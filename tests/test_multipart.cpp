// test_multipart.cpp  -  tests the parallel segmented download (Part A extension).
// Needs the internet. Build on the Parallel-Download branch, run from the project
// folder: ./build/test_multipart
//
// It downloads the same URL two ways - once as a single stream, once split into
// four parallel parts - and checks that the bytes are identical and that the
// split really used four segments.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "network/Downloader.h"
#include "network/MultipartDownloader.h"

namespace fs = std::filesystem;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << '\n';
    if (!ok) ++failures;
}

static std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

int main() {
    if (!initNetwork()) {
        std::cout << "libcurl could not start\n";
        return 1;
    }

    const std::string url = "https://www.example.com/";

    // Reference: a plain single-stream download.
    DownloadResult single = fetch(url, "downloads/mp_single.html");
    check(single.ok, "single-stream reference download succeeds");

    // Split into four parallel parts.
    int partsUsed = -1;
    DownloadResult multi = fetchParallel(url, "downloads/mp_multi.html", 4, nullptr, &partsUsed);
    check(multi.ok, "4-part parallel download succeeds");
    check(partsUsed == 4, "the download was actually split into 4 parts");
    check(single.ok && multi.ok && readAll("downloads/mp_single.html") ==
                                        readAll("downloads/mp_multi.html"),
          "parallel result is byte-for-byte identical to the single stream");
    check(multi.ok && multi.bytes == single.bytes, "byte counts match");

    // The segment files and the .meta sidecar must be cleaned up after combining.
    bool leftovers = fs::exists("downloads/mp_multi.html.0") ||
                     fs::exists("downloads/mp_multi.html.meta");
    check(!leftovers, "segment files and .meta are removed after combining");

    // Tidy up.
    std::error_code ec;
    fs::remove("downloads/mp_single.html", ec);
    fs::remove("downloads/mp_multi.html", ec);

    cleanupNetwork();

    std::cout << '\n'
              << (failures == 0 ? "All multipart checks passed\n"
                                : "Some multipart checks failed\n");
    return failures == 0 ? 0 : 1;
}
