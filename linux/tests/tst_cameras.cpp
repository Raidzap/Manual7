// Which node is which camera, from what the nodes say (fake answers: no
// camera needed), how pictures are turned, and the modes chosen.
#include "core/cameras.h"

#include <QTest>

using namespace omacam;

namespace {
QList<Mode> ispModes()
{
    QList<Mode> modes;
    for (QSize s : {QSize(1280, 720), QSize(1920, 1080), QSize(4032, 3024)}) {
        modes.append({PixelFormat::NV12, s});
        modes.append({PixelFormat::YUYV, s});
    }
    return modes;
}

CameraInfo camera(const QString &id, const QString &card, QList<Mode> modes = ispModes())
{
    CameraInfo c;
    c.id = id;
    c.card = card;
    c.modes = modes;
    return c;
}

// An iPhone 7 Plus's ISP: Rear, Telephoto, Front, each turned 270 by V4L2;
// and a codec node.
std::optional<NodeInfo> fakeProbe(const QString &id)
{
    NodeInfo n;
    if (id == "/dev/video3") {
        n.memoryToMemory = true;
        return n;
    }
    if (id == "/dev/video9")
        return std::nullopt; // a node that cannot be opened: Qt's answer stands
    n.sensorRotation = 270;
    n.orientation = id == "/dev/video2" ? Front : Back;
    return n;
}
} // namespace

class CamerasTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void labels()
    {
        QCOMPARE(shortLabel("Rear camera"), QString("Rear"));
        QCOMPARE(shortLabel("Telephoto camera"), QString("Telephoto"));
        QCOMPARE(shortLabel("USB Camera"), QString("USB"));
        QCOMPARE(shortLabel("Integrated Webcam"), QString("Integrated Webcam"));
        QCOMPARE(shortLabel(""), QString("Camera"));
    }

    void rotationAndMirror()
    {
        CameraInfo c;
        QCOMPARE(c.rotation(), 0);
        QVERIFY(!c.mirrored());
        c.sensorRotation = 270;
        QCOMPARE(c.rotation(), 90);
        c.sensorRotation = 90;
        QCOMPARE(c.rotation(), 270);
        c.sensorRotation = 180;
        QCOMPARE(c.rotation(), 180);
        c.orientation = Front;
        QVERIFY(c.mirrored());
        c.orientation = External;
        QVERIFY(!c.mirrored());
    }

    void iphonePlus()
    {
        const QList<CameraInfo> found = usableCameras(
            {camera("/dev/video2", "Front camera"), camera("/dev/video3", "apple-jpeg"),
             camera("/dev/video0", "Rear camera"), camera("/dev/video1", "Telephoto camera")},
            fakeProbe);
        QCOMPARE(found.size(), 3);
        QCOMPARE(found[0].id, QString("/dev/video0")); // node order
        QCOMPARE(found[0].rotation(), 90);
        QVERIFY(found[2].mirrored());
        const Lenses l = pickLenses(found);
        QCOMPARE(l.back, 0);
        QCOMPARE(l.tele, 1);
        QCOMPARE(l.front, 2);
    }

    void unsupportedFormatsLeftOut()
    {
        const QList<CameraInfo> found = usableCameras(
            {camera("/dev/video0", "Rear camera"), camera("/dev/video5", "MJPEG only", {{PixelFormat::Other, QSize(640, 480)}})},
            fakeProbe);
        QCOMPARE(found.size(), 1);
    }

    void unprobedNodeKept()
    {
        const QList<CameraInfo> found = usableCameras({camera("/dev/video9", "USB Camera")}, fakeProbe);
        QCOMPARE(found.size(), 1);
        QVERIFY(!found[0].orientation);
        const Lenses l = pickLenses(found);
        QCOMPARE(l.back, 0);
        QCOMPARE(l.front, -1);
        QCOMPARE(l.tele, -1);
    }

    void rearAndFront()
    {
        QList<CameraInfo> cams{camera("/dev/video0", "Rear camera"), camera("/dev/video1", "Front camera")};
        cams[1].orientation = Front;
        const Lenses l = pickLenses(cams);
        QCOMPARE(l.back, 0);
        QCOMPARE(l.front, 1);
        QCOMPARE(l.tele, -1);
    }

    void telephotoFirstIsNotMain()
    {
        QList<CameraInfo> cams{camera("/dev/video0", "Telephoto camera"), camera("/dev/video1", "Rear camera")};
        const Lenses l = pickLenses(cams);
        QCOMPARE(l.back, 1);
        QCOMPARE(l.tele, 0);
    }

    void twoWebcamsReachable()
    {
        // No front camera: the second webcam takes the switch button.
        const Lenses l = pickLenses({camera("/dev/video0", "USB Camera"), camera("/dev/video2", "HD Webcam")});
        QCOMPARE(l.back, 0);
        QCOMPARE(l.front, 1);
        QCOMPARE(l.tele, -1);
    }

    void scriptNames()
    {
        const QList<CameraInfo> cams{camera("/dev/video0", "Rear camera"), camera("/dev/video1", "Telephoto camera"),
                                     camera("/dev/video2", "Front camera")};
        QCOMPARE(cameraLabels(cams), QStringList({"Rear", "Telephoto", "Front"}));
        QCOMPARE(findCamera(cams, "Front"), 2);
        QCOMPARE(findCamera(cams, "telephoto"), 1);
        QCOMPARE(findCamera(cams, "/dev/video0"), 0);
        QCOMPARE(findCamera(cams, "Wide"), -1);
        // Two of a name: the node tells them apart, as in John Beatty's app.
        const QList<CameraInfo> webcams{camera("/dev/video0", "USB Camera"), camera("/dev/video4", "USB Camera")};
        QCOMPARE(cameraLabels(webcams), QStringList({"USB (video0)", "USB (video4)"}));
        QCOMPARE(findCamera(webcams, "USB (video4)"), 1);
        QCOMPARE(findCamera(webcams, "USB"), -1);
    }

    void noCameras()
    {
        const Lenses l = pickLenses({});
        QCOMPARE(l.back, -1);
        QCOMPARE(l.front, -1);
    }

    void preview()
    {
        auto m = previewMode(ispModes());
        QVERIFY(m);
        QCOMPARE(m->format, PixelFormat::NV12);
        QCOMPARE(m->size, QSize(1920, 1080));
        QCOMPARE(previewMode(ispModes(), QSize(1280, 720))->size, QSize(1280, 720));
        m = previewMode({{PixelFormat::YUYV, QSize(640, 480)}, {PixelFormat::YUYV, QSize(1280, 720)}});
        QCOMPARE(m->format, PixelFormat::YUYV);
        QCOMPARE(m->size, QSize(1280, 720));
        // Nothing small enough: the smallest.
        m = previewMode({{PixelFormat::NV12, QSize(4000, 3000)}, {PixelFormat::NV12, QSize(3000, 2000)}});
        QCOMPARE(m->size, QSize(3000, 2000));
        QVERIFY(!previewMode({{PixelFormat::Other, QSize(1920, 1080)}}));
    }

    void a9FrontPreview()
    {
        // The A9's front camera lists no 1920x1080: its widescreen 1280x720
        // (a binned preset), not 1600x1200 off the whole 5 MP sensor.
        QList<Mode> front;
        for (QSize s : {QSize(1024, 720), QSize(1376, 968), QSize(1280, 720), QSize(640, 360), QSize(1600, 1200),
                        QSize(1024, 768), QSize(640, 480), QSize(2592, 1936)})
            front.append({PixelFormat::NV12, s});
        QCOMPARE(previewMode(front)->size, QSize(1280, 720));
        QCOMPARE(previewMode(front, QSize(1280, 720))->size, QSize(1280, 720));
        QCOMPARE(stillMode(front, PixelFormat::NV12)->size, QSize(2592, 1936));
    }

    void still()
    {
        auto m = stillMode(ispModes(), PixelFormat::NV12);
        QCOMPARE(m->format, PixelFormat::NV12);
        QCOMPARE(m->size, QSize(4032, 3024));
        m = stillMode({{PixelFormat::YUYV, QSize(4000, 3000)}, {PixelFormat::NV12, QSize(1920, 1080)}}, PixelFormat::NV12);
        QCOMPARE(m->format, PixelFormat::NV12);
        m = stillMode({{PixelFormat::YUYV, QSize(4000, 3000)}, {PixelFormat::Other, QSize(8000, 6000)}}, PixelFormat::NV12);
        QCOMPARE(m->size, QSize(4000, 3000));
    }
};

QTEST_GUILESS_MAIN(CamerasTest)
#include "tst_cameras.moc"
