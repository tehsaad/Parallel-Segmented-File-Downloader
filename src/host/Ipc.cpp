// Ipc.cpp

#include "host/Ipc.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalSocket>

namespace ipc {

QString serverName() {
    QByteArray user = qgetenv("USER");
    if (user.isEmpty()) user = qgetenv("USERNAME");
    const QByteArray instance = qgetenv("FETCHLY_INSTANCE");
    const QByteArray hash = QCryptographicHash::hash(user + "|" + instance, QCryptographicHash::Sha256).toHex().left(16);
    return "fetchly-" + QString::fromLatin1(hash);
}

bool request(const QJsonObject& message, QJsonObject* reply, int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (!socket.waitForConnected(qMin(timeoutMs, 1500))) return false;
    QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact);
    line += '\n';
    socket.write(line);
    if (!socket.waitForBytesWritten(timeoutMs)) return false;

    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();
    while (!buffer.contains('\n')) {
        const int left = timeoutMs - static_cast<int>(timer.elapsed());
        if (left <= 0 || !socket.waitForReadyRead(left)) return false;
        buffer += socket.readAll();
        if (buffer.size() > (8 << 20)) return false;
    }
    if (reply) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(buffer.left(buffer.indexOf('\n')), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
        *reply = doc.object();
    }
    socket.disconnectFromServer();
    return true;
}

bool appRunning(int timeoutMs) {
    QJsonObject reply;
    return request(QJsonObject{{"cmd", "ping"}}, &reply, timeoutMs) && reply.value("ok").toBool();
}

}  // namespace ipc
