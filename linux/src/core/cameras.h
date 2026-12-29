// The cameras: what each capture node is, how its picture is turned, which
// one is the rear, telephoto and front camera. Nothing here names a board:
// a node says what it is through V4L2 (its name, V4L2_CID_CAMERA_ORIENTATION
// and V4L2_CID_CAMERA_SENSOR_ROTATION), as in John Beatty's camera app.
#pragma once

#include <QList>
#include <QStringList>
#include <QSize>
#include <QString>

#include <functional>
#include <optional>

namespace omacam {

// The pixel formats a photo can be made from here (in order of preference),
// and anything else.
enum class PixelFormat { NV12, YUYV, Other };

struct Mode
{
    PixelFormat format = PixelFormat::Other;
    QSize size;
    bool operator==(const Mode &o) const { return format == o.format && size == o.size; }
};

// V4L2_CAMERA_ORIENTATION_*
enum Orientation { Front = 0, Back = 1, External = 2 };

// What a node says about itself through V4L2, beyond what Qt Multimedia lists.
struct NodeInfo
{
    bool memoryToMemory = false; // a codec, not a camera
    std::optional<int> orientation;
    std::optional<int> sensorRotation;
};

struct CameraInfo
{
    QString id;   // the node, /dev/videoN
    QString card; // what the driver calls it: "Rear camera"
    QList<Mode> modes;
    std::optional<int> orientation;
    std::optional<int> sensorRotation;

    // The clockwise quarter turns, in degrees, that put the picture upright.
    // V4L2's sensor rotation is the counter-clockwise correction.
    int rotation() const { return (360 - (sensorRotation.value_or(0) % 360)) % 360; }
    // A front camera's preview is a mirror, as people expect to see themselves.
    bool mirrored() const { return orientation == Front; }
    bool front() const { return orientation == Front; }
    bool telephoto() const { return card.contains(QLatin1String("tele"), Qt::CaseInsensitive); }
};

// "Rear camera" -> "Rear"; a product's own name ("USB Camera") stays.
QString shortLabel(const QString &card);

// Each camera's name for scripts (the D-Bus "camera" action), in the list's
// order: its short label ("Rear", "Telephoto", "Front"), with the node added
// where two share one ("USB (video2)"), as John Beatty's app named them.
QStringList cameraLabels(const QList<CameraInfo> &cameras);
// The camera WANTED names, by its label or its node (/dev/videoN), or -1.
int findCamera(const QList<CameraInfo> &cameras, const QString &wanted);

// The /dev/video* nodes Qt could not list because they cannot be opened,
// with the reason ("/dev/video0: Permission denied"), so a missing camera
// says why in the log. Linux only.
QStringList unopenableNodes();

// Reads a node's V4L2 controls and capabilities (Linux), nothing elsewhere.
std::optional<NodeInfo> probeNode(const QString &path);

// Discovers all usable V4L2 capture nodes under /dev/video* (Linux),
// enumerating NV12 and YUYV modes directly without Qt Multimedia/FFmpeg.
QList<CameraInfo> discoverCameras();

// The cameras among CANDIDATES (Qt's list), in node order: codecs and nodes
// without a mode this app can show are left out, and PROBE fills in what
// V4L2 says beyond Qt's list.
QList<CameraInfo> usableCameras(QList<CameraInfo> candidates,
                                const std::function<std::optional<NodeInfo>(const QString &)> &probe = probeNode);

// Which camera is which: the main back camera, the telephoto (a second back
// lens, the "2x"), the front camera, each an index into the list or -1. A
// device with only external cameras (USB webcams) has them as back cameras;
// with no front camera, a second one stands in for it so it can be reached.
struct Lenses
{
    int back = -1;
    int tele = -1;
    int front = -1;
};
Lenses pickLenses(const QList<CameraInfo> &cameras);

// The live picture's mode: NV12 before YUYV; the shape nearest TARGET's and
// the largest of those up to its size (previewTarget(): 1920x1080, turned a
// 1080x1920 phone panel pixel for pixel; 1280x720 on small boards).
std::optional<Mode> previewMode(const QList<Mode> &modes, QSize target = QSize(1920, 1080));
// A photo's mode: the largest size, in the preview's format where it can.
std::optional<Mode> stillMode(const QList<Mode> &modes, PixelFormat prefer);

} // namespace omacam
