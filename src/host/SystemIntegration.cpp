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

static QString dataDir() {
    // ~/.local/share/parallel-segmented-downloader (Windows: %LOCALAPPDATA%\...)
#ifdef _WIN32
    QString base = qEnvironmentVariable("LOCALAPPDATA");
    if (base.isEmpty()) base = QDir::homePath() + "/AppData/Local";
    return base + "/Parallel Segmented File Downloader";
#else
    QString base = qEnvironmentVariable("XDG_DATA_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.local/share";
    return base + "/parallel-segmented-downloader";
#endif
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
    for (const QString& d : {app + "/extension", app + "/../share/parallel-segmented-downloader/extension",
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
    const QString exe = dir + "/psfd-native-host.exe";
    if (QFileInfo::exists(exe)) return QDir::toNativeSeparators(exe);
    errors << "psfd-native-host.exe was not found next to the app";
    return {};
#else
    // An AppImage is mounted at a new place on every start, so the browser
    // gets a small script that runs the AppImage itself in helper mode.
    QString target;
    if (qEnvironmentVariableIsSet("APPIMAGE")) target = qEnvironmentVariable("APPIMAGE");
    else if (QFileInfo(dir + "/psfd-native-host").isExecutable()) return dir + "/psfd-native-host";
    else target = QCoreApplication::applicationFilePath();
    const QString script = dataDir() + "/psfd-native-host.sh";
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
                  {"description", "Parallel Segmented File Downloader helper"},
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

void unregisterBrowserHost() {
    const QString name = browser::kHostName;
#ifdef _WIN32
    for (const Browser& b : kBrowsers) {
        QSettings reg(QString("HKEY_CURRENT_USER\\") + b.where + "\\NativeMessagingHosts", QSettings::NativeFormat);
        reg.remove(name);
    }
    QFile::remove(dataDir() + "/native-host/chrome.json");
    QFile::remove(dataDir() + "/native-host/firefox.json");
#else
    const QString home = QDir::homePath();
    for (const Browser& b : kBrowsers)
        QFile::remove(home + "/" + b.where + (b.firefox ? "/native-messaging-hosts/" : "/NativeMessagingHosts/") +
                      name + ".json");
#endif
}

bool setLaunchAtLogin(bool on, QString* error) {
#ifdef _WIN32
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (on) run.setValue("ParallelSegmentedDownloader", "\"" + QDir::toNativeSeparators(appCommand()) + "\" --background");
    else run.remove("ParallelSegmentedDownloader");
    run.sync();
    if (run.status() != QSettings::NoError) {
        if (error) *error = "could not change the Run key";
        return false;
    }
    return true;
#else
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.config";
    const QString file = base + "/autostart/parallel-segmented-downloader.desktop";
    if (!on) {
        QFile::remove(file);
        return true;
    }
    QString cmd = appCommand();
    cmd.replace("\\", "\\\\").replace("\"", "\\\"");
    const QByteArray body = "[Desktop Entry]\nType=Application\nName=Parallel Segmented File Downloader\n"
                            "Exec=\"" + cmd.toUtf8() + "\" --background\nIcon=parallel-segmented-downloader\n"
                            "X-GNOME-Autostart-enabled=true\nNoDisplay=false\n";
    return writeFile(file, body, error);
#endif
}

bool launchAtLoginEnabled() {
#ifdef _WIN32
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    return run.contains("ParallelSegmentedDownloader");
#else
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) base = QDir::homePath() + "/.config";
    return QFileInfo::exists(base + "/autostart/parallel-segmented-downloader.desktop");
#endif
}

}  // namespace integration
