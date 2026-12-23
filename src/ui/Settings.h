// Settings.h  -  ui: the options the Settings page saves (shared work)
// Stored with QSettings, so they survive a restart.

#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include <QSettings>
#include <QString>

#include <algorithm>

#include "core/Schedule.h"
#include "network/MultipartDownloader.h"  // kMaxParts

struct AppSettings {
    // ---- Downloads & connections ----
    QString folder;                // where new downloads are saved
    int connections = 8;           // parallel connections per download (1..16)
    int maxSimultaneous = 3;       // downloads running at the same time (1..8)
    int speedLimitKBps = 0;        // shared limit for all downloads, 0 = none
    bool autoRetry = true;         // retry failed downloads by themselves
    int retryAttempts = 5;         // how many times (1..20)
    int retryDelaySeconds = 10;    // first wait, doubles each time
    int addMode = 0;               // 0 = start now, 1 = add to queue (paused)
    bool askBeforeRemove = true;   // confirm before "Remove" deletes a row
    bool computeSha256 = false;    // checksum every finished file

    // ---- Behaviour ----
    bool startQueueOnOpen = false; // resume paused downloads when the app opens
    bool resumeInterrupted = true; // resume what was running when the app crashed / closed
    bool closeToTray = true;       // closing the window keeps downloads running in the tray
    bool notifications = true;     // tray message when a download finishes or fails
    bool launchAtLogin = false;    // start (hidden in the tray) when you log in
    int theme = 0;                 // 0 light (warm paper), 1 dark

    // ---- Browser & video ----
    bool browserIntegration = true;  // register the native host for the extension
    bool confirmBrowserDownloads = true;  // show the dialog for downloads from the browser
    QString ffmpegPath;            // "" = find ffmpeg on the PATH
    bool mergeStreams = true;      // join a video's picture and sound into one file

    // ---- Schedule ----
    ScheduleConfig schedule;

    static AppSettings defaults(const QString& defaultFolder) {
        AppSettings s;
        s.folder = defaultFolder;
        return s;
    }

    static AppSettings load(const QString& defaultFolder) {
        QSettings q;
        AppSettings s = defaults(defaultFolder);
        s.folder = q.value("folder", s.folder).toString();
        if (s.folder.isEmpty()) s.folder = defaultFolder;
        s.connections = std::clamp(q.value("connections", s.connections).toInt(), 1, kMaxParts);
        s.maxSimultaneous = std::clamp(q.value("maxSimultaneous", s.maxSimultaneous).toInt(), 1, 8);
        s.speedLimitKBps = std::max(0, q.value("speedLimitKBps", s.speedLimitKBps).toInt());
        s.autoRetry = q.value("autoRetry", s.autoRetry).toBool();
        s.retryAttempts = std::clamp(q.value("retryAttempts", s.retryAttempts).toInt(), 1, 20);
        s.retryDelaySeconds = std::clamp(q.value("retryDelaySeconds", s.retryDelaySeconds).toInt(), 1, 600);
        s.addMode = std::clamp(q.value("addMode", s.addMode).toInt(), 0, 1);
        s.askBeforeRemove = q.value("askBeforeRemove", s.askBeforeRemove).toBool();
        s.computeSha256 = q.value("computeSha256", s.computeSha256).toBool();
        s.startQueueOnOpen = q.value("startQueueOnOpen", s.startQueueOnOpen).toBool();
        s.resumeInterrupted = q.value("resumeInterrupted", s.resumeInterrupted).toBool();
        s.closeToTray = q.value("closeToTray", s.closeToTray).toBool();
        s.notifications = q.value("notifications", s.notifications).toBool();
        s.launchAtLogin = q.value("launchAtLogin", s.launchAtLogin).toBool();
        s.theme = std::clamp(q.value("theme", s.theme).toInt(), 0, 1);
        s.browserIntegration = q.value("browserIntegration", s.browserIntegration).toBool();
        s.confirmBrowserDownloads = q.value("confirmBrowserDownloads", s.confirmBrowserDownloads).toBool();
        s.ffmpegPath = q.value("ffmpegPath", s.ffmpegPath).toString();
        s.mergeStreams = q.value("mergeStreams", s.mergeStreams).toBool();
        s.schedule.enabled = q.value("schedule/enabled", false).toBool();
        s.schedule.startMinute = std::clamp(q.value("schedule/start", s.schedule.startMinute).toInt(), 0, 1439);
        s.schedule.stopEnabled = q.value("schedule/stopEnabled", false).toBool();
        s.schedule.stopMinute = std::clamp(q.value("schedule/stop", s.schedule.stopMinute).toInt(), 0, 1439);
        s.schedule.daysMask = q.value("schedule/days", 0x7f).toInt() & 0x7f;
        if (s.schedule.daysMask == 0) s.schedule.daysMask = 0x7f;
        return s;
    }

    void save() const {
        QSettings q;
        q.setValue("folder", folder);
        q.setValue("connections", connections);
        q.setValue("maxSimultaneous", maxSimultaneous);
        q.setValue("speedLimitKBps", speedLimitKBps);
        q.setValue("autoRetry", autoRetry);
        q.setValue("retryAttempts", retryAttempts);
        q.setValue("retryDelaySeconds", retryDelaySeconds);
        q.setValue("addMode", addMode);
        q.setValue("askBeforeRemove", askBeforeRemove);
        q.setValue("computeSha256", computeSha256);
        q.setValue("startQueueOnOpen", startQueueOnOpen);
        q.setValue("resumeInterrupted", resumeInterrupted);
        q.setValue("closeToTray", closeToTray);
        q.setValue("notifications", notifications);
        q.setValue("launchAtLogin", launchAtLogin);
        q.setValue("theme", theme);
        q.setValue("browserIntegration", browserIntegration);
        q.setValue("confirmBrowserDownloads", confirmBrowserDownloads);
        q.setValue("ffmpegPath", ffmpegPath);
        q.setValue("mergeStreams", mergeStreams);
        q.setValue("schedule/enabled", schedule.enabled);
        q.setValue("schedule/start", schedule.startMinute);
        q.setValue("schedule/stopEnabled", schedule.stopEnabled);
        q.setValue("schedule/stop", schedule.stopMinute);
        q.setValue("schedule/days", schedule.daysMask);
        q.sync();
    }
};

#endif
