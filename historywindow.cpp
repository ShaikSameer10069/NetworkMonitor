#include "historywindow.h"
#include "mainwindow.h"
#include "addipdialog.h"
#include "theme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QFrame>
#include <QHeaderView>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QPainter>
#include <QPixmap>
#include <QIcon>
#include <QBrush>
#include <QFont>
#include <QMap>
#include <QVector>
#include <QPair>
#include <QStatusBar>
#include <QMessageBox>
#include <QInputDialog>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QClipboard>
#include <QApplication>
#include <algorithm>

// Tree item "node type" tag (Qt::UserRole+1) distinguishes a branch header
// from a host leaf, now that branches can nest arbitrarily deep - can't
// just check "item->parent() == nullptr" any more like the old flat-group
// version did (a sub-branch has a non-null parent but still isn't a host).
// Qt::UserRole itself keeps meaning "host target string", host items only,
// exactly as before. RoleBranchPath (branch items only) holds the node's
// full "A > B > C" path.
static const int RoleNodeType = Qt::UserRole + 1;
static const int RoleBranchPath = Qt::UserRole + 2;
static const QString NodeTypeHost = "host";
static const QString NodeTypeBranch = "branch";

// ---------------------------------------------------------------------
// Small custom-painted widget: a proportional bar of the selected host's
// entire recorded history (green = up, red = down), segment width scaled
// by how long each state actually lasted. Not tied to a specific calendar
// day (we don't bucket events by day), so it's labelled "full history"
// rather than "today".
// ---------------------------------------------------------------------
class TimelineBarWidget : public QWidget
{
public:
    struct Segment { bool isUp; qint64 seconds; };

    explicit TimelineBarWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(38);

        // Hand-painted, so the app-wide stylesheet can't recolour it - repaint
        // ourselves whenever the palette flips.
        connect(ThemeManager::instance(), &ThemeManager::changed,
                this, [this] { update(); });
    }

    void setSegments(const QVector<Segment> &segs)
    {
        segments = segs;
        update();
    }

    // Cheap live update of just the trailing "ongoing" segment's length,
    // reusing the segments from the last setSegments() call. Lets the bar keep
    // growing between status transitions without the caller re-parsing the log.
    void tickOngoing(qint64 seconds)
    {
        if (segments.isEmpty())
            return;
        segments.last().seconds = qMax<qint64>(1, seconds);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        qint64 total = 0;
        for (const auto &s : segments)
            total += qMax<qint64>(1, s.seconds);

        if (total <= 0)
        {
            p.setPen(theme().textMuted);
            p.drawText(rect(), Qt::AlignCenter, "No history yet - start monitoring to build one");
            return;
        }

        double x = 2;
        double w = width() - 4;

        for (const auto &s : segments)
        {
            double segW = (qMax<qint64>(1, s.seconds) / double(total)) * w;
            QColor c = s.isUp ? theme().up : theme().down;

            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawRoundedRect(QRectF(x, 4, qMax(2.0, segW - 1.5), height() - 8), 3, 3);

            x += segW;
        }
    }

private:
    QVector<Segment> segments;
};

// ---------------------------------------------------------------------

static QIcon statusDotIcon(const QString &status)
{
    const Palette &pal = theme();

    // This is on the hot path: updateHostLiveStatus() asks for a dot for every
    // host on every poll. Painting a fresh QPixmap each time is pure waste, so
    // cache the three dots. The cache is keyed on the palette's dot colours as
    // well, so a light/dark flip (which changes up/down/textMuted) rebuilds them
    // instead of handing back stale-coloured icons.
    static QMap<QString, QIcon> cache;
    static QString paletteSig;

    const QString sig = pal.up.name() + pal.down.name() + pal.textMuted.name();
    if (sig != paletteSig)
    {
        cache.clear();
        paletteSig = sig;
    }

    auto it = cache.constFind(status);
    if (it != cache.constEnd())
        return it.value();

    QColor color = pal.textMuted; // unknown/gray
    if (status == "UP")
        color = pal.up;
    else if (status == "DOWN")
        color = pal.down;

    QPixmap pixmap(14, 14);
    pixmap.fill(Qt::transparent);

    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(2, 2, 10, 10);

    QIcon icon(pixmap);
    cache.insert(status, icon);
    return icon;
}

HistoryWindow::HistoryWindow(MainWindow *owner, QWidget *parent)
    : QWidget(parent)
    , owner(owner)
{
    setMinimumSize(1000, 640);

    buildUi();
    applyTheme();
    refreshTree();

    // Re-theme on light/dark flips. applyTheme() rebuilds this widget's
    // stylesheet from the new palette; refreshTree() rebuilds the status-dot
    // icons and re-loads the selected host's details (which re-tints the
    // status badge and event-history colours) via its preserved selection.
    connect(ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        applyTheme();
        refreshTree();
    });
}

void HistoryWindow::buildUi()
{
    QVBoxLayout *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    QWidget *central = new QWidget(this);
    QHBoxLayout *rootLayout = new QHBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // ===== LEFT: navigation tree =====
    QWidget *leftPanel = new QWidget(central);
    leftPanel->setObjectName("leftPanel");
    leftPanel->setFixedWidth(340);

    QVBoxLayout *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(16, 16, 16, 16);
    leftLayout->setSpacing(10);

    QLabel *navLabel = new QLabel("Navigation", leftPanel);
    navLabel->setObjectName("navHeader");

    // Add Branch / Delete Branch / Add IP / Remove IP - moved here from the
    // main window's toolbar so any of these can act directly on whichever
    // branch or host is currently selected in the tree below.
    QGridLayout *actionsGrid = new QGridLayout();
    actionsGrid->setSpacing(6);

    btnAddBranch = new QPushButton("+ Branch", leftPanel);
    btnAddBranch->setObjectName("actionBtn");
    btnAddBranch->setToolTip("Add a new branch (inside the selected branch, or top-level if none is selected)");

    btnDeleteBranch = new QPushButton("Delete Branch", leftPanel);
    btnDeleteBranch->setObjectName("actionBtnDanger");
    btnDeleteBranch->setToolTip("Delete the selected branch, its sub-branches, and every host inside it");

    btnAddIP = new QPushButton("+ Add IP", leftPanel);
    btnAddIP->setObjectName("actionBtn");
    btnAddIP->setToolTip("Add a new host (into the selected branch, if any)");

    btnRemoveIP = new QPushButton("Remove IP", leftPanel);
    btnRemoveIP->setObjectName("actionBtnDanger");
    btnRemoveIP->setToolTip("Remove the selected host(s)");

    actionsGrid->addWidget(btnAddBranch, 0, 0);
    actionsGrid->addWidget(btnDeleteBranch, 0, 1);
    actionsGrid->addWidget(btnAddIP, 1, 0);
    actionsGrid->addWidget(btnRemoveIP, 1, 1);

    connect(btnAddBranch, &QPushButton::clicked, this, &HistoryWindow::onAddBranchClicked);
    connect(btnDeleteBranch, &QPushButton::clicked, this, &HistoryWindow::onDeleteBranchClicked);
    connect(btnAddIP, &QPushButton::clicked, this, &HistoryWindow::onAddIPClicked);
    connect(btnRemoveIP, &QPushButton::clicked, this, &HistoryWindow::onRemoveIPClicked);

    searchBox = new QLineEdit(leftPanel);
    searchBox->setPlaceholderText("Search IP or Name...");
    connect(searchBox, &QLineEdit::textChanged, this, &HistoryWindow::onSearchTextChanged);

    tree = new QTreeWidget(leftPanel);
    tree->setHeaderHidden(true);
    tree->setColumnCount(1);
    tree->setAnimated(true);
    tree->setIndentation(16);
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree, &QTreeWidget::itemClicked, this, &HistoryWindow::onTreeItemClicked);
    connect(tree, &QTreeWidget::itemSelectionChanged, this, &HistoryWindow::onTreeSelectionChanged);
    connect(tree, &QTreeWidget::customContextMenuRequested, this, &HistoryWindow::onTreeContextMenuRequested);

    QFrame *legend = new QFrame(leftPanel);
    QHBoxLayout *legendLayout = new QHBoxLayout(legend);
    legendLayout->setContentsMargins(4, 4, 4, 4);
    QLabel *legUp = new QLabel("\u25CF Up", legend);
    legUp->setObjectName("legendUp");
    QLabel *legDown = new QLabel("\u25CF Down", legend);
    legDown->setObjectName("legendDown");
    QLabel *legUnknown = new QLabel("\u25CF Unknown", legend);
    legUnknown->setObjectName("legendUnknown");
    legendLayout->addWidget(legUp);
    legendLayout->addWidget(legDown);
    legendLayout->addWidget(legUnknown);
    legendLayout->addStretch();

    leftLayout->addWidget(navLabel);
    leftLayout->addLayout(actionsGrid);
    leftLayout->addWidget(searchBox);
    leftLayout->addWidget(tree, 1);
    leftLayout->addWidget(legend);

    // ===== RIGHT: details + history (scrollable) =====
    QScrollArea *scroll = new QScrollArea(central);
    scroll->setWidgetResizable(true);
    scroll->setObjectName("rightScroll");
    scroll->setFrameShape(QFrame::NoFrame);

    detailsPanel = new QWidget(scroll);
    QVBoxLayout *rightLayout = new QVBoxLayout(detailsPanel);
    rightLayout->setContentsMargins(24, 20, 24, 20);
    rightLayout->setSpacing(16);

    // -- header row --
    QFrame *headerRow = new QFrame(detailsPanel);
    QHBoxLayout *headerLayout = new QHBoxLayout(headerRow);
    headerLayout->setContentsMargins(0, 0, 0, 0);

    lblDeviceIcon = new QLabel(headerRow);
    lblDeviceIcon->setObjectName("deviceIcon");
    lblDeviceIcon->setFixedSize(56, 56);
    lblDeviceIcon->setAlignment(Qt::AlignCenter);
    lblDeviceIcon->setText("\U0001F4F7");

    QVBoxLayout *nameCol = new QVBoxLayout();
    lblDeviceName = new QLabel("Select a host from the tree", headerRow);
    lblDeviceName->setObjectName("deviceName");
    lblDeviceSub = new QLabel("", headerRow);
    lblDeviceSub->setObjectName("deviceSub");
    lblStatusBadge = new QLabel("", headerRow);
    lblStatusBadge->setObjectName("statusBadge");
    lblStatusBadge->setFixedHeight(22);
    nameCol->addWidget(lblDeviceName);
    nameCol->addWidget(lblDeviceSub);
    nameCol->addWidget(lblStatusBadge, 0, Qt::AlignLeft);

    QPushButton *btnRefresh = new QPushButton("\u21BB  Refresh", headerRow);
    btnRefresh->setObjectName("refreshBtn");
    connect(btnRefresh, &QPushButton::clicked, this, &HistoryWindow::onRefreshClicked);

    headerLayout->addWidget(lblDeviceIcon);
    headerLayout->addSpacing(12);
    headerLayout->addLayout(nameCol);
    headerLayout->addStretch();
    headerLayout->addWidget(btnRefresh);

    // -- stat cards --
    QFrame *cardsRow = new QFrame(detailsPanel);
    QHBoxLayout *cardsLayout = new QHBoxLayout(cardsRow);
    cardsLayout->setContentsMargins(0, 0, 0, 0);
    cardsLayout->setSpacing(12);

    auto makeCard = [&](const QString &title, QLabel *&valueLabelOut, const QString &accent) -> QFrame*
    {
        QFrame *card = new QFrame(cardsRow);
        card->setObjectName("statCard");
        card->setProperty("accent", accent);
        QVBoxLayout *cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        QLabel *titleLbl = new QLabel(title, card);
        titleLbl->setObjectName("statTitle");
        valueLabelOut = new QLabel("--", card);
        valueLabelOut->setObjectName("statValue");
        cl->addWidget(titleLbl);
        cl->addWidget(valueLabelOut);
        return card;
    };

    cardsLayout->addWidget(makeCard("Current Status", lblStatusValue, "green"));
    cardsLayout->addWidget(makeCard("Uptime % (recent)", lblUptimeValue, "blue"));
    cardsLayout->addWidget(makeCard("Down Events (total)", lblDownEventsValue, "red"));
    cardsLayout->addWidget(makeCard("Last Status Change", lblLastChangeValue, "amber"));

    // -- timeline --
    QLabel *timelineTitle = new QLabel("Status Timeline (full history)", detailsPanel);
    timelineTitle->setObjectName("sectionTitle");
    timelineBar = new TimelineBarWidget(detailsPanel);

    // -- event history table --
    QLabel *eventsTitle = new QLabel("Event History", detailsPanel);
    eventsTitle->setObjectName("sectionTitle");

    tblEvents = new QTableWidget(detailsPanel);
    tblEvents->setColumnCount(5);
    tblEvents->setHorizontalHeaderLabels({"#", "Status", "From", "To", "Duration"});
    tblEvents->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    tblEvents->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    tblEvents->setColumnWidth(0, 40);
    tblEvents->setColumnWidth(1, 90);
    tblEvents->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    tblEvents->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    tblEvents->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    tblEvents->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tblEvents->setSelectionMode(QAbstractItemView::NoSelection);
    tblEvents->verticalHeader()->setVisible(false);
    tblEvents->setMinimumHeight(220);

    // -- IP details --
    QLabel *detailsTitle = new QLabel("IP Details", detailsPanel);
    detailsTitle->setObjectName("sectionTitle");

    QFrame *detailsCard = new QFrame(detailsPanel);
    detailsCard->setObjectName("detailsCard");
    QGridLayout *dgrid = new QGridLayout(detailsCard);
    dgrid->setContentsMargins(16, 14, 16, 14);
    dgrid->setHorizontalSpacing(16);
    dgrid->setVerticalSpacing(8);

    auto addDetailRow = [&](int row, const QString &label, QLabel *&valueOut)
    {
        QLabel *l = new QLabel(label, detailsCard);
        l->setObjectName("detailLabel");
        valueOut = new QLabel("--", detailsCard);
        valueOut->setObjectName("detailValue");
        dgrid->addWidget(l, row, 0);
        dgrid->addWidget(valueOut, row, 1);
    };

    addDetailRow(0, "IP Address", lblIpValue);
    addDetailRow(1, "Device Name", lblNameValue);
    addDetailRow(2, "Type", lblTypeValue);
    addDetailRow(3, "Group", lblGroupValue);

    lblEmptyState = new QLabel(
        "Pick a host on the left to see its live status and full up/down history.",
        detailsPanel);
    lblEmptyState->setObjectName("emptyState");
    lblEmptyState->setAlignment(Qt::AlignCenter);

    rightLayout->addWidget(headerRow);
    rightLayout->addWidget(cardsRow);
    rightLayout->addWidget(timelineTitle);
    rightLayout->addWidget(timelineBar);
    rightLayout->addWidget(eventsTitle);
    rightLayout->addWidget(tblEvents);
    rightLayout->addWidget(detailsTitle);
    rightLayout->addWidget(detailsCard);
    rightLayout->addWidget(lblEmptyState);
    rightLayout->addStretch();

    scroll->setWidget(detailsPanel);

    rootLayout->addWidget(leftPanel);
    rootLayout->addWidget(scroll, 1);

    outerLayout->addWidget(central, 1);

    // ===== bottom footer bar =====
    statusBarWidget = new QStatusBar(this);

    QFrame *footer = new QFrame(statusBarWidget);
    footer->setObjectName("footerBar");
    footer->setFixedHeight(34);
    QHBoxLayout *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(14, 0, 14, 0);
    lblFooterCounts = new QLabel("Total Devices: 0", footer);
    lblFooterCounts->setObjectName("footerLabel");
    footerLayout->addWidget(lblFooterCounts);
    footerLayout->addStretch();

    statusBarWidget->addPermanentWidget(footer, 1);
    statusBarWidget->setSizeGripEnabled(false);
    outerLayout->addWidget(statusBarWidget);

    // Start with only the header/empty-state useful; hide the data widgets
    // until a host is actually selected.
    tblEvents->setVisible(false);
    timelineTitle->setVisible(false);
    timelineBar->setVisible(false);
    eventsTitle->setVisible(false);
    detailsTitle->setVisible(false);
    detailsCard->setVisible(false);
    cardsRow->setVisible(false);
}

void HistoryWindow::applyTheme()
{
    const Palette &p = theme();

    // Same object-name rules as before, but every colour now comes from the
    // active palette so this tab flips with the rest of the app. Tokens are
    // written %name% (trailing '%' included) so e.g. %text% never matches the
    // start of %textMuted% during replacement - same trick theme.cpp uses.
    QString qss = QStringLiteral(R"(
        QWidget#leftPanel, QScrollArea#rightScroll, QWidget {
            background-color: %surface%;
            color: %text%;
            font-family: "Segoe UI", sans-serif;
        }
        QWidget#leftPanel {
            background-color: %card%;
            border-right: 1px solid %border%;
        }
        QLabel#navHeader {
            font-size: 15pt;
            font-weight: bold;
            color: %text%;
        }
        QLineEdit {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 6px;
            padding: 7px 10px;
            color: %text%;
        }
        QLineEdit:focus {
            border: 1px solid %accent%;
        }
        QPushButton#actionBtn, QPushButton#actionBtnDanger {
            border-radius: 6px;
            padding: 7px 4px;
            font-weight: 500;
            font-size: 9pt;
        }
        QPushButton#actionBtn {
            background-color: %accentSoft%;
            border: 1px solid %border%;
            color: %text%;
        }
        QPushButton#actionBtn:hover {
            background-color: %cardHover%;
            border-color: %accent%;
        }
        QPushButton#actionBtnDanger {
            background-color: %downSoft%;
            border: 1px solid %down%;
            color: %down%;
        }
        QPushButton#actionBtnDanger:hover {
            border-color: %down%;
        }
        QPushButton#actionBtn:disabled, QPushButton#actionBtnDanger:disabled {
            background-color: %surfaceAlt%;
            border-color: %border%;
            color: %textMuted%;
        }
        QTreeWidget {
            background-color: transparent;
            border: none;
            color: %text%;
            font-size: 10pt;
        }
        QTreeWidget::item {
            padding: 5px 2px;
        }
        QTreeWidget::item:selected {
            background-color: %accentSoft%;
            border-radius: 4px;
            color: %text%;
        }
        QTreeWidget::item:hover {
            background-color: %cardHover%;
            border-radius: 4px;
        }
        QLabel#legendUp { color: %up%; }
        QLabel#legendDown { color: %down%; }
        QLabel#legendUnknown { color: %textMuted%; }
        QLabel#deviceIcon {
            background-color: %accentSoft%;
            border-radius: 28px;
            font-size: 20pt;
        }
        QLabel#deviceName {
            font-size: 16pt;
            font-weight: bold;
            color: %text%;
        }
        QLabel#deviceSub {
            color: %textMuted%;
            font-size: 10pt;
        }
        QPushButton#refreshBtn {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 6px;
            padding: 8px 16px;
            color: %text%;
        }
        QPushButton#refreshBtn:hover {
            background-color: %cardHover%;
            border-color: %accent%;
        }
        QFrame#statCard {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 10px;
        }
        QLabel#statTitle {
            color: %textMuted%;
            font-size: 9pt;
        }
        QLabel#statValue {
            color: %text%;
            font-size: 15pt;
            font-weight: bold;
        }
        QLabel#sectionTitle {
            color: %text%;
            font-size: 12pt;
            font-weight: bold;
            margin-top: 6px;
        }
        QTableWidget {
            background-color: %card%;
            alternate-background-color: %surfaceAlt%;
            border: 1px solid %border%;
            border-radius: 8px;
            gridline-color: %border%;
            color: %text%;
        }
        QHeaderView::section {
            background-color: %surfaceAlt%;
            color: %textMuted%;
            padding: 6px;
            border: none;
            border-bottom: 1px solid %border%;
            font-weight: bold;
        }
        QFrame#detailsCard {
            background-color: %card%;
            border: 1px solid %border%;
            border-radius: 10px;
        }
        QLabel#detailLabel {
            color: %textMuted%;
        }
        QLabel#detailValue {
            color: %text%;
            font-weight: 500;
        }
        QLabel#emptyState {
            color: %textMuted%;
            font-size: 11pt;
            padding: 40px;
        }
        QFrame#footerBar {
            background-color: %card%;
        }
        QLabel#footerLabel {
            color: %textMuted%;
        }
        QScrollBar:vertical {
            background: %surface%;
            width: 10px;
        }
        QScrollBar::handle:vertical {
            background: %borderStrong%;
            border-radius: 5px;
            min-height: 24px;
        }
        QScrollBar::handle:vertical:hover {
            background: %accent%;
        }
        QMenu {
            background-color: %menuBg%;
            border: 1px solid %menuBorder%;
            border-radius: 10px;
            padding: 6px;
            color: %text%;
        }
        QMenu::item {
            padding: 8px 28px 8px 14px;
            border-radius: 7px;
            color: %text%;
        }
        QMenu::item:selected { background-color: %menuHover%; }
        QMenu::item:disabled { color: %textMuted%; }
        QMenu::separator {
            height: 1px;
            background: %menuBorder%;
            margin: 6px 8px;
        }
    )");

    const QVector<QPair<QString, QColor>> tokens = {
        { "%surfaceAlt%",   p.surfaceAlt },
        { "%surface%",      p.surface },
        { "%cardHover%",    p.cardHover },
        { "%card%",         p.card },
        { "%borderStrong%", p.borderStrong },
        { "%border%",       p.border },
        { "%textMuted%",    p.textMuted },
        { "%text%",         p.text },
        { "%accentSoft%",   p.accentSoft },
        { "%accent%",       p.accent },
        { "%downSoft%",     p.downSoft },
        { "%down%",         p.down },
        { "%up%",           p.up },
        { "%menuBg%",       p.menuBg },
        { "%menuBorder%",   p.menuBorder },
        { "%menuHover%",    p.menuHover },
    };

    for (const auto &t : tokens)
        qss.replace(t.first, t.second.name(QColor::HexRgb));

    setStyleSheet(qss);
}

void HistoryWindow::refreshTree()
{
    QString previouslySelectedHost = currentTarget;

    QString previouslySelectedBranch;
    if (QTreeWidgetItem *cur = tree->currentItem())
        if (cur->data(0, RoleNodeType).toString() == NodeTypeBranch)
            previouslySelectedBranch = cur->data(0, RoleBranchPath).toString();

    tree->clear();

    QMap<QString, QTreeWidgetItem*> pathToItem;

    // Branches first, so an empty branch (no hosts yet) still shows up.
    for (const QString &branchPath : owner->getAllBranches())
        ensureBranchTreeItem(pathToItem, branchPath);

    QList<HostEntry> entries = owner->getAllHostEntries();
    int upCount = 0, downCount = 0, unknownCount = 0;

    for (const HostEntry &entry : entries)
    {
        QString groupPath = entry.group.trimmed().isEmpty() ? GROUP_OTHER : entry.group;
        QTreeWidgetItem *branchItem = ensureBranchTreeItem(pathToItem, groupPath);

        HostSnapshot snap = owner->getHostSnapshot(entry.target);
        QString status = snap.found ? snap.status : "Unknown";

        if (status == "UP") upCount++;
        else if (status == "DOWN") downCount++;
        else unknownCount++;

        QTreeWidgetItem *hostItem = new QTreeWidgetItem(branchItem);
        hostItem->setText(0, entry.name + " - " + entry.target);
        hostItem->setIcon(0, statusDotIcon(status));
        hostItem->setData(0, Qt::UserRole, entry.target);
        hostItem->setData(0, RoleNodeType, NodeTypeHost);
    }

    lblFooterCounts->setText(
        QString("Total Devices: %1     Up: %2     Down: %3     Unknown: %4")
            .arg(entries.size()).arg(upCount).arg(downCount).arg(unknownCount));

    // Re-select whatever was selected before, if it still exists.
    if (!previouslySelectedHost.isEmpty())
        loadHostDetails(previouslySelectedHost);
    else if (!previouslySelectedBranch.isEmpty())
    {
        if (QTreeWidgetItem *item = findBranchItem(previouslySelectedBranch))
            tree->setCurrentItem(item);
    }

    // Re-apply any active search filter, since clear()+rebuild above just
    // showed everything again.
    if (!searchBox->text().isEmpty())
        onSearchTextChanged(searchBox->text());

    onTreeSelectionChanged();
}

QTreeWidgetItem* HistoryWindow::ensureBranchTreeItem(QMap<QString, QTreeWidgetItem*> &pathToItem, const QString &fullPath)
{
    QString normalized = normalizeBranchPath(fullPath);
    if (normalized.isEmpty())
        normalized = GROUP_OTHER;

    if (pathToItem.contains(normalized))
        return pathToItem.value(normalized);

    QStringList segments = splitBranchPath(normalized);
    QString running;
    QTreeWidgetItem *parentItem = nullptr;
    QTreeWidgetItem *lastItem = nullptr;

    for (const QString &seg : segments)
    {
        running = running.isEmpty() ? seg : (running + " > " + seg);

        QTreeWidgetItem *item = pathToItem.value(running, nullptr);
        if (!item)
        {
            item = parentItem ? new QTreeWidgetItem(parentItem) : new QTreeWidgetItem(tree);
            item->setText(0, seg);
            item->setData(0, RoleNodeType, NodeTypeBranch);
            item->setData(0, RoleBranchPath, running);

            QFont f = item->font(0);
            f.setBold(true);
            item->setFont(0, f);
            item->setExpanded(true);

            pathToItem[running] = item;
        }

        parentItem = item;
        lastItem = item;
    }

    return lastItem;
}

QTreeWidgetItem* HistoryWindow::findBranchItem(const QString &fullPath) const
{
    QString target = normalizeBranchPath(fullPath);

    for (int i = 0; i < tree->topLevelItemCount(); i++)
    {
        QTreeWidgetItem *found = findBranchItemRecursive(tree->topLevelItem(i), target);
        if (found)
            return found;
    }

    return nullptr;
}

QTreeWidgetItem* HistoryWindow::findBranchItemRecursive(QTreeWidgetItem *node, const QString &normalizedTarget) const
{
    if (node->data(0, RoleNodeType).toString() == NodeTypeBranch &&
        node->data(0, RoleBranchPath).toString().compare(normalizedTarget, Qt::CaseInsensitive) == 0)
        return node;

    for (int i = 0; i < node->childCount(); i++)
    {
        QTreeWidgetItem *found = findBranchItemRecursive(node->child(i), normalizedTarget);
        if (found)
            return found;
    }

    return nullptr;
}

void HistoryWindow::onSearchTextChanged(const QString &text)
{
    for (int i = 0; i < tree->topLevelItemCount(); i++)
        applySearchFilter(tree->topLevelItem(i), text, false);
}

bool HistoryWindow::applySearchFilter(QTreeWidgetItem *node, const QString &text, bool forceShow)
{
    bool isHost = node->data(0, RoleNodeType).toString() == NodeTypeHost;

    if (isHost)
    {
        bool match = forceShow || text.isEmpty() || node->text(0).contains(text, Qt::CaseInsensitive);
        node->setHidden(!match);
        return match;
    }

    // Branch node: visible if its own name matches (which also reveals its
    // whole subtree, so e.g. typing "Lane" shows every host under Lane
    // regardless of the host's own name), or if any descendant matches.
    bool selfMatch = !text.isEmpty() && node->text(0).contains(text, Qt::CaseInsensitive);
    bool childForce = forceShow || selfMatch;

    bool anyChildVisible = false;
    for (int i = 0; i < node->childCount(); i++)
        if (applySearchFilter(node->child(i), text, childForce))
            anyChildVisible = true;

    bool visible = forceShow || text.isEmpty() || selfMatch || anyChildVisible;
    node->setHidden(!visible);
    return visible;
}

void HistoryWindow::onTreeItemClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);

    if (!item || item->data(0, RoleNodeType).toString() != NodeTypeHost)
        return; // branch node - nothing to load, just expands/collapses

    QString target = item->data(0, Qt::UserRole).toString();
    loadHostDetails(target);
}

void HistoryWindow::onRefreshClicked()
{
    refreshTree();
    if (!currentTarget.isEmpty())
        loadHostDetails(currentTarget);
}

void HistoryWindow::loadHostDetails(const QString &target)
{
    HostSnapshot snap = owner->getHostSnapshot(target);

    if (!snap.found)
        return;

    currentTarget = target;
    lblEmptyState->setVisible(false);

    lblDeviceName->setText(snap.name + "  -  " + snap.target);
    lblDeviceSub->setText(snap.type);

    setStatusBadge(snap.status);

    lblStatusValue->setText(snap.status);
    lblUptimeValue->setText(snap.uptime);
    lblLastChangeValue->setText(snap.lastChange);

    lblIpValue->setText(snap.target);
    lblNameValue->setText(snap.name);
    lblTypeValue->setText(snap.type);

    HostEntry match;
    for (const HostEntry &e : owner->getAllHostEntries())
        if (e.target == target) { match = e; break; }
    lblGroupValue->setText(match.group.isEmpty() ? "Rooms / Other" : match.group);

    // Remember the status the event table was just built for, so live polls
    // that don't change the status can skip re-parsing the whole log (see
    // updateHostLiveStatus).
    detailStatus = snap.status;
    populateEventHistory(target);

    // Reveal the data sections now that something is selected.
    tblEvents->setVisible(true);
    timelineBar->setVisible(true);
    for (QObject *child : detailsPanel->children())
    {
        QLabel *lbl = qobject_cast<QLabel*>(child);
        if (lbl && lbl->objectName() == "sectionTitle")
            lbl->setVisible(true);
    }
    detailsPanel->findChild<QFrame*>("detailsCard")->setVisible(true);
    detailsPanel->layout()->itemAt(1)->widget()->setVisible(true); // cards row
}

void HistoryWindow::updateHostLiveStatus(const QString &target, const QString &status,
                                          const QString &lastChange, double uptimePercent,
                                          int responseTimeMs)
{
    Q_UNUSED(responseTimeMs);

    // Keep the tree's status dot fresh for every host, live.
    QIcon icon = statusDotIcon(status);
    for (int i = 0; i < tree->topLevelItemCount(); i++)
        updateHostIconRecursive(tree->topLevelItem(i), target, icon);

    if (target != currentTarget)
        return;

    lblStatusValue->setText(status);
    lblLastChangeValue->setText(lastChange);

    if (uptimePercent >= 0)
        lblUptimeValue->setText(QString::number(uptimePercent, 'f', 1) + "%");

    setStatusBadge(status);

    // The event table + timeline only change when the status actually
    // TRANSITIONS (which is also the only time a new log line is written).
    // Re-parsing the entire append-only log on every identical poll is what
    // makes the app grind to a halt - and eventually drag the whole machine
    // down - after it's been left monitoring for hours. So only rebuild on a
    // real change; the lightweight labels above still update every poll.
    if (status != detailStatus)
    {
        detailStatus = status;
        populateEventHistory(target);
    }
    else if (ongoingSince.isValid())
    {
        // Same status as last rebuild, so the log is unchanged and we skip the
        // expensive re-parse. But the trailing "ongoing" segment still needs to
        // reflect real elapsed time, so cheaply re-length just that segment from
        // its anchor - O(1), no file I/O.
        static_cast<TimelineBarWidget*>(timelineBar)
            ->tickOngoing(ongoingSince.secsTo(QDateTime::currentDateTime()));
    }
}

QString HistoryWindow::formatDuration(qint64 seconds) const
{
    if (seconds < 0) seconds = 0;
    qint64 h = seconds / 3600;
    qint64 m = (seconds % 3600) / 60;
    qint64 s = seconds % 60;
    return QString("%1h %2m %3s")
        .arg(h, 2, 10, QChar('0'))
        .arg(m, 2, 10, QChar('0'))
        .arg(s, 2, 10, QChar('0'));
}

void HistoryWindow::populateEventHistory(const QString &target)
{
    tblEvents->setRowCount(0);

    QFile file(owner->getLogFilePath());

    struct Transition { QDateTime time; QString oldStatus; QString newStatus; };
    QVector<Transition> transitions;

    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);

        while (!in.atEnd())
        {
            QString line = in.readLine();
            // Format: "dd-MM-yyyy hh:mm:ss | name | target | oldStatus -> newStatus"
            QStringList parts = line.split(" | ");
            if (parts.size() < 4)
                continue;

            QString lineTarget = parts[2].trimmed();
            if (lineTarget != target)
                continue;

            QDateTime t = QDateTime::fromString(parts[0].trimmed(), "dd-MM-yyyy hh:mm:ss");
            QStringList statusParts = parts[3].split("->");
            if (statusParts.size() < 2 || !t.isValid())
                continue;

            Transition tr;
            tr.time = t;
            tr.oldStatus = statusParts[0].trimmed();
            tr.newStatus = statusParts[1].trimmed();
            transitions.append(tr);
        }
        file.close();
    }

    std::sort(transitions.begin(), transitions.end(),
              [](const Transition &a, const Transition &b) { return a.time < b.time; });

    HostSnapshot liveSnap = owner->getHostSnapshot(target);

    QVector<TimelineBarWidget::Segment> segments;
    QVector<QStringList> rows; // Status, From, To, Duration

    qint64 totalDownSeconds = 0;
    int downEventCount = 0;

    // Reset the live anchor; only the has-transitions branch below sets a real
    // one. (A host with no logged transitions renders a fixed placeholder
    // segment, so there's nothing to tick between polls.)
    ongoingSince = QDateTime();

    if (transitions.isEmpty())
    {
        // Never changed state since monitoring began - one ongoing segment
        // using whatever the current live status is.
        QString status = liveSnap.found ? liveSnap.status : "Unknown";
        if (status == "DOWN") downEventCount = 1;

        rows.append({status, "--", "--", "(Ongoing)"});
        segments.append({status != "DOWN", 1});
    }
    else
    {
        for (int i = 0; i < transitions.size(); i++)
        {
            const Transition &tr = transitions[i];

            QString segState = tr.oldStatus;
            QString fromText = (i == 0) ? "--" : transitions[i - 1].time.toString("dd-MM hh:mm:ss");
            QString toText = tr.time.toString("dd-MM hh:mm:ss");

            qint64 durationSec = (i == 0)
                ? 0
                : transitions[i - 1].time.secsTo(tr.time);

            if (i > 0)
            {
                rows.append({segState, fromText, toText, formatDuration(durationSec)});
                segments.append({segState != "DOWN", qMax<qint64>(1, durationSec)});
                if (segState == "DOWN") { downEventCount++; totalDownSeconds += durationSec; }
            }
        }

        // Final ongoing segment, from the last transition until now.
        const Transition &last = transitions.last();
        qint64 ongoingSec = last.time.secsTo(QDateTime::currentDateTime());
        rows.append({last.newStatus, last.time.toString("dd-MM hh:mm:ss"), "--", "(Ongoing)"});
        segments.append({last.newStatus != "DOWN", qMax<qint64>(1, ongoingSec)});
        if (last.newStatus == "DOWN") { downEventCount++; totalDownSeconds += ongoingSec; }

        // Anchor the ongoing segment so updateHostLiveStatus() can keep it
        // growing each poll without re-parsing the log.
        ongoingSince = last.time;
    }

    // Newest first in the table (most relevant events at the top).
    tblEvents->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); i++)
    {
        int displayRow = i;
        int dataIdx = rows.size() - 1 - i;
        const QStringList &r = rows[dataIdx];

        tblEvents->setItem(displayRow, 0, new QTableWidgetItem(QString::number(dataIdx + 1)));

        QTableWidgetItem *statusItem = new QTableWidgetItem(r[0]);
        QColor statusColor = r[0] == "UP"   ? theme().up
                           : r[0] == "DOWN" ? theme().down
                                            : theme().textMuted;
        statusItem->setForeground(QBrush(statusColor));
        tblEvents->setItem(displayRow, 1, statusItem);

        tblEvents->setItem(displayRow, 2, new QTableWidgetItem(r[1]));
        tblEvents->setItem(displayRow, 3, new QTableWidgetItem(r[2]));

        QTableWidgetItem *durItem = new QTableWidgetItem(r[3]);
        if (r[3] == "(Ongoing)")
            durItem->setForeground(QBrush(theme().up));
        tblEvents->setItem(displayRow, 4, durItem);
    }

    static_cast<TimelineBarWidget*>(timelineBar)->setSegments(segments);
    lblDownEventsValue->setText(QString::number(downEventCount));
}

void HistoryWindow::updateFooterCounts()
{
    // Counts are recomputed as part of refreshTree() already.
}

void HistoryWindow::updateHostIconRecursive(QTreeWidgetItem *node, const QString &target, const QIcon &icon)
{
    if (node->data(0, RoleNodeType).toString() == NodeTypeHost)
    {
        if (node->data(0, Qt::UserRole).toString() == target)
            node->setIcon(0, icon);
        return; // a host node never has children
    }

    for (int i = 0; i < node->childCount(); i++)
        updateHostIconRecursive(node->child(i), target, icon);
}

QStringList HistoryWindow::selectedHostTargets() const
{
    QStringList targets;

    for (QTreeWidgetItem *item : tree->selectedItems())
        if (item->data(0, RoleNodeType).toString() == NodeTypeHost)
            targets.append(item->data(0, Qt::UserRole).toString());

    return targets;
}

void HistoryWindow::showEmptyState()
{
    currentTarget.clear();

    lblDeviceName->setText("Select a host from the tree");
    lblDeviceSub->setText("");
    lblStatusBadge->setText("");

    tblEvents->setVisible(false);
    timelineBar->setVisible(false);
    for (QObject *child : detailsPanel->children())
    {
        QLabel *lbl = qobject_cast<QLabel*>(child);
        if (lbl && lbl->objectName() == "sectionTitle")
            lbl->setVisible(false);
    }
    detailsPanel->findChild<QFrame*>("detailsCard")->setVisible(false);
    detailsPanel->layout()->itemAt(1)->widget()->setVisible(false); // cards row
    lblEmptyState->setVisible(true);
}

void HistoryWindow::onTreeSelectionChanged()
{
    QTreeWidgetItem *item = tree->currentItem();
    bool isBranch = item && item->data(0, RoleNodeType).toString() == NodeTypeBranch;

    btnDeleteBranch->setEnabled(isBranch);
    btnRemoveIP->setEnabled(!selectedHostTargets().isEmpty());
}

void HistoryWindow::onTreeContextMenuRequested(const QPoint &pos)
{
    QTreeWidgetItem *item = tree->itemAt(pos);
    if (!item)
        return;

    const QString nodeType = item->data(0, RoleNodeType).toString();
    QMenu menu(this);

    if (nodeType == NodeTypeBranch)
    {
        tree->setCurrentItem(item); // branch action slots read the current item

        QAction *addSub = menu.addAction("Add Sub-Branch Here");
        QAction *addIpHere = menu.addAction("Add IP Here");
        menu.addSeparator();
        QAction *del = menu.addAction("Delete Branch");

        QAction *chosen = menu.exec(tree->viewport()->mapToGlobal(pos));

        if (chosen == addSub)
            onAddBranchClicked();
        else if (chosen == addIpHere)
            onAddIPClicked();
        else if (chosen == del)
            onDeleteBranchClicked();

        return;
    }

    if (nodeType != NodeTypeHost)
        return;

    const QString target = item->data(0, Qt::UserRole).toString();

    // Multi-select rule: if the right-clicked host is already part of the
    // selection, act on the whole selection; otherwise reduce the selection to
    // just this one host. (Right-click normally clears a multi-selection, so
    // we only override the selection when the click lands outside it.)
    QStringList selection = selectedHostTargets();
    const bool clickedInSelection = selection.contains(target);
    if (!clickedInSelection)
    {
        tree->setCurrentItem(item);
        selection = QStringList{ target };
    }
    const bool multi = selection.size() > 1;

    // Point the details panel at the host being acted on.
    loadHostDetails(target);

    HostEntry entry;
    const bool haveEntry = owner->hostEntryForTarget(target, &entry);
    const QString currentGroup = haveEntry
        ? (entry.group.trimmed().isEmpty() ? GROUP_OTHER : normalizeBranchPath(entry.group))
        : QString();

    QAction *edit = menu.addAction("Edit IP…");
    edit->setEnabled(haveEntry);

    // Move to Branch  ▶  (one entry per known branch; current one checked +
    // disabled; then "New Branch…").
    QMenu *moveMenu = menu.addMenu("Move to Branch");
    moveMenu->setEnabled(haveEntry);
    QActionGroup *moveGroup = new QActionGroup(moveMenu);
    moveGroup->setExclusive(true);

    QVector<QPair<QAction*, QString>> branchActions;
    for (const QString &branch : owner->getAllBranches())
    {
        const QString norm = normalizeBranchPath(branch);
        QAction *a = moveMenu->addAction(norm);
        a->setCheckable(true);
        moveGroup->addAction(a);

        if (norm.compare(currentGroup, Qt::CaseInsensitive) == 0)
        {
            a->setChecked(true);
            a->setEnabled(false); // already lives here
        }

        branchActions.append({ a, norm });
    }
    moveMenu->addSeparator();
    QAction *moveNew = moveMenu->addAction("New Branch…");

    menu.addSeparator();
    QAction *copyIp = menu.addAction("Copy IP Address");
    QAction *copyName = menu.addAction("Copy Name");
    copyName->setEnabled(haveEntry);
    QAction *recheck = menu.addAction("Recheck Now");

    menu.addSeparator();
    QAction *del = menu.addAction(multi
        ? QString("Delete %1 Selected IPs").arg(selection.size())
        : QStringLiteral("Delete IP"));

    QAction *chosen = menu.exec(tree->viewport()->mapToGlobal(pos));
    if (!chosen)
        return;

    if (chosen == edit)
    {
        editHostByTarget(target);
    }
    else if (chosen == moveNew)
    {
        bool ok = false;
        QString name = QInputDialog::getText(
            this, "Move to New Branch",
            "New top-level branch name:", QLineEdit::Normal, QString(), &ok);
        if (!ok)
            return;

        QString error;
        if (!owner->createBranch(QString(), name, &error))
        {
            QMessageBox::warning(this, "Couldn't Create Branch", error);
            return;
        }
        moveHostToBranch(target, normalizeBranchPath(name));
    }
    else if (chosen == copyIp)
    {
        QApplication::clipboard()->setText(target);
        statusBarWidget->showMessage("IP address copied", 2000);
    }
    else if (chosen == copyName)
    {
        QApplication::clipboard()->setText(entry.name);
        statusBarWidget->showMessage("Name copied", 2000);
    }
    else if (chosen == recheck)
    {
        owner->recheckHost(target);
        statusBarWidget->showMessage("Rechecking " + target + "…", 3000);
    }
    else if (chosen == del)
    {
        if (multi)
            onRemoveIPClicked();      // operates on the whole selection
        else
            deleteHostByTarget(target);
    }
    else
    {
        // One of the branch destinations under the Move submenu.
        for (const auto &pair : branchActions)
        {
            if (chosen == pair.first)
            {
                moveHostToBranch(target, pair.second);
                break;
            }
        }
    }
}

void HistoryWindow::onAddBranchClicked()
{
    QString parentPath;
    QString parentLabel = "top level";

    QTreeWidgetItem *item = tree->currentItem();
    if (item && item->data(0, RoleNodeType).toString() == NodeTypeBranch)
    {
        parentPath = item->data(0, RoleBranchPath).toString();
        parentLabel = parentPath;
    }

    bool ok = false;
    QString name = QInputDialog::getText(
        this,
        "Add Branch",
        QString("New branch name inside \"%1\":").arg(parentLabel),
        QLineEdit::Normal,
        QString(),
        &ok);

    if (!ok)
        return;

    QString error;
    if (!owner->createBranch(parentPath, name, &error))
    {
        QMessageBox::warning(this, "Couldn't Add Branch", error);
        return;
    }

    QString newFullPath = normalizeBranchPath(
        parentPath.isEmpty() ? name : (parentPath + " > " + name));

    refreshTree();

    if (QTreeWidgetItem *newItem = findBranchItem(newFullPath))
    {
        tree->setCurrentItem(newItem);
        tree->scrollToItem(newItem);
    }

    statusBarWidget->showMessage("Branch added", 3000);
}

void HistoryWindow::onDeleteBranchClicked()
{
    QTreeWidgetItem *item = tree->currentItem();

    if (!item || item->data(0, RoleNodeType).toString() != NodeTypeBranch)
    {
        QMessageBox::information(this, "Select a Branch",
            "Select a branch in the tree first, then click Delete Branch.");
        return;
    }

    QString path = item->data(0, RoleBranchPath).toString();
    QString branchLabel = item->text(0);

    QStringList affectedBranches = owner->branchAndDescendantPaths(path);
    QList<HostEntry> affectedHosts = owner->hostsUnderBranch(path);
    int subBranchCount = affectedBranches.size() - 1; // exclude itself

    QString message = (subBranchCount == 0 && affectedHosts.isEmpty())
        ? QString("Delete the empty branch \"%1\"?").arg(branchLabel)
        : QString("Delete branch \"%1\"?\n\n"
                   "This will also permanently delete %2 sub-branch(es) and %3 host(s) inside it. "
                   "This cannot be undone.")
              .arg(branchLabel).arg(subBranchCount).arg(affectedHosts.size());

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Delete Branch", message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (reply != QMessageBox::Yes)
        return;

    bool viewedHostDeleted = false;

    if (!affectedHosts.isEmpty())
    {
        QStringList targets;
        for (const HostEntry &e : affectedHosts)
        {
            targets.append(e.target);
            if (e.target == currentTarget)
                viewedHostDeleted = true;
        }
        owner->removeHostsByTarget(targets);
    }

    owner->deleteBranchPath(path);

    if (viewedHostDeleted)
        showEmptyState();

    refreshTree();
    statusBarWidget->showMessage("Branch deleted", 3000);
}

void HistoryWindow::onAddIPClicked()
{
    QString contextBranch;

    QTreeWidgetItem *item = tree->currentItem();
    if (item && item->data(0, RoleNodeType).toString() == NodeTypeBranch)
        contextBranch = item->data(0, RoleBranchPath).toString();

    AddIPDialog dialog(this);
    dialog.setAvailableGroups(owner->getAllBranches());

    if (!contextBranch.isEmpty())
        dialog.setGroup(contextBranch);

    if (dialog.exec() == QDialog::Accepted)
    {
        HostEntry entry;
        entry.name = dialog.getName();
        entry.target = dialog.getIP();
        entry.type = dialog.getType();
        entry.extra = dialog.getExtra();
        entry.group = normalizeBranchPath(dialog.getGroup());
        if (entry.group.isEmpty())
            entry.group = contextBranch.isEmpty() ? GROUP_OTHER : contextBranch;

        owner->addHostEntry(entry);

        statusBarWidget->showMessage("Host added", 3000);
    }
}

void HistoryWindow::onRemoveIPClicked()
{
    QStringList targets = selectedHostTargets();

    if (targets.isEmpty())
    {
        QMessageBox::information(this, "Select a Host",
            "Select one or more hosts in the tree first.\n"
            "(To remove a whole branch and everything inside it, use Delete Branch instead.)");
        return;
    }

    QString message = (targets.size() == 1)
        ? QString("Remove the selected host?")
        : QString("Remove %1 selected hosts?").arg(targets.size());

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Remove Host", message, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (reply != QMessageBox::Yes)
        return;

    bool viewedHostRemoved = targets.contains(currentTarget);

    owner->removeHostsByTarget(targets);

    if (viewedHostRemoved)
        showEmptyState();

    statusBarWidget->showMessage(
        targets.size() == 1 ? "Host removed" : QString("%1 hosts removed").arg(targets.size()),
        3000);
}

// ---------------------------------------------------------------------
// Per-host context-menu actions
// ---------------------------------------------------------------------

void HistoryWindow::editHostByTarget(const QString &target)
{
    HostEntry existing;
    if (!owner->hostEntryForTarget(target, &existing))
    {
        QMessageBox::warning(this, "Edit Host", "That host no longer exists.");
        refreshTree();
        return;
    }

    AddIPDialog dialog(this);
    dialog.setAvailableGroups(owner->getAllBranches());
    dialog.setName(existing.name);
    dialog.setIP(existing.target);
    dialog.setType(existing.type);
    dialog.setExtra(existing.extra);
    dialog.setGroup(existing.group.trimmed().isEmpty() ? GROUP_OTHER : existing.group);

    if (dialog.exec() != QDialog::Accepted)
        return;

    HostEntry updated;
    updated.name = dialog.getName();
    updated.target = dialog.getIP();
    updated.type = dialog.getType();
    updated.extra = dialog.getExtra();
    updated.group = dialog.getGroup();   // updateHostByTarget normalizes this

    QString error;
    if (!owner->updateHostByTarget(target, updated, &error))
    {
        QMessageBox::warning(this, "Couldn't Update Host", error);
        return;
    }

    // updateHostByTarget() already rebuilt the tree; make sure the details
    // panel stays on this host even if its IP (our key) just changed.
    currentTarget = updated.target.trimmed();
    loadHostDetails(currentTarget);
    statusBarWidget->showMessage("Host updated", 3000);
}

void HistoryWindow::moveHostToBranch(const QString &target, const QString &branchPath)
{
    HostEntry existing;
    if (!owner->hostEntryForTarget(target, &existing))
    {
        QMessageBox::warning(this, "Move Host", "That host no longer exists.");
        refreshTree();
        return;
    }

    HostEntry updated = existing;
    updated.group = branchPath;

    QString error;
    if (!owner->updateHostByTarget(target, updated, &error))
    {
        QMessageBox::warning(this, "Couldn't Move Host", error);
        return;
    }

    // Re-select the moved host in its new branch and re-show its details.
    loadHostDetails(target);
    if (QTreeWidgetItem *branchItem = findBranchItem(normalizeBranchPath(branchPath)))
        branchItem->setExpanded(true);

    statusBarWidget->showMessage("Moved to " + normalizeBranchPath(branchPath), 3000);
}

void HistoryWindow::deleteHostByTarget(const QString &target)
{
    HostEntry existing;
    QString label = target;
    if (owner->hostEntryForTarget(target, &existing) && !existing.name.trimmed().isEmpty())
        label = existing.name + " (" + target + ")";

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Delete Host",
        QString("Delete host %1?\n\nThis cannot be undone.").arg(label),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

    if (reply != QMessageBox::Yes)
        return;

    const bool viewedHostRemoved = (target == currentTarget);

    owner->removeHostsByTarget({ target });

    if (viewedHostRemoved)
        showEmptyState();

    statusBarWidget->showMessage("Host removed", 3000);
}

void HistoryWindow::setStatusBadge(const QString &status)
{
    const Palette &p = theme();

    QString text;
    QColor bg, fg;

    if (status == "UP")        { text = "Online";  bg = p.upSoft;     fg = p.up; }
    else if (status == "DOWN") { text = "Offline"; bg = p.downSoft;   fg = p.down; }
    else                       { text = "Unknown"; bg = p.surfaceAlt; fg = p.textMuted; }

    lblStatusBadge->setText(text);
    lblStatusBadge->setStyleSheet(QString(
        "background-color:%1;color:%2;border-radius:6px;padding:2px 10px;font-weight:bold;")
        .arg(bg.name(QColor::HexRgb), fg.name(QColor::HexRgb)));
}
