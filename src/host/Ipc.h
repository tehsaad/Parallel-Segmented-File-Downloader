// Ipc.h  -  talking to the running app over a local socket (Qt Core only).
// Used by the second copy of the app ("show the window", "add this link") and
// by the browser's native host. One JSON object per line, one reply per line.

#ifndef HOST_IPC_H
#define HOST_IPC_H

#include <QJsonObject>
#include <QString>

namespace ipc {

// The socket name: one per user, so two people on one computer don't mix.
// The environment variable FETCHLY_INSTANCE gives a separate name (for tests).
QString serverName();

// Sends `message` to the running app and waits for its reply.
// False if the app is not running or did not answer in time.
bool request(const QJsonObject& message, QJsonObject* reply = nullptr, int timeoutMs = 4000);

// Is the app running (does it answer a ping)?
bool appRunning(int timeoutMs = 800);

}  // namespace ipc

#endif
