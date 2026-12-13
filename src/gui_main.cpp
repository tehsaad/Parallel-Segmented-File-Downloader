// gui_main.cpp  -  entry point for the Qt desktop version (shared work)
// The console version lives in main.cpp; this file builds the GUI program.

#include <QApplication>

#include "network/Downloader.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("Personal Download Manager");
    theme::apply(app);  // editorial / warm-paper theme

    if (!initNetwork()) {
        return 1;
    }

    MainWindow window("data/downloads.db", "downloads");
    window.show();

    int rc = app.exec();
    cleanupNetwork();
    return rc;
}
