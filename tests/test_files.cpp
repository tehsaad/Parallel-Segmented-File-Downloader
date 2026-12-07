// test_files.cpp  -  tests Part B on its own, without libcurl.
// It uses fake DownloadResult values instead of real downloads.
// Build on the File-Handling branch, run from the project folder:
//   ./build/test_files            (Linux)
//   build\Debug\test_files.exe    (Windows)

#include <cstdio>
#include <fstream>
#include <iostream>
#include "files/Database.h"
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

    // --- .part helpers ------------------------------------------------------
    {
        const std::string finalPath = folder + "/movie.mp4";
        std::remove(finalPath.c_str());
        std::remove(partPath(finalPath).c_str());

        check(partPath(finalPath) == finalPath + ".part", ".part path is name + .part");
        check(partSize(finalPath) == 0, "partSize is 0 when there is no .part file");

        std::ofstream(partPath(finalPath), std::ios::binary) << "12345";  // 5 bytes
        check(partSize(finalPath) == 5, "partSize reports the bytes in the .part file");

        check(finalizePart(finalPath), "finalizePart renames .part to the final file");
        check(std::ifstream(finalPath).good(), "final file exists after finalize");
        check(partSize(finalPath) == 0, ".part file is gone after finalize");
        check(!finalizePart(finalPath), "finalizePart fails when there is no .part file");
    }

    // --- SQLite download records --------------------------------------------
    {
        const std::string dbPath = folder + "/downloads.db";
        std::remove(dbPath.c_str());

        long long id1 = 0;
        {
            Database db;
            check(db.open(dbPath), "database opens and creates the schema");

            DownloadRecord r1;
            r1.url = "https://a.com/one.zip";
            r1.fileName = "one.zip";
            r1.savePath = "downloads/one.zip";
            r1.status = DownloadStatus::Queued;
            check(db.save(r1) && r1.id > 0, "save() inserts a new row and sets the id");
            id1 = r1.id;

            // Update the SAME record: must not create a second row.
            r1.status = DownloadStatus::Completed;
            r1.bytes = 2048;
            r1.totalBytes = 2048;
            check(db.save(r1), "save() updates the existing row");
            check(db.loadAll().size() == 1, "updating does not create a duplicate row");

            // A second download, left mid-flight as Downloading.
            DownloadRecord r2;
            r2.url = "https://b.com/two.iso";
            r2.fileName = "two.iso";
            r2.savePath = "downloads/two.iso";
            r2.status = DownloadStatus::Downloading;
            r2.bytes = 500;
            r2.totalBytes = 4000;
            check(db.save(r2), "save() inserts a second row");
        }

        // Reopen: the data must survive, newest first, and the row that was
        // Downloading must come back as Paused.
        {
            Database db;
            check(db.open(dbPath), "database reopens the existing file");
            std::vector<DownloadRecord> all = db.loadAll();
            check(all.size() == 2, "both records persist across reopen");
            check(all.size() == 2 && all[0].url == "https://b.com/two.iso",
                  "loadAll returns newest first");
            check(all.size() == 2 && all[0].status == DownloadStatus::Paused,
                  "stale Downloading row loads as Paused");
            check(all.size() == 2 && all[1].status == DownloadStatus::Completed &&
                  all[1].bytes == 2048,
                  "completed row keeps its status and byte count");

            check(db.remove(id1), "remove() deletes a row");
            check(db.loadAll().size() == 1, "row count drops after remove");
        }

        check(statusFromText(statusToText(DownloadStatus::Failed)) == DownloadStatus::Failed,
              "status round-trips through text");
    }

    std::cout << '\n' << (failures == 0 ? "All file checks passed\n" : "Some file checks failed\n");
    return failures == 0 ? 0 : 1;
}
