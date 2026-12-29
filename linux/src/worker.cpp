#include "worker.h"

#include "core/photos.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QMetaObject>
#include <QStandardPaths>
#include <QTimer>
#include <QThreadPool>

#ifdef __linux__
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace omacam {

namespace {

// The first frames in a new mode are dark while auto exposure settles.
constexpr int StillSettleMs = 800;
constexpr quint32 BufferCount = 4;

#ifdef __linux__
int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do
        r = ::ioctl(fd, request, arg);
    while (r < 0 && errno == EINTR);
    return r;
}

quint32 fourccFor(PixelFormat pf, bool mplane)
{
    if (pf == PixelFormat::YUYV)
        return V4L2_PIX_FMT_YUYV;
    return mplane ? V4L2_PIX_FMT_NV12M : V4L2_PIX_FMT_NV12;
}
#endif

struct OwnedYuv {
    YuvFrame::Format format = YuvFrame::NV12;
    int width = 0, height = 0;
    int yStride = 0, uvStride = 0;
    QByteArray yData;
    QByteArray uvData;

    YuvFrame view() const
    {
        YuvFrame f;
        f.format = format;
        f.width = width;
        f.height = height;
        f.y = reinterpret_cast<const uchar *>(yData.constData());
        f.yStride = yStride;
        f.uv = uvData.isEmpty() ? nullptr : reinterpret_cast<const uchar *>(uvData.constData());
        f.uvStride = uvStride;
        return f;
    }
};

QString saveStill(const OwnedYuv &owned, int rotation, const QString &path, bool square, QSize *size)
{
    const QImage image = toUprightImage(owned.view(), rotation, 1);
    if (image.isNull())
        return QStringLiteral("cannot convert the frame");
    const QImage saved = square ? cropSquare(image) : image;
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return QStringLiteral("cannot make %1").arg(QFileInfo(path).absolutePath());
    QImageWriter writer(path, "jpeg");
    writer.setQuality(92);
    if (!writer.write(saved))
        return writer.errorString();
    *size = saved.size();
    return {};
}

} // namespace

CameraWorker::CameraWorker(QObject *parent)
    : QObject(parent)
{
}

CameraWorker::~CameraWorker()
{
    close();
}

void CameraWorker::setLiveConfig(int rotation, QSize targetSize, bool gpuNv12)
{
    QMutexLocker lock(&m_lock);
    m_liveRotation = rotation;
    m_liveTarget = targetSize;
    m_liveGpuNv12 = gpuNv12;
}

void CameraWorker::open(int token, const QString &devicePath, const Mode &preview)
{
    if (m_recorder) {
        Q_EMIT failed(token, QStringLiteral("cannot switch camera while recording"));
        return;
    }
    if (m_stillPending)
        finishStill(QStringLiteral("the camera changed"));
    // One camera streams at a time: an ISP serves one at once, so the old one
    // stops and closes before the next opens.
    close();
    m_token = token;
    m_seenFrame = false;
    m_devicePath = devicePath;
    m_preview = preview;
    if (devicePath.isEmpty())
        return;

#ifdef __linux__
    m_fd = ::open(QFile::encodeName(devicePath).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        Q_EMIT failed(m_token, QStringLiteral("%1: %2").arg(devicePath, QString::fromLocal8Bit(strerror(errno))));
        return;
    }
    v4l2_capability cap = {};
    if (xioctl(m_fd, VIDIOC_QUERYCAP, &cap) < 0) {
        Q_EMIT failed(m_token, QStringLiteral("VIDIOC_QUERYCAP failed: %1").arg(QString::fromLocal8Bit(strerror(errno))));
        close();
        return;
    }
    const quint32 caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS) ? cap.device_caps : cap.capabilities;
    m_mplane = (caps & V4L2_CAP_VIDEO_CAPTURE_MPLANE) && !(caps & V4L2_CAP_VIDEO_CAPTURE);
    m_bufType = m_mplane ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_CAPTURE;

    QString error;
    if (!startStream(preview, &error)) {
        Q_EMIT failed(m_token, error);
        close();
    }
#else
    Q_EMIT failed(m_token, QStringLiteral("V4L2 capture is only supported on Linux"));
#endif
}

bool CameraWorker::startStream(const Mode &mode, QString *error)
{
#ifdef __linux__
    stopStream();
    if (m_fd < 0) {
        if (error)
            *error = QStringLiteral("camera not open");
        return false;
    }

    v4l2_format fmt = {};
    fmt.type = m_bufType;
    if (m_mplane) {
        fmt.fmt.pix_mp.width = quint32(mode.size.width());
        fmt.fmt.pix_mp.height = quint32(mode.size.height());
        fmt.fmt.pix_mp.pixelformat = fourccFor(mode.format, true);
        fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
        if (xioctl(m_fd, VIDIOC_S_FMT, &fmt) < 0) {
            // Fall back to single-plane NV12 fourcc inside mplane if NV12M is rejected.
            if (mode.format == PixelFormat::NV12) {
                fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
                if (xioctl(m_fd, VIDIOC_S_FMT, &fmt) < 0) {
                    if (error)
                        *error = QStringLiteral("VIDIOC_S_FMT: %1").arg(QString::fromLocal8Bit(strerror(errno)));
                    return false;
                }
            } else {
                if (error)
                    *error = QStringLiteral("VIDIOC_S_FMT: %1").arg(QString::fromLocal8Bit(strerror(errno)));
                return false;
            }
        }
        m_width = int(fmt.fmt.pix_mp.width);
        m_height = int(fmt.fmt.pix_mp.height);
        m_numPlanes = qMax(1, int(fmt.fmt.pix_mp.num_planes));
        m_yStride = int(fmt.fmt.pix_mp.plane_fmt[0].bytesperline);
        m_uvStride = m_numPlanes > 1 ? int(fmt.fmt.pix_mp.plane_fmt[1].bytesperline) : m_yStride;
        m_pixelFormat = (fmt.fmt.pix_mp.pixelformat == V4L2_PIX_FMT_YUYV) ? PixelFormat::YUYV : PixelFormat::NV12;
    } else {
        fmt.fmt.pix.width = quint32(mode.size.width());
        fmt.fmt.pix.height = quint32(mode.size.height());
        fmt.fmt.pix.pixelformat = fourccFor(mode.format, false);
        fmt.fmt.pix.field = V4L2_FIELD_NONE;
        if (xioctl(m_fd, VIDIOC_S_FMT, &fmt) < 0) {
            if (error)
                *error = QStringLiteral("VIDIOC_S_FMT: %1").arg(QString::fromLocal8Bit(strerror(errno)));
            return false;
        }
        m_width = int(fmt.fmt.pix.width);
        m_height = int(fmt.fmt.pix.height);
        m_numPlanes = 1;
        m_yStride = int(fmt.fmt.pix.bytesperline);
        m_uvStride = m_yStride;
        m_pixelFormat = (fmt.fmt.pix.pixelformat == V4L2_PIX_FMT_YUYV) ? PixelFormat::YUYV : PixelFormat::NV12;
    }
    if (m_yStride <= 0)
        m_yStride = m_pixelFormat == PixelFormat::YUYV ? m_width * 2 : m_width;
    if (m_uvStride <= 0)
        m_uvStride = m_yStride;

    v4l2_requestbuffers req = {};
    req.count = BufferCount;
    req.type = m_bufType;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(m_fd, VIDIOC_REQBUFS, &req) < 0 || req.count == 0) {
        if (error)
            *error = QStringLiteral("VIDIOC_REQBUFS: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        return false;
    }

    m_buffers.resize(req.count);
    for (quint32 i = 0; i < req.count; ++i) {
        v4l2_buffer buf = {};
        v4l2_plane planes[VIDEO_MAX_PLANES] = {};
        buf.type = m_bufType;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (m_mplane) {
            buf.m.planes = planes;
            buf.length = quint32(m_numPlanes);
        }
        if (xioctl(m_fd, VIDIOC_QUERYBUF, &buf) < 0) {
            if (error)
                *error = QStringLiteral("VIDIOC_QUERYBUF: %1").arg(QString::fromLocal8Bit(strerror(errno)));
            stopStream();
            return false;
        }
        if (m_mplane) {
            m_buffers[i].planes.resize(size_t(m_numPlanes));
            for (int p = 0; p < m_numPlanes; ++p) {
                void *addr = ::mmap(nullptr, planes[p].length, PROT_READ | PROT_WRITE, MAP_SHARED, m_fd,
                                    off_t(planes[p].m.mem_offset));
                if (addr == MAP_FAILED) {
                    if (error)
                        *error = QStringLiteral("mmap failed");
                    stopStream();
                    return false;
                }
                m_buffers[i].planes[size_t(p)] = {addr, planes[p].length};
            }
        } else {
            void *addr = ::mmap(nullptr, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, m_fd, off_t(buf.m.offset));
            if (addr == MAP_FAILED) {
                if (error)
                    *error = QStringLiteral("mmap failed");
                stopStream();
                return false;
            }
            m_buffers[i].planes.push_back({addr, buf.length});
        }
        if (xioctl(m_fd, VIDIOC_QBUF, &buf) < 0) {
            if (error)
                *error = QStringLiteral("VIDIOC_QBUF: %1").arg(QString::fromLocal8Bit(strerror(errno)));
            stopStream();
            return false;
        }
    }

    quint32 type = m_bufType;
    if (xioctl(m_fd, VIDIOC_STREAMON, &type) < 0) {
        if (error)
            *error = QStringLiteral("VIDIOC_STREAMON: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        stopStream();
        return false;
    }

    m_notifier = std::make_unique<QSocketNotifier>(m_fd, QSocketNotifier::Read);
    connect(m_notifier.get(), &QSocketNotifier::activated, this, &CameraWorker::onReadable);
    return true;
#else
    Q_UNUSED(mode);
    Q_UNUSED(error);
    return false;
#endif
}

void CameraWorker::stopStream()
{
#ifdef __linux__
    m_notifier.reset();
    if (m_fd >= 0 && !m_buffers.empty()) {
        quint32 type = m_bufType;
        xioctl(m_fd, VIDIOC_STREAMOFF, &type);
    }
    for (Buffer &b : m_buffers) {
        for (MappedPlane &p : b.planes) {
            if (p.ptr && p.ptr != MAP_FAILED)
                ::munmap(p.ptr, p.length);
        }
    }
    m_buffers.clear();
    if (m_fd >= 0) {
        v4l2_requestbuffers req = {};
        req.count = 0;
        req.type = m_bufType;
        req.memory = V4L2_MEMORY_MMAP;
        xioctl(m_fd, VIDIOC_REQBUFS, &req);
    }
#endif
}

void CameraWorker::stop(int token)
{
    if (m_stillPending)
        finishStill(QStringLiteral("the system went to sleep"));
    close(); // finishes a recording, so its video is kept
    m_token = token;
    m_seenFrame = false;
    m_devicePath.clear();
    Q_EMIT stopped(token);
}

void CameraWorker::close()
{
    if (m_recorder)
        finishRecording();
    stopStream();
#ifdef __linux__
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
#endif
}

void CameraWorker::startRecording(int token, const QString &path, int rotation, RecordingAudio audio)
{
    if (m_recorder || m_fd < 0 || !m_seenFrame) {
        Q_EMIT recordingFinished(token, path, QStringLiteral("camera is not ready to record")); return;
    }
    const QString exe = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (exe.isEmpty()) { Q_EMIT recordingFinished(token, path, QStringLiteral("ffmpeg is unavailable")); return; }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        Q_EMIT recordingFinished(token, path, QStringLiteral("cannot create Videos directory")); return;
    }
    m_recordToken = token; m_recordPath = path; m_recordAccepting = true;
    m_recordPacer.invalidate();
    m_recorder = new QProcess(this);
    m_recorder->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_recorder, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) {
                QTimer::singleShot(0, this, [this] {
                    if (m_recorder && m_recorder->state() != QProcess::Running)
                        finishRecording();
                });
            });
    m_recorder->start(exe, ffmpegVideoArgs(m_width, m_height, m_pixelFormat, rotation, audio, path), QIODevice::ReadWrite);
    if (!m_recorder->waitForStarted(1000)) {
        const QString error = m_recorder->errorString(); delete m_recorder; m_recorder = nullptr;
        m_recordAccepting = false; Q_EMIT recordingFinished(token, path, error);
    }
}

void CameraWorker::stopRecording(int token)
{
    if (m_recorder && token == m_recordToken) finishRecording();
}

void CameraWorker::finishRecording(const QString &reason)
{
    if (!m_recorder) return;
    m_recordAccepting = false;
    QProcess *process = m_recorder;
    if (process->bytesToWrite() > 0)
        process->waitForBytesWritten(500);
    process->closeWriteChannel();
    bool sentSigInt = false;
    if (!process->waitForFinished(2500)) {
#ifdef __linux__
        if (const qint64 pid = process->processId(); pid > 0) {
            ::kill(pid_t(pid), SIGINT);
            sentSigInt = true;
        }
#endif
        if (!process->waitForFinished(3000)) {
            process->terminate();
            if (!process->waitForFinished(500)) { process->kill(); process->waitForFinished(500); }
        }
    }
    const int token = m_recordToken; const QString path = m_recordPath;
    const bool hasFile = QFileInfo::exists(path) && QFileInfo(path).size() > 0;
    QString error = reason;
    if (error.isEmpty() && !sentSigInt && (process->exitStatus() != QProcess::NormalExit || process->exitCode() != 0))
        error = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
    if (error.isEmpty() && !hasFile) error = QStringLiteral("ffmpeg produced no video");
    m_recorder = nullptr; process->deleteLater();
    Q_EMIT recordingFinished(token, error.isEmpty() ? path : QString(), error);
}

void CameraWorker::takeStill(int token, const Mode &still, int rotation, const QString &path, bool square)
{
    if (m_fd < 0 || m_stillPending || m_recorder) {
        Q_EMIT stillDone(token, {}, {}, QStringLiteral("no camera"));
        return;
    }
    m_stillPending = true;
    m_stillToken = token;
    m_stillRotation = rotation;
    m_stillSquare = square;
    m_stillPath = path;
    m_stillSize = still.size;
    m_stillSince.invalidate();
    m_stillSwitched = !(still == m_preview);
    if (m_stillSwitched) {
        QString error;
        if (!startStream(still, &error) && !startStillWithoutTorch(still, &error))
            finishStill(error);
    } else {
        m_stillSize = QSize(m_width, m_height);
    }
}

void CameraWorker::onReadable()
{
#ifdef __linux__
    if (m_fd < 0)
        return;
    v4l2_buffer buf = {};
    v4l2_plane planes[VIDEO_MAX_PLANES] = {};
    buf.type = m_bufType;
    buf.memory = V4L2_MEMORY_MMAP;
    if (m_mplane) {
        buf.m.planes = planes;
        buf.length = quint32(m_numPlanes);
    }
    if (xioctl(m_fd, VIDIOC_DQBUF, &buf) < 0) {
        if (errno != EAGAIN)
            Q_EMIT failed(m_token, QStringLiteral("VIDIOC_DQBUF: %1").arg(QString::fromLocal8Bit(strerror(errno))));
        return;
    }

    auto requeue = [&] {
        xioctl(m_fd, VIDIOC_QBUF, &buf);
    };

    if (buf.index >= m_buffers.size()) {
        requeue();
        return;
    }

    const QSize frameSize(m_width, m_height);
    if (!m_seenFrame) {
        m_seenFrame = true;
        Q_EMIT firstFrame(m_token, frameSize);
    }
    if (m_logFps) {
        if (!m_fpsSince.isValid())
            m_fpsSince.start();
        ++m_frames;
        if (m_fpsSince.elapsed() >= 1000) {
            Q_EMIT fps(m_frames * 1000.0 / m_fpsSince.elapsed());
            m_frames = 0;
            m_fpsSince.restart();
        }
    }

    auto copyFrame = [&]() -> OwnedYuv {
        OwnedYuv out;
        out.format = (m_pixelFormat == PixelFormat::YUYV) ? YuvFrame::YUYV : YuvFrame::NV12;
        out.width = m_width;
        out.height = m_height;
        out.yStride = m_yStride;
        out.uvStride = m_uvStride;
        const Buffer &b = m_buffers[buf.index];
        const size_t yBytes = size_t(m_yStride) * size_t(m_height);
        if (out.format == YuvFrame::YUYV) {
            if (!b.planes.empty() && b.planes[0].length >= yBytes)
                out.yData = QByteArray(static_cast<const char *>(b.planes[0].ptr), qsizetype(yBytes));
        } else {
            const size_t uvBytes = size_t(m_uvStride) * size_t(m_height / 2);
            if (b.planes.size() >= 2) {
                if (b.planes[0].length >= yBytes && b.planes[1].length >= uvBytes) {
                    out.yData = QByteArray(static_cast<const char *>(b.planes[0].ptr), qsizetype(yBytes));
                    out.uvData = QByteArray(static_cast<const char *>(b.planes[1].ptr), qsizetype(uvBytes));
                }
            } else if (!b.planes.empty() && b.planes[0].length >= yBytes + uvBytes) {
                const auto *base = static_cast<const char *>(b.planes[0].ptr);
                out.yData = QByteArray(base, qsizetype(yBytes));
                out.uvData = QByteArray(base + yBytes, qsizetype(uvBytes));
            }
        }
        return out;
    };

    bool captureStillNow = false;
    if (m_stillPending && (!m_stillSize.isValid() || frameSize == m_stillSize)) {
        if (m_stillSwitched) {
            if (!m_stillSince.isValid())
                m_stillSince.start();
            if (m_stillSince.elapsed() >= StillSettleMs)
                captureStillNow = true;
        } else {
            captureStillNow = true;
        }
    }

    OwnedYuv stillCopy;
    if (captureStillNow)
        stillCopy = copyFrame();

    // At most one frame is handed to QProcess at a time, paced to ~15 fps so
    // the dual-core A5 keeps UI & touch responsive while encoding.
    if (m_recorder && m_recordAccepting && m_recorder->state() == QProcess::Running
        && m_recorder->bytesToWrite() == 0
        && (!m_recordPacer.isValid() || m_recordPacer.elapsed() >= 66)) {
        m_recordPacer.restart();
        const Buffer &b = m_buffers[buf.index];
        QByteArray packed;
        if (m_pixelFormat == PixelFormat::YUYV && !b.planes.empty()
            && b.planes[0].length >= size_t(m_yStride) * size_t(m_height)) {
            packed.resize(m_width * m_height * 2);
            for (int row = 0; row < m_height; ++row)
                std::memcpy(packed.data() + row * m_width * 2,
                            static_cast<const char *>(b.planes[0].ptr) + row * m_yStride, size_t(m_width * 2));
        } else if (m_pixelFormat == PixelFormat::NV12) {
            const size_t yBytes = size_t(m_yStride) * size_t(m_height), uvBytes = size_t(m_uvStride) * size_t(m_height / 2);
            const char *y = nullptr, *uv = nullptr;
            if (b.planes.size() >= 2 && b.planes[0].length >= yBytes && b.planes[1].length >= uvBytes) {
                y = static_cast<const char *>(b.planes[0].ptr); uv = static_cast<const char *>(b.planes[1].ptr);
            } else if (!b.planes.empty() && b.planes[0].length >= yBytes + uvBytes) {
                y = static_cast<const char *>(b.planes[0].ptr); uv = y + yBytes;
            }
            if (y && uv) {
                packed.resize(m_width * m_height * 3 / 2); char *out = packed.data();
                for (int row = 0; row < m_height; ++row) std::memcpy(out + row * m_width, y + row * m_yStride, size_t(m_width));
                out += m_width * m_height;
                for (int row = 0; row < m_height / 2; ++row) std::memcpy(out + row * m_width, uv + row * m_uvStride, size_t(m_width));
            }
        }
        if (!packed.isEmpty()) m_recorder->write(packed);
    }

    int rotation = 0;
    QSize target;
    bool gpuNv12 = false;
    {
        QMutexLocker lock(&m_lock);
        rotation = m_liveRotation;
        target = m_liveTarget;
        gpuNv12 = m_liveGpuNv12;
    }

    if (gpuNv12 && m_pixelFormat == PixelFormat::NV12 && (m_width % 2) == 0 && (m_height % 2) == 0) {
        auto packPlane = [](const char *src, int srcStride, int rowBytes, int rows) -> QByteArray {
            if (srcStride == rowBytes)
                return QByteArray(src, qsizetype(rowBytes) * qsizetype(rows));
            QByteArray dst(qsizetype(rowBytes) * qsizetype(rows), Qt::Uninitialized);
            char *out = dst.data();
            for (int r = 0; r < rows; ++r)
                std::memcpy(out + qsizetype(r) * rowBytes, src + qsizetype(r) * srcStride, size_t(rowBytes));
            return dst;
        };
        const Buffer &b = m_buffers[buf.index];
        const size_t yBytes = size_t(m_yStride) * size_t(m_height);
        const size_t uvBytes = size_t(m_uvStride) * size_t(m_height / 2);
        const char *ySrc = nullptr;
        const char *uvSrc = nullptr;
        if (b.planes.size() >= 2 && b.planes[0].length >= yBytes && b.planes[1].length >= uvBytes) {
            ySrc = static_cast<const char *>(b.planes[0].ptr);
            uvSrc = static_cast<const char *>(b.planes[1].ptr);
        } else if (!b.planes.empty() && b.planes[0].length >= yBytes + uvBytes) {
            ySrc = static_cast<const char *>(b.planes[0].ptr);
            uvSrc = ySrc + yBytes;
        }
        if (ySrc && uvSrc) {
            Nv12Frame nv12;
            nv12.width = m_width;
            nv12.height = m_height;
            nv12.rotation = rotation;
            nv12.yData = packPlane(ySrc, m_yStride, m_width, m_height);
            nv12.uvData = packPlane(uvSrc, m_uvStride, m_width, m_height / 2);
            Q_EMIT liveNv12(nv12);
        }
    } else if (!m_converting.exchange(true)) {
        OwnedYuv liveCopy = captureStillNow ? stillCopy : copyFrame();
        CameraWorker *self = this;
        QThreadPool::globalInstance()->start([self, liveCopy = std::move(liveCopy), rotation, target] {
            const QImage image = target.isValid() ? toUprightImage(liveCopy.view(), rotation, target)
                                                  : toUprightImage(liveCopy.view(), rotation, 1);
            if (!image.isNull())
                Q_EMIT self->liveImage(image);
            self->m_converting = false;
        });
    }

    requeue();

    if (captureStillNow) {
        m_stillPending = false;
        restorePreview();
        const int token = m_stillToken, rotation = m_stillRotation;
        const bool square = m_stillSquare;
        const QString path = m_stillPath;
        CameraWorker *self = this;
        QThreadPool::globalInstance()->start([self, stillCopy = std::move(stillCopy), rotation, path, square, token] {
            QSize size;
            const QString error = saveStill(stillCopy, rotation, path, square, &size);
            Q_EMIT self->stillDone(token, error.isEmpty() ? path : QString(), size, error);
        });
    }
#endif
}

// O t8010-isp so aumenta a memoria da camera (a foto de 12 MP pede mais que a
// previa) reiniciando o firmware, e a lanterna acesa impede: REQBUFS responde
// EBUSY em toda foto ate ela apagar. Apaga, abre o modo da foto e reacende;
// a memoria continua grande, entao isso acontece no maximo uma vez.
bool CameraWorker::startStillWithoutTorch(const Mode &still, QString *error)
{
#ifdef __linux__
    v4l2_control torch = {};
    torch.id = V4L2_CID_FLASH_LED_MODE;
    if (m_fd < 0 || xioctl(m_fd, VIDIOC_G_CTRL, &torch) < 0 || torch.value != V4L2_FLASH_LED_MODE_TORCH)
        return false;
    torch.value = V4L2_FLASH_LED_MODE_NONE;
    if (xioctl(m_fd, VIDIOC_S_CTRL, &torch) < 0)
        return false;
    const bool started = startStream(still, error);
    torch.value = V4L2_FLASH_LED_MODE_TORCH;
    xioctl(m_fd, VIDIOC_S_CTRL, &torch);
    return started;
#else
    Q_UNUSED(still);
    Q_UNUSED(error);
    return false;
#endif
}

void CameraWorker::restorePreview()
{
    if (!m_stillSwitched)
        return;
    m_stillSwitched = false;
    QMetaObject::invokeMethod(
        this, [this] {
            if (m_fd >= 0) {
                QString error;
                startStream(m_preview, &error);
            }
        },
        Qt::QueuedConnection);
}

void CameraWorker::finishStill(const QString &error)
{
    m_stillPending = false;
    restorePreview();
    Q_EMIT stillDone(m_stillToken, {}, {}, error);
}

} // namespace omacam
