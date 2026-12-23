// gui_main.cpp  -  entry point for the Qt desktop version (shared work)
// The console version lives in main.cpp; this file builds the GUI program.
//
//   PersonalDownloadManagerGUI                  open the window
//   PersonalDownloadManagerGUI --background     start hidden in the tray (sign-in)
//   PersonalDownloadManagerGUI <link> ...       add the links (to the running copy, if any)
//   PersonalDownloadManagerGUI --quit           stop the running copy (downloads pause)
//   PersonalDownloadManagerGUI --native-host    the browser extension's helper (AppImage)

#include <QApplication>
#include <QDir>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>

#include "core/Url.h"
#include "host/Ipc.h"
#include "host/NativeHost.h"
#include "network/Downloader.h"
#include "ui/Background.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

int main(int argc, char** argv) {
    // Started by the browser: no window, just the helper on stdin / stdout.
    if (looksLikeNativeHostCall(argc, argv)) {
        QCoreApplication core(argc, argv);
        return runNativeHost(argc, argv);
    }

    QApplication app(argc, argv);
    app.setApplicationName("Parallel Segmented File Downloader");
    app.setApplicationVersion("1.1");
    app.setDesktopFileName("parallel-segmented-downloader");

    bool background = false;
    QStringList links;
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--quit") return ipc::request(QJsonObject{{"cmd", "quit"}}) ? 0 : 1;
        if (a == "--background" || a == "--tray") background = true;
        else if (isHttpUrl(a.toStdString())) links << a;
    }

    // Only one copy runs: a second one hands its links to the first and ends.
    if (ipc::appRunning()) {
        for (const QString& l : links) ipc::request(QJsonObject{{"cmd", "add"}, {"url", l}});
        if (links.isEmpty() && !background) ipc::request(QJsonObject{{"cmd", "show"}});
        return 0;
    }

    theme::setDark(QSettings().value("theme", 0).toInt() == 1);
    theme::apply(app);  // editorial / warm-paper theme (or its dark twin)

    if (!initNetwork()) return 1;

    // Where to keep the history and the downloaded files.
    //  * Started from the project folder (it has a data/ folder): use data/
    //    and downloads/ there, as during development and the demo.
    //  * Installed (.deb, AppImage or Windows installer): use the user's own
    //    folders, because the install folder is read-only.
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

    int rc = 0;
    {
        MainWindow window(dbPath, downloadFolder);
        window.startLocalServer();
        if (background) window.startInBackground();
        else window.show();
        for (const QString& l : links) {
            AddRequest r;
            r.url = l;
            window.addFromOutside(r);
        }
        rc = app.exec();
    }  // the window stops and saves every download here
    // A link check may still be running on its own thread: libcurl must stay up for it.
    if (bg::waitIdle(3000)) cleanupNetwork();
    return rc;
}
