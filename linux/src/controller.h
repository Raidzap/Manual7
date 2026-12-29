// The camera behind the window: which camera streams, how its picture is
// turned on the screen, and photos. The capture itself runs on its own
// thread (CameraWorker): nothing here waits for a camera.
#pragma once

#include "core/cameras.h"

#include <QFileSystemWatcher>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QUrl>

class QScreen;

namespace omacam {

class CameraWorker;
class FrameItem;
class SleepGuard;

class Controller : public QObject
{
    Q_OBJECT
public:
    enum CaptureMode { PhotoMode = 0, VideoMode = 1, SquareMode = 2 };
    Q_ENUM(CaptureMode)

    Q_PROPERTY(bool ready READ ready NOTIFY changed)          // the cameras have been looked for
    Q_PROPERTY(bool available READ available NOTIFY changed)  // there is one to show
    Q_PROPERTY(bool canSwitch READ canSwitch NOTIFY changed)  // a front and a back camera
    Q_PROPERTY(bool hasTele READ hasTele NOTIFY changed)      // the 1x/2x toggle applies
    Q_PROPERTY(bool tele READ tele NOTIFY changed)
    Q_PROPERTY(bool front READ front NOTIFY changed)
    Q_PROPERTY(int rotation READ rotation NOTIFY changed)     // the picture's clockwise turn in the window
    Q_PROPERTY(bool mirrored READ mirrored NOTIFY changed)
    Q_PROPERTY(bool software READ software NOTIFY changed)    // Qt Quick draws on the CPU: FrameItem shows the picture
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QUrl lastPhoto READ lastPhoto NOTIFY lastPhotoChanged)
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(CaptureMode captureMode READ captureMode NOTIFY changed)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    Q_PROPERTY(int recordingSeconds READ recordingSeconds NOTIFY changed)
    Q_PROPERTY(bool gridEnabled READ gridEnabled WRITE setGridEnabled NOTIFY changed)
    Q_PROPERTY(int timerSeconds READ timerSeconds NOTIFY changed)
    Q_PROPERTY(int countdownRemaining READ countdownRemaining NOTIFY changed)

public:
    explicit Controller(bool demo, QObject *parent = nullptr);
    ~Controller() override;

    bool ready() const { return m_ready; }
    bool available() const { return m_demo || m_current >= 0; }
    bool canSwitch() const;
    bool hasTele() const;
    bool tele() const;
    bool front() const;
    int rotation() const;
    bool mirrored() const;
    bool software() const { return m_software; }
    bool busy() const { return m_busy; }
    QUrl lastPhoto() const { return m_lastPhoto; }
    bool demo() const { return m_demo; }
    CaptureMode captureMode() const { return m_captureMode; }
    bool recording() const { return m_recording; }
    int recordingSeconds() const { return m_recording ? int(m_recordElapsed.elapsed() / 1000) : 0; }
    bool gridEnabled() const { return m_gridEnabled; }
    int timerSeconds() const { return m_timerSeconds; }
    int countdownRemaining() const { return m_countdownRemaining; }

    // The window's FrameItem. The camera starts once it is attached.
    Q_INVOKABLE void attach(QObject *frameItem);
    Q_INVOKABLE void switchCamera();
    Q_INVOKABLE void toggleLens();
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void triggerShutter();
    Q_INVOKABLE void setCaptureMode(int mode);
    Q_INVOKABLE void cycleTimer();
    Q_INVOKABLE void setGridEnabled(bool enabled);
    Q_INVOKABLE void cancelCountdown();
    void setLastPhoto(const QString &path);
    // Fotos e videos deste app, do mais novo ao mais antigo.
    Q_INVOKABLE QStringList media() const;
    Q_INVOKABLE void openFile(const QString &path);
    // O no da camera que esta transmitindo, ou vazio.
    QString streamingDevice() const { return m_started && !m_asleep && m_current >= 0 ? m_cameras[m_current].id : QString(); }
    // For scripts (the D-Bus "camera" action): show the camera NAME names
    // (its label, "Rear", or its node); false when there is none.
    bool chooseCamera(const QString &name);
    QStringList cameraNames() const { return cameraLabels(m_cameras); }

Q_SIGNALS:
    void changed();
    void busyChanged();
    void lastPhotoChanged();
    void toast(const QString &text);
    void firstFrame();
    void photoSaved(const QString &path, QSize size);
    void photoFailed(const QString &reason);

private:
    void refresh();
    void select(int index);
    void updateRotation();
    void onFirstFrame(int token, QSize size);
    void onFailed(int token, const QString &text);
    void onStillDone(int token, const QString &path, QSize size, const QString &error);
    void onRecordingFinished(int token, const QString &path, const QString &error);
    void startRecording();
    void stopRecording();
    void endPhoto();
    void sleep();
    void wake();
    QSize previewTargetSize() const;

    bool m_demo = false;
    bool m_ready = false;
    bool m_attached = false;
    bool m_demoFront = false, m_demoTele = false;
    QFileSystemWatcher m_devWatcher;
    QTimer m_refreshDebounce;
    QList<CameraInfo> m_cameras;
    Lenses m_lenses;
    int m_current = -1;
    Mode m_preview;
    QSize m_frameSize; // the live frames' size, once they come

    QThread m_thread;
    CameraWorker *m_worker = nullptr; // lives on m_thread
    int m_token = 0;                  // the camera opened last
    bool m_started = false;           // its first frame came
    SleepGuard *m_sleepGuard = nullptr;
    bool m_asleep = false;            // the system sleeps: no camera is open
    int m_sleepToken = 0;             // the stop that sleep waits for
    QTimer m_startTimeout;

    bool m_software = false;
    bool m_gpuFrames = true; // false once FrameItem reports the GPU route unusable
    QPointer<QObject> m_frameItem;
    QSize m_windowPixels;
    bool m_panelPortrait = true;
    QPointer<QScreen> m_screen;
    int m_rotation = 0;

    bool m_busy = false;
    int m_photoToken = 0;
    QTimer m_photoTimeout;
    QUrl m_lastPhoto;
    CaptureMode m_captureMode = PhotoMode;
    bool m_recording = false, m_gridEnabled = false;
    int m_timerSeconds = 0, m_countdownRemaining = 0, m_recordToken = 0;
    QTimer m_countdownTimer, m_recordUiTimer;
    QElapsedTimer m_recordElapsed;
};

} // namespace omacam
