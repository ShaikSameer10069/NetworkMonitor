#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QMap>
#include <QVector>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QDateTime>
#include "monitortype.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class HeartbeatWidget;
class HistoryWindow;
class ReportsWindow;
class RemoteApiServer;
class RemoteAccessWindow;
class FirebasePublisher;
class QTabWidget;
class QPushButton;

// Table column layout - named so the rest of the code never hardcodes a
// "magic number" for a column index.
enum Column
{
    ColName = 0,
    ColTarget,
    ColType,
    ColStatus,
    ColLastChange,
    ColResponseTime,
    ColUptime,
    ColHeartbeat,
    ColActions,
    ColumnCount
};

// Suggested branch names shown in the Add/Edit dialog's Group dropdown -
// used by the separate History window to organize the left-hand tree.
// Typing any other name there just creates its own branch there too.
static const QString GROUP_LANE = "Lane";
static const QString GROUP_AVC = "AVC";
static const QString GROUP_CAMERAS = "Cameras";
static const QString GROUP_OTHER = "Rooms / Other";

// --- Nested branch paths -------------------------------------------------
// A host's "group" can now be a whole branch path, e.g. "Lane > Lane 1 > ICS",
// so branches can contain sub-branches (created/deleted from the History
// window). '>' is the segment separator - NOT '/', because the default
// "Rooms / Other" group already contains a literal '/' as part of its name,
// so '/' can't safely be reused as the path delimiter.
static const QChar BRANCH_PATH_SEP = QChar('>');

inline QStringList splitBranchPath(const QString &path)
{
    QStringList segments = path.split(BRANCH_PATH_SEP, Qt::SkipEmptyParts);
    for (QString &s : segments)
        s = s.trimmed();
    segments.removeAll(QString());
    return segments;
}

inline QString joinBranchPath(const QStringList &segments)
{
    return segments.join(" > ");
}

// Trims/re-joins a raw path into its canonical display form, e.g.
// " Lane> Lane 1 >ICS " -> "Lane > Lane 1 > ICS".
inline QString normalizeBranchPath(const QString &path)
{
    return joinBranchPath(splitBranchPath(path));
}

// True if candidatePath is exactly ancestorPath, or a branch/host nested
// somewhere underneath it - compared segment-by-segment (so "Lane" is NOT
// treated as an ancestor of "Lane2").
inline bool isPathSelfOrDescendant(const QString &candidatePath, const QString &ancestorPath)
{
    QStringList candidate = splitBranchPath(candidatePath);
    QStringList ancestor = splitBranchPath(ancestorPath);

    if (candidate.size() < ancestor.size())
        return false;

    for (int i = 0; i < ancestor.size(); i++)
        if (candidate[i].compare(ancestor[i], Qt::CaseInsensitive) != 0)
            return false;

    return true;
}

// Per-host record describing what to check and how; persisted to disk.
struct HostEntry
{
    QString name;
    QString target;   // IP / hostname / URL
    MonitorType type;
    QString extra;     // port number (TcpPort) or full URL override (Http)
    QString group;      // branch this host belongs to in the History window
};

// A live status snapshot for one host - handed to the History window so it
// can show current details without duplicating MainWindow's state.
struct HostSnapshot
{
    bool found = false;
    QString name;
    QString target;
    QString type;
    QString status;
    QString lastChange;
    QString responseTime;
    QString uptime;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Used by HistoryWindow to populate its right-hand details panel.
    HostSnapshot getHostSnapshot(const QString &target) const;

    // Used by HistoryWindow to build its left-hand tree (every host, with
    // its group/branch).
    QList<HostEntry> getAllHostEntries() const;

    // --- Branch tree + host mutation, used by HistoryWindow ------------
    // HistoryWindow owns the "Add IP"/"Remove IP"/branch management UI;
    // MainWindow stays the single source of truth for the table and the
    // on-disk files, so HistoryWindow calls these instead of touching
    // ui->tblIPs or ips.txt/branches.txt directly.

    // Every known branch path - explicitly created ones, plus any path a
    // host's group already references, so nothing already saved is ever
    // hidden even if branches.txt doesn't explicitly list it.
    QStringList getAllBranches() const;

    // Creates "parentPath > name" (or just "name" if parentPath is empty).
    // Fails (returns false + *errorOut) on an empty/duplicate name, or a
    // name containing the '>' path separator.
    bool createBranch(const QString &parentPath, const QString &name, QString *errorOut = nullptr);

    // Deletes fullPath and every branch nested under it. Does NOT touch
    // hosts - call removeHostsByTarget() first for anything hostsUnderBranch()
    // reports, same as the History window's "Delete Branch" flow does.
    void deleteBranchPath(const QString &fullPath);

    // fullPath itself plus every branch path nested under it.
    QStringList branchAndDescendantPaths(const QString &fullPath) const;

    // Every host whose group is fullPath or nested under it.
    QList<HostEntry> hostsUnderBranch(const QString &fullPath) const;

    // Adds one host: persists to ips.txt, appends a table row, and makes
    // sure its branch (and every ancestor segment) exists.
    void addHostEntry(const HostEntry &entry);

    // Removes hosts (by target) from ips.txt and the table in one go -
    // caller is expected to have already confirmed with the user.
    void removeHostsByTarget(const QStringList &targets);

    // --- Per-host edit / move / recheck --------------------------------
    // Driven by HistoryWindow's right-click context menu, and reused by the
    // Devices-tab double-click editor so both paths share one implementation.

    // Applies newEntry to the host currently keyed by oldTarget: rewrites its
    // ips.txt line, updates the table row, re-sorts, and refreshes History.
    // Fails (returns false + *errorOut) if oldTarget is gone, name/target is
    // empty, or the new target would collide with a different existing host.
    bool updateHostByTarget(const QString &oldTarget, const HostEntry &newEntry, QString *errorOut = nullptr);

    // Fires a single immediate background check for one host, without
    // disturbing an in-progress monitoring round's result bookkeeping.
    void recheckHost(const QString &target);

    // Fills *out with the host currently keyed by target. Returns false (and
    // leaves *out untouched) if no such host exists.
    bool hostEntryForTarget(const QString &target, HostEntry *out) const;

    QString getIPsFilePath();
    QString getLogFilePath();
    QString getBranchesFilePath();

    // Opens the Firebase settings dialog and re-applies the saved config.
    // Public because the entry point now lives in RemoteAccessWindow (the
    // "Remote Access" tab) rather than a header pill; that window calls this.
    void openFirebaseSettings();

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    Ui::MainWindow *ui;

private:
    void setupTable();
    void setupTrayIcon();

private:
    void loadIPs();

private:
    QStringList branchPaths;
    void loadBranches();
    void saveBranches();
    void ensureBranchExists(const QString &fullPath);

private:
    void saveIP(const HostEntry &entry);
    void appendRowForEntry(const HostEntry &entry);

private slots:
    void on_btnImportIP_clicked();

private slots:
    void on_btnExportIP_clicked();

private:
    QTimer *monitorTimer;

    void startMonitoring();
    void stopMonitoring();
    void checkIPs();

private slots:
    void on_btnStartMonitoring_clicked();

private slots:
    void on_btnStopMonitoring_clicked();

private:
    // Dispatches one background MonitorWorker (QThreadPool) per row instead
    // of ever blocking the GUI thread.
    void monitorHostAsync(const HostEntry &entry);

private slots:
    // Delivered (queued, on the GUI thread) when a background worker
    // finishes. Safe to touch the UI here.
    void onCheckResult(const QString &target, bool isUp, int responseTimeMs);

private:
    QMap<QString, QString> previousStatus;
    QMap<QString, QVector<bool>> checkHistory;   // target -> recent up/down results

    // Last time we actually raised a tray notification for a host. A host that
    // flaps (toggles UP/DOWN nearly every poll) would otherwise fire one toast
    // per poll forever; we throttle to at most one per host per minute. Bounded
    // (one entry per host) and cleaned up alongside previousStatus/checkHistory.
    QMap<QString, QDateTime> lastNotifyTime;

    // Guards against piling up a new round of checks before the previous
    // round has finished (can happen if the refresh interval is very short
    // or hosts are slow to time out).
    bool checkInProgress = false;
    int pendingResults = 0;

    QSystemTrayIcon *trayIcon = nullptr;
    bool allowClose = false;

    HistoryWindow *historyWindow = nullptr;
    ReportsWindow *reportsWindow = nullptr;
    RemoteApiServer *remoteServer = nullptr;
    RemoteAccessWindow *remoteAccessWindow = nullptr;

    // Optional: mirrors each host's current status up to a Firebase Realtime
    // Database (over the REST API, Qt Network only) so it can be viewed
    // remotely. Always constructed; only actually publishes once enabled and
    // configured via firebase.ini. See setupFirebase() and onCheckResult().
    FirebasePublisher *firebase = nullptr;
    void setupFirebase();

    QString getFirebaseConfigPath() const;
    void loadFirebaseConfigAndApply();

    // Firebase is the source of truth for the host list + branch tree; the
    // local ips.txt / branches.txt are just an offline cache. On startup we
    // pull the cloud config into those files (syncConfigFromFirebase) before
    // the normal local load; after any change we push the full config back
    // (publishConfigToFirebase). m_configLoaded guards against the initial
    // load itself triggering a push.
    bool m_configLoaded = false;
    bool syncConfigFromFirebase();   // true if cloud had a config (wrote cache)
    void publishConfigToFirebase();

    QTabWidget *mainTabs = nullptr;
    QWidget *devicesTab = nullptr;
    QPushButton *btnTheme = nullptr;

    // Re-applies the bits of theming that aren't covered by the app-wide
    // stylesheet: the Devices page background, the light/dark toggle glyph,
    // and a repaint of the status-pill column. Called once at startup and
    // again on every ThemeManager::changed().
    void applyChromeTheme();

    void notifyHistoryWindowHostsChanged();

    void writeLog(
        const QString& name,
        const QString& target,
        const QString& oldStatus,
        const QString& newStatus);

    int findRowForTarget(const QString &target) const;
    HostEntry entryFromRow(int row) const;
    void applyEntryToRow(int row, const HostEntry &entry, bool resetStatus);
    double uptimePercentFor(const QString &target) const;

private slots:
    void on_btnAutoRefresh_clicked();

private slots:
    void on_txtSearch_textChanged(const QString &text);

private slots:
    void on_chkShowDownOnly_toggled(bool checked);

private slots:
    void on_cmbRefreshInterval_currentIndexChanged(int index);

private slots:
    void on_btnReload_clicked();

private slots:
    void on_tblIPs_cellDoubleClicked(int row, int column);

private slots:
    void onHeaderClicked(int column);

private:
    int currentSortColumn = -1;
    Qt::SortOrder currentSortOrder = Qt::AscendingOrder;
    void rebuildHeartbeatWidgets();
    void reapplySortIfAny();

private slots:
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);

private:
    void updateEntryInFile(
        const QString& oldTarget,
        const HostEntry &newEntry);

public:
};
#endif // MAINWINDOW_H
