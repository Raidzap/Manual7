// Photo names, and finding the last one.
#include "core/photos.h"

#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace omacam;

class PhotosTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void names()
    {
        QTemporaryDir dir;
        const QDateTime when(QDate(2026, 12, 7), QTime(9, 5, 3));
        const QString first = stillPath(dir.path(), when);
        QCOMPARE(first, dir.filePath("Photo 2026-12-07 09.05.03.jpg"));
        QVERIFY(QFile(first).open(QIODevice::WriteOnly));
        const QString second = stillPath(dir.path(), when);
        QCOMPARE(second, dir.filePath("Photo 2026-12-07 09.05.03 2.jpg"));
        QVERIFY(QFile(second).open(QIODevice::WriteOnly));
        QCOMPARE(stillPath(dir.path(), when), dir.filePath("Photo 2026-12-07 09.05.03 3.jpg"));
    }

    void latest()
    {
        QTemporaryDir dir;
        QCOMPARE(latestPhoto(dir.path()), QString());
        auto touch = [&](const QString &name, int secondsAgo) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            f.flush();
            f.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime);
        };
        touch("Photo 2026-12-01 10.00.00.jpg", 300);
        touch("Photo 2026-12-02 10.00.00.jpg", 100);
        touch("Screenshot.png", 1);
        touch("holiday.jpg", 1);
        QCOMPARE(latestPhoto(dir.path()), dir.filePath("Photo 2026-12-02 10.00.00.jpg"));
    }

    void videosAndLatestMedia()
    {
        QTemporaryDir root;
        const QString pics = root.filePath("Pictures"), vids = root.filePath("Videos");
        QDir().mkpath(pics); QDir().mkpath(vids);
        const QDateTime when(QDate(2026, 12, 7), QTime(9, 5, 3));
        const QString first = videoPath(vids, when);
        QCOMPARE(first, vids + "/Video 2026-12-07 09.05.03.mp4");
        QFile f(first); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("x"); f.close();
        QCOMPARE(videoPath(vids, when), vids + "/Video 2026-12-07 09.05.03-2.mp4");
        QCOMPARE(latestMedia(pics, vids), first);
        QFile photo(pics + "/Photo 2026-12-07 09.05.03.jpg"); QVERIFY(photo.open(QIODevice::WriteOnly)); photo.write("x");
        photo.setFileTime(QDateTime::currentDateTime().addSecs(2), QFileDevice::FileModificationTime);
        photo.close();
        QCOMPARE(latestMedia(pics, vids), photo.fileName());
    }

    void squareCrop()
    {
        QImage wide(8, 4, QImage::Format_RGB32); wide.fill(Qt::red);
        QCOMPARE(cropSquare(wide).size(), QSize(4, 4));
        QImage square(5, 5, QImage::Format_RGB32); square.fill(Qt::blue);
        QCOMPARE(cropSquare(square), square);
        QVERIFY(cropSquare(QImage()).isNull());
    }

    void silentRecording()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QCOMPARE(recordingAudio(dir.filePath("missing"), dir.path()), RecordingAudio::Silent);
        for (const auto &name : {"timer", "controlC0", "pcmC0D0p"}) {
            QVERIFY(QFile(dir.filePath(QLatin1String(name))).open(QIODevice::WriteOnly));
            QCOMPARE(recordingAudio(dir.path(), dir.path()), RecordingAudio::Silent);
        }
        QVERIFY(QFile(dir.filePath("pcmC12D3c")).open(QIODevice::WriteOnly));
        QCOMPARE(recordingAudio(dir.path(), QString()), RecordingAudio::Alsa);
        QCOMPARE(recordingAudio(dir.path(), dir.path()), RecordingAudio::Alsa);
        QVERIFY(QDir(dir.path()).mkdir("pulse"));
        QVERIFY(QFile(dir.filePath("pulse/native")).open(QIODevice::WriteOnly));
        QCOMPARE(recordingAudio(dir.path(), dir.path()), RecordingAudio::Pulse);
        QVERIFY(QFile::remove(dir.filePath("pcmC12D3c")));
        QCOMPARE(recordingAudio(dir.path(), dir.path()), RecordingAudio::Silent);
        const auto args = ffmpegVideoArgs(1280, 720, PixelFormat::NV12, 90, RecordingAudio::Silent, "/tmp/silent.mp4");
        QCOMPARE(args.count(QStringLiteral("-i")), 1);
        QVERIFY(args.contains(QStringLiteral("pipe:0")));
        QVERIFY(args.contains(QStringLiteral("libx264")));
        for (const auto &arg : {"alsa", "pulse", "default", "-shortest", "-c:a", "-b:a", "-ac", "-ar", "aac"})
            QVERIFY(!args.contains(QLatin1String(arg)));
    }

    void allMediaNewestFirst()
    {
        QTemporaryDir pictures, videos;
        auto make = [](const QString &path, int age) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(-age), QFileDevice::FileModificationTime));
        };
        make(pictures.filePath("Photo a.jpg"), 300);
        make(pictures.filePath("Photo b.jpg"), 100);
        make(pictures.filePath("other.jpg"), 0);
        make(videos.filePath("Video c.mp4"), 200);
        QCOMPARE(allMedia(pictures.path(), videos.path()),
                 QStringList({pictures.filePath("Photo b.jpg"), videos.filePath("Video c.mp4"), pictures.filePath("Photo a.jpg")}));
        QVERIFY(allMedia(QStringLiteral("/nonexistent"), QStringLiteral("/nonexistent")).isEmpty());
    }

    void ffmpegArguments()
    {
        QCOMPARE(ffmpegRotationFilter(0), QString());
        QCOMPARE(ffmpegRotationFilter(90), QStringLiteral("transpose=1"));
        QCOMPARE(ffmpegRotationFilter(180), QStringLiteral("hflip,vflip"));
        QCOMPARE(ffmpegRotationFilter(270), QStringLiteral("transpose=2"));
        const QStringList args = ffmpegVideoArgs(1280, 720, PixelFormat::NV12, 90, RecordingAudio::Alsa, "/tmp/out.mp4");
        QVERIFY(args.contains(QStringLiteral("pipe:0")));
        QVERIFY(args.contains(QStringLiteral("default")));
        QVERIFY(args.contains(QStringLiteral("alsa")));
        const auto pulse = ffmpegVideoArgs(1280, 720, PixelFormat::NV12, 90, RecordingAudio::Pulse, "/tmp/out.mp4");
        QCOMPARE(pulse.mid(pulse.indexOf("pulse") - 1, 8),
                 QStringList({"-f", "pulse", "-ac", "1", "-ar", "48000", "-i", "default"}));
        QVERIFY(pulse.contains(QStringLiteral("aac")));
        QVERIFY(pulse.contains(QStringLiteral("-shortest")));
        QVERIFY(args.contains(QStringLiteral("nv12")));
        QVERIFY(args.contains(QStringLiteral("transpose=1,scale=-2:640")));
        QVERIFY(args.contains(QStringLiteral("libx264")));
        QVERIFY(args.contains(QStringLiteral("/tmp/out.mp4")));
    }
};

QTEST_GUILESS_MAIN(PhotosTest)
#include "tst_photos.moc"
