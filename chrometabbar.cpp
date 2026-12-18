#include "chrometabbar.h"
#include "theme.h"

#include <QPainter>
#include <QPen>
#include <QPaintEvent>
#include <QMouseEvent>
#include <QFontMetrics>

// ---------------------------------------------------------------------------
// ChromeTabBar
// ---------------------------------------------------------------------------

ChromeTabBar::ChromeTabBar(QWidget *parent)
    : QTabBar(parent)
{
    // No style-drawn base line - the strip background is painted here.
    setDrawBase(false);

    // Stretch the tabs to share the full width of the strip (each of the two
    // tabs takes ~half the window) instead of sitting at their natural width
    // on the left. tabSizeHint() still sets the *minimum*; expanding only ever
    // grows a tab past that, so labels can never clip.
    setExpanding(true);

    // Needed so hover highlighting works without a button being held down.
    setMouseTracking(true);

    setFocusPolicy(Qt::NoFocus);

    // Text is elided in paintTab() with the real available width, so let
    // QTabBar keep the untouched label.
    setElideMode(Qt::ElideNone);

    // Hand-painted, so the app-wide stylesheet can't recolour it - repaint
    // ourselves whenever the palette flips.
    connect(ThemeManager::instance(), &ThemeManager::changed,
            this, [this] { update(); });
}

QSize ChromeTabBar::tabSizeHint(int index) const
{
    // Measured with the heavier of the two weights a tab can be drawn in
    // (the active one is DemiBold), so a tab never changes width - and never
    // clips its label - just because it got selected.
    QFont f = font();
    f.setWeight(QFont::DemiBold);

    const int textWidth = QFontMetrics(f).horizontalAdvance(tabText(index));

    // The flare on each side is decoration that text must not sit on.
    const int natural = qMax(textWidth + 2 * (Flare + HPadding), MinWidth);

    // Stretch every tab to an equal share of the parent's full width so the
    // strip is filled edge-to-edge. setExpanding(true) alone can't do this: a
    // QTabWidget sizes its tab bar to the bar's own size hint, so there'd be no
    // empty space for expanding to distribute. By hinting each tab at its full
    // share, the bar's hint becomes the whole width and the tabs fill it. Never
    // drop below the natural width, so a long label on a narrow window scrolls
    // instead of clipping.
    const int n = qMax(1, count());
    const int avail = parentWidget() ? parentWidget()->width() : 0;
    const int share = avail > 0 ? avail / n : 0;

    return QSize(qMax(natural, share), TabHeight);
}

QSize ChromeTabBar::minimumTabSizeHint(int index) const
{
    Q_UNUSED(index);
    return QSize(2 * (Flare + HPadding), TabHeight);
}

QPainterPath ChromeTabBar::tabShape(const QRectF &r) const
{
    const qreal f = Flare;
    const qreal rad = Radius;

    QPainterPath path;

    // Start at the very bottom-left, on the strip's baseline.
    path.moveTo(r.left(), r.bottom());

    // Bottom-left fillet: a quarter circle centred at (left, bottom - f), so
    // the corner is carved *inward* and the tab appears to flare outward.
    path.arcTo(QRectF(r.left() - f, r.bottom() - 2 * f, 2 * f, 2 * f), 270, 90);

    // Up the left edge.
    path.lineTo(r.left() + f, r.top() + rad);

    // Rounded top-left corner.
    path.arcTo(QRectF(r.left() + f, r.top(), 2 * rad, 2 * rad), 180, -90);

    // Across the top.
    path.lineTo(r.right() - f - rad, r.top());

    // Rounded top-right corner.
    path.arcTo(QRectF(r.right() - f - 2 * rad, r.top(), 2 * rad, 2 * rad), 90, -90);

    // Down the right edge.
    path.lineTo(r.right() - f, r.bottom() - f);

    // Bottom-right fillet - mirror of the bottom-left one.
    path.arcTo(QRectF(r.right() - f, r.bottom() - 2 * f, 2 * f, 2 * f), 180, 90);

    path.closeSubpath();
    return path;
}

void ChromeTabBar::paintTab(QPainter &p, int index, bool active)
{
    QRectF r = tabRect(index);

    // Leave a sliver of bare strip above the tab (Chrome does the same), and
    // keep the bottom flush with the tab bar so the active tab runs straight
    // into the page underneath with no seam.
    r.setTop(r.top() + TopGap);
    r.setBottom(rect().bottom());

    const bool hovered = (index == m_hovered);

    if (active || hovered)
    {
        p.setPen(Qt::NoPen);
        p.setBrush(active ? activeColor() : hoverColor());
        p.drawPath(tabShape(r));
    }

    // Text sits inside the straight middle section, clear of both fillets.
    QRectF textRect = r.adjusted(Flare + 6, 0, -(Flare + 6), 0);

    // The active tab's label is a touch heavier, matching Chrome.
    QFont f = font();
    f.setWeight(active ? QFont::DemiBold : QFont::Normal);
    p.setFont(f);

    const QString label = QFontMetrics(f).elidedText(
        tabText(index), Qt::ElideRight, static_cast<int>(textRect.width()));

    p.setPen(active ? textActive() : textInactive());
    p.drawText(textRect, Qt::AlignCenter, label);
}

void ChromeTabBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // 1. The tab strip itself.
    p.fillRect(rect(), stripColor());

    const int current = currentIndex();

    // 2. Thin separators, but only between two "quiet" tabs - Chrome hides a
    //    separator as soon as either neighbour is selected or hovered,
    //    because that tab's own shape already provides the edge.
    for (int i = 0; i < count() - 1; i++)
    {
        const bool quiet = (i != current && i + 1 != current &&
                            i != m_hovered && i + 1 != m_hovered);
        if (!quiet)
            continue;

        const QRect a = tabRect(i);
        const int x = a.right();

        p.setPen(QPen(separatorColor(), 1));
        p.drawLine(x, a.top() + TopGap + 8, x, a.bottom() - Flare - 2);
    }

    // 3. Inactive tabs first, then the active one on top, so its flares
    //    overlap its neighbours rather than being clipped by them.
    for (int i = 0; i < count(); i++)
    {
        if (i == current)
            continue;

        paintTab(p, i, false);
    }

    if (current >= 0)
        paintTab(p, current, true);
}

void ChromeTabBar::setHovered(int index)
{
    if (m_hovered == index)
        return;

    m_hovered = index;
    update();
}

void ChromeTabBar::mouseMoveEvent(QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    setHovered(tabAt(event->position().toPoint()));
#else
    setHovered(tabAt(event->pos()));
#endif

    QTabBar::mouseMoveEvent(event);
}

void ChromeTabBar::leaveEvent(QEvent *event)
{
    setHovered(-1);
    QTabBar::leaveEvent(event);
}

// ---------------------------------------------------------------------------
// ChromeTabWidget
// ---------------------------------------------------------------------------

ChromeTabWidget::ChromeTabWidget(QWidget *parent)
    : QTabWidget(parent)
{
    setTabBar(new ChromeTabBar(this));

    // Borderless pane in the same colour as the active tab, so the two read
    // as one surface. The widget's own background is the strip colour, which
    // is what fills the gap left of the first tab and the empty space to the
    // right of the last one - otherwise the strip would stop dead where the
    // tab bar's own width ends.
    //
    // Only the pane, the tab-bar position and this background are styled -
    // deliberately no QTabBar::tab rules, since ChromeTabBar paints the tabs
    // itself and a stylesheet rule would only fight with it.
    //
    // Colours come from the active palette and are re-applied on every theme
    // flip so the pane stays glued to the (also-repainted) active tab.
    auto applyPaneStyle = [this] {
        const Palette &p = theme();
        setStyleSheet(QString(
            "ChromeTabWidget { background: %1; }"
            "QTabWidget::pane { border: none; top: 0px; background: %2; }"
            "QTabWidget::tab-bar { left: 0px; }")   // flush left, so the two expanded tabs span the full width
            .arg(p.tabStrip.name(QColor::HexRgb),
                 p.tabActive.name(QColor::HexRgb)));
    };

    applyPaneStyle();
    connect(ThemeManager::instance(), &ThemeManager::changed, this, applyPaneStyle);
}
