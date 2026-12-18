#include "branchstatuschartwidget.h"
#include "theme.h"

#include <QPainter>
#include <QFontMetrics>

BranchStatusChartWidget::BranchStatusChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(260);
    setMinimumWidth(360);

    // Hand-painted, so repaint on a light/dark flip to pick up new colours -
    // same convention as HeartbeatWidget / TimelineBarWidget.
    connect(ThemeManager::instance(), &ThemeManager::changed,
            this, [this] { update(); });
}

void BranchStatusChartWidget::setData(const QVector<BranchStat> &stats)
{
    data = stats;
    update();
}

QSize BranchStatusChartWidget::sizeHint() const
{
    return QSize(640, 320);
}

QSize BranchStatusChartWidget::minimumSizeHint() const
{
    return QSize(360, 260);
}

void BranchStatusChartWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const Palette &pal = theme();
    const QRect full = rect();

    // --- legend + summary row -------------------------------------------
    const int legendY = 8;
    QFont legendFont = p.font();
    legendFont.setPointSizeF(legendFont.pointSizeF() * 0.92);
    p.setFont(legendFont);
    QFontMetrics legendFm(legendFont);

    auto drawSwatch = [&](int &x, const QColor &color, const QString &label)
    {
        const int dotSize = 10;
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QRect(x, legendY + 3, dotSize, dotSize));
        x += dotSize + 6;
        p.setPen(pal.textMuted);
        p.drawText(x, legendY + dotSize + 1, label);
        x += legendFm.horizontalAdvance(label) + 18;
    };

    int legendX = 4;
    drawSwatch(legendX, pal.up, QStringLiteral("Active"));
    drawSwatch(legendX, pal.down, QStringLiteral("Inactive"));
    drawSwatch(legendX, pal.textMuted, QStringLiteral("Unknown"));

    int totalDevices = 0;
    for (const auto &b : data)
        totalDevices += b.total();

    const QString summary = data.isEmpty()
        ? QString()
        : QStringLiteral("%1 branch%2 \u2022 %3 device%4 total")
              .arg(data.size())
              .arg(data.size() == 1 ? "" : "es")
              .arg(totalDevices)
              .arg(totalDevices == 1 ? "" : "s");

    if (!summary.isEmpty())
    {
        p.setPen(pal.textMuted);
        p.drawText(QRect(0, legendY, full.width() - 8, legendFm.height() + 8),
                   Qt::AlignRight | Qt::AlignTop, summary);
    }

    // --- empty state -------------------------------------------------
    if (data.isEmpty())
    {
        p.setPen(pal.textMuted);
        QFont f = p.font();
        f.setPointSizeF(f.pointSizeF() * 1.05);
        p.setFont(f);
        p.drawText(full, Qt::AlignCenter,
                   QStringLiteral("No hosts configured yet - add some from the History tab."));
        return;
    }

    // --- layout ----------------------------------------------------------
    const int legendBandHeight = 34;
    const int labelHeight = 40;
    const int topPad = legendBandHeight + 10;
    const int chartTop = topPad;
    const int chartBottom = full.height() - labelHeight;

    if (chartBottom <= chartTop + 10)
        return; // too small to draw anything meaningful

    const int chartHeight = chartBottom - chartTop;
    const int n = data.size();

    int maxTotal = 1;
    for (const auto &b : data)
        maxTotal = qMax(maxTotal, b.total());

    const int spacing = 16;
    const int idealBarWidth = 64;
    const int minBarWidth = 20;

    int barWidth = idealBarWidth;
    int totalIdealWidth = n * idealBarWidth + (n - 1) * spacing;
    int availableWidth = full.width() - 16;

    int startX;
    if (totalIdealWidth > availableWidth)
    {
        barWidth = qMax(minBarWidth, (availableWidth - (n - 1) * spacing) / n);
        startX = 8;
    }
    else
    {
        startX = (full.width() - totalIdealWidth) / 2;
    }

    // Baseline
    p.setPen(QPen(pal.border, 1));
    p.drawLine(QPoint(4, chartBottom), QPoint(full.width() - 4, chartBottom));

    QFont labelFont = p.font();
    labelFont.setPointSizeF(labelFont.pointSizeF() * 0.88);
    QFontMetrics labelFm(labelFont);

    QFont countFont = p.font();
    countFont.setPointSizeF(countFont.pointSizeF() * 0.82);
    countFont.setBold(true);
    QFontMetrics countFm(countFont);

    for (int i = 0; i < n; i++)
    {
        const BranchStat &b = data.at(i);
        const int x = startX + i * (barWidth + spacing);
        const int total = b.total();

        const double activeH = chartHeight * (double(b.active) / maxTotal);
        const double inactiveH = chartHeight * (double(b.inactive) / maxTotal);
        const double unknownH = chartHeight * (double(b.unknown) / maxTotal);

        double yCursor = chartBottom;

        struct Seg { double h; QColor color; int count; };
        const Seg segs[3] = {
            { activeH,   pal.up,        b.active },
            { inactiveH, pal.down,      b.inactive },
            { unknownH,  pal.textMuted, b.unknown },
        };

        p.setFont(countFont);

        for (const Seg &seg : segs)
        {
            if (seg.h < 0.5)
                continue;

            QRectF segRect(x, yCursor - seg.h, barWidth, seg.h);
            p.setPen(Qt::NoPen);
            p.setBrush(seg.color);
            p.drawRoundedRect(segRect, 3, 3);

            if (seg.h >= countFm.height() + 2 && seg.count > 0)
            {
                p.setPen(pal.card);
                p.drawText(segRect, Qt::AlignCenter, QString::number(seg.count));
            }

            yCursor -= (seg.h + 1);
        }

        // Empty-branch guard (shouldn't happen - a branch only appears here
        // because it has hosts - but keep the bar area visibly outlined if
        // total is somehow 0, rather than rendering nothing at all).
        if (total == 0)
        {
            p.setPen(QPen(pal.border, 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(x, chartBottom - 6, barWidth, 6), 2, 2);
        }

        // Branch name + total, under the bar.
        const QString elidedName = labelFm.elidedText(b.name, Qt::ElideRight, barWidth + spacing - 4);
        p.setFont(labelFont);
        p.setPen(pal.text);
        p.drawText(QRect(x - spacing / 2, chartBottom + 6, barWidth + spacing, labelFm.height()),
                   Qt::AlignHCenter | Qt::AlignTop, elidedName);

        const QString totalText = QStringLiteral("%1 total").arg(total);
        p.setPen(pal.textMuted);
        p.drawText(QRect(x - spacing / 2, chartBottom + 6 + labelFm.height() + 2, barWidth + spacing, labelFm.height()),
                   Qt::AlignHCenter | Qt::AlignTop, totalText);
    }
}
