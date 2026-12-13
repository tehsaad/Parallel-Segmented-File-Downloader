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

using namespace std;

namespace fs = filesystem;

static void show(const DownloadResult& r) {
    cout << (r.ok ? "[OK]   " : "[FAIL] ") << r.url << '\n'
              << "       status=" << r.httpStatus
              << " bytes=" << r.bytes
              << " resumedFrom=" << r.resumedFrom
              << " file=" << r.savedPath;
    if (!r.ok) cout << " error=" << r.error;
    cout << "\n\n";
}

// Reads a whole file into a string so two downloads can be compared byte for byte.
static string readAll(const string& path) {
    ifstream in(path, ios::binary);
    return string(istreambuf_iterator<char>(in), {});
}

int main() {
    if (!initNetwork()) {
        cout << "libcurl could not start\n";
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
        string whole = readAll("downloads/example.html");
        const string partial = "downloads/example_resume.html";
        {
            ofstream out(partial, ios::binary);
            out.write(whole.data(), static_cast<streamsize>(whole.size() / 2));
        }
        cout << "Resuming from " << (whole.size() / 2) << " of " << whole.size()
                  << " bytes...\n";
        DownloadResult d = fetchResumable("https://www.example.com/", partial);
        show(d);
        resumeOk = d.ok && readAll(partial) == whole;
        cout << (resumeOk ? "Resumed file matches the original\n\n"
                               : "Resumed file does NOT match the original\n\n");
        error_code ec;
        fs::remove(partial, ec);
    }

    // 5. Pause/cancel: a progress hook that says "stop" must abort the transfer,
    //    report error "aborted", and NOT delete the partial file (so it can
    //    later be resumed).
    const string abortPath = "downloads/example_abort.html";
    DownloadResult e = fetchResumable(
        "https://www.example.com/", abortPath,
        [](uint64_t, uint64_t) { return false; });  // abort at once
    show(e);
    bool abortOk = !e.ok && e.error == "aborted" && fs::exists(abortPath);
    cout << (abortOk ? "Abort kept the partial file\n\n"
                          : "Abort did not behave as expected\n\n");
    {
        error_code ec;
        fs::remove(abortPath, ec);
    }

    cleanupNetwork();

    bool passed = a.ok && !b.ok && !c.ok && c.httpStatus == 0 && resumeOk && abortOk;
    cout << (passed ? "All network checks passed\n" : "Some network checks failed\n");
    return passed ? 0 : 1;
}
