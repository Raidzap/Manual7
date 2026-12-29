// Which way the picture goes on the screen, and what the device can afford.
//
// A camera's frames are fixed to the device: V4L2's sensor rotation says how
// far to turn them clockwise for the device held upright in the panel's own
// orientation. Omarchy A turns the whole output when the device turns (a
// wl_output transform, set by the shell's rotation service), and the window
// turns with it, so on screen the picture needs the sensor's turn plus the
// output's: windowRotation().
#pragma once

#include <QRectF>
#include <QSize>
#include <QString>
#include <Qt>

#include <optional>

namespace omacam {

struct CameraInfo;

// The wl_output transform (degrees counter-clockwise, 0/90/180/270) behind
// Qt's screen orientation, which QtWayland derives from the transform and
// the panel's own (untransformed) size.
int outputTransform(Qt::ScreenOrientation orientation, bool panelPortrait);

// The clockwise turn of the picture in the window.
// When the device rotates, a front-facing camera (looking toward the user)
// turns in the opposite sense relative to the viewer compared to a rear-facing
// camera, so the output transform is subtracted for front cameras and added
// for rear cameras.
inline int windowRotation(int deviceRotation, int outputTransform, bool front = false)
{
    const int delta = front ? -outputTransform : outputTransform;
    return (((deviceRotation + delta) % 360) + 360) % 360;
}

// The clockwise turn that puts a camera's picture upright on the device held
// upright. From V4L2's sensor rotation where the driver reports it. A
// built-in camera (it reports front or back) that does not, streaming
// landscape frames on a portrait panel, reads out landscape as phone and
// tablet cameras do (Apple's: AVFoundation's buffers are landscape-right on
// every iPhone and iPad, front and back; V4L2's 270): 90.
int deviceRotation(const CameraInfo &camera, QSize frame, bool panelPortrait);

// Whether the panel itself is portrait: its connected DRM connector's first
// mode, else the framebuffer's size. Nothing when neither says.
std::optional<bool> panelPortrait(const QString &drm = QStringLiteral("/sys/class/drm"),
                                  const QString &fb = QStringLiteral("/sys/class/graphics/fb0"));

// MemTotal in KiB, or 0.
qint64 memoryKiB(const QString &meminfo = QStringLiteral("/proc/meminfo"));

// The live picture's target size: 1920x1080, or 1280x720 on a board with
// little memory (2 GB or less) or without a GPU (Qt Quick's software
// renderer draws the picture on the CPU).
QSize previewTarget(qint64 memoryKiB, bool softwareRendering);

// TARGET's pixel count in the shape of a WINDOW (any orientation), wide as
// cameras' frames are: the live picture fills the window, so a 4:3 tablet
// gets a 4:3 mode that shows the whole sensor, as its photos do, instead of
// a 16:9 one cropped at its long sides. Without a window: TARGET.
QSize previewShape(QSize target, QSize window);

// The part of an image of SOURCE size that fills an item of TARGET size
// without stretching (centred, the rest cropped).
QRectF cropToFill(QSizeF source, QSizeF target);

} // namespace omacam
