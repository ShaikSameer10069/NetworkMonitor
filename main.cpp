#include <QApplication>
#include <QIcon>
#include "mainwindow.h"
#include "theme.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Needed so QStandardPaths::AppDataLocation always resolves to the same
    // folder (used to persist the host list and logs across restarts).
    QApplication::setOrganizationName("NetworkMonitorApp");
    QApplication::setApplicationName("NetworkMonitor");

    app.setWindowIcon(QIcon(":/app_logo.png"));

    // Must run after the names above are set - ThemeManager reads the saved
    // light/dark choice out of QSettings, which needs that scope to exist.
    // Also must run before MainWindow is built, so widgets get their final
    // metrics (padding, font sizes) on the very first layout pass instead of
    // visibly reflowing a moment later.
    ThemeManager::instance()->apply();

    MainWindow w;
    w.show();

    return app.exec();
}
