// Tocar para focar, como na Camera do iPhone. O driver nao aceita um ponto de
// foco: a lente percorre as posicoes e a nitidez e medida so em volta do toque.
#pragma once

#include "core/focussweep.h"
#include "frameitem.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QPointer>

namespace omacam {

class Manual;

class TapFocus : public QObject
{
    Q_OBJECT
    // "idle", "searching", "holding" (volta ao automatico se a cena mudar) ou "locked"
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
public:
    explicit TapFocus(Manual *manual, QObject *parent = nullptr);
    QString state() const { return m_state; }

    Q_INVOKABLE void attach(QQuickItem *frame);
    // Coordenadas do proprio FrameItem. Falso quando nao ha o que ajustar.
    Q_INVOKABLE bool focusAt(double x, double y, bool lock);
    // O sol do iPhone: passos de 1/3 EV a partir do valor no inicio do gesto.
    Q_INVOKABLE void beginBrightness();
    Q_INVOKABLE void brightness(int steps);
    void cancel();

Q_SIGNALS:
    void stateChanged();
    void requested(double x, double y, bool lock); // pelo --cmd, em fracoes da tela

private:
    void onFrame(const Nv12Frame &frame);
    void setState(const QString &state);
    void moveLens(int position);
    void search(const Nv12Frame &frame);
    void meter(const Nv12Frame &frame);
    void finish(const Nv12Frame &frame);
    void watchScene(const Nv12Frame &frame);
    QRect region(const Nv12Frame &frame) const;

    Manual *const m_manual;
    QPointer<FrameItem> m_item;
    QString m_state = QStringLiteral("idle");
    QPointF m_uv;
    bool m_lock = false, m_own = false, m_exposure = false, m_focus = false;
    int m_before = -1, m_brightnessFrom = 6;
    FocusSweep m_sweep;
    QElapsedTimer m_since, m_total, m_changedSince;
    int m_skip = 0;
    // Relogio dos quadros, em ms de m_total.
    qint64 m_moved = 0, m_ahead = -1, m_last = 0;
    bool m_far = false; // o ultimo movimento atravessou boa parte do curso
    double m_period = 33;
    const bool m_log, m_trace;
    QList<double> m_scene;
};

} // namespace omacam
