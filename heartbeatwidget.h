#ifndef HEARTBEATWIDGET_H
#define HEARTBEATWIDGET_H

#include <QWidget>
#include <QVector>

// A small strip of colored bars showing the last N check results for a
// host, in chronological order (oldest on the left, newest on the right) -
// the same at-a-glance idea Uptime Kuma uses on its dashboard.
class HeartbeatWidget : public QWidget
{
    Q_OBJECT

public:
    explicit HeartbeatWidget(QWidget *parent = nullptr);

    // 1 = up, 0 = down. Oldest entries are dropped once maxBeats is reached.
    void addResult(bool isUp);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    static const int maxBeats = 20;
    QVector<bool> m_results;
};

#endif // HEARTBEATWIDGET_H
