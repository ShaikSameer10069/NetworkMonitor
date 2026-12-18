#ifndef REMOTEACCESSWINDOW_H
#define REMOTEACCESSWINDOW_H

#include <QWidget>

class RemoteApiServer;
class FirebasePublisher;
class MainWindow;
class QCheckBox;
class QSpinBox;
class QPushButton;
class QLabel;
class QVBoxLayout;

// Fourth tab in MainWindow's tab bar: lets the person turn the embedded
// RemoteApiServer on/off, pick its port, see this machine's addresses and
// the access token, and copy a ready-to-open link for their phone.
//
// It also hosts the Firebase Cloud Sync controls (moved here from the window
// header): the connection state, a button to open the settings dialog, and an
// "Upload All History" button that mirrors the full local UP/DOWN log to the
// database's <root>/history node.
class RemoteAccessWindow : public QWidget
{
    Q_OBJECT

public:
    explicit RemoteAccessWindow(RemoteApiServer *server,
                                FirebasePublisher *firebase,
                                MainWindow *owner,
                                QWidget *parent = nullptr);

private slots:
    void onEnabledToggled(bool enabled);
    void onApplyPortClicked();
    void onRegenerateTokenClicked();
    void onCopyTokenClicked();
    void onServerStatusChanged();

    // Firebase card.
    void onFirebaseConfigureClicked();
    void onUploadHistoryClicked();
    void refreshFirebaseStatus();

private:
    RemoteApiServer *server;
    FirebasePublisher *firebase = nullptr;
    MainWindow *owner = nullptr;

    QCheckBox *chkEnabled = nullptr;
    QLabel *lblStatus = nullptr;
    QSpinBox *spinPort = nullptr;
    QPushButton *btnApplyPort = nullptr;
    QLabel *lblToken = nullptr;
    QPushButton *btnCopyToken = nullptr;
    QPushButton *btnRegenerateToken = nullptr;
    QVBoxLayout *addressListLayout = nullptr;
    QWidget *addressListContainer = nullptr;

    QLabel *lblFirebaseStatus = nullptr;
    QPushButton *btnFirebaseSettings = nullptr;
    QPushButton *btnUploadHistory = nullptr;

    void buildUi();
    void applyTheme();
    void refreshFromServer();
    void rebuildAddressList();
};

#endif // REMOTEACCESSWINDOW_H
