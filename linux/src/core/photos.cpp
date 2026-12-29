#include "photos.h"
#include "orientation.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QVarLengthArray>

#include <algorithm>
#include <utility>

namespace omacam {

QString picturesDirectory()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!dir.isEmpty() && dir != QDir::homePath())
        return dir;
    return QDir::homePath() + QLatin1String("/Pictures");
}

QString stillPath(const QString &directory, const QDateTime &when)
{
    const QString base = QDir(directory).filePath(when.toString(QStringLiteral("'Photo 'yyyy-MM-dd HH.mm.ss")));
    QString path = base + QLatin1String(".jpg");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = QStringLiteral("%1 %2.jpg").arg(base).arg(n);
    return path;
}

QString latestPhoto(const QString &directory)
{
    const QFileInfoList files = QDir(directory).entryInfoList({QStringLiteral("Photo *.jpg")}, QDir::Files,
                                                             QDir::Time);
    return files.isEmpty() ? QString() : files.first().absoluteFilePath();
}

QString videoPath(const QString &directory, const QDateTime &when)
{
    const QString base = QDir(directory).filePath(when.toString(QStringLiteral("'Video 'yyyy-MM-dd HH.mm.ss")));
    QString path = base + QLatin1String(".mp4");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = QStringLiteral("%1-%2.mp4").arg(base).arg(n);
    return path;
}

QString latestMedia(const QString &pictures, const QString &videos)
{
    const QFileInfoList images = QDir(pictures).entryInfoList({QStringLiteral("Photo *.jpg")}, QDir::Files, QDir::Time);
    const QFileInfoList movies = QDir(videos).entryInfoList({QStringLiteral("Video *.mp4")}, QDir::Files, QDir::Time);
    if (images.isEmpty()) return movies.isEmpty() ? QString() : movies.first().absoluteFilePath();
    if (movies.isEmpty()) return images.first().absoluteFilePath();
    return images.first().lastModified() >= movies.first().lastModified()
        ? images.first().absoluteFilePath() : movies.first().absoluteFilePath();
}

QStringList allMedia(const QString &pictures, const QString &videos)
{
    QFileInfoList files = QDir(pictures).entryInfoList({QStringLiteral("Photo *.jpg")}, QDir::Files)
        + QDir(videos).entryInfoList({QStringLiteral("Video *.mp4")}, QDir::Files);
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QStringList out;
    for (const QFileInfo &f : std::as_const(files))
        out.append(f.absoluteFilePath());
    return out;
}

QImage cropSquare(const QImage &image)
{
    if (image.isNull() || image.width() == image.height()) return image;
    const int side = qMin(image.width(), image.height());
    return image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
}

QString ffmpegRotationFilter(int rotation)
{
    switch ((rotation % 360 + 360) % 360) {
    case 0: return {};
    case 90: return QStringLiteral("transpose=1");
    case 180: return QStringLiteral("hflip,vflip");
    case 270: return QStringLiteral("transpose=2");
    default: return {};
    }
}

RecordingAudio recordingAudio(const QString &soundDirectory, const QString &runtimeDirectory)
{
    // ALSA exposes playback and capture separately. A timer alone is common
    // on boards whose cameras work before the audio drivers are available.
    const QDir devices(soundDirectory);
    if (devices.entryList({QStringLiteral("pcmC*D*c")},
                          QDir::Files | QDir::System | QDir::Readable).isEmpty())
        return RecordingAudio::Silent;

    // On Omarchy A, PipeWire exposes the selected input through PulseAudio.
    // ALSA default can point to PCM 0 (playback only) instead of the mic.
    if (!runtimeDirectory.isEmpty() &&
        QFileInfo::exists(QDir(runtimeDirectory).filePath(QStringLiteral("pulse/native"))))
        return RecordingAudio::Pulse;
    return RecordingAudio::Alsa;
}

QStringList ffmpegVideoArgs(int width, int height, PixelFormat format, int rotation,
                            RecordingAudio audio, const QString &path)
{
    QStringList args{QStringLiteral("-loglevel"), QStringLiteral("error"),
                     QStringLiteral("-probesize"), QStringLiteral("32"),
                     QStringLiteral("-analyzeduration"), QStringLiteral("0"),
                     QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"),
                     format == PixelFormat::YUYV ? QStringLiteral("yuyv422") : QStringLiteral("nv12"),
                     QStringLiteral("-video_size"), QStringLiteral("%1x%2").arg(width).arg(height),
                     QStringLiteral("-use_wallclock_as_timestamps"), QStringLiteral("1"),
                     QStringLiteral("-i"), QStringLiteral("pipe:0")};
    const bool withAudio = audio != RecordingAudio::Silent;
    if (withAudio) {
        const bool pulse = audio == RecordingAudio::Pulse;
        args << QStringLiteral("-f") << (pulse ? QStringLiteral("pulse") : QStringLiteral("alsa"))
             << QStringLiteral("-ac") << QStringLiteral("1") << QStringLiteral("-ar")
             << (pulse ? QStringLiteral("48000") : QStringLiteral("22050"))
             << QStringLiteral("-i") << QStringLiteral("default");
    }
    QStringList filters;
    const QString turn = ffmpegRotationFilter(rotation);
    if (!turn.isEmpty()) filters << turn;
    const bool swapped = rotation % 180 != 0;
    const int outW = swapped ? height : width, outH = swapped ? width : height;
    if (qMax(outW, outH) > 640)
        filters << (outW >= outH ? QStringLiteral("scale=640:-2") : QStringLiteral("scale=-2:640"));
    if (!filters.isEmpty()) args << QStringLiteral("-vf") << filters.join(QLatin1Char(','));
    args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
         << QStringLiteral("ultrafast") << QStringLiteral("-tune") << QStringLiteral("zerolatency")
         << QStringLiteral("-profile:v") << QStringLiteral("baseline") << QStringLiteral("-level")
         << QStringLiteral("3.0") << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p")
         << QStringLiteral("-threads") << QStringLiteral("1")
         << QStringLiteral("-b:v") << QStringLiteral("1000k") << QStringLiteral("-maxrate")
         << QStringLiteral("1400k") << QStringLiteral("-bufsize") << QStringLiteral("1400k")
         << QStringLiteral("-g") << QStringLiteral("10") << QStringLiteral("-fps_mode")
         << QStringLiteral("cfr") << QStringLiteral("-r") << QStringLiteral("15");
    if (withAudio) args << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a")
                        << QStringLiteral("64k") << QStringLiteral("-ac") << QStringLiteral("1")
                        << QStringLiteral("-shortest");
    args << QStringLiteral("-movflags") << QStringLiteral("frag_keyframe+empty_moov+default_base_moof")
         << QStringLiteral("-y") << path;
    return args;
}

namespace {
inline quint32 rgb(int y, int u, int v)
{
    const int c = 298 * (y - 16), d = u - 128, e = v - 128;
    auto clamp = [](int x) { return x < 0 ? 0 : (x > 255 ? 255 : x); };
    const int r = clamp((c + 409 * e + 128) >> 8);
    const int g = clamp((c - 100 * d - 208 * e + 128) >> 8);
    const int b = clamp((c + 516 * d + 128) >> 8);
    return 0xff000000u | quint32(r) << 16 | quint32(g) << 8 | quint32(b);
}

// Converts a cropped region of an upright NV12 or YUYV frame into an RGB32
// QImage of size OUT in one pass, always writing destination rows sequentially
// (no vertical-stride cache misses on 90/270 degree rotations).
QImage convertRegion(const YuvFrame &f, int rotation, const QVarLengthArray<int, 1024> &rxMap,
                     const QVarLengthArray<int, 1024> &ryMap)
{
    const int outW = int(rxMap.size()), outH = int(ryMap.size());
    if (outW <= 0 || outH <= 0 || !f.y || (f.format == YuvFrame::NV12 && !f.uv))
        return {};
    QImage image(outW, outH, QImage::Format_RGB32);
    if (image.isNull())
        return {};

    const int lastX = f.width - 1, lastY = f.height - 1;
    QVarLengthArray<qsizetype, 1024> colY(outW), colUv(outW);
    QVarLengthArray<qsizetype, 1024> rowY(outH), rowUv(outH);

    if (f.format == YuvFrame::NV12) {
        auto mapX = [](int sx, qsizetype *yOff, qsizetype *uvOff) {
            *yOff = sx;
            *uvOff = sx & ~1;
        };
        auto mapY = [&](int sy, qsizetype *yOff, qsizetype *uvOff) {
            *yOff = qsizetype(sy) * f.yStride;
            *uvOff = qsizetype(sy >> 1) * f.uvStride;
        };
        for (int ox = 0; ox < outW; ++ox) {
            const int rx = rxMap[ox];
            switch (rotation) {
            case 90: mapY(lastY - rx, &colY[ox], &colUv[ox]); break;
            case 180: mapX(lastX - rx, &colY[ox], &colUv[ox]); break;
            case 270: mapY(rx, &colY[ox], &colUv[ox]); break;
            default: mapX(rx, &colY[ox], &colUv[ox]); break;
            }
        }
        for (int oy = 0; oy < outH; ++oy) {
            const int ry = ryMap[oy];
            switch (rotation) {
            case 90: mapX(ry, &rowY[oy], &rowUv[oy]); break;
            case 180: mapY(lastY - ry, &rowY[oy], &rowUv[oy]); break;
            case 270: mapX(lastX - ry, &rowY[oy], &rowUv[oy]); break;
            default: mapY(ry, &rowY[oy], &rowUv[oy]); break;
            }
        }
        const uchar *const yBase = f.y;
        const uchar *const uvBase = f.uv;
        for (int oy = 0; oy < outH; ++oy) {
            auto *dst = reinterpret_cast<quint32 *>(image.scanLine(oy));
            const uchar *const yRow = yBase + rowY[oy];
            const uchar *const uvRow = uvBase + rowUv[oy];
            for (int ox = 0; ox < outW; ++ox) {
                const uchar *const uv = uvRow + colUv[ox];
                dst[ox] = rgb(yRow[colY[ox]], uv[0], uv[1]);
            }
        }
        return image;
    }

    // YUYV: packed 4 bytes per 2 pixels [Y0 U Y1 V].
    auto mapYuyvX = [](int sx, qsizetype *yOff, qsizetype *uvOff) {
        *yOff = qsizetype(sx) * 2;
        *uvOff = qsizetype(sx & ~1) * 2;
    };
    auto mapYuyvY = [&](int sy, qsizetype *yOff, qsizetype *uvOff) {
        const qsizetype off = qsizetype(sy) * f.yStride;
        *yOff = off;
        *uvOff = off;
    };
    for (int ox = 0; ox < outW; ++ox) {
        const int rx = rxMap[ox];
        switch (rotation) {
        case 90: mapYuyvY(lastY - rx, &colY[ox], &colUv[ox]); break;
        case 180: mapYuyvX(lastX - rx, &colY[ox], &colUv[ox]); break;
        case 270: mapYuyvY(rx, &colY[ox], &colUv[ox]); break;
        default: mapYuyvX(rx, &colY[ox], &colUv[ox]); break;
        }
    }
    for (int oy = 0; oy < outH; ++oy) {
        const int ry = ryMap[oy];
        switch (rotation) {
        case 90: mapYuyvX(ry, &rowY[oy], &rowUv[oy]); break;
        case 180: mapYuyvY(lastY - ry, &rowY[oy], &rowUv[oy]); break;
        case 270: mapYuyvX(lastX - ry, &rowY[oy], &rowUv[oy]); break;
        default: mapYuyvY(ry, &rowY[oy], &rowUv[oy]); break;
        }
    }
    const uchar *const base = f.y;
    for (int oy = 0; oy < outH; ++oy) {
        auto *dst = reinterpret_cast<quint32 *>(image.scanLine(oy));
        const uchar *const yRow = base + rowY[oy];
        const uchar *const uvRow = base + rowUv[oy];
        for (int ox = 0; ox < outW; ++ox) {
            const uchar *const pair = uvRow + colUv[ox];
            dst[ox] = rgb(yRow[colY[ox]], pair[1], pair[3]);
        }
    }
    return image;
}
} // namespace

QImage toUprightImage(const YuvFrame &f, int rotation, int step)
{
    step = qMax(1, step);
    const int w = f.width / step, h = f.height / step;
    if (w <= 0 || h <= 0 || !f.y || (f.format == YuvFrame::NV12 && !f.uv))
        return {};
    rotation = ((rotation % 360) + 360) % 360;
    const bool turned = rotation == 90 || rotation == 270;
    const int outW = turned ? h : w;
    const int outH = turned ? w : h;
    QVarLengthArray<int, 1024> rxMap(outW), ryMap(outH);
    for (int ox = 0; ox < outW; ++ox)
        rxMap[ox] = (rotation == 90) ? (f.height - 1 - (h - 1 - ox) * step) : (ox * step);
    for (int oy = 0; oy < outH; ++oy)
        ryMap[oy] = (rotation == 180) ? (f.height - 1 - (h - 1 - oy) * step)
                  : (rotation == 270) ? (f.width - 1 - (w - 1 - oy) * step)
                  : (oy * step);
    if (rotation == 180) {
        for (int ox = 0; ox < outW; ++ox)
            rxMap[ox] = f.width - 1 - (w - 1 - ox) * step;
    }
    return convertRegion(f, rotation, rxMap, ryMap);
}

QImage toUprightImage(const YuvFrame &f, int rotation, QSize target)
{
    if (f.width <= 0 || f.height <= 0 || !f.y || (f.format == YuvFrame::NV12 && !f.uv))
        return {};
    if (!target.isValid())
        return toUprightImage(f, rotation, 1);
    rotation = ((rotation % 360) + 360) % 360;
    const bool turned = rotation == 90 || rotation == 270;
    const QSize upright(turned ? f.height : f.width, turned ? f.width : f.height);
    const QRect crop = cropToFill(upright, target).toAlignedRect().intersected(QRect(QPoint(0, 0), upright));
    if (crop.isEmpty())
        return {};
    const int outW = qMin(target.width(), crop.width());
    const int outH = qMin(target.height(), crop.height());
    QVarLengthArray<int, 1024> rxMap(outW), ryMap(outH);
    for (int ox = 0; ox < outW; ++ox)
        rxMap[ox] = crop.x() + int((qint64(2 * ox + 1) * crop.width()) / (2 * outW));
    for (int oy = 0; oy < outH; ++oy)
        ryMap[oy] = crop.y() + int((qint64(2 * oy + 1) * crop.height()) / (2 * outH));
    return convertRegion(f, rotation, rxMap, ryMap);
}

} // namespace omacam
