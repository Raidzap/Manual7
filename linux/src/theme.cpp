#include "theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cmath>

namespace omacam {

namespace {

QColor withAlpha(QColor c, qreal a)
{
    c.setAlphaF(float(qBound(0.0, a, 1.0)));
    return c;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

qreal luminance(const QColor &c)
{
    auto lin = [](qreal v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

} // namespace

Theme::Theme(QObject *parent)
    : QObject(parent)
{
    // Omarchy A keeps the current theme under ~/.local/state, upstream
    // Omarchy under ~/.config.
    const QString home = QDir::homePath();
    m_themeDir = home + QLatin1String("/.local/state/omarchy/current/theme");
    if (!QFileInfo::exists(m_themeDir) && QFileInfo::exists(home + QLatin1String("/.config/omarchy/current/theme")))
        m_themeDir = home + QLatin1String("/.config/omarchy/current/theme");
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80); // a theme switch replaces several files
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    reload();
}

void Theme::watch()
{
    // A theme switch may replace the directory or its symlink, which drops
    // the watches: set them again after every reload.
    const QStringList paths{m_themeDir, QFileInfo(m_themeDir).path(), m_themeDir + QLatin1String("/colors.toml")};
    for (const QString &p : paths) {
        if (QFileInfo::exists(p) && !m_watcher.files().contains(p) && !m_watcher.directories().contains(p))
            m_watcher.addPath(p);
    }
}

QHash<QString, QString> Theme::parseToml(const QByteArray &data)
{
    // colors.toml is flat: key = "string" | bare word, with comments.
    QHash<QString, QString> out;
    QString section;
    for (const QByteArray &raw : data.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (line.startsWith('[')) {
            const int end = line.indexOf(']');
            if (end > 0)
                section = QString::fromUtf8(line.mid(1, end - 1).trimmed());
            continue;
        }
        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString key = QString::fromUtf8(line.left(eq).trimmed());
        QByteArray value = line.mid(eq + 1).trimmed();
        if (value.startsWith('"') || value.startsWith('\'')) {
            const int close = value.indexOf(value[0], 1);
            value = close > 0 ? value.mid(1, close - 1) : value.mid(1);
        } else if (const int hash = value.indexOf('#'); hash >= 0) {
            value = value.left(hash).trimmed();
        }
        out.insert(section.isEmpty() ? key : section + QLatin1Char('.') + key, QString::fromUtf8(value));
    }
    return out;
}

void Theme::reload()
{
    QFile file(m_themeDir + QLatin1String("/colors.toml"));
    const QHash<QString, QString> raw = parseToml(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
    QHash<QString, QColor> colors;
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        const QColor c(it.value());
        if (c.isValid())
            colors.insert(it.key(), c);
    }
    auto pick = [&](std::initializer_list<const char *> names, const char *fallback) {
        for (const char *n : names) {
            if (const auto it = colors.constFind(QLatin1String(n)); it != colors.constEnd())
                return *it;
        }
        return QColor(QLatin1String(fallback));
    };
    const bool themed = !colors.isEmpty();
    const QColor black(0, 0, 0), white(255, 255, 255);

    m_bg = pick({"background", "color0"}, "#1a1b26");
    m_fg = pick({"foreground", "color7"}, "#a9b1d6");
    m_accent = pick({"accent", "blue", "color4"}, "#7aa2f7");
    m_red = pick({"red", "color1"}, "#f7768e");
    m_bright = themed ? pick({"bright_foreground", "foreground", "color15"}, "#c0caf5") : QColor(QLatin1String("#c0caf5"));
    m_muted = themed ? pick({"muted", "color8"}, "#414868") : QColor(QLatin1String("#414868"));
    if (themed && !colors.contains(QStringLiteral("muted")) && !colors.contains(QStringLiteral("color8")))
        m_muted = mix(m_fg, m_bg, 0.65);

    const QString mode = raw.value(QStringLiteral("mode")).toLower();
    const bool light = mode == QLatin1String("light") || (mode.isEmpty() && luminance(m_bg) > 0.4);
    // Darker layers are the background toward black: by the design's
    // amounts on a dark theme, much less on paper, where a grey slab would
    // drown small secondary text.
    m_surface = colors.value(QStringLiteral("dark_background"), mix(m_bg, black, light ? 0.06 : 0.22));
    m_card = mix(m_bg, black, light ? 0.03 : 0.15);
    const QColor deep = mix(m_bg, black, light ? 0.10 : 0.55);
    m_field = withAlpha(m_surface, 0.93);
    m_menu = withAlpha(m_card, 0.97);
    m_inset = withAlpha(deep, 0.70);
    // Settings' backdrop, unless the theme names its own.
    m_backdrop = colors.contains(QStringLiteral("backdrop")) ? colors.value(QStringLiteral("backdrop")) : withAlpha(deep, 0.92);
    m_sec = mix(m_bg, m_fg, 0.68);
    m_accentFg = luminance(m_accent) > 0.179 ? black : white;
    m_line = withAlpha(m_fg, 0.12);
    m_cardBorder = withAlpha(m_fg, 0.20);
    m_pressed = withAlpha(m_fg, 0.10);

    watch();
    Q_EMIT changed();
}

} // namespace omacam
