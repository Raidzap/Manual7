#include "orientation.h"

#include "cameras.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <cmath>

namespace omacam {

int outputTransform(Qt::ScreenOrientation o, bool panelPortrait)
{
    // QWaylandScreen::toScreenOrientation, inverted.
    if (panelPortrait) {
        switch (o) {
        case Qt::InvertedLandscapeOrientation: return 90;
        case Qt::InvertedPortraitOrientation: return 180;
        case Qt::LandscapeOrientation: return 270;
        default: return 0;
        }
    }
    switch (o) {
    case Qt::PortraitOrientation: return 90;
    case Qt::InvertedLandscapeOrientation: return 180;
    case Qt::InvertedPortraitOrientation: return 270;
    default: return 0;
    }
}

int deviceRotation(const CameraInfo &camera, QSize frame, bool panelPortrait)
{
    if (camera.sensorRotation)
        return camera.rotation();
    const bool builtIn = camera.orientation == Front || camera.orientation == Back;
    if (builtIn && panelPortrait && frame.width() > frame.height())
        return 90;
    return 0;
}

namespace {
std::optional<bool> portraitOf(const QByteArray &text)
{
    static const QRegularExpression size(QStringLiteral("^(\\d+)[x,](\\d+)"));
    const auto m = size.match(QString::fromLatin1(text.trimmed()));
    if (!m.hasMatch())
        return std::nullopt;
    const int w = m.captured(1).toInt(), h = m.captured(2).toInt();
    if (w <= 0 || h <= 0 || w == h)
        return std::nullopt;
    return h > w;
}

// Files under /proc and /sys say they are empty until read: read them whole,
// never by their size or atEnd().
QByteArray contents(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return {};
    return f.readAll();
}

QByteArray firstLine(const QString &path)
{
    return contents(path).split('\n').value(0);
}
} // namespace

std::optional<bool> panelPortrait(const QString &drm, const QString &fb)
{
    const QStringList connectors = QDir(drm).entryList({QStringLiteral("card*-*")}, QDir::Dirs | QDir::System, QDir::Name);
    for (const QString &c : connectors) {
        const QString dir = drm + QLatin1Char('/') + c;
        if (firstLine(dir + QLatin1String("/status")).trimmed() != "connected")
            continue;
        if (const auto p = portraitOf(firstLine(dir + QLatin1String("/modes"))))
            return p;
    }
    return portraitOf(firstLine(fb + QLatin1String("/virtual_size")));
}

qint64 memoryKiB(const QString &meminfo)
{
    for (const QByteArray &line : contents(meminfo).split('\n')) {
        if (line.startsWith("MemTotal:"))
            return line.mid(9).trimmed().split(' ').value(0).toLongLong();
    }
    return 0;
}

QSize previewTarget(qint64 memory, bool software)
{
    const bool small = memory > 0 && memory <= 2LL * 1024 * 1024;
    return small || software ? QSize(1280, 720) : QSize(1920, 1080);
}

QSize previewShape(QSize target, QSize window)
{
    if (target.isEmpty() || window.isEmpty())
        return target;
    const double shape = double(qMax(window.width(), window.height())) / qMin(window.width(), window.height());
    const double pixels = double(target.width()) * target.height();
    const int height = qRound(std::sqrt(pixels / shape));
    return QSize(qRound(height * shape), height);
}

QRectF cropToFill(QSizeF source, QSizeF target)
{
    if (source.isEmpty() || target.isEmpty())
        return QRectF(QPointF(0, 0), source);
    const qreal scale = qMax(target.width() / source.width(), target.height() / source.height());
    const QSizeF shown = target / scale;
    return QRectF(QPointF((source.width() - shown.width()) / 2, (source.height() - shown.height()) / 2), shown);
}

} // namespace omacam
