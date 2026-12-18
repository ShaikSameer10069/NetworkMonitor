#include "firebasesettingsdialog.h"
#include "firebasepublisher.h"

#include <QVBoxLayout>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QCheckBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QFileDialog>

namespace {
// One place to describe the current connection state as text + colour, reused
// for the dialog's status line (and mirrored by MainWindow's header pill).
struct StateView { QString text; QString colour; };

StateView viewForState(FirebaseState s, const QString &err)
{
    switch (s)
    {
    case FirebaseState::Connected:
        return { QStringLiteral("Connected – publishing"), QStringLiteral("#1a7f37") };
    case FirebaseState::Error:
        return { QStringLiteral("Error: %1").arg(err.isEmpty() ? QStringLiteral("unknown") : err),
                 QStringLiteral("#cf222e") };
    case FirebaseState::Unsupported:
        return { QStringLiteral("Not available"), QStringLiteral("#9a6700") };
    case FirebaseState::Disabled:
    default:
        return { QStringLiteral("Disabled"), QStringLiteral("#57606a") };
    }
}
} // namespace

FirebaseSettingsDialog::FirebaseSettingsDialog(const FirebaseConfig &current,
                                               const FirebasePublisher *publisher,
                                               QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Firebase Settings"));
    setModal(true);
    setMinimumWidth(460);

    auto *root = new QVBoxLayout(this);

    auto *intro = new QLabel(
        tr("Mirror each host's live UP/DOWN status to a Firebase Realtime "
           "Database so it can be viewed remotely."), this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    // Current connection status.
    m_statusLine = new QLabel(this);
    m_statusLine->setWordWrap(true);
    if (publisher)
    {
        const StateView v = viewForState(publisher->state(), publisher->lastError());
        m_statusLine->setText(tr("Status: %1").arg(v.text));
        m_statusLine->setStyleSheet(QStringLiteral("font-weight:600; color:%1;").arg(v.colour));
    }
    root->addWidget(m_statusLine);

    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    m_enabled = new QCheckBox(tr("Enable Firebase publishing"), this);
    m_enabled->setChecked(current.enabled);
    form->addRow(QString(), m_enabled);

    m_databaseUrl = new QLineEdit(current.databaseUrl, this);
    m_databaseUrl->setPlaceholderText(
        QStringLiteral("https://your-project-default-rtdb.firebaseio.com"));
    form->addRow(tr("Database URL:"), m_databaseUrl);

    // Optional auth secret / token, appended to REST requests as ?auth=.
    // Leave empty when the database rules allow unauthenticated access.
    m_authToken = new QLineEdit(current.authToken, this);
    m_authToken->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    m_authToken->setPlaceholderText(tr("Database secret or ID token (optional)"));
    form->addRow(tr("Auth secret:"), m_authToken);

    m_rootPath = new QLineEdit(
        current.rootPath.isEmpty() ? QStringLiteral("network_monitor") : current.rootPath, this);
    form->addRow(tr("Root node:"), m_rootPath);

    root->addLayout(form);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

FirebaseConfig FirebaseSettingsDialog::config() const
{
    FirebaseConfig c;
    c.enabled     = m_enabled->isChecked();
    c.databaseUrl = m_databaseUrl->text().trimmed();
    c.authToken   = m_authToken->text().trimmed();
    c.rootPath    = m_rootPath->text().trimmed();
    if (c.rootPath.isEmpty())
        c.rootPath = QStringLiteral("network_monitor");
    return c;
}
