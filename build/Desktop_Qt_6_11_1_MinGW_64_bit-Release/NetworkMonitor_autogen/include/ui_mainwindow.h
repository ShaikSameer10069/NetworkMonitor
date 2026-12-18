/********************************************************************************
** Form generated from reading UI file 'mainwindow.ui'
**
** Created by: Qt User Interface Compiler version 6.11.1
**
** WARNING! All changes made in this file will be lost when recompiling UI file!
********************************************************************************/

#ifndef UI_MAINWINDOW_H
#define UI_MAINWINDOW_H

#include <QtCore/QVariant>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QTableWidget>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

QT_BEGIN_NAMESPACE

class Ui_MainWindow
{
public:
    QWidget *centralwidget;
    QVBoxLayout *verticalLayoutMain;
    QFrame *frameHeader;
    QHBoxLayout *horizontalLayout;
    QLabel *lblLogo;
    QLabel *lblTitle;
    QFrame *frameUpCard;
    QGridLayout *gridLayout;
    QLabel *lblUpIcon;
    QLabel *lblUpText;
    QLabel *lblUpCount;
    QFrame *frameDownCard;
    QGridLayout *gridLayout_2;
    QLabel *lblDownIcon;
    QLabel *lblDownText;
    QLabel *lblDownCount;
    QFrame *frameTotalCard;
    QGridLayout *gridLayout_3;
    QLabel *lblTotalIcon;
    QLabel *lblTotalText;
    QLabel *lblTotalCount;
    QFrame *frameSearch;
    QHBoxLayout *layoutSearch;
    QLineEdit *txtSearch;
    QCheckBox *chkShowDownOnly;
    QPushButton *btnAutoRefresh;
    QComboBox *cmbRefreshInterval;
    QFrame *frameButtons;
    QHBoxLayout *layoutButtons;
    QPushButton *btnImportIP;
    QPushButton *btnExportIP;
    QPushButton *btnReload;
    QPushButton *btnStartMonitoring;
    QPushButton *btnStopMonitoring;
    QFrame *frameFooter;
    QHBoxLayout *layoutFooter;
    QLabel *lblLastUpdated;
    QLabel *lblMonitoringStatus;
    QTableWidget *tblIPs;
    QMenuBar *menubar;
    QStatusBar *statusbar;

    void setupUi(QMainWindow *MainWindow)
    {
        if (MainWindow->objectName().isEmpty())
            MainWindow->setObjectName("MainWindow");
        MainWindow->resize(1150, 820);
        MainWindow->setMinimumSize(QSize(820, 560));
        centralwidget = new QWidget(MainWindow);
        centralwidget->setObjectName("centralwidget");
        verticalLayoutMain = new QVBoxLayout(centralwidget);
        verticalLayoutMain->setObjectName("verticalLayoutMain");
        frameHeader = new QFrame(centralwidget);
        frameHeader->setObjectName("frameHeader");
        horizontalLayout = new QHBoxLayout(frameHeader);
        horizontalLayout->setObjectName("horizontalLayout");
        lblLogo = new QLabel(frameHeader);
        lblLogo->setObjectName("lblLogo");
        lblLogo->setMinimumSize(QSize(80, 80));
        lblLogo->setMaximumSize(QSize(120, 120));
        lblLogo->setAlignment(Qt::AlignmentFlag::AlignCenter);

        horizontalLayout->addWidget(lblLogo);

        lblTitle = new QLabel(frameHeader);
        lblTitle->setObjectName("lblTitle");
        QFont font;
        font.setPointSize(24);
        font.setBold(true);
        lblTitle->setFont(font);
        lblTitle->setAlignment(Qt::AlignmentFlag::AlignCenter);

        horizontalLayout->addWidget(lblTitle);

        frameUpCard = new QFrame(frameHeader);
        frameUpCard->setObjectName("frameUpCard");
        QSizePolicy sizePolicy(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Preferred);
        sizePolicy.setHorizontalStretch(0);
        sizePolicy.setVerticalStretch(0);
        sizePolicy.setHeightForWidth(frameUpCard->sizePolicy().hasHeightForWidth());
        frameUpCard->setSizePolicy(sizePolicy);
        gridLayout = new QGridLayout(frameUpCard);
        gridLayout->setObjectName("gridLayout");
        lblUpIcon = new QLabel(frameUpCard);
        lblUpIcon->setObjectName("lblUpIcon");
        QFont font1;
        font1.setPointSize(14);
        lblUpIcon->setFont(font1);
        lblUpIcon->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout->addWidget(lblUpIcon, 0, 0, 1, 1);

        lblUpText = new QLabel(frameUpCard);
        lblUpText->setObjectName("lblUpText");
        QFont font2;
        font2.setPointSize(12);
        font2.setBold(true);
        lblUpText->setFont(font2);
        lblUpText->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout->addWidget(lblUpText, 0, 1, 1, 1);

        lblUpCount = new QLabel(frameUpCard);
        lblUpCount->setObjectName("lblUpCount");
        QFont font3;
        font3.setPointSize(18);
        font3.setBold(true);
        lblUpCount->setFont(font3);
        lblUpCount->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout->addWidget(lblUpCount, 0, 2, 1, 1);


        horizontalLayout->addWidget(frameUpCard);

        frameDownCard = new QFrame(frameHeader);
        frameDownCard->setObjectName("frameDownCard");
        sizePolicy.setHeightForWidth(frameDownCard->sizePolicy().hasHeightForWidth());
        frameDownCard->setSizePolicy(sizePolicy);
        gridLayout_2 = new QGridLayout(frameDownCard);
        gridLayout_2->setObjectName("gridLayout_2");
        lblDownIcon = new QLabel(frameDownCard);
        lblDownIcon->setObjectName("lblDownIcon");
        lblDownIcon->setFont(font1);
        lblDownIcon->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_2->addWidget(lblDownIcon, 0, 0, 1, 1);

        lblDownText = new QLabel(frameDownCard);
        lblDownText->setObjectName("lblDownText");
        lblDownText->setFont(font2);
        lblDownText->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_2->addWidget(lblDownText, 0, 1, 1, 1);

        lblDownCount = new QLabel(frameDownCard);
        lblDownCount->setObjectName("lblDownCount");
        lblDownCount->setFont(font3);
        lblDownCount->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_2->addWidget(lblDownCount, 0, 2, 1, 1);


        horizontalLayout->addWidget(frameDownCard);

        frameTotalCard = new QFrame(frameHeader);
        frameTotalCard->setObjectName("frameTotalCard");
        sizePolicy.setHeightForWidth(frameTotalCard->sizePolicy().hasHeightForWidth());
        frameTotalCard->setSizePolicy(sizePolicy);
        gridLayout_3 = new QGridLayout(frameTotalCard);
        gridLayout_3->setObjectName("gridLayout_3");
        lblTotalIcon = new QLabel(frameTotalCard);
        lblTotalIcon->setObjectName("lblTotalIcon");
        lblTotalIcon->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_3->addWidget(lblTotalIcon, 0, 0, 1, 1);

        lblTotalText = new QLabel(frameTotalCard);
        lblTotalText->setObjectName("lblTotalText");
        lblTotalText->setFont(font2);
        lblTotalText->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_3->addWidget(lblTotalText, 0, 1, 1, 1);

        lblTotalCount = new QLabel(frameTotalCard);
        lblTotalCount->setObjectName("lblTotalCount");
        lblTotalCount->setFont(font3);
        lblTotalCount->setAlignment(Qt::AlignmentFlag::AlignCenter);

        gridLayout_3->addWidget(lblTotalCount, 0, 2, 1, 1);


        horizontalLayout->addWidget(frameTotalCard);


        verticalLayoutMain->addWidget(frameHeader);

        frameSearch = new QFrame(centralwidget);
        frameSearch->setObjectName("frameSearch");
        layoutSearch = new QHBoxLayout(frameSearch);
        layoutSearch->setObjectName("layoutSearch");
        txtSearch = new QLineEdit(frameSearch);
        txtSearch->setObjectName("txtSearch");
        txtSearch->setMinimumSize(QSize(0, 40));
        txtSearch->setMaximumSize(QSize(16777215, 40));

        layoutSearch->addWidget(txtSearch);

        chkShowDownOnly = new QCheckBox(frameSearch);
        chkShowDownOnly->setObjectName("chkShowDownOnly");

        layoutSearch->addWidget(chkShowDownOnly);

        btnAutoRefresh = new QPushButton(frameSearch);
        btnAutoRefresh->setObjectName("btnAutoRefresh");

        layoutSearch->addWidget(btnAutoRefresh);

        cmbRefreshInterval = new QComboBox(frameSearch);
        cmbRefreshInterval->addItem(QString());
        cmbRefreshInterval->addItem(QString());
        cmbRefreshInterval->addItem(QString());
        cmbRefreshInterval->addItem(QString());
        cmbRefreshInterval->addItem(QString());
        cmbRefreshInterval->setObjectName("cmbRefreshInterval");

        layoutSearch->addWidget(cmbRefreshInterval);


        verticalLayoutMain->addWidget(frameSearch);

        frameButtons = new QFrame(centralwidget);
        frameButtons->setObjectName("frameButtons");
        layoutButtons = new QHBoxLayout(frameButtons);
        layoutButtons->setObjectName("layoutButtons");
        btnImportIP = new QPushButton(frameButtons);
        btnImportIP->setObjectName("btnImportIP");

        layoutButtons->addWidget(btnImportIP);

        btnExportIP = new QPushButton(frameButtons);
        btnExportIP->setObjectName("btnExportIP");

        layoutButtons->addWidget(btnExportIP);

        btnReload = new QPushButton(frameButtons);
        btnReload->setObjectName("btnReload");

        layoutButtons->addWidget(btnReload);

        btnStartMonitoring = new QPushButton(frameButtons);
        btnStartMonitoring->setObjectName("btnStartMonitoring");

        layoutButtons->addWidget(btnStartMonitoring);

        btnStopMonitoring = new QPushButton(frameButtons);
        btnStopMonitoring->setObjectName("btnStopMonitoring");

        layoutButtons->addWidget(btnStopMonitoring);


        verticalLayoutMain->addWidget(frameButtons);

        frameFooter = new QFrame(centralwidget);
        frameFooter->setObjectName("frameFooter");
        layoutFooter = new QHBoxLayout(frameFooter);
        layoutFooter->setObjectName("layoutFooter");
        lblLastUpdated = new QLabel(frameFooter);
        lblLastUpdated->setObjectName("lblLastUpdated");

        layoutFooter->addWidget(lblLastUpdated);

        lblMonitoringStatus = new QLabel(frameFooter);
        lblMonitoringStatus->setObjectName("lblMonitoringStatus");

        layoutFooter->addWidget(lblMonitoringStatus);


        verticalLayoutMain->addWidget(frameFooter);

        tblIPs = new QTableWidget(centralwidget);
        if (tblIPs->columnCount() < 6)
            tblIPs->setColumnCount(6);
        QTableWidgetItem *__qtablewidgetitem = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(0, __qtablewidgetitem);
        QTableWidgetItem *__qtablewidgetitem1 = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(1, __qtablewidgetitem1);
        QTableWidgetItem *__qtablewidgetitem2 = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(2, __qtablewidgetitem2);
        QTableWidgetItem *__qtablewidgetitem3 = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(3, __qtablewidgetitem3);
        QTableWidgetItem *__qtablewidgetitem4 = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(4, __qtablewidgetitem4);
        QTableWidgetItem *__qtablewidgetitem5 = new QTableWidgetItem();
        tblIPs->setHorizontalHeaderItem(5, __qtablewidgetitem5);
        tblIPs->setObjectName("tblIPs");
        QSizePolicy sizePolicy1(QSizePolicy::Policy::Expanding, QSizePolicy::Policy::Expanding);
        sizePolicy1.setHorizontalStretch(0);
        sizePolicy1.setVerticalStretch(1);
        sizePolicy1.setHeightForWidth(tblIPs->sizePolicy().hasHeightForWidth());
        tblIPs->setSizePolicy(sizePolicy1);

        verticalLayoutMain->addWidget(tblIPs);

        MainWindow->setCentralWidget(centralwidget);
        menubar = new QMenuBar(MainWindow);
        menubar->setObjectName("menubar");
        menubar->setGeometry(QRect(0, 0, 1300, 22));
        MainWindow->setMenuBar(menubar);
        statusbar = new QStatusBar(MainWindow);
        statusbar->setObjectName("statusbar");
        MainWindow->setStatusBar(statusbar);

        retranslateUi(MainWindow);

        QMetaObject::connectSlotsByName(MainWindow);
    } // setupUi

    void retranslateUi(QMainWindow *MainWindow)
    {
        MainWindow->setWindowTitle(QCoreApplication::translate("MainWindow", "Network IP Availability Monitor", nullptr));
        lblLogo->setText(QCoreApplication::translate("MainWindow", "LOGO", nullptr));
        lblTitle->setText(QCoreApplication::translate("MainWindow", "Network IP Availability Monitor", nullptr));
        lblUpIcon->setText(QString());
        lblUpText->setText(QCoreApplication::translate("MainWindow", "UP", nullptr));
        lblUpCount->setText(QCoreApplication::translate("MainWindow", "0", nullptr));
        lblDownIcon->setText(QString());
        lblDownText->setText(QCoreApplication::translate("MainWindow", "Down", nullptr));
        lblDownCount->setText(QCoreApplication::translate("MainWindow", "0", nullptr));
        lblTotalIcon->setText(QString());
        lblTotalText->setText(QCoreApplication::translate("MainWindow", "Total", nullptr));
        lblTotalCount->setText(QCoreApplication::translate("MainWindow", "0", nullptr));
        txtSearch->setPlaceholderText(QCoreApplication::translate("MainWindow", "Search by name or IP address...", nullptr));
        chkShowDownOnly->setText(QCoreApplication::translate("MainWindow", "Show only down", nullptr));
        btnAutoRefresh->setText(QCoreApplication::translate("MainWindow", "Auto Refresh", nullptr));
        cmbRefreshInterval->setItemText(0, QCoreApplication::translate("MainWindow", "5 sec", nullptr));
        cmbRefreshInterval->setItemText(1, QCoreApplication::translate("MainWindow", "10 sec", nullptr));
        cmbRefreshInterval->setItemText(2, QCoreApplication::translate("MainWindow", "15 sec", nullptr));
        cmbRefreshInterval->setItemText(3, QCoreApplication::translate("MainWindow", "30 sec", nullptr));
        cmbRefreshInterval->setItemText(4, QCoreApplication::translate("MainWindow", "60 sec", nullptr));

        btnImportIP->setText(QCoreApplication::translate("MainWindow", "Import IPs", nullptr));
        btnExportIP->setText(QCoreApplication::translate("MainWindow", "Export IPs", nullptr));
        btnReload->setText(QCoreApplication::translate("MainWindow", "Reload", nullptr));
        btnStartMonitoring->setText(QCoreApplication::translate("MainWindow", "Start Monitor", nullptr));
        btnStopMonitoring->setText(QCoreApplication::translate("MainWindow", "Stop Monitor", nullptr));
        QTableWidgetItem *___qtablewidgetitem = tblIPs->horizontalHeaderItem(0);
        ___qtablewidgetitem->setText(QCoreApplication::translate("MainWindow", "Name", nullptr));
        QTableWidgetItem *___qtablewidgetitem1 = tblIPs->horizontalHeaderItem(1);
        ___qtablewidgetitem1->setText(QCoreApplication::translate("MainWindow", "IP Address", nullptr));
        QTableWidgetItem *___qtablewidgetitem2 = tblIPs->horizontalHeaderItem(2);
        ___qtablewidgetitem2->setText(QCoreApplication::translate("MainWindow", "Status", nullptr));
        QTableWidgetItem *___qtablewidgetitem3 = tblIPs->horizontalHeaderItem(3);
        ___qtablewidgetitem3->setText(QCoreApplication::translate("MainWindow", "Last Change", nullptr));
        QTableWidgetItem *___qtablewidgetitem4 = tblIPs->horizontalHeaderItem(4);
        ___qtablewidgetitem4->setText(QCoreApplication::translate("MainWindow", "Response Time (ms)", nullptr));
        QTableWidgetItem *___qtablewidgetitem5 = tblIPs->horizontalHeaderItem(5);
        ___qtablewidgetitem5->setText(QCoreApplication::translate("MainWindow", "Actions", nullptr));
    } // retranslateUi

};

namespace Ui {
    class MainWindow: public Ui_MainWindow {};
} // namespace Ui

QT_END_NAMESPACE

#endif // UI_MAINWINDOW_H
