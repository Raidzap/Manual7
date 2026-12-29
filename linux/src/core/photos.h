// Photos: where they go, what they are called, and how a camera frame
// becomes an upright picture.
#pragma once

#include "cameras.h"
#include <QDateTime>
#include <QImage>
#include <QString>
#include <QStringList>

namespace omacam {

// Pictures (the XDG pictures directory), or ~/Pictures.
QString picturesDirectory();

// DIRECTORY/"Photo YYYY-MM-DD HH.MM.SS.jpg", or "... 2.jpg" and so on when
// that name is taken.
QString stillPath(const QString &directory, const QDateTime &when = QDateTime::currentDateTime());

// The newest photo this app saved in DIRECTORY, or an empty string.
QString latestPhoto(const QString &directory);
QString videoPath(const QString &directory, const QDateTime &when = QDateTime::currentDateTime());
QString latestMedia(const QString &pictures, const QString &videos);
// Todas, da mais nova a mais antiga.
QStringList allMedia(const QString &pictures, const QString &videos);
QImage cropSquare(const QImage &image);
QString ffmpegRotationFilter(int rotation);
enum class RecordingAudio { Silent, Alsa, Pulse };
RecordingAudio recordingAudio(const QString &soundDirectory, const QString &runtimeDirectory);
QStringList ffmpegVideoArgs(int width, int height, PixelFormat format, int rotation,
                            RecordingAudio audio, const QString &path);

// One NV12 (luma plane, then interleaved CbCr at half height) or YUYV frame,
// with rows STRIDE bytes apart (padding at the end of each row is skipped).
struct YuvFrame
{
    enum Format { NV12, YUYV } format = NV12;
    int width = 0, height = 0;
    const uchar *y = nullptr; // NV12 luma, or the YUYV plane
    int yStride = 0;
    const uchar *uv = nullptr; // NV12 chroma
    int uvStride = 0;
};

// The frame in RGB, turned ROTATION degrees clockwise (0, 90, 180, 270) in
// the same pass. BT.601 limited range, as libswscale's default, which John
// Beatty's app used. Never mirrored: photos are what the camera saw. STEP
// takes every STEP-th pixel and row (the live picture where Qt Quick draws
// on the CPU: smaller, for a fraction of the work).
QImage toUprightImage(const YuvFrame &frame, int rotation, int step = 1);

// Like toUprightImage, but crops the upright frame to fill TARGET and scales
// to at most TARGET in the same single pass (sequential destination writes),
// avoiding wasted work on cropped-off pixels or extra CPU scaling.
QImage toUprightImage(const YuvFrame &frame, int rotation, QSize target);

} // namespace omacam
