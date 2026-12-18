#include "heartbeatwidget.h"
#include "theme.h"

#include <QPainter>
#include <QColor>

HeartbeatWidget::HeartbeatWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(28);
    setMinimumWidth(maxBeats * 8);

    // Hand-painted bars, so repaint on a light/dark flip to pick up the new
    // up/down/empty colours.
    connect(ThemeManager::instance(), &ThemeManager::changed,
            this, [this] { update(); });
}

void HeartbeatWidget::addResult(bool isUp)
{
    m_results.append(isUp);

    while (m_results.size() > maxBeats)
    {
        m_results.removeFirst();
    }

    update();
}

QSize HeartbeatWidget::sizeHint() const
{
    return QSize(maxBeats * 8, 28);
}

void HeartbeatWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int count = maxBeats;
    int barWidth = qMax(3, (width() - (count - 1) * 2) / count);
    int barHeight = height() - 6;
    int x = 0;

    // Draw right-aligned so the newest beat is always flush with the
    // right edge, and older/missing slots on the left are shown as
    // faint placeholders.
    int missing = count - m_results.size();

    const Palette &pal = theme();

    for (int i = 0; i < count; i++)
    {
        QColor color;

        if (i < missing)
        {
            color = pal.heartbeatEmpty; // no data yet
        }
        else
        {
            bool up = m_results.at(i - missing);
            color = up ? pal.up : pal.down;
        }

        QRect bar(x, 3, barWidth, barHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(bar, 2, 2);

        x += barWidth + 2;
    }
}
