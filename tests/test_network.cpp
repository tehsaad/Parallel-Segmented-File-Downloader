// test_network.cpp  -  tests Part A on its own, without the file handling part.
// Build on the Networking branch, run from the project folder:
//   ./build/test_network            (Linux)
//   build\Debug\test_network.exe    (Windows)

#include <iostream>
#include "network/Downloader.h"

static void show(const DownloadResult& r) {
    std::cout << (r.ok ? "[OK]   " : "[FAIL] ") << r.url << '\n'
              << "       status=" << r.httpStatus
              << " bytes=" << r.bytes
              << " file=" << r.savedPath;
    if (!r.ok) std::cout << " error=" << r.error;
    std::cout << "\n\n";
}

int main() {
    if (!initNetwork()) {
        std::cout << "libcurl could not start\n";
        return 1;
    }

    // 1. A normal page: should succeed.
    DownloadResult a = fetch("https://www.example.com/", "downloads/example.html");
    show(a);

    // 2. A missing page: should fail with status 404 and leave no file.
    DownloadResult b = fetch("https://httpbin.org/status/404", "downloads/missing.html");
    show(b);

    // 3. A host that does not exist: should fail with status 0.
    DownloadResult c = fetch("https://no-such-host.invalid/", "downloads/nohost.html");
    show(c);

    cleanupNetwork();

    bool passed = a.ok && !b.ok && !c.ok && c.httpStatus == 0;
    std::cout << (passed ? "All network checks passed\n" : "Some network checks failed\n");
    return passed ? 0 : 1;
}
