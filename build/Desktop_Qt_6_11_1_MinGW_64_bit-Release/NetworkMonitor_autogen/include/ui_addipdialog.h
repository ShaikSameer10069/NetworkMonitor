/********************************************************************************
** Form generated from reading UI file 'addipdialog.ui'
**
** Created by: Qt User Interface Compiler version 6.11.1
**
** WARNING! All changes made in this file will be lost when recompiling UI file!
********************************************************************************/

#ifndef UI_ADDIPDIALOG_H
#define UI_ADDIPDIALOG_H

#include <QtCore/QVariant>
#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpacerItem>
#include <QtWidgets/QVBoxLayout>

QT_BEGIN_NAMESPACE

class Ui_AddIPDialog
{
public:
    QVBoxLayout *verticalLayoutRoot;
    QLabel *label;
    QLineEdit *txtName;
    QLabel *label_2;
    QComboBox *cmbType;
    QLabel *label_3;
    QLineEdit *txtIP;
    QLabel *lblExtra;
    QLineEdit *txtExtra;
    QLabel *label_4;
    QComboBox *cmbGroup;
    QSpacerItem *verticalSpacer;
    QHBoxLayout *horizontalLayout;
    QPushButton *btnSave;
    QPushButton *btnCancel;

    void setupUi(QDialog *AddIPDialog)
    {
        if (AddIPDialog->objectName().isEmpty())
            AddIPDialog->setObjectName("AddIPDialog");
        AddIPDialog->resize(420, 460);
        AddIPDialog->setMinimumSize(QSize(380, 440));
        AddIPDialog->setStyleSheet(QString::fromUtf8("QDialog{\n"
"    background:#ffffff;\n"
"}\n"
"\n"
"QLineEdit, QComboBox{\n"
"    border:1px solid #cccccc;\n"
"    border-radius:4px;\n"
"    padding:5px;\n"
"    min-height:28px;\n"
"}\n"
"\n"
"QPushButton{\n"
"    min-height:32px;\n"
"    border:1px solid #cccccc;\n"
"    border-radius:4px;\n"
"}\n"
"\n"
"QPushButton:hover{\n"
"    background:#f0f0f0;\n"
"}"));
        verticalLayoutRoot = new QVBoxLayout(AddIPDialog);
        verticalLayoutRoot->setObjectName("verticalLayoutRoot");
        label = new QLabel(AddIPDialog);
        label->setObjectName("label");
        QFont font;
        font.setPointSize(12);
        font.setBold(true);
        label->setFont(font);

        verticalLayoutRoot->addWidget(label);

        txtName = new QLineEdit(AddIPDialog);
        txtName->setObjectName("txtName");

        verticalLayoutRoot->addWidget(txtName);

        label_2 = new QLabel(AddIPDialog);
        label_2->setObjectName("label_2");
        label_2->setFont(font);

        verticalLayoutRoot->addWidget(label_2);

        cmbType = new QComboBox(AddIPDialog);
        cmbType->addItem(QString());
        cmbType->addItem(QString());
        cmbType->addItem(QString());
        cmbType->setObjectName("cmbType");

        verticalLayoutRoot->addWidget(cmbType);

        label_3 = new QLabel(AddIPDialog);
        label_3->setObjectName("label_3");
        label_3->setFont(font);

        verticalLayoutRoot->addWidget(label_3);

        txtIP = new QLineEdit(AddIPDialog);
        txtIP->setObjectName("txtIP");

        verticalLayoutRoot->addWidget(txtIP);

        lblExtra = new QLabel(AddIPDialog);
        lblExtra->setObjectName("lblExtra");
        lblExtra->setFont(font);

        verticalLayoutRoot->addWidget(lblExtra);

        txtExtra = new QLineEdit(AddIPDialog);
        txtExtra->setObjectName("txtExtra");

        verticalLayoutRoot->addWidget(txtExtra);

        label_4 = new QLabel(AddIPDialog);
        label_4->setObjectName("label_4");
        label_4->setFont(font);

        verticalLayoutRoot->addWidget(label_4);

        cmbGroup = new QComboBox(AddIPDialog);
        cmbGroup->addItem(QString());
        cmbGroup->addItem(QString());
        cmbGroup->addItem(QString());
        cmbGroup->addItem(QString());
        cmbGroup->setObjectName("cmbGroup");
        cmbGroup->setEditable(true);

        verticalLayoutRoot->addWidget(cmbGroup);

        verticalSpacer = new QSpacerItem(20, 10, QSizePolicy::Policy::Minimum, QSizePolicy::Policy::Expanding);

        verticalLayoutRoot->addItem(verticalSpacer);

        horizontalLayout = new QHBoxLayout();
        horizontalLayout->setObjectName("horizontalLayout");
        btnSave = new QPushButton(AddIPDialog);
        btnSave->setObjectName("btnSave");

        horizontalLayout->addWidget(btnSave);

        btnCancel = new QPushButton(AddIPDialog);
        btnCancel->setObjectName("btnCancel");

        horizontalLayout->addWidget(btnCancel);


        verticalLayoutRoot->addLayout(horizontalLayout);


        retranslateUi(AddIPDialog);

        QMetaObject::connectSlotsByName(AddIPDialog);
    } // setupUi

    void retranslateUi(QDialog *AddIPDialog)
    {
        AddIPDialog->setWindowTitle(QCoreApplication::translate("AddIPDialog", "Add / Edit Host", nullptr));
        label->setText(QCoreApplication::translate("AddIPDialog", "Device Name:", nullptr));
        label_2->setText(QCoreApplication::translate("AddIPDialog", "Monitor Type:", nullptr));
        cmbType->setItemText(0, QCoreApplication::translate("AddIPDialog", "Ping", nullptr));
        cmbType->setItemText(1, QCoreApplication::translate("AddIPDialog", "TCP Port", nullptr));
        cmbType->setItemText(2, QCoreApplication::translate("AddIPDialog", "HTTP(S)", nullptr));

        label_3->setText(QCoreApplication::translate("AddIPDialog", "IP Address / Host:", nullptr));
        txtIP->setPlaceholderText(QCoreApplication::translate("AddIPDialog", "e.g. 192.168.1.1 or example.com", nullptr));
        lblExtra->setText(QCoreApplication::translate("AddIPDialog", "Port:", nullptr));
        txtExtra->setPlaceholderText(QCoreApplication::translate("AddIPDialog", "Only needed for TCP Port / HTTP(S)", nullptr));
        label_4->setText(QCoreApplication::translate("AddIPDialog", "Group / Branch:", nullptr));
        cmbGroup->setItemText(0, QCoreApplication::translate("AddIPDialog", "Lane", nullptr));
        cmbGroup->setItemText(1, QCoreApplication::translate("AddIPDialog", "AVC", nullptr));
        cmbGroup->setItemText(2, QCoreApplication::translate("AddIPDialog", "Cameras", nullptr));
        cmbGroup->setItemText(3, QCoreApplication::translate("AddIPDialog", "Rooms / Other", nullptr));

#if QT_CONFIG(tooltip)
        cmbGroup->setToolTip(QCoreApplication::translate("AddIPDialog", "Pick a branch or type a new one - it becomes its own group in the tree.", nullptr));
#endif // QT_CONFIG(tooltip)
        btnSave->setText(QCoreApplication::translate("AddIPDialog", "Save", nullptr));
        btnCancel->setText(QCoreApplication::translate("AddIPDialog", "Cancel", nullptr));
    } // retranslateUi

};

namespace Ui {
    class AddIPDialog: public Ui_AddIPDialog {};
} // namespace Ui

QT_END_NAMESPACE

#endif // UI_ADDIPDIALOG_H
