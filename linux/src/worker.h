// Direct Linux V4L2 MMAP capture worker on its own thread.
// Opening, starting, switching and stopping a V4L2 camera are ioctls that can
// take seconds on an ISP (its firmware powers the sensor up and down), so none
// of them runs on the window's thread: the Controller asks for them here,
// queued, and hears back by signals.
//
// Frames are dequeued on this thread via QSocketNotifier and immediately
// re-queued after copying the raw YUV buffer (or skipped when a conversion is
// already in flight), so the ISP never stalls. Conversion to an upright QImage
// and JPEG encoding run on QThreadPool.
#pragma once

#include "core/cameras.h"
#include "core/photos.h"
#include "frameitem.h"

#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QProcess>
#include <QSocketNotifier>
#include <QString>

#include <atomic>
#include <memory>
#include <vector>

namespace omacam {

class CameraWorker : public QObject
{
    Q_OBJECT
public:
    explicit CameraWorker(QObject *parent = nullptr);
    ~CameraWorker() override;

    // From any thread: rotation (0/90/180/270), target pixel size, and whether
    // NV12 frames should be emitted raw for GPU texture upload.
    void setLiveConfig(int rotation, QSize targetSize = {}, bool gpuNv12 = false);
    void setLogFps(bool on) { m_logFps = on; }

    // On the worker's thread (queued).
    void open(int token, const QString &devicePath, const Mode &preview);
    void close();
    // Close the camera (a recording is finished, a photo in progress fails),
    // then say so.
    void stop(int token);
    void takeStill(int token, const Mode &still, int rotation, const QString &path, bool square = false);
    void startRecording(int token, const QString &path, int rotation, RecordingAudio audio);
    void stopRecording(int token);

Q_SIGNALS:
    void firstFrame(int token, QSize size);
    void failed(int token, const QString &text);
    void stillDone(int token, const QString &path, QSize size, const QString &error);
    void liveImage(const QImage &image);
    void liveNv12(const omacam::Nv12Frame &frame);
    void fps(double perSecond);
    void recordingFinished(int token, const QString &path, const QString &error);
    void stopped(int token);

private:
    struct MappedPlane {
        void *ptr = nullptr;
        size_t length = 0;
    };
    struct Buffer {
        std::vector<MappedPlane> planes;
    };

    bool startStream(const Mode &mode, QString *error);
    void stopStream();
    void onReadable();
    void finishStill(const QString &error);
    void restorePreview();
    bool startStillWithoutTorch(const Mode &still, QString *error);
    void finishRecording(const QString &reason = {});

    int m_fd = -1;
    bool m_mplane = false;
    quint32 m_bufType = 0;
    int m_numPlanes = 1;
    PixelFormat m_pixelFormat = PixelFormat::NV12;
    int m_width = 0, m_height = 0;
    int m_yStride = 0, m_uvStride = 0;
    std::vector<Buffer> m_buffers;
    std::unique_ptr<QSocketNotifier> m_notifier;

    QString m_devicePath;
    int m_token = 0;
    bool m_seenFrame = false;
    Mode m_preview;

    QMutex m_lock;
    int m_liveRotation = 0;
    QSize m_liveTarget;
    bool m_liveGpuNv12 = false;
    std::atomic<bool> m_converting{false};

    bool m_stillPending = false, m_stillSwitched = false, m_stillSquare = false;
    int m_stillToken = 0, m_stillRotation = 0;
    QSize m_stillSize;
    QString m_stillPath;
    QElapsedTimer m_stillSince;

    bool m_logFps = false;
    int m_frames = 0;
    QElapsedTimer m_fpsSince;
    QProcess *m_recorder = nullptr;
    int m_recordToken = 0;
    QString m_recordPath;
    bool m_recordAccepting = false;
    QElapsedTimer m_recordPacer;
};

} // namespace omacam
