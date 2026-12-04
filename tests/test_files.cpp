// test_files.cpp  -  tests Part B on its own, without libcurl.
// It uses fake DownloadResult values instead of real downloads.
// Build on the File-Handling branch, run from the project folder:
//   ./build/test_files            (Linux)
//   build\Debug\test_files.exe    (Windows)

#include <cstdio>
#include <fstream>
#include <iostream>
#include "files/FileManager.h"

static int failures = 0;

static void check(bool condition, const std::string& what) {
    std::cout << (condition ? "[PASS] " : "[FAIL] ") << what << '\n';
    if (!condition) ++failures;
}

int main() {
    const std::string folder = "test_output";
    check(ensureFolder(folder), "ensureFolder creates the folder");

    // --- loadUrls -----------------------------------------------------------
    {
        std::ofstream f(folder + "/urls.txt");
        f << "# comment line\n"
          << "https://a.com/one.zip\r\n"   // Windows line ending
          << "\n"
          << "   https://b.com/two.pdf   \n";
    }
    std::vector<std::string> urls = loadUrls(folder + "/urls.txt");
    check(urls.size() == 2, "loadUrls skips comments and blank lines");
    check(urls.size() == 2 && urls[0] == "https://a.com/one.zip", "loadUrls removes \\r");
    check(urls.size() == 2 && urls[1] == "https://b.com/two.pdf", "loadUrls trims spaces");
    check(loadUrls(folder + "/does_not_exist.txt").empty(), "missing file gives empty list");

    check(saveUrl("https://c.com/three.txt", folder + "/urls.txt"), "saveUrl appends");
    check(loadUrls(folder + "/urls.txt").size() == 3, "saved URL is read back");

    // --- makeFileName -------------------------------------------------------
    check(makeFileName("https://site.com/files/report.pdf", 1) == "report.pdf", "name from path");
    check(makeFileName("https://site.com/a/b.zip?token=1#top", 1) == "b.zip", "query removed");
    check(makeFileName("https://site.com/", 7) == "download_7.html", "no name -> download_7.html");
    check(makeFileName("https://site.com", 3) == "download_3.html", "host only -> download_3.html");
    check(makeFileName("https://site.com/a:b*c.txt", 1) == "a_b_c.txt", "bad characters replaced");

    // --- uniquePath ---------------------------------------------------------
    std::string first = uniquePath(folder, "same.txt");
    std::ofstream(first) << "x";
    std::string second = uniquePath(folder, "same.txt");
    check(first != second, "uniquePath does not overwrite");
    check(second.find("same(1).txt") != std::string::npos, "second copy is same(1).txt");

    // --- appendLog with fake results ---------------------------------------
    DownloadResult good;
    good.url = "https://a.com/one.zip";
    good.httpStatus = 200;
    good.bytes = 1234;
    good.savedPath = "downloads/one.zip";
    good.ok = true;

    DownloadResult bad;
    bad.url = "https://a.com/missing";
    bad.httpStatus = 404;
    bad.error = "server returned HTTP 404";

    const std::string log = folder + "/log.txt";
    std::remove(log.c_str());
    appendLog(good, log);
    appendLog(bad, log);

    std::ifstream in(log);
    std::string line1, line2;
    std::getline(in, line1);
    std::getline(in, line2);
    check(line1.find("OK") != std::string::npos && line1.find("1234 bytes") != std::string::npos,
          "log line for a good download");
    check(line2.find("FAIL") != std::string::npos && line2.find("HTTP 404") != std::string::npos,
          "log line for a failed download");

    std::cout << "\nLog file contents:\n";
    printLog(log);

    std::cout << '\n' << (failures == 0 ? "All file checks passed\n" : "Some file checks failed\n");
    return failures == 0 ? 0 : 1;
}
