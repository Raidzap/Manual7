// Manual7 no Linux: os controles manuais da camera (V4L2), em uma thread
// propria, com a grade de 1/3 de stop e o ISO logaritmico do M7Math.
#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

namespace omacam {

class Manual : public QObject
{
    Q_OBJECT
    // O que a camera aberta oferece: nome -> {min, max}; vazio sem camera.
    Q_PROPERTY(QVariantMap ranges READ ranges NOTIFY rangesChanged)
    // Os valores que o sensor informa agora: nome -> int.
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
public:
    explicit Manual(QObject *parent = nullptr);
    ~Manual() override;

    QVariantMap ranges() const { return m_ranges; }
    QVariantMap values() const { return m_values; }
    bool active() const { return m_active; }
    // Ligar le os valores; desligar devolve tudo ao automatico.
    void setActive(bool on);

    void setDevice(const QString &path);
    // Repete as escolhas, depois que o fluxo de video recomeca.
    void reapply();

    Q_INVOKABLE void set(const QString &name, int value);
    Q_INVOKABLE void automatic();
    // 0..1 no controle deslizante -> valor, e o contrario.
    Q_INVOKABLE int fromSlider(const QString &name, double position) const;
    Q_INVOKABLE double toSlider(const QString &name, int value) const;
    Q_INVOKABLE QString label(const QString &name, int value) const;

Q_SIGNALS:
    void rangesChanged();
    void valuesChanged();
    void activeChanged();
    void touched(const QString &name); // vazio: tudo ao automatico
    void failed(const QString &text);
    void slideRequested(const QString &name, double position); // o mesmo que arrastar e soltar
    void galleryRequested();
    void tapRequested(const QString &name); // o mesmo que tocar no item do painel
    void peakingRequested(double threshold); // negativo desliga

private:
    using Writes = QList<QPair<QString, int>>;
    void write(const Writes &writes);
    void poll();
    static Writes automaticWrites(const QVariantMap &ranges);

    QThread m_thread;
    QObject *m_io = nullptr; // vive em m_thread
    QTimer m_poll;
    QString m_path, m_last;
    bool m_active = false;
    bool m_polling = false;
    int m_generation = 0;
    QVariantMap m_ranges, m_values, m_lastRanges;
    Writes m_chosen; // na ordem em que valem
    QMutex m_lock;
    Writes m_pending; // o ultimo valor de cada controle, ainda nao escrito
};

} // namespace omacam
