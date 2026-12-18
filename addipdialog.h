#ifndef ADDIPDIALOG_H
#define ADDIPDIALOG_H

#include <QDialog>
#include <QStringList>
#include "monitortype.h"

namespace Ui {
class AddIPDialog;
}

class AddIPDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AddIPDialog(QWidget *parent = nullptr);
    ~AddIPDialog();

    QString getName() const;
    QString getIP() const;
    MonitorType getType() const;
    QString getExtra() const;
    QString getGroup() const;

    void setName(const QString& name);
    void setIP(const QString& ip);
    void setType(MonitorType type);
    void setExtra(const QString& extra);
    void setGroup(const QString& group);

    // Repopulates the Group dropdown with the given branch paths (keeping
    // whatever value is currently shown, so call order vs setGroup()
    // doesn't matter). Called by whoever opens this dialog so the list
    // always reflects the real, current branch tree instead of a few
    // hardcoded suggestions.
    void setAvailableGroups(const QStringList &groups);

private slots:
    void on_btnSave_clicked();
    void on_btnCancel_clicked();
    void onTypeChanged(int index);

private:
    Ui::AddIPDialog *ui;
    void updateExtraFieldForType();
};

#endif
