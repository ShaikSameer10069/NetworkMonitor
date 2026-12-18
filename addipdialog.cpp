#include "addipdialog.h"
#include "ui_addipdialog.h"
#include <QMessageBox>

AddIPDialog::AddIPDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::AddIPDialog)
{
    ui->setupUi(this);

    connect(ui->cmbType, &QComboBox::currentIndexChanged,
            this, &AddIPDialog::onTypeChanged);

    updateExtraFieldForType();
}

AddIPDialog::~AddIPDialog()
{
    delete ui;
}

QString AddIPDialog::getName() const
{
    return ui->txtName->text().trimmed();
}

QString AddIPDialog::getIP() const
{
    return ui->txtIP->text().trimmed();
}

MonitorType AddIPDialog::getType() const
{
    return monitorTypeFromString(ui->cmbType->currentText());
}

QString AddIPDialog::getExtra() const
{
    return ui->txtExtra->text().trimmed();
}

QString AddIPDialog::getGroup() const
{
    QString group = ui->cmbGroup->currentText().trimmed();
    return group.isEmpty() ? "Rooms / Other" : group;
}

void AddIPDialog::setName(const QString& name)
{
    ui->txtName->setText(name);
}

void AddIPDialog::setIP(const QString& ip)
{
    ui->txtIP->setText(ip);
}

void AddIPDialog::setType(MonitorType type)
{
    ui->cmbType->setCurrentText(monitorTypeToString(type));
    updateExtraFieldForType();
}

void AddIPDialog::setExtra(const QString& extra)
{
    ui->txtExtra->setText(extra);
}

void AddIPDialog::setGroup(const QString& group)
{
    ui->cmbGroup->setCurrentText(group);
}

void AddIPDialog::setAvailableGroups(const QStringList &groups)
{
    // Keep whatever value is already showing (from setGroup(), or just
    // typed in by hand) so this can be called either before or after
    // setGroup() without one undoing the other.
    QString current = ui->cmbGroup->currentText();

    ui->cmbGroup->clear();
    ui->cmbGroup->addItems(groups);

    if (!current.isEmpty())
        ui->cmbGroup->setCurrentText(current);
}

void AddIPDialog::onTypeChanged(int index)
{
    Q_UNUSED(index);
    updateExtraFieldForType();
}

void AddIPDialog::updateExtraFieldForType()
{
    MonitorType type = monitorTypeFromString(ui->cmbType->currentText());

    switch (type)
    {
    case MonitorType::TcpPort:
        ui->lblExtra->setText("Port:");
        ui->txtExtra->setPlaceholderText("e.g. 443, 3389, 22");
        ui->txtExtra->setEnabled(true);
        break;
    case MonitorType::Http:
        ui->lblExtra->setText("Full URL:");
        ui->txtExtra->setPlaceholderText("Leave blank to use http://<host>");
        ui->txtExtra->setEnabled(true);
        break;
    case MonitorType::Ping:
    default:
        ui->lblExtra->setText("Port:");
        ui->txtExtra->setPlaceholderText("Not needed for Ping");
        ui->txtExtra->clear();
        ui->txtExtra->setEnabled(false);
        break;
    }
}

void AddIPDialog::on_btnSave_clicked()
{
    if (ui->txtName->text().trimmed().isEmpty())
    {
        QMessageBox::warning(this, "Missing info", "Please enter a device name.");
        return;
    }

    if (ui->txtIP->text().trimmed().isEmpty())
    {
        QMessageBox::warning(this, "Missing info", "Please enter an IP address or host.");
        return;
    }

    MonitorType type = getType();

    if (type == MonitorType::TcpPort)
    {
        bool ok = false;
        int port = ui->txtExtra->text().trimmed().toInt(&ok);

        if (!ok || port <= 0 || port > 65535)
        {
            QMessageBox::warning(this, "Invalid port",
                                  "Please enter a valid port number (1-65535).");
            return;
        }
    }

    accept();
}

void AddIPDialog::on_btnCancel_clicked()
{
    reject();
}
