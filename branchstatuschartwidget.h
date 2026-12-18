#ifndef BRANCHSTATUSCHARTWIDGET_H
#define BRANCHSTATUSCHARTWIDGET_H

#include <QWidget>
#include <QVector>
#include <QString>

// A small custom-painted bar chart: one stacked bar per branch, showing how
// many of that branch's hosts are currently Up / Down / never-yet-checked,
// stacked bottom-to-top with counts labelled on each segment and the branch
// name + total underneath.
//
// Same "hand-painted, theme-aware" approach as HeartbeatWidget and
// HistoryWindow's TimelineBarWidget (see heartbeatwidget.cpp) rather than
// pulling in a charting module - it keeps this in sync with the app's own
// up/down colours and repaints itself on a light/dark flip, and it avoids
// depending on the optional Qt Charts add-on being present on whatever
// machine this gets built on.
class BranchStatusChartWidget : public QWidget
{
    Q_OBJECT

public:
    struct BranchStat
    {
        QString name;
        int active = 0;     // currently UP
        int inactive = 0;   // currently DOWN
        int unknown = 0;    // never checked yet
        int total() const { return active + inactive + unknown; }
    };

    explicit BranchStatusChartWidget(QWidget *parent = nullptr);

    // Replaces the chart's data and repaints. Branches are drawn in the
    // order given - the caller decides sort order.
    void setData(const QVector<BranchStat> &stats);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QVector<BranchStat> data;
};

#endif // BRANCHSTATUSCHARTWIDGET_H
