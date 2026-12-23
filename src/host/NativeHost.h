// NativeHost.h  -  the browser extension's helper ("native messaging host").
//
// The browser starts this program when the extension wants to talk to the app.
// Messages come on stdin and go out on stdout: a 4-byte length, then JSON.
// The host checks the caller is our extension, answers "what is this link?"
// itself (it can read HLS/DASH playlists), and passes "download this" to the
// running app, starting the app in the background if it is not running.

#ifndef NATIVE_HOST_H
#define NATIVE_HOST_H

namespace browser {
extern const char* const kHostName;           // io.github.tehsaad.fetchly
extern const char* const kChromeExtensionId;  // fixed by the "key" in manifest.json
extern const char* const kFirefoxExtensionId;
}

// True when the arguments are the ones a browser passes to a native host.
bool looksLikeNativeHostCall(int argc, char** argv);

// Runs the host until the browser closes stdin. Returns the exit code.
int runNativeHost(int argc, char** argv);

#endif
