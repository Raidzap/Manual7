#include "cameras.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#ifdef __linux__
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#endif

namespace omacam {

QString shortLabel(const QString &card)
{
    static const QRegularExpression suffix(QStringLiteral("\\s+camera$"), QRegularExpression::CaseInsensitiveOption);
    QString label = card;
    label.remove(suffix);
    label = label.trimmed();
    if (!label.isEmpty())
        return label;
    return card.isEmpty() ? QStringLiteral("Camera") : card;
}

#ifdef __linux__
namespace {
int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do
        r = ioctl(fd, request, arg);
    while (r < 0 && errno == EINTR);
    return r;
}
} // namespace
#endif

std::optional<NodeInfo> probeNode(const QString &path)
{
#ifdef __linux__
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return std::nullopt;
    NodeInfo info;
    v4l2_capability cap = {};
    if (xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0) {
        const quint32 caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
        info.memoryToMemory = caps & (V4L2_CAP_VIDEO_M2M | V4L2_CAP_VIDEO_M2M_MPLANE);
    }
    auto control = [fd](quint32 id) -> std::optional<int> {
        v4l2_control c = {};
        c.id = id;
        if (xioctl(fd, VIDIOC_G_CTRL, &c) < 0)
            return std::nullopt;
        return c.value;
    };
    info.orientation = control(V4L2_CID_CAMERA_ORIENTATION);
    info.sensorRotation = control(V4L2_CID_CAMERA_SENSOR_ROTATION);
    ::close(fd);
    return info;
#else
    Q_UNUSED(path);
    return std::nullopt;
#endif
}

QList<CameraInfo> discoverCameras()
{
    QList<CameraInfo> candidates;
#ifdef __linux__
    const QStringList nodes = QDir(QStringLiteral("/dev")).entryList({QStringLiteral("video*")}, QDir::System, QDir::Name);
    for (const QString &name : nodes) {
        const QString path = QStringLiteral("/dev/") + name;
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        v4l2_capability cap = {};
        if (xioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
            ::close(fd);
            continue;
        }
        const quint32 caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
        const bool m2m = caps & (V4L2_CAP_VIDEO_M2M | V4L2_CAP_VIDEO_M2M_MPLANE);
        const bool capture = caps & V4L2_CAP_VIDEO_CAPTURE;
        const bool mplane = caps & V4L2_CAP_VIDEO_CAPTURE_MPLANE;
        if (m2m || (!capture && !mplane) || !(caps & V4L2_CAP_STREAMING)) {
            ::close(fd);
            continue;
        }
        const quint32 bufType = mplane ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_CAPTURE;

        CameraInfo info;
        info.id = path;
        info.card = QString::fromLocal8Bit(reinterpret_cast<const char *>(cap.card)).trimmed();
        auto control = [fd](quint32 id) -> std::optional<int> {
            v4l2_control c = {};
            c.id = id;
            if (xioctl(fd, VIDIOC_G_CTRL, &c) < 0)
                return std::nullopt;
            return c.value;
        };
        info.orientation = control(V4L2_CID_CAMERA_ORIENTATION);
        info.sensorRotation = control(V4L2_CID_CAMERA_SENSOR_ROTATION);

        for (quint32 fmtIdx = 0;; ++fmtIdx) {
            v4l2_fmtdesc desc = {};
            desc.index = fmtIdx;
            desc.type = bufType;
            if (xioctl(fd, VIDIOC_ENUM_FMT, &desc) < 0)
                break;
            PixelFormat pf = PixelFormat::Other;
            if (desc.pixelformat == V4L2_PIX_FMT_NV12 || desc.pixelformat == V4L2_PIX_FMT_NV12M)
                pf = PixelFormat::NV12;
            else if (desc.pixelformat == V4L2_PIX_FMT_YUYV)
                pf = PixelFormat::YUYV;
            else
                continue;

            auto addMode = [&](int w, int h) {
                if (w <= 0 || h <= 0)
                    return;
                const Mode m{pf, QSize(w, h)};
                if (!info.modes.contains(m))
                    info.modes.append(m);
            };
            bool anySize = false;
            for (quint32 szIdx = 0;; ++szIdx) {
                v4l2_frmsizeenum sz = {};
                sz.index = szIdx;
                sz.pixel_format = desc.pixelformat;
                if (xioctl(fd, VIDIOC_ENUM_FRAMESIZES, &sz) < 0)
                    break;
                anySize = true;
                if (sz.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
                    addMode(int(sz.discrete.width), int(sz.discrete.height));
                } else if (sz.type == V4L2_FRMSIZE_TYPE_STEPWISE || sz.type == V4L2_FRMSIZE_TYPE_CONTINUOUS) {
                    addMode(int(sz.stepwise.max_width), int(sz.stepwise.max_height));
                    if (sz.stepwise.min_width <= 1280 && sz.stepwise.max_width >= 1280
                        && sz.stepwise.min_height <= 720 && sz.stepwise.max_height >= 720)
                        addMode(1280, 720);
                    if (sz.stepwise.min_width <= 1920 && sz.stepwise.max_width >= 1920
                        && sz.stepwise.min_height <= 1080 && sz.stepwise.max_height >= 1080)
                        addMode(1920, 1080);
                    break;
                }
            }
            if (!anySize) {
                v4l2_format cur = {};
                cur.type = bufType;
                if (xioctl(fd, VIDIOC_G_FMT, &cur) == 0) {
                    if (mplane)
                        addMode(int(cur.fmt.pix_mp.width), int(cur.fmt.pix_mp.height));
                    else
                        addMode(int(cur.fmt.pix.width), int(cur.fmt.pix.height));
                }
            }
        }
        ::close(fd);
        if (!info.modes.isEmpty())
            candidates.append(std::move(info));
    }
#endif
    return usableCameras(std::move(candidates), [](const QString &) -> std::optional<NodeInfo> { return std::nullopt; });
}

QStringList cameraLabels(const QList<CameraInfo> &cameras)
{
    QStringList labels;
    for (const CameraInfo &c : cameras)
        labels.append(shortLabel(c.card));
    QStringList out;
    for (int i = 0; i < cameras.size(); ++i) {
        const QString node = cameras[i].id.section(QLatin1Char('/'), -1);
        out.append(labels.count(labels[i]) == 1 ? labels[i] : QStringLiteral("%1 (%2)").arg(labels[i], node));
    }
    return out;
}

int findCamera(const QList<CameraInfo> &cameras, const QString &wanted)
{
    const QStringList labels = cameraLabels(cameras);
    for (int i = 0; i < cameras.size(); ++i) {
        if (labels[i] == wanted || cameras[i].id == wanted)
            return i;
    }
    // A name as people say it: "rear", "front", "telephoto".
    for (int i = 0; i < cameras.size(); ++i) {
        if (labels[i].compare(wanted, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

QStringList unopenableNodes()
{
    QStringList out;
#ifdef __linux__
    const QStringList nodes = QDir(QStringLiteral("/dev")).entryList({QStringLiteral("video*")}, QDir::System);
    for (const QString &name : nodes) {
        const QString path = QStringLiteral("/dev/") + name;
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            ::close(fd);
            continue;
        }
        out.append(QStringLiteral("%1: %2").arg(path, QString::fromLocal8Bit(strerror(errno))));
    }
#endif
    return out;
}

namespace {
int nodeNumber(const QString &id)
{
    static const QRegularExpression digits(QStringLiteral("(\\d+)$"));
    const auto m = digits.match(id);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}
} // namespace

QList<CameraInfo> usableCameras(QList<CameraInfo> candidates,
                                const std::function<std::optional<NodeInfo>(const QString &)> &probe)
{
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const CameraInfo &a, const CameraInfo &b) { return nodeNumber(a.id) < nodeNumber(b.id); });
    QList<CameraInfo> out;
    for (CameraInfo camera : std::as_const(candidates)) {
        if (!previewMode(camera.modes))
            continue;
        if (probe) {
            if (const auto info = probe(camera.id)) {
                if (info->memoryToMemory)
                    continue;
                camera.orientation = info->orientation;
                camera.sensorRotation = info->sensorRotation;
            }
        }
        out.append(camera);
    }
    return out;
}

Lenses pickLenses(const QList<CameraInfo> &cameras)
{
    Lenses lenses;
    QList<int> backs;
    for (int i = 0; i < cameras.size(); ++i) {
        if (cameras[i].front()) {
            if (lenses.front < 0)
                lenses.front = i;
        } else {
            backs.append(i);
        }
    }
    // The main back camera is the first that is not a telephoto.
    for (int i : std::as_const(backs)) {
        if (!cameras[i].telephoto()) {
            lenses.back = i;
            break;
        }
    }
    if (lenses.back < 0 && !backs.isEmpty())
        lenses.back = backs.first();
    for (int i : std::as_const(backs)) {
        if (i != lenses.back && cameras[i].telephoto()) {
            lenses.tele = i;
            break;
        }
    }
    if (lenses.front < 0) {
        for (int i : std::as_const(backs)) {
            if (i != lenses.back && i != lenses.tele) {
                lenses.front = i;
                break;
            }
        }
    }
    return lenses;
}

namespace {
bool supported(PixelFormat f)
{
    return f == PixelFormat::NV12 || f == PixelFormat::YUYV;
}
qint64 area(QSize s)
{
    return qint64(s.width()) * s.height();
}
} // namespace

std::optional<Mode> previewMode(const QList<Mode> &modes, QSize target)
{
    // The picture fills the screen, cropped: the mode whose shape is nearest
    // the target's (no pixels cropped away for nothing), the largest of those
    // up to the target's size (a tenth more allowed). Nothing that small:
    // the smallest mode.
    const qint64 limit = area(target) * 11 / 10;
    const double shape = double(target.width()) / qMax(1, target.height());
    auto shapeOff = [shape](QSize s) { return std::abs(double(s.width()) / s.height() - shape); };
    for (PixelFormat format : {PixelFormat::NV12, PixelFormat::YUYV}) {
        std::optional<Mode> best, smallest;
        for (const Mode &m : modes) {
            if (m.format != format || m.size.isEmpty())
                continue;
            if (!smallest || area(m.size) < area(smallest->size))
                smallest = m;
            if (area(m.size) > limit)
                continue;
            if (!best) {
                best = m;
                continue;
            }
            const double d = shapeOff(m.size), bd = shapeOff(best->size);
            if (d < bd - 0.01 || (std::abs(d - bd) <= 0.01 && area(m.size) > area(best->size)))
                best = m;
        }
        if (best)
            return best;
        if (smallest)
            return smallest;
    }
    return std::nullopt;
}

std::optional<Mode> stillMode(const QList<Mode> &modes, PixelFormat prefer)
{
    std::optional<Mode> best;
    auto better = [&](const Mode &m) {
        if (!best)
            return true;
        const bool mine = m.format == prefer, theirs = best->format == prefer;
        if (mine != theirs)
            return mine;
        if (area(m.size) != area(best->size))
            return area(m.size) > area(best->size);
        return m.size.width() > best->size.width();
    };
    for (const Mode &m : modes) {
        if (supported(m.format) && !m.size.isEmpty() && better(m))
            best = m;
    }
    return best;
}

} // namespace omacam
