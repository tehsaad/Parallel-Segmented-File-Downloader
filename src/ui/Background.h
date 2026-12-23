// Background.h  -  ui: small jobs on a plain thread (checking a link, a checksum)
// so the window never freezes. The app waits for them before shutting libcurl
// down at exit.

#ifndef UI_BACKGROUND_H
#define UI_BACKGROUND_H

#include <functional>

namespace bg {

// Runs `job` on its own thread. Results go back to the window with
// QMetaObject::invokeMethod(qApp, ..., Qt::QueuedConnection).
void run(std::function<void()> job);

// Waits up to `ms` for every job to end. True if none is left.
bool waitIdle(int ms);

}  // namespace bg

#endif
