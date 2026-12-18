#include "remoteaccesswindow.h"
#include "remoteapiserver.h"
#include "firebasepublisher.h"
#include "mainwindow.h"
#include "theme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QCheckBox>
#include <QSpinBox>
#include <QPushButton>
#include <QFont>
#include <QApplication>
#include <QClipboard>
#include <QLayoutItem>
#include <QMessageBox>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QVector>
#include <QMap>
#include <QStringList>

RemoteAccessWindow::RemoteAccessWindow(RemoteApiServer *server,
                                       FirebasePublisher *firebase,
                                       MainWindow *owner,
                                       QWidget *parent)
    : QWidget(parent)
    , server(server)
    , firebase(firebase)
    , owner(owner)
{
    setMinimumSize(700, 520);

    buildUi();
    applyTheme(); // also does the initial refreshFromServer() (see below)

    connect(server, &RemoteApiServer::statusChanged, this, &RemoteAccessWindow::onServerStatusChanged);
    connect(ThemeManager::instance(), &ThemeManager::changed, this, [this] { applyTheme(); });

    // Keep the Firebase card's state line live without polling.
    if (firebase)
        connect(firebase, &FirebasePublisher::stateChanged,
                this, [this](FirebaseState){ refreshFirebaseStatus(); });
}

void RemoteAccessWindow::buildUi()
{
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(18);

    // ===== Server card =====
    QFrame *serverCard = new QFrame(this);
    serverCard->setObjectName("reportCard");
    QVBoxLayout *serverLayout = new QVBoxLayout(serverCard);
    serverLayout->setContentsMargins(20, 16, 20, 18);
    serverLayout->setSpacing(10);

    QLabel *serverTitle = new QLabel(QString::fromUtf8("\xF0\x9F\x93\xA1  Remote Access Server"), serverCard);
    serverTitle->setObjectName("cardTitle");

    QLabel *serverHint = new QLabel(
        "Turn this on to let the companion phone dashboard fetch live status from this computer. "
        "This computer needs to be on and NetworkMonitor running for your phone to see anything.",
        serverCard);
    serverHint->setObjectName("cardHint");
    serverHint->setWordWrap(true);

    chkEnabled = new QCheckBox("Enable remote access", serverCard);
    connect(chkEnabled, &QCheckBox::toggled, this, &RemoteAccessWindow::onEnabledToggled);

    lblStatus = new QLabel(serverCard);

    QHBoxLayout *portRow = new QHBoxLayout();
    portRow->setSpacing(8);
    QLabel *portLabel = new QLabel("Port:", serverCard);
    portLabel->setObjectName("fieldLabel");
    spinPort = new QSpinBox(serverCard);
    spinPort->setRange(1024, 65535);
    btnApplyPort = new QPushButton("Apply", serverCard);
    btnApplyPort->setObjectName("refreshBtn");
    btnApplyPort->setCursor(Qt::PointingHandCursor);
    connect(btnApplyPort, &QPushButton::clicked, this, &RemoteAccessWindow::onApplyPortClicked);

    portRow->addWidget(portLabel);
    portRow->addWidget(spinPort);
    portRow->addWidget(btnApplyPort);
    portRow->addStretch();

    serverLayout->addWidget(serverTitle);
    serverLayout->addWidget(serverHint);
    serverLayout->addWidget(chkEnabled);
    serverLayout->addWidget(lblStatus);
    serverLayout->addLayout(portRow);

    // ===== Connect card =====
    QFrame *connectCard = new QFrame(this);
    connectCard->setObjectName("reportCard");
    QVBoxLayout *connectLayout = new QVBoxLayout(connectCard);
    connectLayout->setContentsMargins(20, 16, 20, 18);
    connectLayout->setSpacing(10);

    QLabel *connectTitle = new QLabel(QString::fromUtf8("\xF0\x9F\x93\xB1  Connect Your Phone"), connectCard);
    connectTitle->setObjectName("cardTitle");

    QLabel *connectHint = new QLabel(
        "On the same Wi-Fi as this PC, open one of these links in your phone's browser, then use "
        "\"Add to Home Screen\" for an app-like icon. To check status from outside this network too "
        "(mobile data, a different Wi-Fi, etc.), install a free tool like Tailscale on both this PC "
        "and your phone first - it gives this computer a private address reachable from anywhere, "
        "without opening anything up to the public internet.",
        connectCard);
    connectHint->setObjectName("cardHint");
    connectHint->setWordWrap(true);

    addressListContainer = new QWidget(connectCard);
    addressListLayout = new QVBoxLayout(addressListContainer);
    addressListLayout->setContentsMargins(0, 4, 0, 4);
    addressListLayout->setSpacing(6);

    QHBoxLayout *tokenRow = new QHBoxLayout();
    tokenRow->setSpacing(8);
    QLabel *tokenCaption = new QLabel("Access token:", connectCard);
    tokenCaption->setObjectName("fieldLabel");
    lblToken = new QLabel(connectCard);
    lblToken->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont mono = lblToken->font();
    mono.setFamily("Consolas");
    lblToken->setFont(mono);

    btnCopyToken = new QPushButton("Copy", connectCard);
    btnCopyToken->setObjectName("refreshBtn");
    btnCopyToken->setCursor(Qt::PointingHandCursor);
    connect(btnCopyToken, &QPushButton::clicked, this, &RemoteAccessWindow::onCopyTokenClicked);

    btnRegenerateToken = new QPushButton("Regenerate", connectCard);
    btnRegenerateToken->setObjectName("refreshBtn");
    btnRegenerateToken->setCursor(Qt::PointingHandCursor);
    connect(btnRegenerateToken, &QPushButton::clicked, this, &RemoteAccessWindow::onRegenerateTokenClicked);

    tokenRow->addWidget(tokenCaption);
    tokenRow->addWidget(lblToken, 1);
    tokenRow->addWidget(btnCopyToken);
    tokenRow->addWidget(btnRegenerateToken);

    connectLayout->addWidget(connectTitle);
    connectLayout->addWidget(connectHint);
    connectLayout->addWidget(addressListContainer);
    connectLayout->addLayout(tokenRow);

    // ===== Firebase Cloud Sync card =====
    // Moved here from the window header. Mirrors live status to a Firebase
    // Realtime Database so the picture can be viewed remotely, and lets the
    // person push the whole local UP/DOWN log up in one go.
    QFrame *firebaseCard = new QFrame(this);
    firebaseCard->setObjectName("reportCard");
    QVBoxLayout *firebaseLayout = new QVBoxLayout(firebaseCard);
    firebaseLayout->setContentsMargins(20, 16, 20, 18);
    firebaseLayout->setSpacing(10);

    QLabel *firebaseTitle = new QLabel(QString::fromUtf8("\xE2\x98\x81\xEF\xB8\x8F  Firebase Cloud Sync"), firebaseCard);
    firebaseTitle->setObjectName("cardTitle");

    QLabel *firebaseHint = new QLabel(
        "Mirror every host's live UP/DOWN status to a Firebase Realtime Database so it can be "
        "viewed from a phone or web page. \"Upload All History\" pushes the complete change log "
        "(every time a host went down and came back up) to the database's history node.",
        firebaseCard);
    firebaseHint->setObjectName("cardHint");
    firebaseHint->setWordWrap(true);

    lblFirebaseStatus = new QLabel(firebaseCard);

    QHBoxLayout *firebaseBtnRow = new QHBoxLayout();
    firebaseBtnRow->setSpacing(8);

    btnFirebaseSettings = new QPushButton("Configure\xE2\x80\xA6", firebaseCard);
    btnFirebaseSettings->setObjectName("refreshBtn");
    btnFirebaseSettings->setCursor(Qt::PointingHandCursor);
    connect(btnFirebaseSettings, &QPushButton::clicked, this, &RemoteAccessWindow::onFirebaseConfigureClicked);

    btnUploadHistory = new QPushButton("Upload All History", firebaseCard);
    btnUploadHistory->setObjectName("refreshBtn");
    btnUploadHistory->setCursor(Qt::PointingHandCursor);
    connect(btnUploadHistory, &QPushButton::clicked, this, &RemoteAccessWindow::onUploadHistoryClicked);

    firebaseBtnRow->addWidget(btnFirebaseSettings);
    firebaseBtnRow->addWidget(btnUploadHistory);
    firebaseBtnRow->addStretch();

    firebaseLayout->addWidget(firebaseTitle);
    firebaseLayout->addWidget(firebaseHint);
    firebaseLayout->addWidget(lblFirebaseStatus);
    firebaseLayout->addLayout(firebaseBtnRow);

    outer->addWidget(serverCard);
    outer->addWidget(connectCard);
    outer->addWidget(firebaseCard);
    outer->addStretch(1);
}

void RemoteAccessWindow::applyTheme()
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
        QCheckBox {
            spacing: 8px;
            padding: 4px 0;
        }
        QCheckBox::indicator {
            width: 18px;
            height: 18px;
            border-radius: 4px;
            border: 1px solid %borderStrong%;
            background-color: %surface%;
        }
        QCheckBox::indicator:checked {
            background-color: %accent%;
            border-color: %accent%;
        }
        QSpinBox {
            background-color: %surface%;
            border: 1px solid %border%;
            border-radius: 6px;
            padding: 5px 8px;
            color: %text%;
            min-width: 80px;
        }
        QSpinBox:focus { border: 1px solid %accent%; }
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
    )");

    const QVector<QPair<QString, QColor>> tokens = {
        { "%cardHover%",    p.cardHover },
        { "%card%",         p.card },
        { "%borderStrong%", p.borderStrong },
        { "%border%",       p.border },
        { "%textMuted%",    p.textMuted },
        { "%text%",         p.text },
        { "%accent%",       p.accent },
        { "%surface%",      p.surface },
    };

    for (const auto &t : tokens)
        qss.replace(t.first, t.second.name(QColor::HexRgb));

    setStyleSheet(qss);

    // Status label color depends on live state, not just the theme - redraw
    // it too so a theme flip doesn't leave a stale color behind.
    refreshFromServer();
    refreshFirebaseStatus();
}

void RemoteAccessWindow::refreshFromServer()
{
    chkEnabled->blockSignals(true);
    chkEnabled->setChecked(server->enabledSetting());
    chkEnabled->blockSignals(false);

    spinPort->blockSignals(true);
    spinPort->setValue(server->port());
    spinPort->blockSignals(false);

    const Palette &pal = theme();

    if (server->isRunning())
    {
        lblStatus->setText(QString::fromUtf8("\xE2\x97\x8F Running on port %1").arg(server->port()));
        lblStatus->setStyleSheet(QString("color: %1;").arg(pal.up.name(QColor::HexRgb)));
    }
    else if (server->enabledSetting())
    {
        const QString err = server->lastError();
        lblStatus->setText(QString::fromUtf8("\xE2\x97\x8F Not running%1")
            .arg(err.isEmpty() ? QString() : (" - " + err)));
        lblStatus->setStyleSheet(QString("color: %1;").arg(pal.down.name(QColor::HexRgb)));
    }
    else
    {
        lblStatus->setText(QString::fromUtf8("\xE2\x97\x8F Stopped"));
        lblStatus->setStyleSheet(QString("color: %1;").arg(pal.textMuted.name(QColor::HexRgb)));
    }

    lblToken->setText(server->token());

    rebuildAddressList();
}

void RemoteAccessWindow::rebuildAddressList()
{
    QLayoutItem *item;
    while ((item = addressListLayout->takeAt(0)) != nullptr)
    {
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }

    const QStringList addresses = RemoteApiServer::localIPv4Addresses();
    const quint16 p = server->port();
    const QString tok = server->token();

    if (addresses.isEmpty())
    {
        QLabel *none = new QLabel("No network connection detected on this computer right now.", addressListContainer);
        none->setObjectName("cardHint");
        addressListLayout->addWidget(none);
        return;
    }

    for (const QString &addr : addresses)
    {
        QWidget *row = new QWidget(addressListContainer);
        QHBoxLayout *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);

        const QString displayUrl = QString("http://%1:%2/").arg(addr).arg(p);
        QLabel *urlLabel = new QLabel(displayUrl, row);
        urlLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

        QPushButton *copyBtn = new QPushButton("Copy Setup Link", row);
        copyBtn->setObjectName("refreshBtn");
        copyBtn->setCursor(Qt::PointingHandCursor);

        // Bundles the token into the link so opening it on the phone can
        // auto-fill setup instead of the person having to type the token
        // in by hand (see app.js's use of the URL's own query string).
        const QString setupLink = QString("http://%1:%2/?token=%3").arg(addr).arg(p).arg(tok);
        connect(copyBtn, &QPushButton::clicked, this, [setupLink]() {
            QApplication::clipboard()->setText(setupLink);
        });

        rowLayout->addWidget(urlLabel, 1);
        rowLayout->addWidget(copyBtn);

        addressListLayout->addWidget(row);
    }
}

void RemoteAccessWindow::onEnabledToggled(bool enabled)
{
    server->setEnabled(enabled);
}

void RemoteAccessWindow::onApplyPortClicked()
{
    server->setPort(quint16(spinPort->value()));
}

void RemoteAccessWindow::onRegenerateTokenClicked()
{
    server->regenerateToken();
}

void RemoteAccessWindow::onCopyTokenClicked()
{
    QApplication::clipboard()->setText(server->token());
}

void RemoteAccessWindow::onServerStatusChanged()
{
    refreshFromServer();
}

// Reflects the publisher's current state in the Firebase card's status line,
// colouring it green/red/grey like the server status above.
void RemoteAccessWindow::refreshFirebaseStatus()
{
    if (!lblFirebaseStatus)
        return;

    const Palette &pal = theme();
    QString text;
    QColor colour;

    const FirebaseState st = firebase ? firebase->state() : FirebaseState::Disabled;
    switch (st)
    {
    case FirebaseState::Connected:
        text = QString::fromUtf8("\xE2\x97\x8F Connected - publishing live status");
        colour = pal.up;
        break;
    case FirebaseState::Error:
        text = QString::fromUtf8("\xE2\x97\x8F Error: %1")
                   .arg(firebase ? firebase->lastError() : QString("unknown"));
        colour = pal.down;
        break;
    case FirebaseState::Unsupported:
        text = QString::fromUtf8("\xE2\x97\x8F Not available");
        colour = pal.textMuted;
        break;
    case FirebaseState::Disabled:
    default:
        text = QString::fromUtf8("\xE2\x97\x8F Disabled - click Configure to set up cloud sync");
        colour = pal.textMuted;
        break;
    }

    lblFirebaseStatus->setText(text);
    lblFirebaseStatus->setStyleSheet(QString("color: %1;").arg(colour.name(QColor::HexRgb)));

    // Uploading history only makes sense once the database is reachable.
    if (btnUploadHistory)
        btnUploadHistory->setEnabled(firebase && firebase->isReady());
}

void RemoteAccessWindow::onFirebaseConfigureClicked()
{
    if (owner)
        owner->openFirebaseSettings();
    // The publisher emits stateChanged after the dialog re-applies settings,
    // which refreshes the status line; refresh once more in case nothing
    // changed (e.g. the person cancelled) so the button enablement is right.
    refreshFirebaseStatus();
}

// Parses the local log (same "dd-MM-yyyy hh:mm:ss | name | target | old -> new"
// format the History/Reports tabs read) and hands the full transition list to
// the publisher, which mirrors it to <root>/history in one blocking write.
void RemoteAccessWindow::onUploadHistoryClicked()
{
    if (!firebase || !firebase->isReady())
    {
        QMessageBox::warning(this, "Firebase",
            "Firebase isn't connected yet. Click \"Configure\xE2\x80\xA6\" to enable it and enter "
            "your database URL first.");
        return;
    }

    // Map each host target to its branch/group so the uploaded history can be
    // grouped the same way the app shows it.
    QMap<QString, QString> groupByTarget;
    if (owner)
        for (const HostEntry &e : owner->getAllHostEntries())
            groupByTarget.insert(e.target, e.group);

    QVector<FbHistoryEntry> entries;
    QFile file(owner ? owner->getLogFilePath() : QString());
    if (file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        QTextStream in(&file);
        while (!in.atEnd())
        {
            const QString line = in.readLine();
            // Format: "dd-MM-yyyy hh:mm:ss | name | target | oldStatus -> newStatus"
            const QStringList parts = line.split(" | ");
            if (parts.size() < 4)
                continue;

            const QDateTime t = QDateTime::fromString(parts[0].trimmed(), "dd-MM-yyyy hh:mm:ss");
            const QStringList statusParts = parts[3].split("->");
            if (statusParts.size() < 2 || !t.isValid())
                continue;

            FbHistoryEntry e;
            e.at     = parts[0].trimmed();
            e.atMs   = t.toMSecsSinceEpoch();
            e.name   = parts[1].trimmed();
            e.target = parts[2].trimmed();
            e.from   = statusParts[0].trimmed();
            e.to     = statusParts[1].trimmed();
            e.group  = groupByTarget.value(e.target);
            entries.append(e);
        }
        file.close();
    }

    if (entries.isEmpty())
    {
        QMessageBox::information(this, "Upload All History",
            "There's no status-change history in the local log to upload yet. History is "
            "recorded as hosts go up and down while monitoring runs.");
        return;
    }

    btnUploadHistory->setEnabled(false);
    btnUploadHistory->setText("Uploading\xE2\x80\xA6");
    QApplication::processEvents();

    QString err;
    const bool ok = firebase->uploadHistory(entries, &err);

    btnUploadHistory->setText("Upload All History");
    btnUploadHistory->setEnabled(firebase->isReady());

    if (ok)
        QMessageBox::information(this, "Upload All History",
            QString("Uploaded %1 status change%2 to the Firebase history node.")
                .arg(entries.size()).arg(entries.size() == 1 ? "" : "s"));
    else
        QMessageBox::warning(this, "Upload All History",
            "Could not upload history:\n\n" + err);
}
