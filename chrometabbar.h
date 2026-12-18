#ifndef CHROMETABBAR_H
#define CHROMETABBAR_H

#include <QTabBar>
#include <QTabWidget>
#include <QColor>
#include <QRect>
#include <QPainterPath>
#include "theme.h"

class QPainter;

// A QTabBar that paints Chrome-style tabs.
//
// A plain Qt stylesheet can only give a tab rounded *top* corners - it can't
// produce the two outward-flaring curves at the bottom where a Chrome tab
// melts into the tab strip, and it can't draw the active tab so it merges
// seamlessly into the page below. So the shape is painted by hand here with
// a QPainterPath instead:
//
//        ___________
//       /           \        <- rounded top corners (Radius)
//      |             |
//   __/               \__    <- concave fillets (Flare) into the strip
//
// Everything else (layout, hit-testing, keyboard/scroll behaviour) is left
// to QTabBar - only tabSizeHint() and paintEvent() are overridden.
class ChromeTabBar : public QTabBar
{
    Q_OBJECT

public:
    explicit ChromeTabBar(QWidget *parent = nullptr);

    // --- Tab-strip palette (light/dark) --------------------------------
    // All sourced from the active theme so the strip flips with the rest of
    // the app. activeColor() deliberately equals the page background
    // (theme().tabActive == theme().surface in both palettes), which is what
    // makes the selected tab look joined to the content below it. Read live,
    // so a repaint after ThemeManager::changed() picks up new colours.
    static QColor stripColor()   { return theme().tabStrip; }
    static QColor activeColor()  { return theme().tabActive; }
    static QColor hoverColor()   { return theme().tabHover; }
    static QColor textActive()   { return theme().tabTextActive; }
    static QColor textInactive() { return theme().tabTextInactive; }
    static QColor separatorColor() { return theme().tabSeparator; }

    static constexpr int TabHeight = 38;  // full row height incl. TopGap
    static constexpr int TopGap    = 5;   // bare strip left above each tab
    static constexpr int Radius    = 9;   // top corner radius
    static constexpr int Flare     = 10;  // width of the bottom fillets
    static constexpr int HPadding  = 18;  // text padding inside the straight part
    static constexpr int MinWidth  = 120;

protected:
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;

    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    // The Chrome tab outline for the given rect.
    QPainterPath tabShape(const QRectF &r) const;

    void paintTab(QPainter &p, int index, bool active);
    void setHovered(int index);

    int m_hovered = -1;
};

// QTabWidget::setTabBar() is protected, so swapping in ChromeTabBar has to
// happen from inside a QTabWidget subclass. This also styles the pane to
// match, so the active tab and the page below share one continuous surface.
class ChromeTabWidget : public QTabWidget
{
    Q_OBJECT

public:
    explicit ChromeTabWidget(QWidget *parent = nullptr);
};

#endif // CHROMETABBAR_H
