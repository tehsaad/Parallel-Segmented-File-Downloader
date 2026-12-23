// SystemIntegration.h  -  registering the app with the system (Qt Core only):
//   * the browser helper (native messaging host) for Chrome, Edge, Brave,
//     Chromium, Vivaldi and Firefox
//   * starting at login
// Everything is per user: no administrator rights are needed.

#ifndef SYSTEM_INTEGRATION_H
#define SYSTEM_INTEGRATION_H

#include <QString>
#include <QStringList>

namespace integration {

struct Result {
    QStringList browsers;  // where the helper is registered now
    QStringList errors;
};

// Writes the helper's manifest for every browser found, and copies the
// extension to extensionFolder(). Safe to call at every start.
Result registerBrowserHost();
void unregisterBrowserHost();

// Where the browser extension is kept, for "Load unpacked" in the browser.
QString extensionFolder();

// The command the system should run: the AppImage, or this program.
QString appCommand();

bool setLaunchAtLogin(bool on, QString* error = nullptr);
bool launchAtLoginEnabled();

// Version 1.2 renamed the app from "Parallel Segmented File Downloader" to
// Fetchly. This moves the settings and the history over, and replaces the old
// browser helper and start-at-sign-in entries. Safe to call at every start;
// call it after setApplicationName("Fetchly"), before anything reads them.
void migrateFromOldName();

}  // namespace integration

#endif
