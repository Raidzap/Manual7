// The picture's turn on the screen, the panel's own orientation, what a
// board can afford, and the crop.
#include "core/cameras.h"
#include "core/orientation.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

using namespace omacam;

namespace {
void write(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}
} // namespace

class OrientationTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void outputTransformOnAPortraitPanel()
    {
        // QtWayland: NORMAL -> Portrait, 90 -> InvertedLandscape,
        // 180 -> InvertedPortrait, 270 -> Landscape.
        QCOMPARE(outputTransform(Qt::PortraitOrientation, true), 0);
        QCOMPARE(outputTransform(Qt::InvertedLandscapeOrientation, true), 90);
        QCOMPARE(outputTransform(Qt::InvertedPortraitOrientation, true), 180);
        QCOMPARE(outputTransform(Qt::LandscapeOrientation, true), 270);
    }

    void outputTransformOnALandscapePanel()
    {
        QCOMPARE(outputTransform(Qt::LandscapeOrientation, false), 0);
        QCOMPARE(outputTransform(Qt::PortraitOrientation, false), 90);
        QCOMPARE(outputTransform(Qt::InvertedLandscapeOrientation, false), 180);
        QCOMPARE(outputTransform(Qt::InvertedPortraitOrientation, false), 270);
    }

    void windowTurn()
    {
        // The A10's rear camera (sensor rotation 270, so 90 on the device):
        // upright held upright; the output turned 90 (the window turned a
        // quarter counter-clockwise on the panel) needs a quarter more.
        QCOMPARE(windowRotation(90, 0), 90);
        QCOMPARE(windowRotation(90, 90), 180);
        QCOMPARE(windowRotation(90, 270), 0);
        QCOMPARE(windowRotation(90, 180), 270);
        QCOMPARE(windowRotation(0, 0), 0);

        // Landscape tablet rear camera (deviceRotation 0 and 180) across all 4 turns.
        QCOMPARE(windowRotation(0, 0, false), 0);
        QCOMPARE(windowRotation(0, 90, false), 90);
        QCOMPARE(windowRotation(0, 180, false), 180);
        QCOMPARE(windowRotation(0, 270, false), 270);
        QCOMPARE(windowRotation(180, 0, false), 180);
        QCOMPARE(windowRotation(180, 90, false), 270);
        QCOMPARE(windowRotation(180, 180, false), 0);
        QCOMPARE(windowRotation(180, 270, false), 90);

        // Front camera subtracts the output transform: 0 and 180 coincide with
        // rear, while 90 and 270 differ by 180 degrees to stay upright.
        QCOMPARE(windowRotation(0, 0, true), 0);
        QCOMPARE(windowRotation(0, 90, true), 270);
        QCOMPARE(windowRotation(0, 180, true), 180);
        QCOMPARE(windowRotation(0, 270, true), 90);

        QCOMPARE(windowRotation(180, 0, true), 180);
        QCOMPARE(windowRotation(180, 90, true), 90);
        QCOMPARE(windowRotation(180, 180, true), 0);
        QCOMPARE(windowRotation(180, 270, true), 270);

        // Portrait panel front camera (deviceRotation 90) across all 4 turns.
        QCOMPARE(windowRotation(90, 0, true), 90);
        QCOMPARE(windowRotation(90, 90, true), 0);
        QCOMPARE(windowRotation(90, 180, true), 270);
        QCOMPARE(windowRotation(90, 270, true), 180);
    }

    void deviceTurn()
    {
        CameraInfo c;
        c.orientation = Back;
        // Reported: from the control.
        c.sensorRotation = 270;
        QCOMPARE(deviceRotation(c, QSize(1920, 1080), true), 90);
        c.sensorRotation = 0;
        QCOMPARE(deviceRotation(c, QSize(1920, 1080), true), 0);
        // Not reported (the A9's and A7's ISP): a built-in camera's landscape
        // frames on a portrait panel, as phone cameras read out.
        c.sensorRotation.reset();
        QCOMPARE(deviceRotation(c, QSize(1920, 1080), true), 90);
        c.orientation = Front;
        QCOMPARE(deviceRotation(c, QSize(1280, 720), true), 90);
        // A landscape panel (a laptop), portrait frames, a webcam: untouched.
        QCOMPARE(deviceRotation(c, QSize(1280, 720), false), 0);
        QCOMPARE(deviceRotation(c, QSize(720, 1280), true), 0);
        c.orientation = External;
        QCOMPARE(deviceRotation(c, QSize(1280, 720), true), 0);
        c.orientation.reset();
        QCOMPARE(deviceRotation(c, QSize(1280, 720), true), 0);
    }

    void panelFromDrm()
    {
        QTemporaryDir dir;
        const QString drm = dir.filePath("drm"), fb = dir.filePath("fb0");
        QVERIFY(!panelPortrait(drm, fb));
        write(drm + "/card0-HDMI-A-1/status", "disconnected\n");
        write(drm + "/card0-HDMI-A-1/modes", "1920x1080\n");
        write(drm + "/card0-DSI-1/status", "connected\n");
        write(drm + "/card0-DSI-1/modes", "1242x2208\n1080x1920\n");
        QCOMPARE(panelPortrait(drm, fb), std::optional<bool>(true));
        write(drm + "/card0-DSI-1/modes", "2048x1536\n");
        QCOMPARE(panelPortrait(drm, fb), std::optional<bool>(false));
    }

    void panelFromFramebuffer()
    {
        QTemporaryDir dir;
        write(dir.filePath("fb0/virtual_size"), "750,1334\n");
        QCOMPARE(panelPortrait(dir.filePath("none"), dir.filePath("fb0")), std::optional<bool>(true));
    }

    void memory()
    {
        QTemporaryDir dir;
        write(dir.filePath("meminfo"), "MemTotal:        1938292 kB\nMemFree:          123456 kB\n");
        QCOMPARE(memoryKiB(dir.filePath("meminfo")), qint64(1938292));
        QCOMPARE(memoryKiB(dir.filePath("none")), qint64(0));
    }

    void targets()
    {
        QCOMPARE(previewTarget(3 * 1024 * 1024, false), QSize(1920, 1080)); // A10, 3 GB
        QCOMPARE(previewTarget(1938292, false), QSize(1280, 720));          // A9, 2 GB
        QCOMPARE(previewTarget(990000, false), QSize(1280, 720));           // A7, 1 GB
        QCOMPARE(previewTarget(8 * 1024 * 1024, true), QSize(1280, 720));   // no GPU
        QCOMPARE(previewTarget(0, false), QSize(1920, 1080));               // unknown
    }

    void shapes()
    {
        // A phone's 9:16 panel keeps 16:9, in either orientation.
        QCOMPARE(previewShape(QSize(1920, 1080), QSize(1080, 1920)), QSize(1920, 1080));
        QCOMPARE(previewShape(QSize(1920, 1080), QSize(1920, 1080)), QSize(1920, 1080));
        // A 4:3 tablet window (iPad Air 2, 1536x2048 less the panel) gets
        // the same pixel count at its shape, so previewMode() picks a 4:3
        // mode: the whole sensor, as the photos show it.
        const QSize ipad = previewShape(QSize(1280, 720), QSize(1536, 1996));
        QVERIFY(std::abs(double(ipad.width()) / ipad.height() - 1996.0 / 1536) < 0.01);
        QVERIFY(std::abs(double(ipad.width()) * ipad.height() - 1280.0 * 720) < 3000);
        const QList<Mode> air2 = {{PixelFormat::NV12, QSize(1920, 1080)}, {PixelFormat::NV12, QSize(1280, 720)},
                                  {PixelFormat::NV12, QSize(1296, 972)}, {PixelFormat::NV12, QSize(1024, 768)},
                                  {PixelFormat::NV12, QSize(640, 480)}};
        QCOMPARE(previewMode(air2, ipad)->size, QSize(1024, 768));
        QCOMPARE(previewMode(air2, previewShape(QSize(1280, 720), QSize(720, 1280)))->size, QSize(1280, 720));
        // No window yet: the target as it is.
        QCOMPARE(previewShape(QSize(1280, 720), QSize()), QSize(1280, 720));
    }

    void crop()
    {
        // A turned 720x1280 picture in a 414x872 window: full height, the
        // sides cropped evenly.
        const QRectF r = cropToFill(QSizeF(720, 1280), QSizeF(414, 872));
        QCOMPARE(r.height(), 1280.0);
        QVERIFY(qAbs(r.width() - 1280.0 * 414 / 872) < 0.01);
        QVERIFY(qAbs(r.x() - (720 - r.width()) / 2) < 0.01);
        QCOMPARE(r.y(), 0.0);
        QCOMPARE(cropToFill(QSizeF(100, 50), QSizeF(200, 100)), QRectF(0, 0, 100, 50));
    }
};

QTEST_GUILESS_MAIN(OrientationTest)
#include "tst_orientation.moc"
