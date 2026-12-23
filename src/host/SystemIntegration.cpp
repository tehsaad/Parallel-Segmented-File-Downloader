// SystemIntegration.cpp

#include "host/SystemIntegration.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include "host/NativeHost.h"

namespace integration {

// Before version 1.2 the app was called "Parallel Segmented File Downloader".
static const char* const kOldAppName = "Parallel Segmented File Downloader";
static const char* const kOldHostName = "io.github.tehsaad.psfd";
static const char* const kOldRunKey = "ParallelSegmentedDownloader";

static QString localDataBase() {
#ifdef _WIN32
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty()) base = QDir::homePath() + "/AppData/Local";
#else
    QString base = qEnvironmentVariable("XDG_DATA_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.local/share";
#endif
    return base;
}

// ~/.local/share/Fetchly (Windows: %LOCALAPPDATA%\Fetchly)
static QString dataDir() { return localDataBase() + "/Fetchly"; }

// The same folder before version 1.2.
static QString oldDataDir() {
#ifdef _WIN32
    return localDataBase() + "/Parallel Segmented File Downloader";
#else
    return localDataBase() + "/parallel-segmented-downloader";
#endif
}

static QString autostartFile(const char* name) {
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.config";
    return base + "/autostart/" + name + ".desktop";
}

QString extensionFolder() { return dataDir() + "/extension"; }

QString appCommand() {
    if (qEnvironmentVariableIsSet("APPIMAGE")) return qEnvironmentVariable("APPIMAGE");
    return QCoreApplication::applicationFilePath();
}

static bool writeFile(const QString& path, const QByteArray& data, QString* error) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        if (error) *error = path + ": " + f.errorString();
        return false;
    }
    return true;
}

// The bundled extension: next to the program, in ../share, or in the source tree.
static QString bundledExtension() {
    const QString app = QCoreApplication::applicationDirPath();
    for (const QString& d : {app + "/extension", app + "/../share/fetchly/extension",
                             app + "/../extension", app + "/../../extension", QString("extension")}) {
        if (QFileInfo::exists(d + "/manifest.json")) return QDir(d).absolutePath();
    }
    return {};
}

static void copyExtension(QStringList& errors) {
    const QString from = bundledExtension();
    if (from.isEmpty()) return;
    const QString to = extensionFolder();
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString src = it.next();
        const QString rel = QDir(from).relativeFilePath(src);
        QFile in(src);
        if (!in.open(QIODevice::ReadOnly)) continue;
        QString err;
        if (!writeFile(to + "/" + rel, in.readAll(), &err)) errors << err;
    }
}

// The program the browser starts.
static QString hostProgram(QStringList& errors) {
    const QString dir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
    const QString exe = dir + "/fetchly-native-host.exe";
    if (QFileInfo::exists(exe)) return QDir::toNativeSeparators(exe);
    errors << "fetchly-native-host.exe was not found next to the app";
    return {};
#else
    // An AppImage is mounted at a new place on every start, so the browser
    // gets a small script that runs the AppImage itself in helper mode.
    QString target;
    if (qEnvironmentVariableIsSet("APPIMAGE")) target = qEnvironmentVariable("APPIMAGE");
    else if (QFileInfo(dir + "/fetchly-native-host").isExecutable()) return dir + "/fetchly-native-host";
    else target = QCoreApplication::applicationFilePath();
    const QString script = dataDir() + "/fetchly-native-host.sh";
    QString quoted = target;
    quoted.replace("'", "'\\''");
    const QByteArray body = "#!/bin/sh\nexec '" + quoted.toUtf8() + "' --native-host \"$@\"\n";
    QString err;
    if (!writeFile(script, body, &err)) { errors << err; return {}; }
    QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup |
                                      QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
    return script;
#endif
}

static QByteArray manifest(const QString& program, bool firefox) {
    QJsonObject m{{"name", browser::kHostName},
                  {"description", "Fetchly helper"},
                  {"path", program},
                  {"type", "stdio"}};
    if (firefox) m.insert("allowed_extensions", QJsonArray{browser::kFirefoxExtensionId});
    else m.insert("allowed_origins", QJsonArray{QString("chrome-extension://") + browser::kChromeExtensionId + "/"});
    return QJsonDocument(m).toJson();
}

struct Browser { const char* name; const char* where; bool firefox; };

#ifdef _WIN32
static const Browser kBrowsers[] = {
    {"Chrome", "Software\\Google\\Chrome", false},
    {"Chromium", "Software\\Chromium", false},
    {"Edge", "Software\\Microsoft\\Edge", false},
    {"Brave", "Software\\BraveSoftware\\Brave-Browser", false},
    {"Vivaldi", "Software\\Vivaldi", false},
    {"Firefox", "Software\\Mozilla", true},
};
#else
static const Browser kBrowsers[] = {
    {"Chrome", ".config/google-chrome", false},
    {"Chromium", ".config/chromium", false},
    {"Edge", ".config/microsoft-edge", false},
    {"Brave", ".config/BraveSoftware/Brave-Browser", false},
    {"Vivaldi", ".config/vivaldi", false},
    {"Firefox", ".mozilla", true},
    {"Firefox (Snap)", "snap/firefox/common/.mozilla", true},
};
#endif

Result registerBrowserHost() {
    Result r;
    copyExtension(r.errors);
    const QString program = hostProgram(r.errors);
    if (program.isEmpty()) return r;
    const QString name = browser::kHostName;
#ifdef _WIN32
    const QString chromeJson = dataDir() + "/native-host/chrome.json";
    const QString firefoxJson = dataDir() + "/native-host/firefox.json";
    QString err;
    if (!writeFile(chromeJson, manifest(program, false), &err) || !writeFile(firefoxJson, manifest(program, true), &err)) {
        r.errors << err;
        return r;
    }
    for (const Browser& b : kBrowsers) {
        QSettings reg(QString("HKEY_CURRENT_USER\\") + b.where + "\\NativeMessagingHosts\\" + name,
                      QSettings::NativeFormat);
        reg.setValue("Default", QDir::toNativeSeparators(b.firefox ? firefoxJson : chromeJson));
        reg.sync();
        if (reg.status() == QSettings::NoError) r.browsers << b.name;
        else r.errors << QString("could not register for ") + b.name;
    }
#else
    const QString home = QDir::homePath();
    for (const Browser& b : kBrowsers) {
        const QString root = home + "/" + b.where;
        if (!QFileInfo(root).isDir()) continue;  // that browser is not used here
        const QString folder = root + (b.firefox ? "/native-messaging-hosts" : "/NativeMessagingHosts");
        QString err;
        if (writeFile(folder + "/" + name + ".json", manifest(program, b.firefox), &err)) r.browsers << b.name;
        else r.errors << err;
    }
#endif
    return r;
}

static void removeHost(const QString& name, const QString& folder) {
#ifdef _WIN32
    for (const Browser& b : kBrowsers) {
        QSettings reg(QString("HKEY_CURRENT_USER\\") + b.where + "\\NativeMessagingHosts", QSettings::NativeFormat);
        reg.remove(name);
    }
    QFile::remove(folder + "/native-host/chrome.json");
    QFile::remove(folder + "/native-host/firefox.json");
#else
    Q_UNUSED(folder);
    const QString home = QDir::homePath();
    for (const Browser& b : kBrowsers)
        QFile::remove(home + "/" + b.where + (b.firefox ? "/native-messaging-hosts/" : "/NativeMessagingHosts/") +
                      name + ".json");
#endif
}

void unregisterBrowserHost() { removeHost(browser::kHostName, dataDir()); }

bool setLaunchAtLogin(bool on, QString* error) {
#ifdef _WIN32
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (on) run.setValue("Fetchly", "\"" + QDir::toNativeSeparators(appCommand()) + "\" --background");
    else run.remove("Fetchly");
    run.sync();
    if (run.status() != QSettings::NoError) {
        if (error) *error = "could not change the Run key";
        return false;
    }
    return true;
#else
    const QString file = autostartFile("fetchly");
    if (!on) {
        QFile::remove(file);
        return true;
    }
    QString cmd = appCommand();
    cmd.replace("\\", "\\\\").replace("\"", "\\\"");
    const QByteArray body = "[Desktop Entry]\nType=Application\nName=Fetchly\n"
                            "Exec=\"" + cmd.toUtf8() + "\" --background\nIcon=fetchly\n"
                            "X-GNOME-Autostart-enabled=true\nNoDisplay=false\n";
    return writeFile(file, body, error);
#endif
}

bool launchAtLoginEnabled() {
#ifdef _WIN32
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    return run.contains("Fetchly");
#else
    return QFileInfo::exists(autostartFile("fetchly"));
#endif
}

// Moves every entry of `from` that `to` does not have yet, then removes `from`
// if nothing is left in it.
static void moveFolder(const QString& from, const QString& to) {
    if (!QFileInfo(from).isDir()) return;
    if (!QFileInfo::exists(to)) {
        QDir().mkpath(QFileInfo(to).absolutePath());
        if (QDir().rename(from, to)) return;
    }
    QDir().mkpath(to);
    QDir src(from);
    for (const QString& e : src.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
        if (!QFileInfo::exists(to + "/" + e)) QDir().rename(from + "/" + e, to + "/" + e);
    QDir().rmdir(from);  // only if it is empty now
}

void migrateFromOldName() {
    // 1. Settings: copy them once, if Fetchly has none yet.
    {
        QSettings old(QCoreApplication::organizationName(), kOldAppName);
        const QStringList keys = old.allKeys();
        if (!keys.isEmpty()) {
            QSettings now;
            if (now.allKeys().isEmpty()) {
                for (const QString& k : keys) now.setValue(k, old.value(k));
                now.sync();
            }
            // Forget the old ones only when every value is safely in the new place.
            QSettings check;
            bool copied = true;
            for (const QString& k : keys) copied = copied && check.contains(k);
            if (copied) {
                old.clear();
                old.sync();
#ifndef _WIN32
                if (QFileInfo(old.fileName()).size() == 0) QFile::remove(old.fileName());
#endif
            }
        }
    }

    // 2. The history (downloads.db): the app-data folder under the old name.
    {
        const QString newName = QCoreApplication::applicationName();
        const QString to = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QCoreApplication::setApplicationName(kOldAppName);
        const QString from = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QCoreApplication::setApplicationName(newName);
        if (from != to) moveFolder(from, to);
    }

    // 3. The old browser helper, and its folder (the old extension copy).
    removeHost(kOldHostName, oldDataDir());
    if (QFileInfo(oldDataDir()).isDir() && oldDataDir() != dataDir()) QDir(oldDataDir()).removeRecursively();

    // 4. Start at sign-in: replace the old entry with the new one. The app
    //    keeps the entry in step with the "launchAtLogin" setting, so set it too.
    bool hadAutostart = false;
#ifdef _WIN32
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (run.contains(kOldRunKey)) {
        run.remove(kOldRunKey);
        run.sync();
        hadAutostart = true;
    }
#else
    hadAutostart = QFile::remove(autostartFile("parallel-segmented-downloader"));
#endif
    if (hadAutostart) {
        QSettings().setValue("launchAtLogin", true);
        setLaunchAtLogin(true);
    }
}

}  // namespace integration
