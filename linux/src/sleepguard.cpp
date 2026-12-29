#include "sleepguard.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <cstdio>

namespace omacam {

namespace {

const QString Login1 = QStringLiteral("org.freedesktop.login1");
const QString Login1Path = QStringLiteral("/org/freedesktop/login1");
const QString Login1Manager = QStringLiteral("org.freedesktop.login1.Manager");

void log(const QString &text)
{
    fprintf(stderr, "omacam: %s\n", qPrintable(text));
    fflush(stderr);
}

} // namespace

SleepGuard::SleepGuard(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        log(QStringLiteral("no system bus: the camera is not stopped before sleep"));
        return;
    }
    bus.connect(Login1, Login1Path, Login1Manager, QStringLiteral("PrepareForSleep"), this,
                SLOT(onPrepareForSleep(bool)));
    take();
}

void SleepGuard::take()
{
    if (m_lock.isValid() || m_taking)
        return;
    m_taking = true;
    QDBusMessage call = QDBusMessage::createMethodCall(Login1, Login1Path, Login1Manager, QStringLiteral("Inhibit"));
    call << QStringLiteral("sleep") << QStringLiteral("Camera") << QStringLiteral("Stops the camera before sleep")
         << QStringLiteral("delay");
    // Asked without waiting: nothing at start waits for logind.
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QDBusUnixFileDescriptor> reply = *w;
        m_taking = false;
        if (reply.isError())
            log(QStringLiteral("no sleep delay from logind (%1): the camera stops at sleep, but sleep won't wait for it")
                    .arg(reply.error().message()));
        else
            m_lock = reply.value();
        w->deleteLater();
    });
}

void SleepGuard::release()
{
    // The last copy of the descriptor closes it, which ends the lock.
    m_lock = QDBusUnixFileDescriptor();
}

void SleepGuard::onPrepareForSleep(bool start)
{
    if (start) {
        Q_EMIT sleeping();
    } else {
        take(); // for the next sleep
        Q_EMIT woke();
    }
}

} // namespace omacam
