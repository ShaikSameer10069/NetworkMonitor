#ifndef STATUSPILLDELEGATE_H
#define STATUSPILLDELEGATE_H

#include <QStyledItemDelegate>

// Paints the "Status" column as a rounded, colour-filled pill (UP = green,
// DOWN = red, anything else = muted grey) instead of plain coloured text.
//
// Colours are read live from theme() on every paint, so the pills follow the
// current light/dark palette without the delegate needing to be told when it
// changed - the table's viewport just repaints on ThemeManager::changed()
// like every other themed surface.
class StatusPillDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit StatusPillDelegate(QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
};

#endif // STATUSPILLDELEGATE_H
