// The camera stops before the system sleeps. An open camera keeps its ISP
// powered, and a driver may refuse to suspend under it (Apple's t8010-isp
// does, with EBUSY), so a camera left open with the screen off kept the
// device awake (#10). logind says when a sleep starts (PrepareForSleep) and
// waits for the holders of a delay lock, at most InhibitDelayMaxSec (5 s by
// default): the window closes the camera, then lets the lock go, and opens
// the camera again once the system is back. Without a system bus or logind
// it does nothing, and the camera runs as before.
#pragma once

#include <QDBusUnixFileDescriptor>
#include <QObject>

namespace omacam {

class SleepGuard : public QObject
{
    Q_OBJECT
public:
    explicit SleepGuard(QObject *parent = nullptr);

    // The camera is closed: the sleep need not wait for it any longer.
    void release();

Q_SIGNALS:
    void sleeping(); // close the camera, then release()
    void woke();     // the system is back (or the sleep failed)

private Q_SLOTS:
    void onPrepareForSleep(bool start);

private:
    void take();

    QDBusUnixFileDescriptor m_lock;
    bool m_taking = false;
};

} // namespace omacam
