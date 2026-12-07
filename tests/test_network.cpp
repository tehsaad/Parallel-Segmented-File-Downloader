// test_network.cpp  -  tests Part A on its own, without the file handling part.
// Build on the Networking branch, run from the project folder:
//   ./build/test_network            (Linux)
//   build\Debug\test_network.exe    (Windows)
//
// The first three checks need the internet. The resume checks reuse a file that
// was downloaded successfully, truncate it, and make sure finishing it gives the
// same bytes back - whether the server supports Range (206) or restarts (200).

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "network/Downloader.h"

namespace fs = std::filesystem;

static void show(const DownloadResult& r) {
    std::cout << (r.ok ? "[OK]   " : "[FAIL] ") << r.url << '\n'
              << "       status=" << r.httpStatus
              << " bytes=" << r.bytes
              << " resumedFrom=" << r.resumedFrom
              << " file=" << r.savedPath;
    if (!r.ok) std::cout << " error=" << r.error;
    std::cout << "\n\n";
}

// Reads a whole file into a string so two downloads can be compared byte for byte.
static std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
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

    // 4. Resume: take the file from check 1, chop it in half, then finish it with
    //    fetchResumable. The completed file must match the original exactly.
    bool resumeOk = false;
    if (a.ok) {
        std::string whole = readAll("downloads/example.html");
        const std::string partial = "downloads/example_resume.html";
        {
            std::ofstream out(partial, std::ios::binary);
            out.write(whole.data(), static_cast<std::streamsize>(whole.size() / 2));
        }
        std::cout << "Resuming from " << (whole.size() / 2) << " of " << whole.size()
                  << " bytes...\n";
        DownloadResult d = fetchResumable("https://www.example.com/", partial);
        show(d);
        resumeOk = d.ok && readAll(partial) == whole;
        std::cout << (resumeOk ? "Resumed file matches the original\n\n"
                               : "Resumed file does NOT match the original\n\n");
        std::error_code ec;
        fs::remove(partial, ec);
    }

    // 5. Pause/cancel: a progress hook that says "stop" must abort the transfer,
    //    report error "aborted", and NOT delete the partial file (so it can
    //    later be resumed).
    const std::string abortPath = "downloads/example_abort.html";
    DownloadResult e = fetchResumable(
        "https://www.example.com/", abortPath,
        [](unsigned long, unsigned long) { return false; });  // abort at once
    show(e);
    bool abortOk = !e.ok && e.error == "aborted" && fs::exists(abortPath);
    std::cout << (abortOk ? "Abort kept the partial file\n\n"
                          : "Abort did not behave as expected\n\n");
    {
        std::error_code ec;
        fs::remove(abortPath, ec);
    }

    cleanupNetwork();

    bool passed = a.ok && !b.ok && !c.ok && c.httpStatus == 0 && resumeOk && abortOk;
    std::cout << (passed ? "All network checks passed\n" : "Some network checks failed\n");
    return passed ? 0 : 1;
}
