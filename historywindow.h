#ifndef HISTORYWINDOW_H
#define HISTORYWINDOW_H

#include <QWidget>
#include <QTreeWidget>
#include <QTableWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPoint>
#include <QMap>
#include <QStringList>
#include <QIcon>
#include <QDateTime>

class MainWindow;
class QStatusBar;

// One tab's worth of content (embedded in MainWindow's tab bar, alongside
// the Devices tab): left side is a tree of every host nested into its
// branch (Lane/AVC/Cameras/Rooms/... - branches can contain their own
// sub-branches to any depth), right side shows the selected host's live
// details plus its full UP/DOWN history, parsed from the on-disk log file.
// This tab also owns adding/removing hosts and creating/deleting branches
// (moved here from the Devices tab's toolbar), so any host can be added
// straight into whichever branch is selected.
class HistoryWindow : public QWidget
{
    Q_OBJECT

public:
    explicit HistoryWindow(MainWindow *owner, QWidget *parent = nullptr);

    // Called by MainWindow whenever hosts are added/removed/edited/reloaded.
    void refreshTree();

    // Called by MainWindow after every live check result - updates the
    // right-hand panel immediately if the currently selected host matches.
    void updateHostLiveStatus(const QString &target, const QString &status,
                               const QString &lastChange, double uptimePercent,
                               int responseTimeMs);

private slots:
    void onTreeItemClicked(QTreeWidgetItem *item, int column);
    void onSearchTextChanged(const QString &text);
    void onRefreshClicked();
    void onTreeSelectionChanged();
    void onTreeContextMenuRequested(const QPoint &pos);

    // New branch (sub-branch of whatever branch is selected, or top-level
    // if nothing/a host is selected).
    void onAddBranchClicked();

    // Deletes the selected branch and everything nested under it (both
    // sub-branches and hosts), after confirming.
    void onDeleteBranchClicked();

    // Opens the Add/Edit dialog, defaulting its Group to whichever branch
    // is currently selected.
    void onAddIPClicked();

    // Removes every currently-selected host (branches in the selection are
    // ignored - use Delete Branch for those), after confirming.
    void onRemoveIPClicked();

private:
    MainWindow *owner;

    QTreeWidget *tree;
    QLineEdit *searchBox;

    QPushButton *btnAddBranch;
    QPushButton *btnDeleteBranch;
    QPushButton *btnAddIP;
    QPushButton *btnRemoveIP;

    QLabel *lblDeviceIcon;
    QLabel *lblDeviceName;
    QLabel *lblDeviceSub;
    QLabel *lblStatusBadge;

    QLabel *lblStatusValue;
    QLabel *lblUptimeValue;
    QLabel *lblDownEventsValue;
    QLabel *lblLastChangeValue;

    QWidget *timelineBar;

    QTableWidget *tblEvents;

    QLabel *lblIpValue;
    QLabel *lblNameValue;
    QLabel *lblTypeValue;
    QLabel *lblGroupValue;

    QLabel *lblFooterCounts;
    QLabel *lblEmptyState;
    QWidget *detailsPanel;
    QStatusBar *statusBarWidget;

    QString currentTarget;

    // The status the event table / timeline were last built for (for
    // currentTarget). updateHostLiveStatus() re-parses the log only when the
    // live status differs from this, so steady "no change" polls stay cheap
    // no matter how large the log has grown.
    QString detailStatus;

    // Wall-clock start of the currently-selected host's trailing "ongoing"
    // timeline segment (the time of its last logged transition). While the
    // status holds steady the full log re-parse is skipped, but the ongoing
    // segment should still grow with real elapsed time - each poll we cheaply
    // re-length just that segment from this anchor. Invalid => nothing live to
    // tick (no host selected, or a host with no logged transitions yet).
    QDateTime ongoingSince;

    void buildUi();
    void applyTheme();
    void loadHostDetails(const QString &target);
    void populateEventHistory(const QString &target);
    QString formatDuration(qint64 seconds) const;
    void updateFooterCounts();

    // Sets the header status pill's text + colours from the current palette
    // (Online/Offline/Unknown). Called from loadHostDetails / live updates,
    // and re-run on theme flips so the pill re-tints.
    void setStatusBadge(const QString &status);

    // --- Per-host context-menu actions (right-click a host in the tree) --
    // Open the Add/Edit dialog prefilled with this host, then apply the
    // changes through MainWindow::updateHostByTarget().
    void editHostByTarget(const QString &target);

    // Change just this host's branch/group to branchPath (via
    // updateHostByTarget), leaving everything else untouched.
    void moveHostToBranch(const QString &target, const QString &branchPath);

    // Confirm, then remove this single host (context menu's "Delete IP").
    void deleteHostByTarget(const QString &target);

    // --- Branch tree helpers -------------------------------------------
    // Finds (creating if needed, along with any missing ancestor branch
    // nodes) the tree item for fullPath, recording it in pathToItem so
    // later lookups for the same path - or one of its ancestors - are O(1).
    QTreeWidgetItem* ensureBranchTreeItem(QMap<QString, QTreeWidgetItem*> &pathToItem, const QString &fullPath);

    // Locates the (already-built) tree item for a branch path, searching
    // the whole tree. Returns nullptr if that branch isn't in the tree
    // right now.
    QTreeWidgetItem* findBranchItem(const QString &fullPath) const;
    QTreeWidgetItem* findBranchItemRecursive(QTreeWidgetItem *node, const QString &normalizedTarget) const;

    // Every currently tree-selected host's target (branches in the
    // selection are skipped).
    QStringList selectedHostTargets() const;

    // Recursively shows/hides nodes for the search box, propagating a
    // branch-name match down to its whole subtree. Returns whether "node"
    // ended up visible (so a parent branch knows whether to show itself).
    bool applySearchFilter(QTreeWidgetItem *node, const QString &text, bool forceShow);

    // Recursively finds the host item for "target" anywhere in the tree
    // and updates its status-dot icon.
    void updateHostIconRecursive(QTreeWidgetItem *node, const QString &target, const QIcon &icon);

    // Resets the right-hand panel to its initial "nothing selected" state -
    // used when the host currently being viewed gets removed (directly, or
    // because its branch was deleted).
    void showEmptyState();
};

#endif // HISTORYWINDOW_H
