#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "historywindow.h"
#include "reportswindow.h"
#include "remoteapiserver.h"
#include "remoteaccesswindow.h"
#include "firebasepublisher.h"
#include "firebasesettingsdialog.h"
#include <QHeaderView>
#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <QStringList>
#include <QMessageBox>
#include <QTimer>
#include <QDebug>
#include <QBrush>
#include <QStandardPaths>
#include <QDir>
#include <QSettings>
#include <QThreadPool>
#include <QCloseEvent>
#include <QMenu>
#include <QAction>
#include <QFileDialog>
#include <QSet>
#include <QTabWidget>
#include <algorithm>
#include <functional>
#include "addipdialog.h"
#include "monitorworker.h"
#include "heartbeatwidget.h"
#include "chrometabbar.h"
#include "statuspilldelegate.h"
#include "theme.h"
#include <QPushButton>

static const int HISTORY_MAX = 100;

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    setupTable();

    // Firebase is the source of truth for the host list + branches. Bring it
    // online first, pull any cloud config down into the local cache files,
    // then run the normal local load so the table reflects the cloud state.
    setupFirebase();
    const bool cloudHadConfig = syncConfigFromFirebase();

    loadBranches();
    loadIPs();

    // From here on, mutations are allowed to push back up to the cloud.
    m_configLoaded = true;

    // First time enabling on a machine that already had local hosts: seed the
    // (empty) cloud from what we just loaded so nothing is lost.
    if (firebase && firebase->isReady() && !cloudHadConfig)
        publishConfigToFirebase();

    setupTrayIcon();

    monitorTimer = new QTimer(this);

    connect(
        monitorTimer,
        &QTimer::timeout,
        this,
        &MainWindow::checkIPs
        );

    ui->lblLogo->setPixmap(
        QPixmap(":/assets/app_logo.png")
            .scaled(64,64,Qt::KeepAspectRatio,Qt::SmoothTransformation));

    ui->lblUpIcon->setPixmap(
        QPixmap(":/assets/up.png")
            .scaled(32,32,Qt::KeepAspectRatio,Qt::SmoothTransformation));

    ui->lblDownIcon->setPixmap(
        QPixmap(":/assets/down.png")
            .scaled(32,32,Qt::KeepAspectRatio,Qt::SmoothTransformation));

    ui->lblTotalIcon->setPixmap(
        QPixmap(":/assets/total.png")
            .scaled(32,32,Qt::KeepAspectRatio,Qt::SmoothTransformation));

    // --- One window, tabbed with real Chrome-style tabs ----------------
    // ui->setupUi() already built the whole "Devices" page (table +
    // toolbar) as this window's central widget; take it back out so it
    // can become one tab, then add History as a second tab alongside it.
    devicesTab = takeCentralWidget();

    // The Devices page has no background of its own (it inherited the
    // window's). applyChromeTheme() gives it the current palette's surface
    // colour so the selected tab flows into the page instead of butting up
    // against a differently-coloured one - and re-does it on every theme flip.

    // ChromeTabBar does the actual tab painting (rounded top corners, the
    // outward fillets at the bottom, hover fill, and separators that hide
    // next to the active tab); ChromeTabWidget just installs it and matches
    // the pane colour so the active tab flows into the page.
    mainTabs = new ChromeTabWidget(this);

    mainTabs->addTab(devicesTab, "Devices");

    historyWindow = new HistoryWindow(this);
    mainTabs->addTab(historyWindow, "History");

    reportsWindow = new ReportsWindow(this);
    mainTabs->addTab(reportsWindow, "Reports");

    remoteServer = new RemoteApiServer(this, this);
    remoteAccessWindow = new RemoteAccessWindow(remoteServer, firebase, this);
    mainTabs->addTab(remoteAccessWindow, "Remote Access");

    setCentralWidget(mainTabs);

    // --- Light/dark toggle ---------------------------------------------
    // Added in code (kept out of the .ui, so the .ui stays layout-only and
    // style-free) at the right end of the header row. theme.cpp already has
    // a QPushButton#btnTheme rule for it.
    btnTheme = new QPushButton(this);
    btnTheme->setObjectName("btnTheme");
    btnTheme->setCursor(Qt::PointingHandCursor);
    ui->horizontalLayout->addWidget(btnTheme);

    connect(btnTheme, &QPushButton::clicked, this, []() {
        ThemeManager::instance()->toggle();
    });
    connect(ThemeManager::instance(), &ThemeManager::changed,
            this, &MainWindow::applyChromeTheme);

    applyChromeTheme();
}

void MainWindow::applyChromeTheme()
{
    if (devicesTab)
        devicesTab->setStyleSheet(
            QString("QWidget#centralwidget { background: %1; }")
                .arg(theme().surface.name()));

    if (btnTheme)
    {
        const bool dark = ThemeManager::instance()->isDark();
        // Show where the click leads: a sun when dark (→ light), a moon when
        // light (→ dark).
        btnTheme->setText(dark ? QString(QChar(0x2600))    // sun
                               : QString(QChar(0x263E)));   // moon
        btnTheme->setToolTip(dark ? "Switch to light mode" : "Switch to dark mode");
    }

    // The status-pill delegate reads theme() live; nudge the viewport so the
    // pills repaint in the new palette even if the stylesheet re-polish alone
    // didn't trigger it.
    if (ui && ui->tblIPs && ui->tblIPs->viewport())
        ui->tblIPs->viewport()->update();
}

MainWindow::~MainWindow()
{
    delete ui;
}

// Constructs the FirebasePublisher, adds the header status pill, and applies
// whatever firebase.ini currently holds. Config file format (all keys optional
// except databaseUrl):
//
//   [firebase]
//   enabled=true
//   databaseUrl=https://my-project-default-rtdb.firebaseio.com
//   authToken=<database secret or ID token>   ; optional
//   rootPath=network_monitor
//
// Publishing goes over the Realtime Database REST API (Qt Network only, no
// SDK). When disabled or misconfigured, initialize() leaves the publisher
// not-ready and firebase->isReady() stays false, so onCheckResult() simply
// skips publishing. Nothing here throws or blocks the UI beyond a short
// startup reachability probe.
void MainWindow::setupFirebase()
{
    firebase = new FirebasePublisher(this);

    // The Firebase entry point (state indicator + settings + "Upload All
    // History") lives in the Remote Access tab, which is built after this and
    // is handed this same publisher pointer. Nothing to add to the header here.
    loadFirebaseConfigAndApply();
}

QString MainWindow::getFirebaseConfigPath() const
{
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + "/firebase.ini";
}

// Reads firebase.ini (writing a disabled template on first run) and applies it
// to the publisher. Called at startup and again after the settings dialog saves.
void MainWindow::loadFirebaseConfigAndApply()
{
    const QString iniPath = getFirebaseConfigPath();

    if (!QFile::exists(iniPath))
    {
        QFile tmpl(iniPath);
        if (tmpl.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&tmpl);
            out << "[firebase]\n"
                << "; Configure this from the app (click the Firebase pill in the\n"
                << "; header) or edit here. Publishing uses the Realtime Database\n"
                << "; REST API over Qt Network - no SDK required. See FIREBASE_SETUP.md.\n"
                << "enabled=false\n"
                << "databaseUrl=\n"
                << "; authToken: optional. A Realtime Database secret or ID token,\n"
                << "; sent as ?auth=. Leave blank if the database rules allow open access.\n"
                << "authToken=\n"
                << "rootPath=network_monitor\n";
        }
        return;
    }

    QSettings cfg(iniPath, QSettings::IniFormat);
    cfg.beginGroup("firebase");
    const bool enabled = cfg.value("enabled", false).toBool();
    const QString dbUrl = cfg.value("databaseUrl").toString().trimmed();
    const QString authToken = cfg.value("authToken").toString().trimmed();
    const QString rootPath = cfg.value("rootPath", "network_monitor").toString().trimmed();
    cfg.endGroup();

    if (!enabled || dbUrl.isEmpty())
    {
        firebase->shutdown();   // ensure we're dormant if it was on before
        return;
    }

    QString err;
    if (!firebase->initialize(authToken, dbUrl, rootPath, &err))
        qWarning().noquote() << "[Firebase] disabled:" << err;
    else
        qInfo().noquote() << "[Firebase] publishing to" << dbUrl;

    // If Firebase was enabled at runtime (settings dialog) after the initial
    // load, seed the cloud from the current local config when the cloud has
    // none yet. During startup m_configLoaded is still false, so this is
    // skipped there - the constructor handles the startup seed/sync.
    if (m_configLoaded && firebase->isReady())
    {
        QVector<FbHost> cloudHosts;
        QStringList cloudBranches;
        if (!firebase->fetchConfig(&cloudHosts, &cloudBranches))
            publishConfigToFirebase();
    }
}

// Pulls the host list + branch tree from Firebase into the local cache files
// (ips.txt / branches.txt) so the normal loadBranches()/loadIPs() path then
// reflects the cloud state. Returns true only when the cloud actually had a
// config node; false (timeout / empty / not-ready) leaves the local cache as
// the fallback. Called once, before the local load, during startup.
bool MainWindow::syncConfigFromFirebase()
{
    if (!firebase || !firebase->isReady())
        return false;

    QVector<FbHost> hosts;
    QStringList branches;
    if (!firebase->fetchConfig(&hosts, &branches))
        return false;

    QFile ipf(getIPsFilePath());
    if (ipf.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QTextStream out(&ipf);
        for (const FbHost &h : hosts)
            out << h.name << "," << h.target << "," << h.type << ","
                << h.extra << "," << h.group << "\n";
        ipf.close();
    }

    QFile bf(getBranchesFilePath());
    if (bf.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QTextStream out(&bf);
        for (const QString &b : branches)
            out << b << "\n";
        bf.close();
    }

    qInfo().noquote() << "[Firebase] loaded config from cloud:"
                      << hosts.size() << "hosts," << branches.size() << "branches";
    return true;
}

// Mirrors the current host list + branch tree up to Firebase as the
// authoritative copy. No-op until the initial load has finished
// (m_configLoaded) and while Firebase isn't connected.
void MainWindow::publishConfigToFirebase()
{
    if (!m_configLoaded || !firebase || !firebase->isReady())
        return;

    QVector<FbHost> hosts;
    for (const HostEntry &e : getAllHostEntries())
    {
        FbHost h;
        h.name   = e.name;
        h.target = e.target;
        h.type   = monitorTypeToString(e.type);
        h.extra  = e.extra;
        h.group  = e.group;
        hosts.append(h);
    }

    firebase->publishConfig(hosts, branchPaths);
}

// Opens the settings dialog, and on Save persists to firebase.ini + re-applies.
void MainWindow::openFirebaseSettings()
{
    FirebaseConfig current;
    {
        QSettings cfg(getFirebaseConfigPath(), QSettings::IniFormat);
        cfg.beginGroup("firebase");
        current.enabled     = cfg.value("enabled", false).toBool();
        current.databaseUrl = cfg.value("databaseUrl").toString().trimmed();
        current.authToken   = cfg.value("authToken").toString().trimmed();
        current.rootPath    = cfg.value("rootPath", "network_monitor").toString().trimmed();
        cfg.endGroup();
    }

    FirebaseSettingsDialog dlg(current, firebase, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const FirebaseConfig c = dlg.config();
    {
        QSettings cfg(getFirebaseConfigPath(), QSettings::IniFormat);
        cfg.beginGroup("firebase");
        cfg.setValue("enabled", c.enabled);
        cfg.setValue("databaseUrl", c.databaseUrl);
        cfg.setValue("authToken", c.authToken);
        cfg.setValue("rootPath", c.rootPath);
        cfg.endGroup();
        cfg.sync();
    }

    loadFirebaseConfigAndApply();

    // Surface a clear error if the user enabled it but connecting failed.
    if (c.enabled && firebase->state() == FirebaseState::Error)
        QMessageBox::warning(this, "Firebase",
                             "Could not connect to Firebase:\n\n" + firebase->lastError());
}


void MainWindow::setupTrayIcon()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    trayIcon = new QSystemTrayIcon(QIcon(":/assets/app_logo.png"), this);
    trayIcon->setToolTip("Network Monitor");

    QMenu *menu = new QMenu(this);

    QAction *showAction = menu->addAction("Show Window");
    connect(showAction, &QAction::triggered, this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });

    QAction *startAction = menu->addAction("Start Monitoring");
    connect(startAction, &QAction::triggered, this, &MainWindow::on_btnStartMonitoring_clicked);

    QAction *stopAction = menu->addAction("Stop Monitoring");
    connect(stopAction, &QAction::triggered, this, &MainWindow::on_btnStopMonitoring_clicked);

    menu->addSeparator();

    QAction *quitAction = menu->addAction("Quit");
    connect(quitAction, &QAction::triggered, this, [this]() {
        allowClose = true;
        close();
    });

    trayIcon->setContextMenu(menu);

    connect(trayIcon, &QSystemTrayIcon::activated,
            this, &MainWindow::onTrayActivated);

    trayIcon->show();
}

void MainWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::DoubleClick || reason == QSystemTrayIcon::Trigger)
    {
        if (isHidden())
        {
            showNormal();
            raise();
            activateWindow();
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!allowClose && trayIcon && trayIcon->isVisible())
    {
        hide();

        trayIcon->showMessage(
            "Network Monitor",
            "Still running in the background - monitoring continues. "
            "Right-click the tray icon to quit.",
            QSystemTrayIcon::Information,
            3000);

        event->ignore();
        return;
    }

    // Deliberate shutdown: tell the phone this is a close, not a crash.
    if (firebase && firebase->isReady())
        firebase->announceStopped();

    event->accept();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
}

void MainWindow::setupTable()
{
    ui->tblIPs->setColumnCount(ColumnCount);

    QStringList headers;
    headers << "Name"
            << "Target"
            << "Type"
            << "Status"
            << "Last Change"
            << "Response Time (ms)"
            << "Uptime %"
            << "Heartbeat"
            << "Actions";

    ui->tblIPs->setHorizontalHeaderLabels(headers);

    QHeaderView *header = ui->tblIPs->horizontalHeader();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(ColName, QHeaderView::Stretch);
    header->setSectionResizeMode(ColTarget, QHeaderView::Stretch);
    header->setSectionResizeMode(ColType, QHeaderView::Fixed);
    header->setSectionResizeMode(ColStatus, QHeaderView::Fixed);
    header->setSectionResizeMode(ColLastChange, QHeaderView::Stretch);
    header->setSectionResizeMode(ColResponseTime, QHeaderView::Fixed);
    header->setSectionResizeMode(ColUptime, QHeaderView::Fixed);
    header->setSectionResizeMode(ColHeartbeat, QHeaderView::Fixed);
    header->setSectionResizeMode(ColActions, QHeaderView::Fixed);

    ui->tblIPs->setColumnWidth(ColType, 90);
    ui->tblIPs->setColumnWidth(ColStatus, 90);
    ui->tblIPs->setColumnWidth(ColResponseTime, 150);
    ui->tblIPs->setColumnWidth(ColUptime, 90);
    ui->tblIPs->setColumnWidth(ColHeartbeat, 180);
    ui->tblIPs->setColumnWidth(ColActions, 90);

    header->setMinimumSectionSize(60);

    ui->tblIPs->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tblIPs->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->tblIPs->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tblIPs->setAlternatingRowColors(true);

    header->setSectionsClickable(true);
    header->setSortIndicatorShown(true);
    connect(header, &QHeaderView::sectionClicked, this, &MainWindow::onHeaderClicked);

    // Status shown as a colour-filled pill (UP green / DOWN red / else grey),
    // painted live from the current palette.
    ui->tblIPs->setItemDelegateForColumn(ColStatus, new StatusPillDelegate(ui->tblIPs));
}

void MainWindow::onHeaderClicked(int column)
{
    if (column != ColName && column != ColTarget)
        return;

    Qt::SortOrder order = Qt::AscendingOrder;

    if (currentSortColumn == column && currentSortOrder == Qt::AscendingOrder)
        order = Qt::DescendingOrder;

    currentSortColumn = column;
    currentSortOrder = order;

    ui->tblIPs->sortItems(column, order);
    ui->tblIPs->horizontalHeader()->setSortIndicator(column, order);

    rebuildHeartbeatWidgets();
}

void MainWindow::rebuildHeartbeatWidgets()
{
    for (int row = 0; row < ui->tblIPs->rowCount(); row++)
    {
        QTableWidgetItem *targetItem = ui->tblIPs->item(row, ColTarget);
        if (!targetItem)
            continue;

        HeartbeatWidget *hb = new HeartbeatWidget(ui->tblIPs);

        for (bool up : checkHistory.value(targetItem->text()))
            hb->addResult(up);

        ui->tblIPs->setCellWidget(row, ColHeartbeat, hb);
    }
}

void MainWindow::reapplySortIfAny()
{
    if (currentSortColumn < 0)
        return;

    ui->tblIPs->sortItems(currentSortColumn, currentSortOrder);
    rebuildHeartbeatWidgets();
}

HostEntry MainWindow::entryFromRow(int row) const
{
    HostEntry entry;
    entry.name = ui->tblIPs->item(row, ColName)->text();
    entry.target = ui->tblIPs->item(row, ColTarget)->text();
    entry.type = static_cast<MonitorType>(
        ui->tblIPs->item(row, ColType)->data(Qt::UserRole).toInt());
    entry.extra = ui->tblIPs->item(row, ColType)->data(Qt::UserRole + 1).toString();
    entry.group = ui->tblIPs->item(row, ColType)->data(Qt::UserRole + 2).toString();
    return entry;
}

void MainWindow::applyEntryToRow(int row, const HostEntry &entry, bool resetStatus)
{
    ui->tblIPs->setItem(row, ColName, new QTableWidgetItem(entry.name));
    ui->tblIPs->setItem(row, ColTarget, new QTableWidgetItem(entry.target));

    QTableWidgetItem *typeItem = new QTableWidgetItem(monitorTypeToString(entry.type));
    typeItem->setData(Qt::UserRole, static_cast<int>(entry.type));
    typeItem->setData(Qt::UserRole + 1, entry.extra);
    typeItem->setData(Qt::UserRole + 2, entry.group);
    ui->tblIPs->setItem(row, ColType, typeItem);

    if (resetStatus)
    {
        ui->tblIPs->setItem(row, ColStatus, new QTableWidgetItem("Unknown"));
        ui->tblIPs->setItem(row, ColLastChange, new QTableWidgetItem("--"));
        ui->tblIPs->setItem(row, ColResponseTime, new QTableWidgetItem("--"));

        double uptime = uptimePercentFor(entry.target);
        ui->tblIPs->setItem(row, ColUptime, new QTableWidgetItem(
            uptime >= 0 ? (QString::number(uptime, 'f', 1) + "%") : "--"));
    }

    ui->tblIPs->setItem(row, ColActions, new QTableWidgetItem("Edit | Delete"));

    HeartbeatWidget *hb = qobject_cast<HeartbeatWidget*>(ui->tblIPs->cellWidget(row, ColHeartbeat));
    if (!hb)
    {
        hb = new HeartbeatWidget(ui->tblIPs);

        for (bool up : checkHistory.value(entry.target))
            hb->addResult(up);

        ui->tblIPs->setCellWidget(row, ColHeartbeat, hb);
    }
}

void MainWindow::loadIPs()
{
    QFile file(getIPsFilePath());

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    ui->tblIPs->setRowCount(0);
    checkHistory.clear();
    previousStatus.clear();

    QTextStream in(&file);

    int row = 0;

    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();

        if(line.isEmpty())
            continue;

        QStringList parts = line.split(",");

        if(parts.size() < 2)
            continue;

        HostEntry entry;
        entry.name = parts[0];
        entry.target = parts[1];

        if (parts.size() >= 4)
        {
            entry.type = monitorTypeFromString(parts[2]);
            entry.extra = parts[3];
        }
        else
        {
            entry.type = MonitorType::Ping;
            entry.extra = "";
        }

        entry.group = normalizeBranchPath((parts.size() >= 5) ? parts[4] : GROUP_OTHER);
        if (entry.group.isEmpty())
            entry.group = GROUP_OTHER;

        ui->tblIPs->insertRow(row);
        applyEntryToRow(row, entry, true);

        row++;
    }

    file.close();

    ui->lblTotalCount->setText(QString::number(row));
    reapplySortIfAny();
    notifyHistoryWindowHostsChanged();
}

void MainWindow::saveIP(const HostEntry &entry)
{
    QFile file(getIPsFilePath());

    if(!file.open(QIODevice::Append | QIODevice::Text))
        return;

    QTextStream out(&file);

    out << entry.name << "," << entry.target << ","
        << monitorTypeToString(entry.type) << "," << entry.extra << ","
        << entry.group << "\n";

    file.close();
}

void MainWindow::appendRowForEntry(const HostEntry &entry)
{
    int row = ui->tblIPs->rowCount();
    ui->tblIPs->insertRow(row);
    applyEntryToRow(row, entry, true);
    ui->lblTotalCount->setText(QString::number(ui->tblIPs->rowCount()));
}

QString MainWindow::getBranchesFilePath()
{
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + "/branches.txt";
}

void MainWindow::loadBranches()
{
    branchPaths.clear();

    QFile file(getBranchesFilePath());

    if (!file.exists())
    {
        // First run (or an install from before branches.txt existed) - seed
        // with the same four defaults the old Group dropdown used to show,
        // so nothing changes visually until you actually add/rename a branch.
        branchPaths << GROUP_LANE << GROUP_AVC << GROUP_CAMERAS << GROUP_OTHER;
        saveBranches();
        return;
    }

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QTextStream in(&file);

    while (!in.atEnd())
    {
        QString line = normalizeBranchPath(in.readLine());

        if (line.isEmpty())
            continue;

        bool exists = false;
        for (const QString &p : branchPaths)
            if (p.compare(line, Qt::CaseInsensitive) == 0) { exists = true; break; }

        if (!exists)
            branchPaths.append(line);
    }

    file.close();
}

void MainWindow::saveBranches()
{
    QFile file(getBranchesFilePath());

    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;

    QTextStream out(&file);

    for (const QString &path : branchPaths)
        out << path << "\n";

    file.close();
}

void MainWindow::ensureBranchExists(const QString &fullPath)
{
    QStringList segments = splitBranchPath(fullPath);
    QString running;

    for (const QString &seg : segments)
    {
        running = running.isEmpty() ? seg : (running + " > " + seg);

        bool exists = false;
        for (const QString &p : branchPaths)
            if (p.compare(running, Qt::CaseInsensitive) == 0) { exists = true; break; }

        if (!exists)
            branchPaths.append(running);
    }
}

QStringList MainWindow::getAllBranches() const
{
    QStringList result = branchPaths;

    for (const HostEntry &e : getAllHostEntries())
    {
        QString g = normalizeBranchPath(e.group.isEmpty() ? GROUP_OTHER : e.group);

        bool exists = false;
        for (const QString &p : result)
            if (p.compare(g, Qt::CaseInsensitive) == 0) { exists = true; break; }

        if (!exists)
            result.append(g);
    }

    return result;
}

bool MainWindow::createBranch(const QString &parentPath, const QString &name, QString *errorOut)
{
    QString trimmedName = name.trimmed();

    if (trimmedName.isEmpty())
    {
        if (errorOut) *errorOut = "Branch name can't be empty.";
        return false;
    }

    if (trimmedName.contains(BRANCH_PATH_SEP))
    {
        if (errorOut) *errorOut = QString("Branch name can't contain '%1'. Add one level at a time.").arg(BRANCH_PATH_SEP);
        return false;
    }

    QString normalizedParent = normalizeBranchPath(parentPath);
    QString fullPath = normalizedParent.isEmpty()
        ? trimmedName
        : (normalizedParent + " > " + trimmedName);

    for (const QString &p : getAllBranches())
    {
        if (p.compare(fullPath, Qt::CaseInsensitive) == 0)
        {
            if (errorOut) *errorOut = QString("A branch named \"%1\" already exists there.").arg(trimmedName);
            return false;
        }
    }

    ensureBranchExists(fullPath);
    saveBranches();
    publishConfigToFirebase();
    return true;
}

void MainWindow::deleteBranchPath(const QString &fullPath)
{
    QStringList kept;

    for (const QString &p : branchPaths)
        if (!isPathSelfOrDescendant(p, fullPath))
            kept.append(p);

    branchPaths = kept;
    saveBranches();
    publishConfigToFirebase();
}

QStringList MainWindow::branchAndDescendantPaths(const QString &fullPath) const
{
    QStringList result;

    for (const QString &p : getAllBranches())
        if (isPathSelfOrDescendant(p, fullPath))
            result.append(p);

    return result;
}

QList<HostEntry> MainWindow::hostsUnderBranch(const QString &fullPath) const
{
    QList<HostEntry> result;

    for (const HostEntry &e : getAllHostEntries())
    {
        QString g = e.group.trimmed().isEmpty() ? GROUP_OTHER : e.group;

        if (isPathSelfOrDescendant(g, fullPath))
            result.append(e);
    }

    return result;
}

void MainWindow::addHostEntry(const HostEntry &entry)
{
    HostEntry normalizedEntry = entry;
    normalizedEntry.group = normalizedEntry.group.trimmed().isEmpty()
        ? GROUP_OTHER
        : normalizeBranchPath(normalizedEntry.group);

    ensureBranchExists(normalizedEntry.group);
    saveBranches();

    saveIP(normalizedEntry);
    appendRowForEntry(normalizedEntry);
    reapplySortIfAny();
    notifyHistoryWindowHostsChanged();
    publishConfigToFirebase();
}

void MainWindow::removeHostsByTarget(const QStringList &targets)
{
    if(targets.isEmpty())
        return;

    QFile file(getIPsFilePath());

    if(file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QStringList lines;
        QTextStream in(&file);

        while(!in.atEnd())
        {
            QString line = in.readLine();
            QStringList parts = line.split(",");

            bool isSelected = parts.size() >= 2 && targets.contains(parts[1].trimmed());

            if(!isSelected)
                lines.append(line);
        }

        file.close();

        if(file.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&file);

            for(const QString &line : lines)
                out << line << "\n";

            file.close();
        }
    }

    QList<int> rowNumbers;
    for(const QString &target : targets)
    {
        int row = findRowForTarget(target);
        if(row >= 0)
            rowNumbers.append(row);
    }

    std::sort(rowNumbers.begin(), rowNumbers.end(), std::greater<int>());

    for(int row : rowNumbers)
        ui->tblIPs->removeRow(row);

    for(const QString &target : targets)
    {
        previousStatus.remove(target);
        checkHistory.remove(target);
        lastNotifyTime.remove(target);

        // Keep the cloud view in sync when a host is deleted locally.
        if (firebase && firebase->isReady())
            firebase->removeHost(target);
    }

    ui->lblTotalCount->setText(QString::number(ui->tblIPs->rowCount()));
    notifyHistoryWindowHostsChanged();
    publishConfigToFirebase();
}

void MainWindow::on_btnImportIP_clicked()
{
    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Import Hosts",
        QString(),
        "CSV / Text Files (*.csv *.txt);;All Files (*)");

    if (filePath.isEmpty())
        return;

    QFile importFile(filePath);

    if (!importFile.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QMessageBox::warning(this, "Import Failed", "Could not open the selected file.");
        return;
    }

    QSet<QString> existingTargets;
    for (int row = 0; row < ui->tblIPs->rowCount(); row++)
        existingTargets.insert(ui->tblIPs->item(row, ColTarget)->text());

    QTextStream in(&importFile);
    int imported = 0;
    int skipped = 0;
    bool firstLine = true;

    while (!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        QStringList parts = line.split(",");

        if (firstLine)
        {
            firstLine = false;
            if (parts.size() >= 2 &&
                parts[0].trimmed().compare("Name", Qt::CaseInsensitive) == 0)
            {
                continue;
            }
        }

        if (line.isEmpty() || parts.size() < 2)
        {
            continue;
        }

        HostEntry entry;
        entry.name = parts[0].trimmed();
        entry.target = parts[1].trimmed();
        entry.type = (parts.size() >= 4) ? monitorTypeFromString(parts[2].trimmed()) : MonitorType::Ping;
        entry.extra = (parts.size() >= 4) ? parts[3].trimmed() : "";
        entry.group = normalizeBranchPath((parts.size() >= 5) ? parts[4].trimmed() : GROUP_OTHER);
        if (entry.group.isEmpty())
            entry.group = GROUP_OTHER;

        if (entry.name.isEmpty() || entry.target.isEmpty())
        {
            skipped++;
            continue;
        }

        if (existingTargets.contains(entry.target))
        {
            skipped++;
            continue;
        }

        saveIP(entry);
        appendRowForEntry(entry);
        existingTargets.insert(entry.target);
        ensureBranchExists(entry.group);
        imported++;
    }

    importFile.close();

    saveBranches();
    reapplySortIfAny();
    notifyHistoryWindowHostsChanged();
    publishConfigToFirebase();   // one batched push for the whole import

    QMessageBox::information(
        this,
        "Import Complete",
        QString("Imported %1 host(s).\nSkipped %2 (duplicate or invalid).")
            .arg(imported)
            .arg(skipped));

    ui->lblMonitoringStatus->setText("Hosts imported");
}

void MainWindow::on_btnExportIP_clicked()
{
    if (ui->tblIPs->rowCount() == 0)
    {
        QMessageBox::information(this, "Nothing to Export", "The host list is empty.");
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Hosts",
        "hosts_export.csv",
        "CSV Files (*.csv);;Text Files (*.txt)");

    if (filePath.isEmpty())
        return;

    QFile exportFile(filePath);

    if (!exportFile.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::warning(this, "Export Failed", "Could not write to the selected file.");
        return;
    }

    QTextStream out(&exportFile);
    out << "Name,Target,Type,Extra,Group\n";

    for (int row = 0; row < ui->tblIPs->rowCount(); row++)
    {
        HostEntry entry = entryFromRow(row);
        out << entry.name << "," << entry.target << ","
            << monitorTypeToString(entry.type) << "," << entry.extra << ","
            << entry.group << "\n";
    }

    exportFile.close();

    QMessageBox::information(this, "Export Complete",
                              QString("Exported %1 host(s) to:\n%2")
                                  .arg(ui->tblIPs->rowCount())
                                  .arg(filePath));

    ui->lblMonitoringStatus->setText("Hosts exported");
}

void MainWindow::notifyHistoryWindowHostsChanged()
{
    if (historyWindow)
        historyWindow->refreshTree();

    // Host add/remove/edit changes which branch bars exist and how tall
    // they are, same as it does for the History tree above.
    if (reportsWindow)
        reportsWindow->refreshChart();
}

void MainWindow::on_btnStartMonitoring_clicked()
{
    int interval = 5000;

    QString text = ui->cmbRefreshInterval->currentText();

    if(text == "1 sec") interval = 1000;
    else if(text == "5 sec") interval = 5000;
    else if(text == "10 sec") interval = 10000;
    else if(text == "15 sec") interval = 15000;
    else if(text == "30 sec") interval = 30000;
    else if(text == "60 sec") interval = 60000;

    monitorTimer->start(interval);

    ui->lblMonitoringStatus->setText("Monitoring Active");
    ui->btnAutoRefresh->setText("Auto Refresh (On)");

    checkIPs();
}

void MainWindow::on_btnStopMonitoring_clicked()
{
    monitorTimer->stop();

    ui->lblMonitoringStatus->setText("Monitoring Stopped");
    ui->btnAutoRefresh->setText("Auto Refresh");
}

void MainWindow::checkIPs()
{
    if (checkInProgress)
        return;

    int rowCount = ui->tblIPs->rowCount();

    if (rowCount == 0)
        return;

    checkInProgress = true;
    pendingResults = rowCount;

    for (int row = 0; row < rowCount; row++)
    {
        monitorHostAsync(entryFromRow(row));
    }

    ui->lblMonitoringStatus->setText("Checking hosts...");
}

void MainWindow::monitorHostAsync(const HostEntry &entry)
{
    QString effectiveTarget = entry.target;
    QString extra = entry.extra;

    if (entry.type == MonitorType::Http)
    {
        effectiveTarget = entry.extra.isEmpty()
            ? ("http://" + entry.target)
            : entry.extra;
    }

    MonitorWorker *worker = new MonitorWorker(effectiveTarget, entry.type, extra, 1000);
    QString reportTarget = entry.target;

    connect(worker, &MonitorWorker::checkResult, this,
            [this, reportTarget](const QString &, bool isUp, int responseTimeMs) {
                onCheckResult(reportTarget, isUp, responseTimeMs);
            });

    QThreadPool::globalInstance()->start(worker);
}

int MainWindow::findRowForTarget(const QString &target) const
{
    for (int row = 0; row < ui->tblIPs->rowCount(); row++)
    {
        QTableWidgetItem *item = ui->tblIPs->item(row, ColTarget);

        if (item && item->text() == target)
            return row;
    }

    return -1;
}

double MainWindow::uptimePercentFor(const QString &target) const
{
    if (!checkHistory.contains(target) || checkHistory[target].isEmpty())
        return -1.0;

    const QVector<bool> &history = checkHistory[target];
    int upCount = 0;

    for (bool v : history)
        if (v) upCount++;

    return (100.0 * upCount) / history.size();
}

HostSnapshot MainWindow::getHostSnapshot(const QString &target) const
{
    HostSnapshot snap;
    int row = findRowForTarget(target);

    if (row < 0)
        return snap;

    snap.found = true;
    snap.name = ui->tblIPs->item(row, ColName)->text();
    snap.target = target;
    snap.type = ui->tblIPs->item(row, ColType)->text();
    snap.status = ui->tblIPs->item(row, ColStatus) ? ui->tblIPs->item(row, ColStatus)->text() : "Unknown";
    snap.lastChange = ui->tblIPs->item(row, ColLastChange) ? ui->tblIPs->item(row, ColLastChange)->text() : "--";
    snap.responseTime = ui->tblIPs->item(row, ColResponseTime) ? ui->tblIPs->item(row, ColResponseTime)->text() : "--";
    snap.uptime = ui->tblIPs->item(row, ColUptime) ? ui->tblIPs->item(row, ColUptime)->text() : "--";
    return snap;
}

QList<HostEntry> MainWindow::getAllHostEntries() const
{
    QList<HostEntry> result;

    for (int row = 0; row < ui->tblIPs->rowCount(); row++)
        result.append(entryFromRow(row));

    return result;
}

void MainWindow::onCheckResult(const QString &target, bool isUp, int responseTimeMs)
{
    pendingResults--;

    if (pendingResults <= 0)
    {
        checkInProgress = false;
        pendingResults = 0;
    }

    int row = findRowForTarget(target);

    if (row < 0)
        return;

    QString name = ui->tblIPs->item(row, ColName)->text();

    QString currentStatus = isUp ? "UP" : "DOWN";
    QString oldStatus = previousStatus.value(target, "UNKNOWN");

    QVector<bool> &history = checkHistory[target];
    history.append(isUp);
    while (history.size() > HISTORY_MAX)
        history.removeFirst();

    HeartbeatWidget *hb = qobject_cast<HeartbeatWidget*>(ui->tblIPs->cellWidget(row, ColHeartbeat));
    if (hb)
        hb->addResult(isUp);

    if (isUp)
    {
        QTableWidgetItem *statusItem = new QTableWidgetItem("UP");
        statusItem->setForeground(QBrush(Qt::darkGreen));
        ui->tblIPs->setItem(row, ColStatus, statusItem);
        ui->tblIPs->setItem(row, ColResponseTime, new QTableWidgetItem(QString::number(responseTimeMs)));
    }
    else
    {
        QTableWidgetItem *statusItem = new QTableWidgetItem("DOWN");
        statusItem->setForeground(QBrush(Qt::red));
        ui->tblIPs->setItem(row, ColStatus, statusItem);
        ui->tblIPs->setItem(row, ColResponseTime, new QTableWidgetItem("---"));
    }

    double uptime = uptimePercentFor(target);
    if (uptime >= 0)
        ui->tblIPs->setItem(row, ColUptime, new QTableWidgetItem(QString::number(uptime, 'f', 1) + "%"));

    QString lastChangeText = ui->tblIPs->item(row, ColLastChange)->text();

    if (oldStatus != "UNKNOWN" && oldStatus != currentStatus)
    {
        QDateTime now = QDateTime::currentDateTime();
        lastChangeText = now.toString("dd-MM-yyyy hh:mm:ss");
        ui->tblIPs->setItem(row, ColLastChange, new QTableWidgetItem(lastChangeText));

        writeLog(name, target, oldStatus, currentStatus);

        // Push the transition to Firebase the instant it happens (not just as
        // part of the periodic snapshot below), so a phone/dashboard sees the
        // UP<->DOWN flip immediately and the event is recorded permanently.
        if (firebase && firebase->isReady())
        {
            QString evGroup;
            HostEntry evHe;
            if (hostEntryForTarget(target, &evHe))
                evGroup = evHe.group;
            firebase->publishEvent(name, target, oldStatus, currentStatus,
                                   isUp ? responseTimeMs : -1, evGroup);
        }

        // A flapping host (one toggling UP/DOWN on nearly every poll) would
        // otherwise hand Windows one tray toast per poll, indefinitely - a
        // steady drip of work into a shared OS notification service that only
        // adds up the longer the app is left running. Throttle to at most one
        // toast per host per minute. writeLog() above still runs on every flip,
        // so the on-disk event history stays complete.
        const bool notifyAllowed = trayIcon &&
            (!lastNotifyTime.contains(target) ||
             lastNotifyTime.value(target).secsTo(now) >= 60);

        if (oldStatus == "UP" && currentStatus == "DOWN" && notifyAllowed)
        {
            trayIcon->showMessage(
                "Host DOWN",
                name + " (" + target + ") stopped responding.",
                QSystemTrayIcon::Critical,
                6000);
            lastNotifyTime[target] = now;
        }
        else if (oldStatus == "DOWN" && currentStatus == "UP" && notifyAllowed)
        {
            trayIcon->showMessage(
                "Host back UP",
                name + " (" + target + ") is responding again.",
                QSystemTrayIcon::Information,
                4000);
            lastNotifyTime[target] = now;
        }
    }

    if (oldStatus == "UNKNOWN")
    {
        lastChangeText = "Monitoring Started";
        ui->tblIPs->setItem(row, ColLastChange, new QTableWidgetItem(lastChangeText));
    }

    previousStatus[target] = currentStatus;

    // Mirror this host's freshly-settled status to Firebase (no-op unless
    // firebase.ini enabled it and the publisher connected). Reuse the uptime we
    // computed above; pass the host's branch/group when we have it.
    if (firebase && firebase->isReady())
    {
        QString group;
        HostEntry he;
        if (hostEntryForTarget(target, &he))
            group = he.group;
        firebase->publishStatus(name,
                                target,
                                currentStatus,
                                isUp ? responseTimeMs : -1,
                                uptime,   // -1 when not yet known
                                group);
    }

    int upCount = 0;
    int downCount = 0;

    for (int r = 0; r < ui->tblIPs->rowCount(); r++)
    {
        QTableWidgetItem *statusItem = ui->tblIPs->item(r, ColStatus);

        if (statusItem && statusItem->text() == "UP") upCount++;
        else if (statusItem && statusItem->text() == "DOWN") downCount++;
    }

    ui->lblUpCount->setText(QString::number(upCount));
    ui->lblDownCount->setText(QString::number(downCount));
    ui->lblTotalCount->setText(QString::number(ui->tblIPs->rowCount()));

    if (!checkInProgress)
    {
        ui->lblLastUpdated->setText(
            "Last Updated: " + QDateTime::currentDateTime().toString("dd-MM-yyyy hh:mm:ss"));
        ui->lblMonitoringStatus->setText("Monitoring Active");

        // A round of checks (or a one-off recheck) just settled - refresh
        // the branch chart once per round rather than once per host, since
        // recomputing it doesn't need to happen for every single result.
        if (reportsWindow)
            reportsWindow->refreshChart();
    }

    if (historyWindow)
        historyWindow->updateHostLiveStatus(target, currentStatus, lastChangeText, uptime, responseTimeMs);
}

void MainWindow::writeLog(
    const QString& name,
    const QString& target,
    const QString& oldStatus,
    const QString& newStatus)
{
    QFile file(getLogFilePath());

    if(!file.open(QIODevice::Append | QIODevice::Text))
        return;

    QTextStream out(&file);

    out << QDateTime::currentDateTime().toString("dd-MM-yyyy hh:mm:ss")
        << " | " << name
        << " | " << target
        << " | " << oldStatus
        << " -> " << newStatus
        << "\n";

    file.close();
}

void MainWindow::on_txtSearch_textChanged(const QString &text)
{
    for(int row = 0; row < ui->tblIPs->rowCount(); row++)
    {
        bool match = false;

        for(int col = 0; col < 2; col++)
        {
            QTableWidgetItem *item = ui->tblIPs->item(row, col);

            if(item && item->text().contains(text, Qt::CaseInsensitive))
            {
                match = true;
                break;
            }
        }

        ui->tblIPs->setRowHidden(row, !match);
    }
}

void MainWindow::on_chkShowDownOnly_toggled(bool checked)
{
    for(int row = 0; row < ui->tblIPs->rowCount(); row++)
    {
        QString status = ui->tblIPs->item(row, ColStatus)->text();

        if(checked)
            ui->tblIPs->setRowHidden(row, status != "DOWN");
        else
            ui->tblIPs->setRowHidden(row, false);
    }
}

void MainWindow::on_cmbRefreshInterval_currentIndexChanged(int index)
{
    Q_UNUSED(index);

    if(!monitorTimer) return;
    if(!monitorTimer->isActive()) return;

    int interval = 5000;
    QString text = ui->cmbRefreshInterval->currentText();

    if(text == "1 sec") interval = 1000;
    else if(text == "5 sec") interval = 5000;
    else if(text == "10 sec") interval = 10000;
    else if(text == "15 sec") interval = 15000;
    else if(text == "30 sec") interval = 30000;
    else if(text == "60 sec") interval = 60000;

    monitorTimer->start(interval);
}

void MainWindow::on_btnReload_clicked()
{
    // Reload pulls the authoritative copy from the cloud (when connected)
    // before re-reading the local cache, so a change made on another machine
    // shows up here.
    const bool fromCloud = syncConfigFromFirebase();
    loadBranches();
    loadIPs();

    ui->lblLastUpdated->setText(
        "Reloaded: " + QDateTime::currentDateTime().toString("dd-MM-yyyy hh:mm:ss"));

    ui->lblMonitoringStatus->setText(fromCloud ? "Reloaded from Firebase"
                                               : "IP list reloaded");
}

void MainWindow::on_tblIPs_cellDoubleClicked(int row, int column)
{
    Q_UNUSED(column);

    HostEntry oldEntry = entryFromRow(row);

    AddIPDialog dialog(this);
    dialog.setName(oldEntry.name);
    dialog.setIP(oldEntry.target);
    dialog.setType(oldEntry.type);
    dialog.setExtra(oldEntry.extra);
    dialog.setAvailableGroups(getAllBranches());
    dialog.setGroup(oldEntry.group);

    if (dialog.exec() != QDialog::Accepted)
        return;

    HostEntry newEntry;
    newEntry.name = dialog.getName();
    newEntry.target = dialog.getIP();
    newEntry.type = dialog.getType();
    newEntry.extra = dialog.getExtra();
    newEntry.group = dialog.getGroup();   // updateHostByTarget normalizes this

    QString error;
    if (!updateHostByTarget(oldEntry.target, newEntry, &error))
        QMessageBox::warning(this, "Couldn't Update Host", error);
}

bool MainWindow::updateHostByTarget(const QString &oldTarget, const HostEntry &newEntryIn, QString *errorOut)
{
    int row = findRowForTarget(oldTarget);
    if (row < 0)
    {
        if (errorOut) *errorOut = "That host no longer exists.";
        return false;
    }

    HostEntry newEntry = newEntryIn;
    newEntry.name = newEntry.name.trimmed();
    newEntry.target = newEntry.target.trimmed();
    newEntry.group = normalizeBranchPath(newEntry.group);
    if (newEntry.group.isEmpty())
        newEntry.group = GROUP_OTHER;

    if (newEntry.name.isEmpty() || newEntry.target.isEmpty())
    {
        if (errorOut) *errorOut = "Name and target can't be empty.";
        return false;
    }

    const bool targetChanged = (oldTarget != newEntry.target);

    // Duplicate-target guard: if the target changed to one that already
    // belongs to a different row, refuse - two rows sharing a target would
    // make findRowForTarget()/updateEntryInFile() ambiguous from then on.
    if (targetChanged)
    {
        int existing = findRowForTarget(newEntry.target);
        if (existing >= 0 && existing != row)
        {
            if (errorOut)
                *errorOut = QString("A host with target \"%1\" already exists.").arg(newEntry.target);
            return false;
        }
    }

    ensureBranchExists(newEntry.group);
    saveBranches();

    updateEntryInFile(oldTarget, newEntry);

    if (targetChanged)
    {
        previousStatus.remove(oldTarget);
        checkHistory.remove(oldTarget);
        lastNotifyTime.remove(oldTarget);
    }

    applyEntryToRow(row, newEntry, targetChanged);
    reapplySortIfAny();
    notifyHistoryWindowHostsChanged();

    // Drop the old live-status node when the target (its key) changed, then
    // mirror the updated config to the cloud.
    if (targetChanged && firebase && firebase->isReady())
        firebase->removeHost(oldTarget);
    publishConfigToFirebase();

    ui->lblMonitoringStatus->setText("Device Updated");
    return true;
}

void MainWindow::recheckHost(const QString &target)
{
    int row = findRowForTarget(target);
    if (row < 0)
        return;

    // Balanced against onCheckResult()'s decrement: bumping pendingResults by
    // one (and asserting checkInProgress) means a one-off re-check settles the
    // bookkeeping back to zero cleanly whether or not a full round is already
    // mid-flight.
    checkInProgress = true;
    pendingResults += 1;

    ui->lblMonitoringStatus->setText("Checking host...");
    monitorHostAsync(entryFromRow(row));
}

bool MainWindow::hostEntryForTarget(const QString &target, HostEntry *out) const
{
    int row = findRowForTarget(target);
    if (row < 0)
        return false;

    if (out)
        *out = entryFromRow(row);

    return true;
}

void MainWindow::updateEntryInFile(
    const QString& oldTarget,
    const HostEntry &newEntry)
{
    QFile file(getIPsFilePath());

    if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QStringList lines;
    QTextStream in(&file);

    while(!in.atEnd())
    {
        QString line = in.readLine();
        QStringList parts = line.split(",");

        if(parts.size() < 2)
        {
            lines.append(line);
            continue;
        }

        if(parts[1].trimmed() == oldTarget)
        {
            lines.append(newEntry.name + "," + newEntry.target + "," +
                         monitorTypeToString(newEntry.type) + "," + newEntry.extra + "," +
                         newEntry.group);
        }
        else
        {
            lines.append(line);
        }
    }

    file.close();

    if(!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;

    QTextStream out(&file);

    for(const QString &line : lines)
        out << line << "\n";

    file.close();
}

QString MainWindow::getIPsFilePath()
{
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + "/ips.txt";
}

QString MainWindow::getLogFilePath()
{
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + "/logs.txt";
}

void MainWindow::on_btnAutoRefresh_clicked()
{
    if (monitorTimer->isActive())
    {
        on_btnStopMonitoring_clicked();
    }
    else
    {
        on_btnStartMonitoring_clicked();
    }
}
