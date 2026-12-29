#include "manual.h"

extern "C" {
#include "../../Core/M7Math.h"
}

#include <QFile>
#include <QSemaphore>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <memory>
#include <fcntl.h>
#include <linux/v4l2-controls.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace omacam {

namespace {

struct Control { const char *name; quint32 id; };
constexpr Control Controls[] = {
    {"mode", V4L2_CID_EXPOSURE_AUTO},           // 0 automatico, 1 manual, 2 prioridade do obturador
    {"shutter", V4L2_CID_EXPOSURE},             // microssegundos no t8010-isp
    {"gain", V4L2_CID_ANALOGUE_GAIN},           // 256 = 1x
    {"focusAuto", V4L2_CID_FOCUS_AUTO},
    {"focus", V4L2_CID_FOCUS_ABSOLUTE},
    {"wbAuto", V4L2_CID_AUTO_WHITE_BALANCE},
    {"wb", V4L2_CID_WHITE_BALANCE_TEMPERATURE},
    {"ev", V4L2_CID_AUTO_EXPOSURE_BIAS},        // indice, passos de 1/3 EV
    {"lock", V4L2_CID_3A_LOCK},                 // 1 exposicao, 2 branco, 4 foco
    {"torch", V4L2_CID_FLASH_LED_MODE},         // 0 desligada, 2 lanterna
    {"torchLevel", V4L2_CID_FLASH_TORCH_INTENSITY},
};

quint32 idOf(const QString &name)
{
    for (const Control &c : Controls)
        if (name == QLatin1String(c.name))
            return c.id;
    return 0;
}

int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do r = ::ioctl(fd, request, arg); while (r < 0 && errno == EINTR);
    return r;
}

// Aberto so durante cada operacao: um descritor parado nao segura o ISP
// quando o sistema dorme.
class Device
{
public:
    explicit Device(const QString &path) : fd(::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC)) {}
    ~Device() { if (fd >= 0) ::close(fd); }
    Device(const Device &) = delete;
    Device &operator=(const Device &) = delete;
    const int fd;
};

QVariantMap readValues(int fd, const QVariantMap &ranges)
{
    QVariantMap out;
    for (const Control &c : Controls) {
        if (!ranges.contains(QLatin1String(c.name)))
            continue;
        v4l2_control v = {};
        v.id = c.id;
        if (xioctl(fd, VIDIOC_G_CTRL, &v) == 0)
            out.insert(QLatin1String(c.name), v.value);
    }
    return out;
}

} // namespace

Manual::Manual(QObject *parent)
    : QObject(parent)
    , m_io(new QObject)
{
    m_io->moveToThread(&m_thread);
    m_thread.setObjectName(QStringLiteral("m7"));
    m_thread.start();
    m_poll.setInterval(300);
    connect(&m_poll, &QTimer::timeout, this, &Manual::poll);
}

Manual::~Manual()
{
    if (!m_active && !m_chosen.isEmpty())
        automatic(); // o toque para focar vale com o painel fechado
    setActive(false); // o app Camera original volta a encontrar tudo no automatico
    // Espera essa ultima escrita, sem travar a saida se o driver parar.
    auto done = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(m_io, [done] { done->release(); }, Qt::QueuedConnection);
    done->tryAcquire(1, 2000);
    m_thread.quit();
    if (m_thread.wait(3000))
        delete m_io;
}

Manual::Writes Manual::automaticWrites(const QVariantMap &ranges)
{
    Writes all{{QStringLiteral("lock"), 0}, {QStringLiteral("mode"), 0}, {QStringLiteral("ev"), 6},
               {QStringLiteral("focusAuto"), 1}, {QStringLiteral("wbAuto"), 1}, {QStringLiteral("torch"), 0}};
    Writes out;
    for (const auto &w : all)
        if (ranges.contains(w.first))
            out.append(w);
    return out;
}

void Manual::setActive(bool on)
{
    if (m_active == on)
        return;
    if (!on)
        automatic();
    m_active = on;
    if (on && !m_path.isEmpty())
        m_poll.start();
    else
        m_poll.stop();
    Q_EMIT activeChanged();
}

void Manual::setDevice(const QString &path)
{
    if (path == m_path)
        return;
    // Outra lente recomeca no automatico, como no iOS; a anterior tambem fica
    // assim. O sono do sistema (caminho vazio) nao escreve em camera fechada.
    if (!m_ranges.isEmpty())
        m_lastRanges = m_ranges;
    if (!path.isEmpty() && !m_last.isEmpty() && path != m_last) {
        const QString old = m_last;
        const Writes writes = automaticWrites(m_lastRanges);
        QMetaObject::invokeMethod(m_io, [old, writes] {
            const Device d(old);
            for (const auto &w : writes) {
                v4l2_control v = {};
                v.id = idOf(w.first);
                v.value = w.second;
                if (d.fd >= 0)
                    xioctl(d.fd, VIDIOC_S_CTRL, &v);
            }
        }, Qt::QueuedConnection);
    }
    if (!path.isEmpty() && path != m_last)
        m_chosen.clear(); // a mesma camera, de volta do sono, mantem as escolhas
    if (!path.isEmpty())
        m_last = path;
    m_path = path;
    ++m_generation;
    m_polling = false;
    m_ranges.clear();
    m_values.clear();
    Q_EMIT rangesChanged();
    Q_EMIT valuesChanged();
    if (path.isEmpty()) {
        m_poll.stop();
        return;
    }
    if (m_active)
        m_poll.start();
    const int generation = m_generation;
    QMetaObject::invokeMethod(m_io, [this, path, generation] {
        QVariantMap ranges;
        QVariantMap values;
        const Device d(path);
        if (d.fd >= 0) {
            for (const Control &c : Controls) {
                v4l2_queryctrl q = {};
                q.id = c.id;
                if (xioctl(d.fd, VIDIOC_QUERYCTRL, &q) == 0 && !(q.flags & V4L2_CTRL_FLAG_DISABLED))
                    ranges.insert(QLatin1String(c.name), QVariantList{q.minimum, q.maximum});
            }
            values = readValues(d.fd, ranges);
        }
        QMetaObject::invokeMethod(this, [this, ranges, values, generation] {
            if (generation != m_generation)
                return;
            m_ranges = ranges;
            m_values = values;
            Q_EMIT rangesChanged();
            Q_EMIT valuesChanged();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void Manual::write(const Writes &writes)
{
    if (m_path.isEmpty() || writes.isEmpty())
        return;
    bool scheduled;
    {
        QMutexLocker lock(&m_lock);
        scheduled = !m_pending.isEmpty();
        for (const auto &w : writes) {
            // Arrastar gera muitos valores: so o mais novo de cada um vai ao sensor.
            m_pending.removeIf([&w](const auto &p) { return p.first == w.first; });
            m_pending.append(w);
        }
    }
    if (scheduled)
        return;
    const QString path = m_path;
    QMetaObject::invokeMethod(m_io, [this, path] {
        Writes now;
        {
            QMutexLocker lock(&m_lock);
            now.swap(m_pending);
        }
        const Device d(path);
        QString error;
        for (const auto &w : std::as_const(now)) {
            v4l2_control v = {};
            v.id = idOf(w.first);
            v.value = w.second;
            if (d.fd < 0 || xioctl(d.fd, VIDIOC_S_CTRL, &v) < 0)
                error = QStringLiteral("%1: %2").arg(w.first, QString::fromLocal8Bit(strerror(errno)));
        }
        if (!error.isEmpty())
            QMetaObject::invokeMethod(this, [this, error] { Q_EMIT failed(error); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void Manual::set(const QString &name, int value)
{
    const QVariantList range = m_ranges.value(name).toList();
    if (range.size() != 2 || !idOf(name))
        return;
    value = qBound(range[0].toInt(), value, range[1].toInt());
    Q_EMIT touched(name);
    Writes writes;
    // Mexer em um valor passa o seu grupo para manual, partindo do que o
    // sensor usa agora para o outro valor da exposicao.
    if ((name == QLatin1String("shutter") || name == QLatin1String("gain")) && m_values.value(QStringLiteral("mode")).toInt() != 1) {
        const QString other = name == QLatin1String("shutter") ? QStringLiteral("gain") : QStringLiteral("shutter");
        writes.append({QStringLiteral("mode"), 1});
        writes.append({other, m_values.value(other).toInt()});
        m_values.insert(QStringLiteral("mode"), 1);
    } else if (name == QLatin1String("focus")) {
        writes.append({QStringLiteral("focusAuto"), 0});
        m_values.insert(QStringLiteral("focusAuto"), 0);
    } else if (name == QLatin1String("wb")) {
        writes.append({QStringLiteral("wbAuto"), 0});
        m_values.insert(QStringLiteral("wbAuto"), 0);
    }
    writes.append({name, value});
    m_values.insert(name, value);
    for (const auto &w : std::as_const(writes)) {
        m_chosen.removeIf([&w](const auto &p) { return p.first == w.first; });
        m_chosen.append(w);
    }
    write(writes);
    Q_EMIT valuesChanged();
}

void Manual::automatic()
{
    Q_EMIT touched(QString());
    const Writes writes = automaticWrites(m_ranges);
    m_chosen.clear();
    for (const auto &w : writes)
        m_values.insert(w.first, w.second);
    write(writes);
    Q_EMIT valuesChanged();
}

void Manual::reapply()
{
    write(m_chosen);
}

void Manual::poll()
{
    if (m_polling || m_path.isEmpty() || m_ranges.isEmpty())
        return;
    m_polling = true;
    const QString path = m_path;
    const QVariantMap ranges = m_ranges;
    const int generation = m_generation;
    QMetaObject::invokeMethod(m_io, [this, path, ranges, generation] {
        const Device d(path);
        const QVariantMap values = d.fd >= 0 ? readValues(d.fd, ranges) : QVariantMap();
        QMetaObject::invokeMethod(this, [this, values, generation] {
            if (generation != m_generation)
                return;
            m_polling = false;
            {
                QMutexLocker lock(&m_lock);
                if (!m_pending.isEmpty())
                    return; // leitura mais velha que o dedo
            }
            if (!values.isEmpty() && values != m_values) {
                m_values = values;
                Q_EMIT valuesChanged();
            }
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

int Manual::fromSlider(const QString &name, double position) const
{
    const QVariantList range = m_ranges.value(name).toList();
    if (range.size() != 2)
        return 0;
    const double lo = range[0].toDouble(), hi = range[1].toDouble();
    position = qBound(0.0, position, 1.0);
    if (name == QLatin1String("gain"))
        return int(std::lround(m7_iso_from_slider(position, lo, hi)));
    int first, last;
    if (name == QLatin1String("shutter") && m7_shutter_range(lo / 1e6, hi / 1e6, &first, &last))
        return int(std::lround(m7_shutter_seconds(first + int(std::lround(position * (last - first)))) * 1e6));
    const int value = int(std::lround(lo + position * (hi - lo)));
    return name == QLatin1String("wb") ? (value + 25) / 50 * 50 : value;
}

double Manual::toSlider(const QString &name, int value) const
{
    const QVariantList range = m_ranges.value(name).toList();
    if (range.size() != 2 || range[1].toInt() <= range[0].toInt())
        return 0;
    const double lo = range[0].toDouble(), hi = range[1].toDouble();
    const double v = qBound(lo, double(value), hi);
    if (name == QLatin1String("gain"))
        return std::log(v / lo) / std::log(hi / lo);
    int first, last, index;
    if (name == QLatin1String("shutter") && m7_shutter_range(lo / 1e6, hi / 1e6, &first, &last) && last > first
        && m7_shutter_nearest(v / 1e6, lo / 1e6, hi / 1e6, &index))
        return double(index - first) / (last - first);
    return (v - lo) / (hi - lo);
}

QString Manual::label(const QString &name, int value) const
{
    if (name == QLatin1String("shutter"))
        return value >= 250000 ? QStringLiteral("%1 s").arg(value / 1e6, 0, 'f', 2)
                               : QStringLiteral("1/%1").arg(std::lround(1e6 / qMax(1, value)));
    if (name == QLatin1String("gain"))
        return QStringLiteral("%1×").arg(value / 256.0, 0, 'f', 1);
    if (name == QLatin1String("ev"))
        return QStringLiteral("%1%2").arg(value > 6 ? QStringLiteral("+") : QString()).arg((value - 6) / 3.0, 0, 'f', 1);
    if (name == QLatin1String("wb"))
        return QStringLiteral("%1 K").arg(value);
    const double p = toSlider(name, value);
    return QStringLiteral("%1").arg(p, 0, 'f', 2);
}

} // namespace omacam
