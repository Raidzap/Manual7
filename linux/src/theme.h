// The current Omarchy theme's colours, read the way Omactivity and the
// other Omarchy A apps read them: the theme's colors.toml, nothing else,
// reloaded when the theme changes. The names are the design's tokens
// (expose.pen, "Omaweb"; Camera uses fg, sec and the font); what a theme does not set is derived from its
// background and foreground with the alphas the shell uses. Without a theme
// the values are Tokyo Night, which the design was drawn with.
#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace omacam {

class Theme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

#define THEME_COLOR(name) Q_PROPERTY(QColor name MEMBER m_##name NOTIFY changed)
    THEME_COLOR(bg)          // window
    THEME_COLOR(surface)     // address field fill
    THEME_COLOR(field)       // address field (surface, slightly translucent)
    THEME_COLOR(card)        // dialogs, the download row
    THEME_COLOR(menu)        // menus (card, slightly translucent)
    THEME_COLOR(inset)       // text fields inside dialogs
    THEME_COLOR(backdrop)    // behind every pop-up, the whole window
    THEME_COLOR(fg)          // glyphs, secondary button labels
    THEME_COLOR(bright)      // text
    THEME_COLOR(sec)         // placeholders, hosts, details
    THEME_COLOR(muted)       // JavaScript off
    THEME_COLOR(accent)      // primary buttons, focus, progress
    THEME_COLOR(accentFg)    // labels on accent
    THEME_COLOR(red)         // certificate error, failed download
    THEME_COLOR(line)        // hairlines, outlined buttons
    THEME_COLOR(cardBorder)  // dialog outline
    THEME_COLOR(pressed)     // a pressed row or button
#undef THEME_COLOR
    Q_PROPERTY(QString font MEMBER m_font CONSTANT)

public:
    explicit Theme(QObject *parent = nullptr);

    static QHash<QString, QString> parseToml(const QByteArray &data);

Q_SIGNALS:
    void changed();

private:
    void reload();
    void watch();

    QString m_themeDir;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QColor m_bg, m_surface, m_field, m_card, m_menu, m_inset, m_backdrop, m_fg, m_bright, m_sec, m_muted;
    QColor m_accent, m_accentFg, m_red, m_line, m_cardBorder, m_pressed;
    // The shell's font (Omarchy's default, as every Omarchy A app sets it).
    QString m_font = QStringLiteral("JetBrainsMono Nerd Font");
};

} // namespace omacam
