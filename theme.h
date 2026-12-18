#ifndef THEME_H
#define THEME_H

#include <QObject>
#include <QColor>
#include <QString>

// ---------------------------------------------------------------------------
// One place that owns every colour in the app.
//
// Before this existed, colours were hardcoded in three places at once:
// inline styleSheet properties inside mainwindow.ui, a big stylesheet string
// in HistoryWindow::applyTheme(), and literals in the painting widgets. That
// made a light/dark switch impossible, because a widget's own stylesheet wins
// over the application-wide one - so the .ui files are now style-free and
// everything routes through here instead.
//
// Design notes, so future edits stay coherent:
//  - The app is a wall-monitor for a venue's network (lanes, AV controllers,
//    cameras, rooms). It gets stared at all day, so the chrome is deliberately
//    quiet cool-grey and the only saturated colours are UP/DOWN status.
//  - "accent" is used sparingly - focus rings, the active control, selection.
//    It never competes with status green/red, which have to stay the loudest
//    thing on screen.
//  - tabActive is intentionally identical to surface in both palettes: that's
//    what lets a Chrome-style tab read as joined to the page below it.
// ---------------------------------------------------------------------------
struct Palette
{
    QColor surface;        // page background
    QColor surfaceAlt;     // subtle banding, alternating rows
    QColor card;           // raised panels, table background
    QColor cardHover;
    QColor border;
    QColor borderStrong;

    QColor text;
    QColor textMuted;

    QColor accent;
    QColor accentText;     // text drawn on top of accent
    QColor accentSoft;     // tinted background for selection

    QColor up;
    QColor upSoft;
    QColor down;
    QColor downSoft;
    QColor warn;

    // Chrome-style tab strip (see chrometabbar.cpp)
    QColor tabStrip;
    QColor tabActive;
    QColor tabHover;
    QColor tabTextActive;
    QColor tabTextInactive;
    QColor tabSeparator;

    // Context menus - the right-click menu on a host row leans on these
    QColor menuBg;
    QColor menuBorder;
    QColor menuHover;

    QColor heartbeatEmpty;  // "no data yet" slot in the heartbeat strip
};

class ThemeManager : public QObject
{
    Q_OBJECT

public:
    static ThemeManager *instance();

    const Palette &palette() const;

    bool isDark() const { return m_dark; }

    // Switches palette, re-applies the app-wide stylesheet and emits
    // changed() so hand-painted widgets (heartbeat strip, Chrome tabs,
    // status pills) can repaint themselves.
    void setDark(bool dark);
    void toggle() { setDark(!m_dark); }

    // Pushes styleSheet() onto qApp. Call once at startup.
    void apply();

    QString styleSheet() const;

signals:
    void changed();

private:
    explicit ThemeManager(QObject *parent = nullptr);

    bool m_dark = false;
};

// Shorthand so call sites read as theme().up instead of the full chain.
inline const Palette &theme() { return ThemeManager::instance()->palette(); }

#endif // THEME_H
