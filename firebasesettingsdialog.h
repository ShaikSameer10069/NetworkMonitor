#ifndef FIREBASESETTINGSDIALOG_H
#define FIREBASESETTINGSDIALOG_H

#include <QDialog>
#include <QString>

class FirebasePublisher;
class QCheckBox;
class QLineEdit;
class QLabel;

// Plain-data view of what lives in firebase.ini's [firebase] group. MainWindow
// owns loading/saving it; this dialog just edits a copy.
struct FirebaseConfig
{
    bool enabled = false;
    QString databaseUrl;
    QString authToken;   // optional ?auth= value (RTDB secret or ID token)
    QString rootPath = "network_monitor";
};

// Small in-code (no .ui) dialog for configuring Firebase publishing from the
// GUI instead of hand-editing firebase.ini. On accept, config() returns the
// edited values; the caller persists them and re-initializes the publisher.
class FirebaseSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    FirebaseSettingsDialog(const FirebaseConfig &current,
                           const FirebasePublisher *publisher,
                           QWidget *parent = nullptr);

    FirebaseConfig config() const;

private:
    QCheckBox *m_enabled = nullptr;
    QLineEdit *m_databaseUrl = nullptr;
    QLineEdit *m_authToken = nullptr;
    QLineEdit *m_rootPath = nullptr;
    QLabel *m_statusLine = nullptr;
};

#endif // FIREBASESETTINGSDIALOG_H
