#include "reportswindow.h"
#include "mainwindow.h"
#include "monitortype.h"
#include "branchstatuschartwidget.h"
#include "xlsxwriter.h"
#include "theme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QDateTimeEdit>
#include <QPushButton>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QMap>
#include <QVector>
#include <QFileDialog>
#include <QMessageBox>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QApplication>
#include <algorithm>

// ---------------------------------------------------------------------
// Date-range active/down-time accounting and detailed incident tracking.
// ---------------------------------------------------------------------

namespace
{

struct Transition
{
    QDateTime time;
    QString oldStatus;
    QString newStatus;
};

struct OutageIncident
{
    QString branch;
    QString hostName;
    QString target;
    QDateTime downStart;
    QDateTime downEnd;
    qint64 durationSec = 0;
    bool ongoing = false;
    bool startedBefore = false;
};

struct UptimePeriod
{
    QString branch;
    QString hostName;
    QString target;
    QDateTime upStart;
    QDateTime upEnd;
    qint64 durationSec = 0;
    bool ongoing = false;
};

struct DetailedHostStats
{
    HostEntry entry;
    QString branch;
    QString liveStatus;
    qint64 activeSec = 0;
    qint64 downSec = 0;
    int downEvents = 0;
    double uptimePct = 0.0;
    double downtimePct = 0.0;
    bool hasData = false;
    qint64 mttrSec = 0;       // Mean Time To Recover (avg outage duration)
    qint64 maxOutageSec = 0;  // Longest outage duration
    QString healthStatus;     // "100% - Perfect", "Optimal (>=99%)", etc.
    QVector<OutageIncident> outages;
    QVector<UptimePeriod> uptimes;
};

struct RawEvent
{
    QDateTime time;
    QString hostName;
    QString target;
    QString branch;
    QString oldStatus;
    QString newStatus;
    QString category;
};

// Parses the whole log file ONCE and buckets transitions by target, sorted
// ascending - so exporting many hosts costs one file read total instead of
// one per host.
QMap<QString, QVector<Transition>> parseAllTransitions(const QString &logPath)
{
    QMap<QString, QVector<Transition>> result;

    QFile file(logPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return result;

    QTextStream in(&file);
    while (!in.atEnd())
    {
        QString line = in.readLine();
        // Format: "dd-MM-yyyy hh:mm:ss | name | target | oldStatus -> newStatus"
        QStringList parts = line.split(" | ");
        if (parts.size() < 4)
            continue;

        QDateTime t = QDateTime::fromString(parts[0].trimmed(), "dd-MM-yyyy hh:mm:ss");
        QStringList statusParts = parts[3].split("->");
        if (statusParts.size() < 2 || !t.isValid())
            continue;

        Transition tr;
        tr.time = t;
        tr.oldStatus = statusParts[0].trimmed();
        tr.newStatus = statusParts[1].trimmed();

        result[parts[2].trimmed()].append(tr);
    }
    file.close();

    for (auto it = result.begin(); it != result.end(); ++it)
        std::sort(it->begin(), it->end(),
                  [](const Transition &a, const Transition &b) { return a.time < b.time; });

    return result;
}

// Sums how much of [rangeStart, rangeEnd] one host spent UP vs DOWN, and
// reconstructs each individual outage incident and uptime period.
DetailedHostStats computeDetailedStats(const HostEntry &entry,
                                       const QString &branch,
                                       const QVector<Transition> &transitions,
                                       const QDateTime &rangeStart,
                                       const QDateTime &rangeEnd,
                                       const QString &liveStatus)
{
    DetailedHostStats stats;
    stats.entry = entry;
    stats.branch = branch;
    stats.liveStatus = liveStatus.isEmpty() ? QStringLiteral("UNKNOWN") : liveStatus;

    if (rangeEnd <= rangeStart)
        return stats;

    if (transitions.isEmpty())
    {
        const qint64 totalPeriodSec = rangeStart.secsTo(rangeEnd);
        if (stats.liveStatus == QLatin1String("UP"))
        {
            stats.activeSec = totalPeriodSec;
            stats.hasData = true;
            stats.uptimePct = 100.0;
            stats.downtimePct = 0.0;
            stats.healthStatus = QStringLiteral("100% - Perfect");

            UptimePeriod up;
            up.branch = branch;
            up.hostName = entry.name;
            up.target = entry.target;
            up.upStart = rangeStart;
            up.upEnd = rangeEnd;
            up.durationSec = totalPeriodSec;
            up.ongoing = true;
            stats.uptimes.append(up);
        }
        else if (stats.liveStatus == QLatin1String("DOWN"))
        {
            stats.downSec = totalPeriodSec;
            stats.downEvents = 1;
            stats.hasData = true;
            stats.uptimePct = 0.0;
            stats.downtimePct = 100.0;
            stats.mttrSec = totalPeriodSec;
            stats.maxOutageSec = totalPeriodSec;
            stats.healthStatus = QStringLiteral("Critical (<85%)");

            OutageIncident outg;
            outg.branch = branch;
            outg.hostName = entry.name;
            outg.target = entry.target;
            outg.downStart = rangeStart;
            outg.downEnd = rangeEnd;
            outg.durationSec = totalPeriodSec;
            outg.ongoing = true;
            outg.startedBefore = true;
            stats.outages.append(outg);
        }
        else
        {
            stats.healthStatus = QStringLiteral("No Data");
        }
        return stats;
    }

    // Find last transition at or before rangeStart
    int lastAtOrBefore = -1;
    for (int i = 0; i < transitions.size(); i++)
    {
        if (transitions[i].time <= rangeStart)
            lastAtOrBefore = i;
        else
            break;
    }

    QString currentState;
    int idx;
    bool alreadyDownAtStart = false;
    if (lastAtOrBefore >= 0)
    {
        currentState = transitions[lastAtOrBefore].newStatus;
        idx = lastAtOrBefore + 1;
        if (currentState == QLatin1String("DOWN"))
            alreadyDownAtStart = true;
    }
    else
    {
        currentState = transitions.first().oldStatus;
        idx = 0;
        if (currentState == QLatin1String("DOWN"))
            alreadyDownAtStart = true;
    }

    QDateTime currentSegStart = rangeStart;

    for (; idx < transitions.size() && transitions[idx].time <= rangeEnd; idx++)
    {
        const Transition &tr = transitions[idx];
        const qint64 dur = currentSegStart.secsTo(tr.time);
        if (dur > 0)
        {
            if (currentState == QLatin1String("UP"))
            {
                stats.activeSec += dur;
                UptimePeriod up;
                up.branch = branch;
                up.hostName = entry.name;
                up.target = entry.target;
                up.upStart = currentSegStart;
                up.upEnd = tr.time;
                up.durationSec = dur;
                up.ongoing = false;
                stats.uptimes.append(up);
            }
            else if (currentState == QLatin1String("DOWN"))
            {
                stats.downSec += dur;
                OutageIncident outg;
                outg.branch = branch;
                outg.hostName = entry.name;
                outg.target = entry.target;
                outg.downStart = currentSegStart;
                outg.downEnd = tr.time;
                outg.durationSec = dur;
                outg.ongoing = false;
                outg.startedBefore = (currentSegStart == rangeStart && alreadyDownAtStart);
                stats.outages.append(outg);
            }
        }

        if (tr.newStatus == QLatin1String("DOWN"))
            stats.downEvents++;

        currentState = tr.newStatus;
        currentSegStart = tr.time;
    }

    // Trailing segment, from last transition to rangeEnd
    const qint64 trailingDur = currentSegStart.secsTo(rangeEnd);
    if (trailingDur > 0)
    {
        if (currentState == QLatin1String("UP"))
        {
            stats.activeSec += trailingDur;
            UptimePeriod up;
            up.branch = branch;
            up.hostName = entry.name;
            up.target = entry.target;
            up.upStart = currentSegStart;
            up.upEnd = rangeEnd;
            up.durationSec = trailingDur;
            up.ongoing = true;
            stats.uptimes.append(up);
        }
        else if (currentState == QLatin1String("DOWN"))
        {
            stats.downSec += trailingDur;
            OutageIncident outg;
            outg.branch = branch;
            outg.hostName = entry.name;
            outg.target = entry.target;
            outg.downStart = currentSegStart;
            outg.downEnd = rangeEnd;
            outg.durationSec = trailingDur;
            outg.ongoing = true;
            outg.startedBefore = (currentSegStart == rangeStart && alreadyDownAtStart);
            stats.outages.append(outg);
        }
    }

    const qint64 totalKnownSec = stats.activeSec + stats.downSec;
    stats.hasData = (totalKnownSec > 0);
    if (stats.hasData)
    {
        stats.uptimePct = 100.0 * stats.activeSec / double(totalKnownSec);
        stats.downtimePct = 100.0 * stats.downSec / double(totalKnownSec);
    }

    // MTTR and Max Outage duration
    if (!stats.outages.isEmpty())
    {
        stats.mttrSec = stats.downSec / stats.outages.size();
        for (const OutageIncident &outg : stats.outages)
            stats.maxOutageSec = qMax(stats.maxOutageSec, outg.durationSec);
    }

    // Health / SLA Rating
    if (!stats.hasData)
    {
        stats.healthStatus = QStringLiteral("No Activity");
    }
    else if (stats.outages.isEmpty() && stats.uptimePct >= 99.99)
    {
        stats.healthStatus = QStringLiteral("100% - Perfect");
    }
    else if (stats.uptimePct >= 99.0)
    {
        stats.healthStatus = QStringLiteral("Optimal (>=99%)");
    }
    else if (stats.uptimePct >= 95.0)
    {
        stats.healthStatus = QStringLiteral("Good (95-99%)");
    }
    else if (stats.uptimePct >= 85.0)
    {
        stats.healthStatus = QStringLiteral("Degraded (85-95%)");
    }
    else
    {
        stats.healthStatus = QStringLiteral("Critical (<85%)");
    }

    return stats;
}

QString formatDurationHms(qint64 seconds)
{
    if (seconds < 0)
        seconds = 0;
    qint64 h = seconds / 3600;
    qint64 m = (seconds % 3600) / 60;
    qint64 s = seconds % 60;
    return QString("%1h %2m %3s")
        .arg(h, 2, 10, QChar('0'))
        .arg(m, 2, 10, QChar('0'))
        .arg(s, 2, 10, QChar('0'));
}

XlsxWriter::CellStyle styleForStatus(const QString &st)
{
    if (st == QLatin1String("UP") || st.contains("100%") || st.contains("Optimal") || st == QLatin1String("Resolved"))
        return XlsxWriter::StatusUp;
    if (st == QLatin1String("DOWN") || st.contains("Critical") || st.contains("Ongoing"))
        return XlsxWriter::StatusDown;
    if (st.contains("Good") || st.contains("Degraded"))
        return XlsxWriter::StatusWarning;
    return XlsxWriter::Normal;
}

} // namespace

// ---------------------------------------------------------------------
// ReportsWindow
// ---------------------------------------------------------------------

ReportsWindow::ReportsWindow(MainWindow *owner, QWidget *parent)
    : QWidget(parent)
    , owner(owner)
{
    setMinimumSize(760, 560);

    buildUi();
    applyTheme();
    refreshChart();

    connect(ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        applyTheme();
    });
}

void ReportsWindow::buildUi()
{
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(18);

    // ===== Chart card =====
    QFrame *chartCard = new QFrame(this);
    chartCard->setObjectName("reportCard");
    QVBoxLayout *chartLayout = new QVBoxLayout(chartCard);
    chartLayout->setContentsMargins(20, 16, 20, 20);
    chartLayout->setSpacing(10);

    QHBoxLayout *chartHeader = new QHBoxLayout();
    QLabel *chartTitle = new QLabel(QString::fromUtf8("\xF0\x9F\x93\x8A  Branch Status Overview"), chartCard);
    chartTitle->setObjectName("cardTitle");
    btnRefresh = new QPushButton(QString::fromUtf8("\xE2\x86\xBB  Refresh"), chartCard);
    btnRefresh->setObjectName("refreshBtn");
    btnRefresh->setCursor(Qt::PointingHandCursor);
    connect(btnRefresh, &QPushButton::clicked, this, &ReportsWindow::onRefreshClicked);

    chartHeader->addWidget(chartTitle);
    chartHeader->addStretch();
    chartHeader->addWidget(btnRefresh);

    QLabel *chartHint = new QLabel(
        "How many of each branch's hosts are currently active (up) versus inactive (down).",
        chartCard);
    chartHint->setObjectName("cardHint");
    chartHint->setWordWrap(true);

    chart = new BranchStatusChartWidget(chartCard);

    chartLayout->addLayout(chartHeader);
    chartLayout->addWidget(chartHint);
    chartLayout->addWidget(chart, 1);

    // ===== Export card =====
    QFrame *exportCard = new QFrame(this);
    exportCard->setObjectName("reportCard");
    QVBoxLayout *exportLayout = new QVBoxLayout(exportCard);
    exportLayout->setContentsMargins(20, 16, 20, 18);
    exportLayout->setSpacing(10);

    QLabel *exportTitle = new QLabel(QString::fromUtf8("\xF0\x9F\x93\xA5  Export Detailed Uptime & Downtime Report"), exportCard);
    exportTitle->setObjectName("cardTitle");

    QLabel *exportHint = new QLabel(
        "Generate a comprehensive Excel workbook with multi-sheet analysis: Overall Equipment Performance, "
        "Detailed Downtime Incidents, Continuous Uptime Periods, and State Transition Audit Trail for the selected period.",
        exportCard);
    exportHint->setObjectName("cardHint");
    exportHint->setWordWrap(true);

    QHBoxLayout *controlsRow = new QHBoxLayout();
    controlsRow->setSpacing(10);

    QLabel *fromLabel = new QLabel("From:", exportCard);
    fromLabel->setObjectName("fieldLabel");
    dateTimeFrom = new QDateTimeEdit(QDateTime(QDate::currentDate().addDays(-7), QTime(0, 0, 0)), exportCard);
    dateTimeFrom->setCalendarPopup(true);
    dateTimeFrom->setDisplayFormat("dd-MM-yyyy HH:mm:ss");
    dateTimeFrom->setMaximumDateTime(QDateTime::currentDateTime());

    QLabel *toLabel = new QLabel("To:", exportCard);
    toLabel->setObjectName("fieldLabel");
    dateTimeTo = new QDateTimeEdit(QDateTime::currentDateTime(), exportCard);
    dateTimeTo->setCalendarPopup(true);
    dateTimeTo->setDisplayFormat("dd-MM-yyyy HH:mm:ss");
    dateTimeTo->setMaximumDateTime(QDateTime::currentDateTime());
    dateTimeTo->setMinimumDateTime(dateTimeFrom->dateTime());

    // Keep the two pickers from ever landing on an invalid range.
    connect(dateTimeFrom, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime &dt) {
        dateTimeTo->setMinimumDateTime(dt);
    });
    connect(dateTimeTo, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime &dt) {
        dateTimeFrom->setMaximumDateTime(dt);
    });

    btnExport = new QPushButton("Export to Excel", exportCard);
    btnExport->setObjectName("exportBtn");
    btnExport->setCursor(Qt::PointingHandCursor);
    connect(btnExport, &QPushButton::clicked, this, &ReportsWindow::onExportClicked);

    controlsRow->addWidget(fromLabel);
    controlsRow->addWidget(dateTimeFrom);
    controlsRow->addWidget(toLabel);
    controlsRow->addWidget(dateTimeTo);
    controlsRow->addStretch();
    controlsRow->addWidget(btnExport);

    lblExportStatus = new QLabel("", exportCard);
    lblExportStatus->setObjectName("cardHint");

    exportLayout->addWidget(exportTitle);
    exportLayout->addWidget(exportHint);
    exportLayout->addLayout(controlsRow);
    exportLayout->addWidget(lblExportStatus);

    outer->addWidget(chartCard, 1);
    outer->addWidget(exportCard);

    // ===== History Log Export card =====
    QFrame *histCard = new QFrame(this);
    histCard->setObjectName("reportCard");
    QVBoxLayout *histLayout = new QVBoxLayout(histCard);
    histLayout->setContentsMargins(20, 16, 20, 18);
    histLayout->setSpacing(10);

    QLabel *histTitle = new QLabel(
        QString::fromUtf8("\xF0\x9F\x93\x9C  Export History Log Report"), histCard);
    histTitle->setObjectName("cardTitle");

    QLabel *histHint = new QLabel(
        "Export a complete raw UP/DOWN transition log for all monitored devices "
        "within the selected period. Generates an Excel workbook with a full "
        "chronological event log sheet plus a per-device summary pivot sheet.",
        histCard);
    histHint->setObjectName("cardHint");
    histHint->setWordWrap(true);

    QHBoxLayout *histControlsRow = new QHBoxLayout();
    histControlsRow->setSpacing(10);

    QLabel *histFromLabel = new QLabel("From:", histCard);
    histFromLabel->setObjectName("fieldLabel");
    histDateTimeFrom = new QDateTimeEdit(
        QDateTime(QDate::currentDate().addDays(-7), QTime(0, 0, 0)), histCard);
    histDateTimeFrom->setCalendarPopup(true);
    histDateTimeFrom->setDisplayFormat("dd-MM-yyyy HH:mm:ss");
    histDateTimeFrom->setMaximumDateTime(QDateTime::currentDateTime());

    QLabel *histToLabel = new QLabel("To:", histCard);
    histToLabel->setObjectName("fieldLabel");
    histDateTimeTo = new QDateTimeEdit(QDateTime::currentDateTime(), histCard);
    histDateTimeTo->setCalendarPopup(true);
    histDateTimeTo->setDisplayFormat("dd-MM-yyyy HH:mm:ss");
    histDateTimeTo->setMaximumDateTime(QDateTime::currentDateTime());
    histDateTimeTo->setMinimumDateTime(histDateTimeFrom->dateTime());

    connect(histDateTimeFrom, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime &dt) {
        histDateTimeTo->setMinimumDateTime(dt);
    });
    connect(histDateTimeTo, &QDateTimeEdit::dateTimeChanged, this, [this](const QDateTime &dt) {
        histDateTimeFrom->setMaximumDateTime(dt);
    });

    btnExportHistory = new QPushButton("Export History Log", histCard);
    btnExportHistory->setObjectName("exportBtn");
    btnExportHistory->setCursor(Qt::PointingHandCursor);
    connect(btnExportHistory, &QPushButton::clicked, this, &ReportsWindow::onExportHistoryClicked);

    histControlsRow->addWidget(histFromLabel);
    histControlsRow->addWidget(histDateTimeFrom);
    histControlsRow->addWidget(histToLabel);
    histControlsRow->addWidget(histDateTimeTo);
    histControlsRow->addStretch();
    histControlsRow->addWidget(btnExportHistory);

    lblHistExportStatus = new QLabel("", histCard);
    lblHistExportStatus->setObjectName("cardHint");

    histLayout->addWidget(histTitle);
    histLayout->addWidget(histHint);
    histLayout->addLayout(histControlsRow);
    histLayout->addWidget(lblHistExportStatus);

    outer->addWidget(histCard);
}

void ReportsWindow::applyTheme()
{
    const Palette &p = theme();

    QString qss = QStringLiteral(R"(
        QWidget {
            background-color: %surface%;
            color: %text%;
            font-family: "Segoe UI", sans-serif;
        }
        QFrame#reportCard {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 12px;
        }
        QLabel#cardTitle {
            font-size: 13pt;
            font-weight: bold;
            color: %text%;
        }
        QLabel#cardHint {
            color: %textMuted%;
            font-size: 9pt;
        }
        QLabel#fieldLabel {
            color: %textMuted%;
            font-weight: 500;
        }
        QPushButton#refreshBtn {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 6px;
            padding: 6px 14px;
            color: %text%;
        }
        QPushButton#refreshBtn:hover {
            background-color: %cardHover%;
            border-color: %accent%;
        }
        QPushButton#exportBtn {
            background-color: %accent%;
            border: 1px solid %accent%;
            border-radius: 6px;
            padding: 8px 18px;
            color: %accentText%;
            font-weight: 600;
        }
        QPushButton#exportBtn:hover {
            background-color: %accentSoft%;
            color: %accent%;
        }
        QDateTimeEdit, QDateEdit {
            background-color: %surface%;
            border: 1px solid %border%;
            border-radius: 6px;
            padding: 6px 10px;
            color: %text%;
        }
        QDateTimeEdit:hover, QDateEdit:hover { border: 1px solid %borderStrong%; }
        QDateTimeEdit:focus, QDateEdit:focus { border: 1px solid %accent%; }
        QDateTimeEdit::drop-down, QDateEdit::drop-down { border: none; width: 20px; }
        QCalendarWidget QAbstractItemView {
            background-color: %menuBg%;
            selection-background-color: %accentSoft%;
            selection-color: %text%;
            color: %text%;
        }
        QCalendarWidget QToolButton {
            color: %text%;
            background-color: %menuBg%;
        }
        QCalendarWidget QWidget#qt_calendar_navigationbar {
            background-color: %surfaceAlt%;
        }
    )");

    const QVector<QPair<QString, QColor>> tokens = {
        { "%surfaceAlt%",  p.surfaceAlt },
        { "%surface%",     p.surface },
        { "%cardHover%",   p.cardHover },
        { "%card%",        p.card },
        { "%borderStrong%", p.borderStrong },
        { "%border%",      p.border },
        { "%textMuted%",   p.textMuted },
        { "%text%",        p.text },
        { "%accentSoft%",  p.accentSoft },
        { "%accentText%",  p.accentText },
        { "%accent%",      p.accent },
        { "%menuBg%",      p.menuBg },
    };

    for (const auto &t : tokens)
        qss.replace(t.first, t.second.name(QColor::HexRgb));

    setStyleSheet(qss);
}

void ReportsWindow::refreshChart()
{
    QList<HostEntry> entries = owner->getAllHostEntries();

    QMap<QString, BranchStatusChartWidget::BranchStat> stats;

    for (const HostEntry &e : entries)
    {
        QString group = e.group.trimmed().isEmpty() ? GROUP_OTHER : e.group;
        QStringList segs = splitBranchPath(group);
        QString topBranch = segs.isEmpty() ? GROUP_OTHER : segs.first();

        auto it = stats.find(topBranch);
        if (it == stats.end())
        {
            BranchStatusChartWidget::BranchStat s;
            s.name = topBranch;
            it = stats.insert(topBranch, s);
        }

        HostSnapshot snap = owner->getHostSnapshot(e.target);
        QString status = snap.found ? snap.status : QStringLiteral("Unknown");

        if (status == QLatin1String("UP"))
            it->active++;
        else if (status == QLatin1String("DOWN"))
            it->inactive++;
        else
            it->unknown++;
    }

    // QMap already iterates in ascending key order, so this comes out
    // sorted by branch name for free.
    QVector<BranchStatusChartWidget::BranchStat> result;
    result.reserve(stats.size());
    for (auto it = stats.constBegin(); it != stats.constEnd(); ++it)
        result.append(it.value());

    chart->setData(result);
}

void ReportsWindow::onRefreshClicked()
{
    refreshChart();
}

void ReportsWindow::onExportClicked()
{
    const QDateTime rangeStart = dateTimeFrom->dateTime();
    QDateTime rangeEnd = dateTimeTo->dateTime();

    if (rangeStart > rangeEnd)
    {
        QMessageBox::warning(this, "Invalid Date & Time Range",
                              "The \"From\" date & time must be on or before the \"To\" date & time.");
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    if (rangeEnd > now)
        rangeEnd = now;

    const QString defaultName = QString("NetworkMonitor_Report_%1_to_%2.xlsx")
        .arg(rangeStart.toString("dd-MM-yyyy_HH-mm-ss"), rangeEnd.toString("dd-MM-yyyy_HH-mm-ss"));

    const QString path = QFileDialog::getSaveFileName(
        this, "Export Uptime / Downtime Report",
        QDir::home().filePath(defaultName),
        "Excel Files (*.xlsx)");

    if (path.isEmpty())
        return;

    const QString finalPath = path.endsWith(".xlsx", Qt::CaseInsensitive) ? path : (path + ".xlsx");

    QMap<QString, QVector<Transition>> allTransitions = parseAllTransitions(owner->getLogFilePath());
    QList<HostEntry> entries = owner->getAllHostEntries();

    // Map targets to branch and name for raw event lookup
    QMap<QString, QString> hostBranchMap;
    QMap<QString, QString> hostNameMap;

    // Group entries by top-level branch
    QMap<QString, QList<HostEntry>> byBranch;
    for (const HostEntry &e : entries)
    {
        QString group = e.group.trimmed().isEmpty() ? GROUP_OTHER : e.group;
        QStringList segs = splitBranchPath(group);
        QString topBranch = segs.isEmpty() ? GROUP_OTHER : segs.first();
        byBranch[topBranch].append(e);

        hostBranchMap[e.target] = topBranch;
        hostNameMap[e.target] = e.name;
    }

    // Collect all detailed stats across all hosts
    QVector<DetailedHostStats> allHostStats;
    QVector<OutageIncident> allOutageIncidents;
    QVector<UptimePeriod> allUptimePeriods;
    QVector<RawEvent> allRawEvents;

    int totalHosts = 0;
    int totalHostsWithData = 0;
    int perfectUptimeHosts = 0;
    int hostsWithOutages = 0;
    qint64 grandActiveSec = 0, grandDownSec = 0;
    int grandEvents = 0;
    double uptimeAccum = 0.0;

    struct BranchSummary
    {
        QString name;
        int hostCount = 0;
        int hostsWithData = 0;
        double uptimeAccum = 0.0;
        qint64 totalActiveSec = 0;
        qint64 totalDownSec = 0;
        int totalEvents = 0;
    };

    QMap<QString, BranchSummary> branchSummaries;

    const QStringList branchNames = byBranch.keys();
    for (const QString &branchName : branchNames)
    {
        QList<HostEntry> hosts = byBranch.value(branchName);
        std::sort(hosts.begin(), hosts.end(), [](const HostEntry &a, const HostEntry &b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });

        BranchSummary &bs = branchSummaries[branchName];
        bs.name = branchName;
        bs.hostCount = hosts.size();

        for (const HostEntry &e : hosts)
        {
            QString liveStatus = owner->getHostSnapshot(e.target).status;
            if (liveStatus.isEmpty())
                liveStatus = QStringLiteral("UNKNOWN");

            const QVector<Transition> &trList = allTransitions.value(e.target);
            DetailedHostStats hs = computeDetailedStats(e, branchName, trList, rangeStart, rangeEnd, liveStatus);
            allHostStats.append(hs);

            // Collect outages and uptimes for detailed sheets
            for (const OutageIncident &outg : hs.outages)
                allOutageIncidents.append(outg);
            for (const UptimePeriod &up : hs.uptimes)
                allUptimePeriods.append(up);

            totalHosts++;
            grandActiveSec += hs.activeSec;
            grandDownSec += hs.downSec;
            grandEvents += hs.downEvents;

            bs.totalActiveSec += hs.activeSec;
            bs.totalDownSec += hs.downSec;
            bs.totalEvents += hs.downEvents;

            if (hs.hasData)
            {
                uptimeAccum += hs.uptimePct;
                totalHostsWithData++;
                bs.uptimeAccum += hs.uptimePct;
                bs.hostsWithData++;

                if (hs.outages.isEmpty() && hs.uptimePct >= 99.99)
                    perfectUptimeHosts++;
                else if (!hs.outages.isEmpty() || hs.downSec > 0)
                    hostsWithOutages++;
            }
        }
    }

    // Collect raw event transitions within [rangeStart, rangeEnd]
    for (auto it = allTransitions.constBegin(); it != allTransitions.constEnd(); ++it)
    {
        const QString &target = it.key();
        const QString name = hostNameMap.value(target, target);
        const QString branch = hostBranchMap.value(target, GROUP_OTHER);

        for (const Transition &tr : it.value())
        {
            if (tr.time >= rangeStart && tr.time <= rangeEnd)
            {
                RawEvent rev;
                rev.time = tr.time;
                rev.hostName = name;
                rev.target = target;
                rev.branch = branch;
                rev.oldStatus = tr.oldStatus;
                rev.newStatus = tr.newStatus;
                if (tr.newStatus == QLatin1String("DOWN"))
                    rev.category = QStringLiteral("Failure / Outage");
                else if (tr.newStatus == QLatin1String("UP"))
                    rev.category = QStringLiteral("Recovery / Restored");
                else
                    rev.category = QStringLiteral("State Transition");
                allRawEvents.append(rev);
            }
        }
    }

    // Sort raw events chronologically
    std::sort(allRawEvents.begin(), allRawEvents.end(), [](const RawEvent &a, const RawEvent &b) {
        return a.time < b.time;
    });

    // Sort outage incidents chronologically
    std::sort(allOutageIncidents.begin(), allOutageIncidents.end(), [](const OutageIncident &a, const OutageIncident &b) {
        return a.downStart < b.downStart;
    });

    // Sort uptime periods chronologically
    std::sort(allUptimePeriods.begin(), allUptimePeriods.end(), [](const UptimePeriod &a, const UptimePeriod &b) {
        return a.upStart < b.upStart;
    });

    const double fleetAvgUptime = totalHostsWithData > 0 ? (uptimeAccum / totalHostsWithData) : 0.0;

    XlsxWriter xlsx;

    // =========================================================================
    // SHEET 1: OVERALL PERFORMANCE & SUMMARY
    // =========================================================================
    xlsx.setSheetName("Overall Performance");
    xlsx.setColumnWidths({18, 26, 18, 11, 13, 16, 16, 16, 12, 16, 13, 15, 17, 18, 22});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "NETWORK MONITOR - OVERALL EQUIPMENT PERFORMANCE & UPTIME REPORT", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Report Period: %1 to %2   |   Exported: %3   |   Total Equipment: %4")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"), rangeEnd.toString("dd-MM-yyyy HH:mm:ss"),
                 now.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(totalHosts),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();

    // Section 1: Executive KPI Cards
    xlsx.addRow({
        XlsxWriter::Cell::text_("Total Equipment", XlsxWriter::KpiLabel),
        XlsxWriter::Cell::text_("Overall Fleet Uptime", XlsxWriter::KpiLabel),
        XlsxWriter::Cell::text_("100% Uptime Devices", XlsxWriter::KpiLabel),
        XlsxWriter::Cell::text_("Devices with Outages", XlsxWriter::KpiLabel),
        XlsxWriter::Cell::text_("Total Down Incidents", XlsxWriter::KpiLabel),
        XlsxWriter::Cell::text_("Total Fleet Downtime", XlsxWriter::KpiLabel),
    });
    xlsx.addRow({
        XlsxWriter::Cell::integer(totalHosts, XlsxWriter::KpiValue),
        XlsxWriter::Cell::text_(QString("%1%").arg(fleetAvgUptime, 0, 'f', 2), XlsxWriter::KpiValue),
        XlsxWriter::Cell::integer(perfectUptimeHosts, XlsxWriter::KpiValue),
        XlsxWriter::Cell::integer(hostsWithOutages, XlsxWriter::KpiValue),
        XlsxWriter::Cell::integer(grandEvents, XlsxWriter::KpiValue),
        XlsxWriter::Cell::text_(formatDurationHms(grandDownSec), XlsxWriter::KpiValue),
    });
    xlsx.addBlankRow();

    // Section 2: Branch Overview Table
    xlsx.addRow({ XlsxWriter::Cell::text_("BRANCH PERFORMANCE OVERVIEW", XlsxWriter::HeaderDark) });
    xlsx.addRow({
        XlsxWriter::Cell::text_("Branch Name", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Total Devices", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Avg Uptime %", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Avg Downtime %", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Total Active (hrs)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Total Downtime (hrs)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Down Incidents", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch Health", XlsxWriter::HeaderRow),
    });

    for (const QString &bname : branchNames)
    {
        const BranchSummary &bs = branchSummaries.value(bname);
        const double avgUp = bs.hostsWithData > 0 ? (bs.uptimeAccum / bs.hostsWithData) : 0.0;
        const double avgDown = 100.0 - avgUp;
        const QString bHealth = (avgUp >= 99.0) ? QStringLiteral("Optimal (>=99%)")
                              : (avgUp >= 95.0) ? QStringLiteral("Good (95-99%)")
                              : (avgUp >= 85.0) ? QStringLiteral("Degraded (85-95%)")
                              : QStringLiteral("Critical (<85%)");

        xlsx.addRow({
            XlsxWriter::Cell::text_(bs.name, XlsxWriter::Bold),
            XlsxWriter::Cell::integer(bs.hostCount, XlsxWriter::NumberInt),
            XlsxWriter::Cell::num(avgUp, XlsxWriter::Number2dp),
            XlsxWriter::Cell::num(avgDown, XlsxWriter::Number2dp),
            XlsxWriter::Cell::num(bs.totalActiveSec / 3600.0, XlsxWriter::Number2dp),
            XlsxWriter::Cell::num(bs.totalDownSec / 3600.0, XlsxWriter::Number2dp),
            XlsxWriter::Cell::integer(bs.totalEvents, XlsxWriter::NumberInt),
            XlsxWriter::Cell::text_(bHealth, styleForStatus(bHealth)),
        });
    }
    xlsx.addBlankRow();

    // Section 3: Equipment-wise Detailed Performance Table
    xlsx.addRow({ XlsxWriter::Cell::text_("EQUIPMENT-WISE DETAILED PERFORMANCE", XlsxWriter::HeaderDark) });
    xlsx.addRow({
        XlsxWriter::Cell::text_("Branch", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Equipment Name", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Type", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Live Status", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Uptime % (Period)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Downtime % (Period)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Active Time", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Active (hrs)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Downtime", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Downtime (hrs)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Down Incidents", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Avg Outage (MTTR)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Max Outage Duration", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Performance / SLA", XlsxWriter::HeaderRow),
    });

    for (const QString &bname : branchNames)
    {
        const BranchSummary &bs = branchSummaries.value(bname);
        const double avgUp = bs.hostsWithData > 0 ? (bs.uptimeAccum / bs.hostsWithData) : 0.0;

        xlsx.addRow({ XlsxWriter::Cell::text_(
            QString("%1 - %2 equipment(s), avg uptime %3%")
                .arg(bname).arg(bs.hostCount).arg(avgUp, 0, 'f', 1),
            XlsxWriter::GroupLabel) });

        for (const DetailedHostStats &hs : allHostStats)
        {
            if (hs.branch != bname)
                continue;

            xlsx.addRow({
                XlsxWriter::Cell::text_(hs.branch),
                XlsxWriter::Cell::text_(hs.entry.name, XlsxWriter::Bold),
                XlsxWriter::Cell::text_(hs.entry.target),
                XlsxWriter::Cell::text_(monitorTypeToString(hs.entry.type)),
                XlsxWriter::Cell::text_(hs.liveStatus, styleForStatus(hs.liveStatus)),
                hs.hasData
                    ? XlsxWriter::Cell::num(hs.uptimePct, XlsxWriter::Number2dp)
                    : XlsxWriter::Cell::text_("N/A"),
                hs.hasData
                    ? XlsxWriter::Cell::num(hs.downtimePct, XlsxWriter::Number2dp)
                    : XlsxWriter::Cell::text_("N/A"),
                XlsxWriter::Cell::text_(formatDurationHms(hs.activeSec)),
                XlsxWriter::Cell::num(hs.activeSec / 3600.0, XlsxWriter::Number2dp),
                XlsxWriter::Cell::text_(formatDurationHms(hs.downSec)),
                XlsxWriter::Cell::num(hs.downSec / 3600.0, XlsxWriter::Number2dp),
                XlsxWriter::Cell::integer(hs.downEvents, XlsxWriter::NumberInt),
                XlsxWriter::Cell::text_(hs.mttrSec > 0 ? formatDurationHms(hs.mttrSec) : QStringLiteral("00h 00m 00s")),
                XlsxWriter::Cell::text_(hs.maxOutageSec > 0 ? formatDurationHms(hs.maxOutageSec) : QStringLiteral("00h 00m 00s")),
                XlsxWriter::Cell::text_(hs.healthStatus, styleForStatus(hs.healthStatus)),
            });
        }
    }

    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("GRAND TOTAL", XlsxWriter::TotalLabel),
        XlsxWriter::Cell::text_(
            QString("%1 equipment(s) across %2 branch(es)").arg(totalHosts).arg(branchNames.size()),
            XlsxWriter::TotalLabel),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
        totalHostsWithData > 0
            ? XlsxWriter::Cell::num(fleetAvgUptime, XlsxWriter::TotalNumber2dp)
            : XlsxWriter::Cell::text_("N/A", XlsxWriter::TotalLabel),
        totalHostsWithData > 0
            ? XlsxWriter::Cell::num(100.0 - fleetAvgUptime, XlsxWriter::TotalNumber2dp)
            : XlsxWriter::Cell::text_("N/A", XlsxWriter::TotalLabel),
        XlsxWriter::Cell::text_(formatDurationHms(grandActiveSec), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::num(grandActiveSec / 3600.0, XlsxWriter::TotalNumber2dp),
        XlsxWriter::Cell::text_(formatDurationHms(grandDownSec), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::num(grandDownSec / 3600.0, XlsxWriter::TotalNumber2dp),
        XlsxWriter::Cell::integer(grandEvents, XlsxWriter::TotalNumberInt),
        XlsxWriter::Cell::text_(grandEvents > 0 ? formatDurationHms(grandDownSec / grandEvents) : QStringLiteral("00h 00m 00s"), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::text_(fleetAvgUptime >= 99.0 ? "Fleet Optimal" : "Fleet Degraded", XlsxWriter::TotalLabel),
    });

    // =========================================================================
    // SHEET 2: DOWNTIME & OUTAGE INCIDENTS LOG
    // =========================================================================
    xlsx.addWorksheet("Downtime Incidents");
    xlsx.setColumnWidths({12, 18, 26, 18, 22, 22, 18, 18, 16, 20});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "EQUIPMENT DOWNTIME & OUTAGE INCIDENTS LOG", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Detailed breakdown of every downtime event from %1 to %2 (%3 incidents recorded)")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"), rangeEnd.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(allOutageIncidents.size()),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("Incident #", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Equipment Name", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Down Start Time", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Up / Restored Time", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Outage Duration", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Duration (Minutes)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Duration (Hours)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Incident Status", XlsxWriter::HeaderRow),
    });

    if (allOutageIncidents.isEmpty())
    {
        xlsx.addRow({ XlsxWriter::Cell::text_(
            "No downtime incidents recorded during this period - all equipment operated with 100% availability.",
            XlsxWriter::GroupLabel) });
    }
    else
    {
        int incNum = 1;
        qint64 totalIncSec = 0;
        for (const OutageIncident &outg : allOutageIncidents)
        {
            totalIncSec += outg.durationSec;
            const QString statusStr = outg.ongoing ? QStringLiteral("Ongoing Outage") : QStringLiteral("Resolved");
            const QString restoredStr = outg.ongoing
                ? QStringLiteral("Still DOWN at period end")
                : outg.downEnd.toString("dd-MM-yyyy HH:mm:ss");

            xlsx.addRow({
                XlsxWriter::Cell::integer(incNum++, XlsxWriter::NumberInt),
                XlsxWriter::Cell::text_(outg.branch),
                XlsxWriter::Cell::text_(outg.hostName, XlsxWriter::Bold),
                XlsxWriter::Cell::text_(outg.target),
                XlsxWriter::Cell::text_(outg.downStart.toString("dd-MM-yyyy HH:mm:ss")),
                XlsxWriter::Cell::text_(restoredStr),
                XlsxWriter::Cell::text_(formatDurationHms(outg.durationSec)),
                XlsxWriter::Cell::num(outg.durationSec / 60.0, XlsxWriter::Number2dp),
                XlsxWriter::Cell::num(outg.durationSec / 3600.0, XlsxWriter::Number2dp),
                XlsxWriter::Cell::text_(statusStr, styleForStatus(statusStr)),
            });
        }

        xlsx.addBlankRow();
        xlsx.addRow({
            XlsxWriter::Cell::text_("TOTAL", XlsxWriter::TotalLabel),
            XlsxWriter::Cell::text_(QString("%1 incident(s)").arg(allOutageIncidents.size()), XlsxWriter::TotalLabel),
            XlsxWriter::Cell::empty_(),
            XlsxWriter::Cell::empty_(),
            XlsxWriter::Cell::empty_(),
            XlsxWriter::Cell::empty_(),
            XlsxWriter::Cell::text_(formatDurationHms(totalIncSec), XlsxWriter::TotalLabel),
            XlsxWriter::Cell::num(totalIncSec / 60.0, XlsxWriter::TotalNumber2dp),
            XlsxWriter::Cell::num(totalIncSec / 3600.0, XlsxWriter::TotalNumber2dp),
            XlsxWriter::Cell::empty_(),
        });
    }

    // =========================================================================
    // SHEET 3: UPTIME OPERATIONAL PERIODS LOG
    // =========================================================================
    xlsx.addWorksheet("Uptime Periods");
    xlsx.setColumnWidths({12, 18, 26, 18, 22, 22, 18, 16, 18});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "EQUIPMENT CONTINUOUS UPTIME PERIODS LOG", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Continuous operational uptime intervals for all equipment from %1 to %2")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"), rangeEnd.toString("dd-MM-yyyy HH:mm:ss")),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("Record #", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Equipment Name", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Operational From", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Operational To", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Uptime Duration", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Uptime (Hours)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Period Status", XlsxWriter::HeaderRow),
    });

    int upNum = 1;
    for (const UptimePeriod &up : allUptimePeriods)
    {
        const QString endStr = up.ongoing
            ? QStringLiteral("Active at period end")
            : up.upEnd.toString("dd-MM-yyyy HH:mm:ss");
        const QString statusStr = up.ongoing ? QStringLiteral("Active / Current") : QStringLiteral("Completed");

        xlsx.addRow({
            XlsxWriter::Cell::integer(upNum++, XlsxWriter::NumberInt),
            XlsxWriter::Cell::text_(up.branch),
            XlsxWriter::Cell::text_(up.hostName, XlsxWriter::Bold),
            XlsxWriter::Cell::text_(up.target),
            XlsxWriter::Cell::text_(up.upStart.toString("dd-MM-yyyy HH:mm:ss")),
            XlsxWriter::Cell::text_(endStr),
            XlsxWriter::Cell::text_(formatDurationHms(up.durationSec)),
            XlsxWriter::Cell::num(up.durationSec / 3600.0, XlsxWriter::Number2dp),
            XlsxWriter::Cell::text_(statusStr, up.ongoing ? XlsxWriter::StatusUp : XlsxWriter::Normal),
        });
    }

    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("TOTAL", XlsxWriter::TotalLabel),
        XlsxWriter::Cell::text_(QString("%1 uptime record(s)").arg(allUptimePeriods.size()), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::text_(formatDurationHms(grandActiveSec), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::num(grandActiveSec / 3600.0, XlsxWriter::TotalNumber2dp),
        XlsxWriter::Cell::empty_(),
    });

    // =========================================================================
    // SHEET 4: STATE TRANSITION AUDIT TRAIL
    // =========================================================================
    xlsx.addWorksheet("Audit Event Log");
    xlsx.setColumnWidths({10, 22, 26, 18, 18, 15, 15, 22});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "STATE TRANSITION AUDIT TRAIL", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Chronological sequence of all status transitions recorded from %1 to %2 (%3 total events)")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"), rangeEnd.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(allRawEvents.size()),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("Event #", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Timestamp", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Equipment Name", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Previous State", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("New State", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Event Category", XlsxWriter::HeaderRow),
    });

    if (allRawEvents.isEmpty())
    {
        xlsx.addRow({ XlsxWriter::Cell::text_(
            "No state transition events logged during this period.",
            XlsxWriter::GroupLabel) });
    }
    else
    {
        int evNum = 1;
        for (const RawEvent &rev : allRawEvents)
        {
            xlsx.addRow({
                XlsxWriter::Cell::integer(evNum++, XlsxWriter::NumberInt),
                XlsxWriter::Cell::text_(rev.time.toString("dd-MM-yyyy HH:mm:ss")),
                XlsxWriter::Cell::text_(rev.hostName, XlsxWriter::Bold),
                XlsxWriter::Cell::text_(rev.target),
                XlsxWriter::Cell::text_(rev.branch),
                XlsxWriter::Cell::text_(rev.oldStatus),
                XlsxWriter::Cell::text_(rev.newStatus, styleForStatus(rev.newStatus)),
                XlsxWriter::Cell::text_(rev.category, styleForStatus(rev.category)),
            });
        }
    }

    QString err;
    if (!xlsx.save(finalPath, &err))
    {
        QMessageBox::critical(this, "Export Failed", "Could not save the report:\n" + err);
        lblExportStatus->setText("Export failed - " + err);
        return;
    }

    lblExportStatus->setText(
        QString("Exported 4-sheet report (%1 to %2): %3 devices, %4 branches, %5 downtime incidents to %6")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"), rangeEnd.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(totalHosts).arg(branchNames.size()).arg(allOutageIncidents.size()).arg(QFileInfo(finalPath).fileName()));

    const QMessageBox::StandardButton choice = QMessageBox::question(
        this, "Export Complete",
        "Detailed report with 4 worksheets saved to:\n" + finalPath + "\n\nOpen it now?",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (choice == QMessageBox::Yes)
        QDesktopServices::openUrl(QUrl::fromLocalFile(finalPath));
}

// =============================================================================
// HISTORY LOG EXPORT
// =============================================================================
void ReportsWindow::onExportHistoryClicked()
{
    const QDateTime rangeStart = histDateTimeFrom->dateTime();
    QDateTime rangeEnd   = histDateTimeTo->dateTime();

    if (rangeStart > rangeEnd)
    {
        QMessageBox::warning(this, "Invalid Date & Time Range",
                             "The \"From\" date & time must be on or before the \"To\" date & time.");
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    if (rangeEnd > now)
        rangeEnd = now;

    // ---- File path -------------------------------------------------------
    const QString defaultName = QString("NetworkMonitor_HistoryLog_%1_to_%2.xlsx")
        .arg(rangeStart.toString("dd-MM-yyyy_HH-mm-ss"),
             rangeEnd.toString("dd-MM-yyyy_HH-mm-ss"));

    const QString finalPath = QFileDialog::getSaveFileName(
        this, "Save History Log Report", QDir::homePath() + "/" + defaultName,
        "Excel Workbook (*.xlsx)");

    if (finalPath.isEmpty())
        return;

    lblHistExportStatus->setText("Building history log report...");
    QApplication::processEvents();

    // ---- Read raw log --------------------------------------------------------
    const QString logPath = owner->getLogFilePath();
    QMap<QString, QVector<Transition>> allTransitions = parseAllTransitions(logPath);

    // ---- Gather host metadata -----------------------------------------------
    const QList<HostEntry> entries = owner->getAllHostEntries();
    QMap<QString, HostEntry> entryByTarget;
    QMap<QString, QString>   branchByTarget;
    for (const HostEntry &e : entries)
    {
        entryByTarget[e.target] = e;
        QString group = e.group.trimmed().isEmpty() ? QLatin1String("Other") : e.group;
        QStringList segs = splitBranchPath(group);
        branchByTarget[e.target] = segs.isEmpty() ? QLatin1String("Other") : segs.first();
    }

    // ---- Collect every event in the date range ------------------------------
    // Each row: { eventNum, timestamp, hostName, target, branch, oldStatus, newStatus, duration }
    struct HistEvent {
        QDateTime time;
        QString hostName;
        QString target;
        QString branch;
        QString oldStatus;
        QString newStatus;
        qint64  durationSec; // time since previous event for same host (0 if first)
    };

    QVector<HistEvent> allEvents;
    // Per-host stats for pivot sheet
    struct HostHistStat {
        QString hostName;
        QString target;
        QString branch;
        int     totalEvents   = 0;
        int     downEvents    = 0;
        int     upEvents      = 0;
        qint64  totalDownSec  = 0;
        qint64  totalUpSec    = 0;
        QDateTime firstEvent;
        QDateTime lastEvent;
    };
    QMap<QString, HostHistStat> hostStats;

    for (auto it = allTransitions.constBegin(); it != allTransitions.constEnd(); ++it)
    {
        const QString &target = it.key();
        const QVector<Transition> &tvec = it.value();

        HostEntry he;
        bool entryFound = entryByTarget.contains(target);
        if (entryFound) he = entryByTarget[target];

        QString hostName = entryFound ? he.name : target;
        QString branch   = branchByTarget.value(target, "Other");

        HostHistStat &hstat = hostStats[target];
        hstat.hostName = hostName;
        hstat.target   = target;
        hstat.branch   = branch;

        QDateTime prevTime;
        for (int i = 0; i < tvec.size(); i++)
        {
            const Transition &tr = tvec[i];
            if (tr.time < rangeStart || tr.time > rangeEnd)
            {
                prevTime = tr.time;
                continue;
            }

            HistEvent ev;
            ev.time      = tr.time;
            ev.hostName  = hostName;
            ev.target    = target;
            ev.branch    = branch;
            ev.oldStatus = tr.oldStatus;
            ev.newStatus = tr.newStatus;
            ev.durationSec = (prevTime.isValid() && prevTime >= rangeStart)
                             ? prevTime.secsTo(tr.time) : 0;

            allEvents.append(ev);

            // Per-host stats
            hstat.totalEvents++;
            if (!hstat.firstEvent.isValid() || tr.time < hstat.firstEvent)
                hstat.firstEvent = tr.time;
            if (!hstat.lastEvent.isValid() || tr.time > hstat.lastEvent)
                hstat.lastEvent = tr.time;

            if (tr.newStatus == QLatin1String("DOWN"))
            {
                hstat.downEvents++;
            }
            else if (tr.newStatus == QLatin1String("UP"))
            {
                hstat.upEvents++;
                if (ev.durationSec > 0)
                    hstat.totalDownSec += ev.durationSec; // outage duration resolved
            }

            prevTime = tr.time;
        }
    }

    // Sort all events chronologically
    std::sort(allEvents.begin(), allEvents.end(),
              [](const HistEvent &a, const HistEvent &b){ return a.time < b.time; });

    // =========================================================================
    // BUILD XLSX
    // =========================================================================
    XlsxWriter xlsx;

    // ---- SHEET 1: Full Chronological Event Log ------------------------------
    xlsx.setSheetName("History Event Log");
    xlsx.setColumnWidths({10, 24, 26, 20, 18, 16, 16, 20});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "NETWORK MONITOR - HISTORY EVENT LOG", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Chronological UP/DOWN transition log from %1 to %2  |  %3 total events across all devices")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"),
                 rangeEnd.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(allEvents.size()),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("Event #",        XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Timestamp",       XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Equipment Name",  XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)",XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch",          XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("From State",      XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("To State",        XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Duration Since Prev", XlsxWriter::HeaderRow),
    });

    if (allEvents.isEmpty())
    {
        xlsx.addRow({ XlsxWriter::Cell::text_(
            "No state transition events found in the selected date range.",
            XlsxWriter::GroupLabel) });
    }
    else
    {
        int evNum = 1;
        for (const HistEvent &ev : allEvents)
        {
            const XlsxWriter::CellStyle toStyle = ev.newStatus == "UP"
                ? XlsxWriter::StatusUp
                : ev.newStatus == "DOWN"
                    ? XlsxWriter::StatusDown
                    : XlsxWriter::Normal;

            const QString durStr = ev.durationSec > 0
                ? formatDurationHms(ev.durationSec)
                : QStringLiteral("--");

            xlsx.addRow({
                XlsxWriter::Cell::integer(evNum++,   XlsxWriter::NumberInt),
                XlsxWriter::Cell::text_(ev.time.toString("dd-MM-yyyy HH:mm:ss")),
                XlsxWriter::Cell::text_(ev.hostName, XlsxWriter::Bold),
                XlsxWriter::Cell::text_(ev.target),
                XlsxWriter::Cell::text_(ev.branch),
                XlsxWriter::Cell::text_(ev.oldStatus),
                XlsxWriter::Cell::text_(ev.newStatus, toStyle),
                XlsxWriter::Cell::text_(durStr),
            });
        }
    }

    // ---- SHEET 2: Per-Device Summary Pivot -----------------------------------
    xlsx.addWorksheet("Device Summary");
    xlsx.setColumnWidths({26, 20, 18, 14, 14, 14, 18, 18, 24, 24});
    xlsx.setFrozenRows(4);

    xlsx.addRow({ XlsxWriter::Cell::text_(
        "PER-DEVICE HISTORY SUMMARY", XlsxWriter::Title) });
    xlsx.addRow({ XlsxWriter::Cell::text_(
        QString("Aggregated event counts and cumulative down-time per device  |  period: %1 to %2")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"),
                 rangeEnd.toString("dd-MM-yyyy HH:mm:ss")),
        XlsxWriter::Subtitle) });
    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("Equipment Name",    XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Target (IP/Host)",  XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Branch",            XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Total Events",      XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("DOWN Events",       XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("UP Events",         XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Total Down Time",   XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Down Time (Hours)", XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("First Event",       XlsxWriter::HeaderRow),
        XlsxWriter::Cell::text_("Last Event",        XlsxWriter::HeaderRow),
    });

    int totalDevices   = 0;
    int grandDownEvts  = 0;
    qint64 grandDownSec= 0;

    // Sort by branch then name
    QList<HostHistStat> sortedStats = hostStats.values();
    std::sort(sortedStats.begin(), sortedStats.end(),
              [](const HostHistStat &a, const HostHistStat &b){
                  return a.branch == b.branch ? a.hostName < b.hostName : a.branch < b.branch;
              });

    QString lastBranch;
    for (const HostHistStat &hs : sortedStats)
    {
        if (hs.totalEvents == 0) continue;

        if (hs.branch != lastBranch)
        {
            xlsx.addRow({ XlsxWriter::Cell::text_(hs.branch, XlsxWriter::GroupLabel) });
            lastBranch = hs.branch;
        }

        const XlsxWriter::CellStyle downStyle = hs.downEvents > 0
            ? XlsxWriter::StatusDown : XlsxWriter::Normal;

        xlsx.addRow({
            XlsxWriter::Cell::text_(hs.hostName,  XlsxWriter::Bold),
            XlsxWriter::Cell::text_(hs.target),
            XlsxWriter::Cell::text_(hs.branch),
            XlsxWriter::Cell::integer(hs.totalEvents, XlsxWriter::NumberInt),
            XlsxWriter::Cell::integer(hs.downEvents,  downStyle),
            XlsxWriter::Cell::integer(hs.upEvents,    XlsxWriter::NumberInt),
            XlsxWriter::Cell::text_(formatDurationHms(hs.totalDownSec)),
            XlsxWriter::Cell::num(hs.totalDownSec / 3600.0, XlsxWriter::Number2dp),
            XlsxWriter::Cell::text_(hs.firstEvent.isValid()
                ? hs.firstEvent.toString("dd-MM-yyyy HH:mm:ss") : "--"),
            XlsxWriter::Cell::text_(hs.lastEvent.isValid()
                ? hs.lastEvent.toString("dd-MM-yyyy HH:mm:ss") : "--"),
        });

        totalDevices++;
        grandDownEvts += hs.downEvents;
        grandDownSec  += hs.totalDownSec;
    }

    xlsx.addBlankRow();
    xlsx.addRow({
        XlsxWriter::Cell::text_("GRAND TOTAL",                                    XlsxWriter::TotalLabel),
        XlsxWriter::Cell::text_(QString("%1 device(s)").arg(totalDevices),         XlsxWriter::TotalLabel),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::integer(allEvents.size(),   XlsxWriter::TotalNumberInt),
        XlsxWriter::Cell::integer(grandDownEvts,      XlsxWriter::TotalNumberInt),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::text_(formatDurationHms(grandDownSec), XlsxWriter::TotalLabel),
        XlsxWriter::Cell::num(grandDownSec / 3600.0,  XlsxWriter::TotalNumber2dp),
        XlsxWriter::Cell::empty_(),
        XlsxWriter::Cell::empty_(),
    });

    // ---- Save ----------------------------------------------------------------
    QString err;
    if (!xlsx.save(finalPath, &err))
    {
        QMessageBox::critical(this, "Export Failed", "Could not save history log report:\n" + err);
        lblHistExportStatus->setText("Export failed - " + err);
        return;
    }

    lblHistExportStatus->setText(
        QString("History log exported (%1 to %2): %3 events, %4 devices  →  %5")
            .arg(rangeStart.toString("dd-MM-yyyy HH:mm:ss"),
                 rangeEnd.toString("dd-MM-yyyy HH:mm:ss"))
            .arg(allEvents.size()).arg(totalDevices)
            .arg(QFileInfo(finalPath).fileName()));

    const QMessageBox::StandardButton choice = QMessageBox::question(
        this, "History Log Exported",
        "History log report (2 sheets) saved to:\n" + finalPath + "\n\nOpen it now?",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (choice == QMessageBox::Yes)
        QDesktopServices::openUrl(QUrl::fromLocalFile(finalPath));
}
