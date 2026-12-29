// Camera for Omarchy A: the live picture of this device's cameras, and
// photos. Adapted from John Beatty's (johnbeatty) camera app.
#include "controller.h"
#include "manual.h"
#include "tapfocus.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QSocketNotifier>
#include <QWindow>

#include <csignal>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace {

// One camera app at a time: a second start shows the first one's window.
QString socketPath()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    // Uma sessao SSH pode nao ter XDG_RUNTIME_DIR; a pasta e a mesma.
    const QString own = QStringLiteral("/run/user/%1").arg(::getuid());
    if (qEnvironmentVariableIsEmpty("XDG_RUNTIME_DIR") && QFileInfo(own).isWritable())
        dir = own;
    if (dir.isEmpty())
        dir = QDir::tempPath();
    return dir + QLatin1String("/dev.manual7.camera");
}

bool forwardToRunning()
{
    QLocalSocket socket;
    socket.connectToServer(socketPath());
    if (!socket.waitForConnected(500))
        return false;
    socket.write("show\n");
    socket.waitForBytesWritten(500);
    return true;
}

// SIGINT and SIGTERM quit through the event loop, so the camera stops and
// closes as on a normal quit.
int signalPipe[2] = {-1, -1};
void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const auto n = ::write(signalPipe[1], &c, 1);
}

void test(const char *format, const QString &value = {})
{
    fprintf(stderr, "omacam test: ");
    fprintf(stderr, format, qPrintable(value));
    fprintf(stderr, "\n");
    fflush(stderr);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && (!strcmp(argv[1], "--version") || !strcmp(argv[1], "-v"))) {
        printf("omacam %s\n", OMACAM_VERSION);
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        printf("Usage: m7camera [--cmd \"m7 on|off, set NAME VALUE, peak 0..1|-1, tap NAME, slide NAME 0..1, focus X Y [lock], auto, photo, gallery, camera NAME, state\"]\nThe live picture of this device's cameras; the shutter saves a photo to Pictures.\n");
        return 0;
    }

    if (argc > 2 && !strcmp(argv[1], "--cmd")) {
        QCoreApplication app(argc, argv); // sem tela: serve tambem por SSH
        QLocalSocket socket;
        socket.connectToServer(socketPath());
        if (!socket.waitForConnected(500)) {
            fprintf(stderr, "m7camera: not running\n");
            return 1;
        }
        socket.write(QByteArray(argv[2]) + '\n');
        while (socket.state() == QLocalSocket::ConnectedState && socket.waitForReadyRead(2000)) {}
        fputs(socket.readAll().constData(), stdout);
        return 0;
    }

    if (qgetenv("OMACAM_RENDERER") == "software")
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("omacam"));
    QCoreApplication::setApplicationName(QStringLiteral("m7camera"));
    QCoreApplication::setApplicationVersion(QStringLiteral(OMACAM_VERSION));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Manual7"));
    QGuiApplication::setDesktopFileName(QStringLiteral("dev.manual7.camera"));
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("org.orchardlinux.camera")));

    if (forwardToRunning())
        return 0;
    QLocalServer server;
    QLocalServer::removeServer(socketPath()); // a crashed one's socket
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketPath()))
        fprintf(stderr, "omacam: cannot listen on %s: %s\n", qPrintable(socketPath()), qPrintable(server.errorString()));

    const bool demo = qEnvironmentVariableIntValue("OMACAM_DEMO") == 1;
    omacam::Controller controller(demo);
    // Os nomes no D-Bus ficam com o app Camera original.
    omacam::Manual manual;
    omacam::TapFocus tapFocus(&manual);
    auto follow = [&] { manual.setDevice(controller.streamingDevice()); };
    QObject::connect(&controller, &omacam::Controller::changed, &manual, follow);
    QObject::connect(&controller, &omacam::Controller::firstFrame, &manual, [&] { follow(); manual.reapply(); });
    // A foto troca o modo do sensor e volta: as escolhas valem de novo.
    QObject::connect(&controller, &omacam::Controller::photoSaved, &manual, [&] {
        QTimer::singleShot(400, &manual, &omacam::Manual::reapply);
    });
    QObject::connect(&manual, &omacam::Manual::failed, &controller, &omacam::Controller::toast);
    if (::pipe(signalPipe) == 0) {
        auto *notifier = new QSocketNotifier(signalPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] {
            char c;
            [[maybe_unused]] const auto n = ::read(signalPipe[0], &c, 1);
            QCoreApplication::quit();
        });
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
    }
    if (const QString photo = qEnvironmentVariable("OMACAM_TEST_PHOTO"); !photo.isEmpty())
        controller.setLastPhoto(photo);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("manual"), &manual);
    engine.rootContext()->setContextProperty(QStringLiteral("tapFocus"), &tapFocus);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("Omacam", "Main");

    QObject::connect(&server, &QLocalServer::newConnection, &app, [&server, &manual, &controller, &tapFocus] {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            // m7camera --cmd "...": um comando por conexao, so deste usuario.
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket, &manual, &controller, &tapFocus] {
                if (!socket->canReadLine())
                    return;
                const QStringList w = QString::fromUtf8(socket->readLine()).trimmed().split(QLatin1Char(' '));
                if (w[0] == QLatin1String("show"))
                    return;
                if (w[0] == QLatin1String("m7") && w.size() == 2)
                    manual.setActive(w[1] == QLatin1String("on"));
                else if (w[0] == QLatin1String("set") && w.size() == 3)
                    manual.set(w[1], w[2].toInt());
                else if (w[0] == QLatin1String("peak") && w.size() == 2)
                    Q_EMIT manual.peakingRequested(w[1].toDouble());
                else if (w[0] == QLatin1String("tap") && w.size() == 2)
                    Q_EMIT manual.tapRequested(w[1]);
                else if (w[0] == QLatin1String("focus") && w.size() >= 3)
                    Q_EMIT tapFocus.requested(w[1].toDouble(), w[2].toDouble(), w.value(3) == QLatin1String("lock"));
                else if (w[0] == QLatin1String("auto"))
                    manual.automatic();
                else if (w[0] == QLatin1String("slide") && w.size() == 3)
                    Q_EMIT manual.slideRequested(w[1], w[2].toDouble());
                else if (w[0] == QLatin1String("gallery"))
                    Q_EMIT manual.galleryRequested();
                else if (w[0] == QLatin1String("photo"))
                    controller.takePhoto();
                else if (w[0] == QLatin1String("camera") && w.size() == 2)
                    controller.chooseCamera(w[1]);
                QJsonObject state{{QStringLiteral("m7"), manual.active()}, {QStringLiteral("camera"), controller.streamingDevice()}, {QStringLiteral("focus"), tapFocus.state()},
                                  {QStringLiteral("values"), QJsonObject::fromVariantMap(manual.values())}};
                socket->write(QJsonDocument(state).toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
                socket->disconnectFromServer();
            });
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            for (QWindow *window : QGuiApplication::topLevelWindows()) {
                window->show();
                window->raise();
                window->requestActivate();
            }
        }
    });

    // Tests (CI): OMACAM_SCREENSHOT=FILE saves the window
    // OMACAM_SCREENSHOT_DELAY seconds (default 5) after start, then quits.
    if (const QString shot = qEnvironmentVariable("OMACAM_SCREENSHOT"); !shot.isEmpty()) {
        const int delay = qEnvironmentVariableIsSet("OMACAM_SCREENSHOT_DELAY")
            ? qEnvironmentVariableIntValue("OMACAM_SCREENSHOT_DELAY") : 5;
        // Headless there is no desktop platform theme to name the XDG icon
        // directories; add them as it does, then say whether the desktop
        // entry's icon is found.
        QStringList paths = QIcon::themeSearchPaths();
        for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
            if (!paths.contains(dir + QLatin1String("/icons")))
                paths.append(dir + QLatin1String("/icons"));
        QIcon::setThemeSearchPaths(paths);
        if (QIcon::themeName().isEmpty())
            QIcon::setThemeName(QStringLiteral("hicolor"));
        test("icon %s", QIcon::fromTheme(QStringLiteral("org.orchardlinux.camera")).isNull() ? QStringLiteral("missing")
                                                                                          : QStringLiteral("found"));
        QTimer::singleShot(delay * 1000, &app, [shot] {
            int status = 1;
            for (QWindow *window : QGuiApplication::topLevelWindows()) {
                auto *quick = qobject_cast<QQuickWindow *>(window);
                if (quick && quick->isVisible()) {
                    status = quick->grabWindow().save(shot) ? 0 : 1;
                    break;
                }
            }
            QCoreApplication::exit(status);
        });
    }
    // OMACAM_TEST_SHOOT=1: a photo two seconds after the first frame; =dbus:
    // the photo a script asks for. Says where it went and how big it is,
    // then quits.
    const QString shoot = qEnvironmentVariable("OMACAM_TEST_SHOOT");
    if (shoot == QLatin1String("1") || shoot == QLatin1String("dbus")) {
        if (shoot == QLatin1String("1"))
            QObject::connect(&controller, &omacam::Controller::firstFrame, &controller, [&controller] {
                QTimer::singleShot(2000, &controller, &omacam::Controller::takePhoto);
            });
        QObject::connect(&controller, &omacam::Controller::photoSaved, &app, [](const QString &path, QSize size) {
            fprintf(stderr, "omacam test: saved %s %dx%d\n", qPrintable(path), size.width(), size.height());
            QTimer::singleShot(1500, qApp, [] { QCoreApplication::exit(0); });
        });
        QObject::connect(&controller, &omacam::Controller::photoFailed, &app, [](const QString &reason) {
            test("photo failed: %s", reason);
            QCoreApplication::exit(1);
        });
    }

    return app.exec();
}
