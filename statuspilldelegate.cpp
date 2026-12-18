#include "statuspilldelegate.h"
#include "theme.h"

#include <QPainter>
#include <QApplication>
#include <QFont>
#include <QFontMetrics>

StatusPillDelegate::StatusPillDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void StatusPillDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                               const QModelIndex &index) const
{
    // Let the style paint the row background (selection tint, alternating-row
    // colour, focus rect) exactly like every other column - but blank the
    // text out first, because we draw the label ourselves inside the pill.
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.text.clear();

    const QWidget *w = opt.widget;
    QStyle *style = w ? w->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, w);

    const QString status = index.data(Qt::DisplayRole).toString().trimmed();
    if (status.isEmpty())
        return;

    const Palette &p = theme();
    QColor bg, fg;

    if (status == "UP")        { bg = p.upSoft;     fg = p.up; }
    else if (status == "DOWN") { bg = p.downSoft;   fg = p.down; }
    else                       { bg = p.surfaceAlt; fg = p.textMuted; }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QFont f = opt.font;
    f.setWeight(QFont::DemiBold);
    painter->setFont(f);

    const QFontMetrics fm(f);
    const int textW = fm.horizontalAdvance(status);
    const int textH = fm.height();

    const int padH = 12;
    const int padV = 3;

    QRect cell = opt.rect;

    // Clamp so a narrow column never spills the pill outside its cell.
    int pillW = qMin(textW + 2 * padH, cell.width() - 8);
    int pillH = qMin(textH + 2 * padV, cell.height() - 6);
    pillW = qMax(pillW, 4);
    pillH = qMax(pillH, 4);

    QRect pill(0, 0, pillW, pillH);
    pill.moveCenter(cell.center());

    const double radius = pill.height() / 2.0;

    painter->setPen(Qt::NoPen);
    painter->setBrush(bg);
    painter->drawRoundedRect(pill, radius, radius);

    painter->setPen(fg);
    painter->drawText(pill, Qt::AlignCenter, status);

    painter->restore();
}

QSize StatusPillDelegate::sizeHint(const QStyleOptionViewItem &option,
                                   const QModelIndex &index) const
{
    // Give the row a little more height so the pill has vertical breathing room.
    QSize base = QStyledItemDelegate::sizeHint(option, index);
    return QSize(base.width(), qMax(base.height(), 30));
}
