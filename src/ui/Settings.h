// Settings.h  -  ui: the options the Settings page saves (shared work)
// Stored with QSettings, so they survive a restart. Only options the app really
// uses are here; the Settings page shows the rest as "not available yet".

#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include <QSettings>
#include <QString>

#include "network/MultipartDownloader.h"  // kMaxParts

struct AppSettings {
    QString folder;                // where new downloads are saved
    int connections = kMaxParts;   // parallel connections per download (1..16)
    bool askBeforeRemove = true;   // confirm before "Remove" deletes a row
    bool startQueueOnOpen = false; // resume paused downloads when the app opens
    int addMode = 0;               // 0 = start now, 1 = add to queue (paused)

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
        s.connections = q.value("connections", s.connections).toInt();
        if (s.connections < 1) s.connections = 1;
        if (s.connections > kMaxParts) s.connections = kMaxParts;
        s.askBeforeRemove = q.value("askBeforeRemove", s.askBeforeRemove).toBool();
        s.startQueueOnOpen = q.value("startQueueOnOpen", s.startQueueOnOpen).toBool();
        s.addMode = q.value("addMode", s.addMode).toInt();
        return s;
    }

    void save() const {
        QSettings q;
        q.setValue("folder", folder);
        q.setValue("connections", connections);
        q.setValue("askBeforeRemove", askBeforeRemove);
        q.setValue("startQueueOnOpen", startQueueOnOpen);
        q.setValue("addMode", addMode);
    }
};

#endif
