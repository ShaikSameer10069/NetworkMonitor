#ifndef REPORTSWINDOW_H
#define REPORTSWINDOW_H

#include <QWidget>

class MainWindow;
class QDateTimeEdit;
class QPushButton;
class QLabel;
class BranchStatusChartWidget;

// Third tab in MainWindow's tab bar, alongside Devices and History:
// - A branch-wise Active/Inactive/Unknown bar chart, backed by live host
//   status (see BranchStatusChartWidget).
// - A date & time-range Excel (.xlsx) export of every host's active/down time for
//   that range, grouped by branch, one row per host - see
//   reportswindow.cpp for how the per-host time accounting works and
//   xlsxwriter.h for how the file itself gets written.
// - A raw history log export that dumps every UP/DOWN state transition event
//   for all monitored hosts within a chosen date range into a dedicated Excel
//   workbook (History Log sheet + per-host pivot sheet).
class ReportsWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ReportsWindow(MainWindow *owner, QWidget *parent = nullptr);

    // Recomputes the branch chart from the current host list/live status.
    // Called by MainWindow whenever hosts are added/removed/edited, and
    // once per completed monitoring round.
    void refreshChart();

private slots:
    void onExportClicked();
    void onRefreshClicked();
    void onExportHistoryClicked();

private:
    MainWindow *owner;

    BranchStatusChartWidget *chart = nullptr;

    // --- Performance / Uptime-Downtime report card ---
    QDateTimeEdit *dateTimeFrom = nullptr;
    QDateTimeEdit *dateTimeTo = nullptr;
    QPushButton *btnExport = nullptr;
    QPushButton *btnRefresh = nullptr;
    QLabel *lblExportStatus = nullptr;

    // --- History Log export card ---
    QDateTimeEdit *histDateTimeFrom = nullptr;
    QDateTimeEdit *histDateTimeTo = nullptr;
    QPushButton *btnExportHistory = nullptr;
    QLabel *lblHistExportStatus = nullptr;

    void buildUi();
    void applyTheme();
};

#endif // REPORTSWINDOW_H
