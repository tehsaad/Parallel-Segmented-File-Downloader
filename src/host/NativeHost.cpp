// NativeHost.cpp

#include "host/NativeHost.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QThread>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "core/Url.h"
#include "host/Ipc.h"
#include "network/Downloader.h"
#include "network/LinkInspector.h"

using namespace std;

namespace browser {
const char* const kHostName = "io.github.tehsaad.psfd";
const char* const kChromeExtensionId = "pncpobacpklniacenehpambdkahlcikp";
const char* const kFirefoxExtensionId = "psfd@tehsaad.github.io";
}

static const uint32_t kMaxIncoming = 1u << 20;  // 1 MB is plenty for a link

bool looksLikeNativeHostCall(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const string a = argv[i];
        if (a == "--native-host" || a.rfind("chrome-extension://", 0) == 0) return true;
        if (a == browser::kFirefoxExtensionId) return true;
    }
    return false;
}

// Which extension called us? Chrome passes its origin, Firefox the add-on id.
static bool callerAllowed(int argc, char** argv) {
    const string chrome = string("chrome-extension://") + browser::kChromeExtensionId + "/";
    bool sawOrigin = false;
    for (int i = 1; i < argc; ++i) {
        const string a = argv[i];
        if (a.rfind("chrome-extension://", 0) == 0) {
            sawOrigin = true;
            if (a == chrome) return true;
        }
        if (a == browser::kFirefoxExtensionId) return true;
    }
    // Started by hand (tests, --native-host without an origin): allowed only
    // with PSFD_HOST_ANY_ORIGIN set, for the end-to-end test.
    return !sawOrigin && qEnvironmentVariableIsSet("PSFD_HOST_ANY_ORIGIN");
}

static bool readExact(void* buf, size_t n) {
    char* p = static_cast<char*>(buf);
    while (n > 0) {
        size_t got = fread(p, 1, n, stdin);
        if (got == 0) return false;
        p += got;
        n -= got;
    }
    return true;
}

static void send(const QJsonObject& obj) {
    const QByteArray body = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    const uint32_t len = static_cast<uint32_t>(body.size());
    fwrite(&len, 4, 1, stdout);
    fwrite(body.constData(), 1, body.size(), stdout);
    fflush(stdout);
}

// Netscape cookie lines from the extension's chrome.cookies objects.
static QString cookieLines(const QJsonArray& cookies) {
    QStringList lines;
    for (const QJsonValue& v : cookies) {
        const QJsonObject c = v.toObject();
        QString name = c.value("name").toString(), value = c.value("value").toString();
        QString domain = c.value("domain").toString();
        if (name.isEmpty() || domain.isEmpty()) continue;
        // No tabs or newlines may sneak into the cookie file format.
        auto clean = [](QString t) { return t.remove('\t').remove('\n').remove('\r'); };
        const bool hostOnly = c.value("hostOnly").toBool();
        if (!hostOnly && !domain.startsWith('.')) domain = "." + domain;
        if (hostOnly && domain.startsWith('.')) domain = domain.mid(1);
        const qint64 expires = static_cast<qint64>(c.value("expirationDate").toDouble());
        QString line = (c.value("httpOnly").toBool() ? "#HttpOnly_" : "") + clean(domain) + "\t" +
                       (hostOnly ? "FALSE" : "TRUE") + "\t" + clean(c.value("path").toString("/")) + "\t" +
                       (c.value("secure").toBool() ? "TRUE" : "FALSE") + "\t" + QString::number(expires) + "\t" +
                       clean(name) + "\t" + clean(value);
        lines << line;
    }
    return lines.join('\n');
}

static NetOptions optionsFrom(const QJsonObject& m) {
    NetOptions o;
    o.referer = m.value("referrer").toString().toStdString();
    o.userAgent = m.value("userAgent").toString().toStdString();
    o.cookies = cookieLines(m.value("cookies").toArray()).toStdString();
    o.retry.maxRetries = 1;
    o.retry.baseDelaySeconds = 1;
    return o;
}

// Where the app is: PSFD_APP (tests), the AppImage, or next to this program.
static QString appPath() {
    if (qEnvironmentVariableIsSet("PSFD_APP")) return qEnvironmentVariable("PSFD_APP");
    if (qEnvironmentVariableIsSet("APPIMAGE")) return qEnvironmentVariable("APPIMAGE");
    const QString dir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
    return dir + "/PersonalDownloadManagerGUI.exe";
#else
    return dir + "/PersonalDownloadManagerGUI";
#endif
}

// Makes sure the app is running, starting it hidden in the tray if needed.
static bool ensureApp(QString& error) {
    if (ipc::appRunning()) return true;
    const QString app = appPath();
    if (!QFileInfo(app).isExecutable()) {
        error = "the app was not found at " + app;
        return false;
    }
    QProcess p;
    p.setProgram(app);
    p.setArguments({"--background"});
#ifdef _WIN32
    // Leave the browser's job so closing the browser does not close the app.
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) {
        a->flags |= CREATE_BREAKAWAY_FROM_JOB | DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP;
    });
    if (!p.startDetached()) {
        QProcess plain;
        plain.setProgram(app);
        plain.setArguments({"--background"});
        if (!plain.startDetached()) { error = "could not start the app"; return false; }
    }
#else
    p.setChildProcessModifier([] { ::setsid(); });  // its own session: survives the browser
    if (!p.startDetached()) { error = "could not start the app"; return false; }
#endif
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 20000) {
        if (ipc::appRunning(500)) return true;
        QThread::msleep(200);
    }
    error = "the app did not start in time";
    return false;
}

static QJsonObject forward(const QJsonObject& msg, bool startApp, int timeoutMs = 6000) {
    QString error;
    if (startApp && !ensureApp(error)) return {{"ok", false}, {"error", error}};
    QJsonObject reply;
    if (!ipc::request(msg, &reply, timeoutMs)) {
        if (!startApp) return {{"ok", true}, {"running", false}, {"downloads", QJsonArray()}};
        return {{"ok", false}, {"error", "the app did not answer"}};
    }
    return reply;
}

static QJsonObject inspect(const QJsonObject& m) {
    const LinkReport r = inspectLink(m.value("url").toString().toStdString(), optionsFrom(m));
    if (!r.ok) return {{"ok", false}, {"error", QString::fromStdString(r.error)}};
    if (r.kind != "file") {
        QJsonArray qualities;
        for (const StreamChoice& c : r.manifest.choices)
            qualities.append(QJsonObject{{"id", QString::fromStdString(c.quality.id)},
                                         {"label", QString::fromStdString(c.quality.label)},
                                         {"height", c.quality.height},
                                         {"audioOnly", c.quality.audioOnly},
                                         {"bytes", static_cast<double>(c.quality.estimatedBytes)}});
        return {{"ok", true}, {"kind", QString::fromStdString(r.kind)},
                {"duration", r.manifest.duration}, {"qualities", qualities}};
    }
    return {{"ok", true}, {"kind", "file"},
            {"fileName", QString::fromStdString(r.info.fileName)},
            {"contentType", QString::fromStdString(r.info.contentType)},
            {"bytes", static_cast<double>(r.info.totalBytes)},
            {"resumable", r.info.rangeOk},
            {"webPage", r.webPage}};
}

static QJsonObject handle(const QJsonObject& m) {
    const QString type = m.value("type").toString();
    if (type == "ping") return {{"ok", true}, {"version", "1.1"}, {"running", ipc::appRunning()}};
    if (type == "inspect") return inspect(m);
    if (type == "status") return forward({{"cmd", "status"}}, false, 2000);
    if (type == "open") return forward({{"cmd", "show"}}, true);
    if (type == "control")
        return forward({{"cmd", "control"}, {"action", m.value("action")}, {"id", m.value("id")}}, false);
    if (type == "add") {
        const QString url = m.value("url").toString();
        if (!isHttpUrl(url.toStdString())) return {{"ok", false}, {"error", "only http:// and https:// links"}};
        QJsonObject msg{{"cmd", "add"},
                        {"url", url},
                        {"referrer", m.value("referrer").toString()},
                        {"fileName", m.value("fileName").toString()},
                        {"userAgent", m.value("userAgent").toString()},
                        {"cookies", cookieLines(m.value("cookies").toArray())},
                        {"kind", m.value("kind").toString()},
                        {"quality", m.value("quality").toString()},
                        {"bytes", m.value("bytes")},
                        {"fromBrowser", true}};
        return forward(msg, true, 8000);
    }
    if (type == "addMany") {
        QJsonArray links = m.value("links").toArray();
        if (links.size() > 500) links = QJsonArray();
        return forward({{"cmd", "addMany"}, {"links", links}, {"referrer", m.value("referrer").toString()},
                        {"cookies", cookieLines(m.value("cookies").toArray())},
                        {"userAgent", m.value("userAgent").toString()}},
                       true, 8000);
    }
    return {{"ok", false}, {"error", "unknown message"}};
}

int runNativeHost(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    if (!callerAllowed(argc, argv)) {
        send({{"ok", false}, {"error", "this host only talks to the Parallel Segmented Downloader extension"}});
        return 1;
    }
    initNetwork();
    for (;;) {
        uint32_t len = 0;
        if (!readExact(&len, 4)) break;  // the browser closed the port
        if (len == 0 || len > kMaxIncoming) {
            send({{"ok", false}, {"error", "message too large"}});
            break;
        }
        QByteArray body(static_cast<int>(len), '\0');
        if (!readExact(body.data(), len)) break;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
        QJsonObject reply = (err.error == QJsonParseError::NoError && doc.isObject())
                                ? handle(doc.object())
                                : QJsonObject{{"ok", false}, {"error", "bad message"}};
        const QJsonValue tag = doc.object().value("requestId");
        if (!tag.isUndefined()) reply.insert("requestId", tag);
        send(reply);
    }
    cleanupNetwork();
    return 0;
}
