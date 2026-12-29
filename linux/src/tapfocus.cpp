#include "tapfocus.h"

#include "manual.h"

#include <QDateTime>

#include <cmath>
#include <cstdio>

namespace omacam {

namespace {
constexpr int FirstMoveMs = 220;    // a lente pode atravessar todo o curso
constexpr int FramesPerStep = 2;
constexpr int SceneSettleMs = 1200; // foco e exposicao assentam antes da referencia
constexpr int SceneChangedMs = 600; // mudanca que dura, nao uma mao passando

QList<double> sceneGrid(const Nv12Frame &f)
{
    QList<double> out;
    const int w = f.width / 8, h = f.height / 6;
    const auto *y = reinterpret_cast<const uchar *>(f.yData.constData());
    double total = 0;
    for (int j = 0; j < 6; ++j)
        for (int i = 0; i < 8; ++i) {
            out.append(regionMean(y, f.width, i * w, j * h, w, h) + 4);
            total += out.last();
        }
    for (double &v : out)
        v *= out.size() / total; // relativo: a exposicao subir inteira nao e outra cena
    return out;
}
} // namespace

TapFocus::TapFocus(Manual *manual, QObject *parent)
    : QObject(parent)
    , m_manual(manual)
    , m_settle(qEnvironmentVariableIsSet("M7_FOCUS_SETTLE") ? qEnvironmentVariableIntValue("M7_FOCUS_SETTLE") : 90)
    , m_log(qEnvironmentVariableIntValue("M7_FOCUS_LOG") >= 1)
    , m_trace(qEnvironmentVariableIntValue("M7_FOCUS_LOG") == 2)
{
    // Outra lente, o painel M7 ou o dedo no controle de foco valem mais.
    connect(manual, &Manual::rangesChanged, this, &TapFocus::cancel);
    connect(manual, &Manual::activeChanged, this, &TapFocus::cancel);
    connect(manual, &Manual::touched, this, [this](const QString &name) {
        if (!m_own && (name.isEmpty() || name == QLatin1String("focus") || name == QLatin1String("focusAuto")))
            cancel();
    });
}

void TapFocus::attach(QQuickItem *frame)
{
    m_item = qobject_cast<FrameItem *>(frame);
    if (m_item)
        connect(m_item, &FrameItem::nv12Arrived, this, &TapFocus::onFrame);
}

void TapFocus::setState(const QString &state)
{
    if (m_state == state)
        return;
    m_state = state;
    Q_EMIT stateChanged();
}

void TapFocus::cancel()
{
    m_scene.clear();
    setState(QStringLiteral("idle"));
}

void TapFocus::moveLens(int position)
{
    m_own = true;
    m_manual->set(QStringLiteral("focus"), position);
    m_own = false;
    m_measured = 0;
    m_sum = 0;
    m_since.start();
}

bool TapFocus::focusAt(double x, double y, bool lock)
{
    if (!m_item || m_manual->ranges().isEmpty())
        return false;
    const QVariantList range = m_manual->ranges().value(QStringLiteral("focus")).toList();
    m_focus = range.size() == 2;
    // Com o M7 aberto a exposicao e de quem esta nos controles.
    m_exposure = !m_manual->active() && m_manual->ranges().contains(QStringLiteral("ev"));
    if (!m_focus && !m_exposure)
        return false;
    m_uv = m_item->rawPoint(x, y);
    m_lock = lock;
    m_scene.clear();
    m_own = true;
    if (m_manual->values().value(QStringLiteral("lock")).toInt() && !m_manual->active())
        m_manual->set(QStringLiteral("lock"), 0);
    m_own = false;
    m_before = m_manual->values().value(QStringLiteral("focusAuto")).toInt() == 0
        ? m_manual->values().value(QStringLiteral("focus")).toInt() : -1;
    m_total.start();
    m_skip = 0;
    if (m_focus) {
        m_sweep.start(range[0].toInt(), range[1].toInt());
        moveLens(m_sweep.position());
        m_wait = qMax(m_settle, FirstMoveMs);
    }
    m_state.clear(); // outro toque durante a busca tambem avisa a tela
    setState(QStringLiteral("searching"));
    return true;
}

QRect TapFocus::region(const Nv12Frame &f) const
{
    const int side = qMin(f.width, f.height) / 5 & ~1;
    const int x = qBound(0, int(m_uv.x() * f.width) - side / 2, f.width - side);
    const int y = qBound(0, int(m_uv.y() * f.height) - side / 2, f.height - side);
    return {x, y, side, side};
}

// O driver mede o quadro inteiro; a compensacao leva o ponto tocado ao cinza medio.
void TapFocus::meter(const Nv12Frame &f)
{
    if (!m_exposure)
        return;
    const QRect r = region(f);
    const double mean = regionMean(reinterpret_cast<const uchar *>(f.yData.constData()), f.width, r.x(), r.y(), r.width(), r.height());
    const double light = std::pow(qMax(mean, 4.0) / 255.0, 2.2);
    const int now = m_manual->values().value(QStringLiteral("ev"), 6).toInt();
    // No maximo 1 EV por conta propria (6 = neutro); mais que isso, so pelo sol.
    const int ev = qBound(3, now + int(std::lround(3 * 0.7 * std::log2(0.18 / light))), 9);
    if (m_log)
        fprintf(stderr, "m7 foco: luz %.0f, ev %d -> %d\n", mean, now, ev);
    if (ev != now)
        m_manual->set(QStringLiteral("ev"), ev);
}

void TapFocus::onFrame(const Nv12Frame &f)
{
    // M7_FOCUS_LOG=2: nitidez e luz do centro em cada quadro, para medir a lente.
    if (m_trace && f.isValid()) {
        const int side = f.height / 4 & ~1, x = (f.width - side) / 2, y = (f.height - side) / 2;
        const auto *p = reinterpret_cast<const uchar *>(f.yData.constData());
        fprintf(stderr, "q %lld %.5f %.1f\n", (long long)QDateTime::currentMSecsSinceEpoch(),
                regionSharpness(p, f.width, x, y, side, side), regionMean(p, f.width, x, y, side, side));
    }
    if (m_state == QLatin1String("holding")) {
        watchScene(f);
        return;
    }
    if (m_state != QLatin1String("searching") || !f.isValid())
        return;
    if (m_skip++ == 0)
        meter(f);
    if (!m_focus) {
        if (m_total.elapsed() > 700)
            finish(f);
        return;
    }
    if (m_since.elapsed() < m_wait)
        return;
    const QRect r = region(f);
    m_sum += regionSharpness(reinterpret_cast<const uchar *>(f.yData.constData()), f.width, r.x(), r.y(), r.width(), r.height());
    if (++m_measured < FramesPerStep)
        return;
    const int from = m_sweep.position();
    m_sweep.feed(m_sum / m_measured);
    if (!m_sweep.running()) {
        finish(f);
        return;
    }
    moveLens(m_sweep.position());
    m_wait = std::abs(m_sweep.position() - from) > 64 ? qMax(m_settle, FirstMoveMs) : m_settle;
}

void TapFocus::finish(const Nv12Frame &f)
{
    if (m_focus) {
        const bool found = m_sweep.conclusive();
        if (m_log) {
            fprintf(stderr, "m7 foco: %s %d em %lld ms:", found ? "achou" : "sem contraste", m_sweep.best(), (long long)m_total.elapsed());
            for (const auto &s : m_sweep.samples())
                fprintf(stderr, " %d=%.5f", s.first, s.second);
            fputc('\n', stderr);
        }
        if (found) {
            moveLens(m_sweep.best());
        } else {
            m_own = true;
            if (m_before >= 0)
                m_manual->set(QStringLiteral("focus"), m_before);
            else
                m_manual->set(QStringLiteral("focusAuto"), 1);
            m_own = false;
        }
    }
    meter(f);
    if (m_lock && m_exposure)
        m_manual->set(QStringLiteral("lock"), 1);
    m_since.start();
    m_changedSince.invalidate();
    // No M7 o valor achado fica, como se viesse do controle deslizante.
    setState(m_lock || m_manual->active() ? QStringLiteral("locked") : QStringLiteral("holding"));
}

void TapFocus::watchScene(const Nv12Frame &f)
{
    if (!f.isValid() || m_skip++ % 8 || m_since.elapsed() < SceneSettleMs)
        return;
    const QList<double> now = sceneGrid(f);
    if (m_scene.isEmpty()) {
        m_scene = now;
        return;
    }
    double difference = 0;
    for (int i = 0; i < now.size(); ++i)
        difference += std::abs(now[i] - m_scene[i]);
    if (difference / now.size() < 0.22) {
        m_changedSince.invalidate();
        return;
    }
    if (!m_changedSince.isValid())
        m_changedSince.start();
    if (m_changedSince.elapsed() < SceneChangedMs)
        return;
    if (m_log)
        fprintf(stderr, "m7 foco: a cena mudou, volta ao automatico\n");
    m_own = true;
    m_manual->automatic();
    m_own = false;
    cancel();
}

void TapFocus::beginBrightness()
{
    m_brightnessFrom = m_manual->values().value(QStringLiteral("ev"), 6).toInt();
}

void TapFocus::brightness(int steps)
{
    if (m_state != QLatin1String("holding") || m_manual->active())
        return;
    m_manual->set(QStringLiteral("ev"), m_brightnessFrom + steps);
    m_scene.clear(); // a luz mudou de proposito
    m_since.start();
}

} // namespace omacam
