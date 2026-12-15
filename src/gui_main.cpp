// gui_main.cpp  -  entry point for the Qt desktop version (shared work)
// The console version lives in main.cpp; this file builds the GUI program.

#include <QApplication>
#include <QDir>
#include <QStandardPaths>

#include "network/Downloader.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("Parallel Segmented File Downloader");
    theme::apply(app);  // editorial / warm-paper theme

    if (!initNetwork()) {
        return 1;
    }

    // Where to keep the history and the downloaded files.
    //  * Started from the project folder (it has a data/ folder): use data/
    //    and downloads/ there, as during development and the demo.
    //  * Installed (.deb or Windows installer): use the user's own folders,
    //    because the install folder (/usr/bin, Program Files) is read-only.
    //      history:   ~/.local/share/Parallel Segmented File Downloader/
    //                 (Windows: %APPDATA%\Parallel Segmented File Downloader)
    //      downloads: ~/Downloads (Windows: C:\Users\<you>\Downloads)
    QString dbPath = "data/downloads.db";
    QString downloadFolder = "downloads";
    if (!QDir("data").exists()) {
        QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QString dlDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (dlDir.isEmpty()) dlDir = QDir::homePath() + "/Downloads";
        QDir().mkpath(dataDir);
        dbPath = dataDir + "/downloads.db";
        downloadFolder = dlDir;
    }

    MainWindow window(dbPath, downloadFolder);
    window.show();

    int rc = app.exec();
    cleanupNetwork();
    return rc;
}
