// main.cpp  -  Integration: joins Part A (network) and Part B (files + database).
// Run from the project folder so data/ and downloads/ are found.
//
// A download is written to "<file>.part" while it runs and renamed to "<file>"
// only when it finishes, so an interrupted download can be resumed from the
// bytes already on disk. Every download is also recorded in a small SQLite
// database (data/downloads.db) so the history survives closing the program.

#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "common/DownloadResult.h"
#include "files/Database.h"
#include "files/FileManager.h"
#include "network/Downloader.h"

using namespace std;

const string URL_FILE = "data/urls.txt";
const string LOG_FILE = "data/log.txt";
const string DB_FILE = "data/downloads.db";
const string DOWNLOAD_FOLDER = "downloads";

// Prints a simple in-place percentage bar; returns true so the download goes on.
static bool showProgress(uint64_t now, uint64_t total) {
    if (total > 0) {
        int percent = static_cast<int>((now * 100) / total);
        cout << "\r  " << percent << "% (" << now << " / " << total << " bytes)   "
                  << flush;
    } else {
        cout << "\r  " << now << " bytes   " << flush;
    }
    return true;
}

// Downloads one URL into its .part file, finalises it, and records everything in
// the database. `rec` is updated and saved. Returns true on success.
static bool runDownload(Database& db, DownloadRecord& rec) {
    rec.status = DownloadStatus::Downloading;
    db.save(rec);

    cout << "Downloading " << rec.url << " ...\n";
    const string part = partPath(rec.savePath);
    DownloadResult result = fetchResumable(rec.url, part, showProgress);
    cout << '\n';

    rec.bytes = result.bytes;
    if (result.totalBytes > 0) rec.totalBytes = result.totalBytes;

    if (result.ok) {
        if (!finalizePart(rec.savePath)) {
            result.ok = false;
            result.error = "could not rename .part file";
        }
    }

    if (result.ok) {
        rec.status = DownloadStatus::Completed;
        rec.error.clear();
        result.savedPath = rec.savePath;
        cout << "  Saved " << result.bytes << " bytes to " << rec.savePath
                  << " (HTTP " << result.httpStatus << ")\n";
    } else if (result.error == "aborted") {
        rec.status = DownloadStatus::Paused;
        cout << "  Paused. " << rec.bytes << " bytes kept; resume later.\n";
    } else {
        rec.status = DownloadStatus::Failed;
        rec.error = result.error;
        cout << "  Failed: " << result.error << '\n';
    }

    db.save(rec);
    appendLog(result, LOG_FILE);
    return result.ok;
}

// Builds a fresh record for a URL and downloads it.
static string askLine(const string& prompt);  // defined further down

// Warns when the link is a web page (HTML) instead of a file such as an
// image, PDF or zip, and asks whether to download it anyway.
static bool confirmIfWebPage(const string& url) {
    string type = probeContentType(url);
    if (!isWebPage(type)) return true;   // a file, or the server did not say
    cout << "Warning: this link is a web page (" << type << "), not a file.\n"
         << "You will get the page's HTML, not the images or files on it.\n"
         << "To download a picture, right-click it in the browser and copy the image address.\n";
    string answer = askLine("Download the page anyway? (y/n): ");
    return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

static bool downloadNew(Database& db, const string& url, int number) {
    string name = makeFileName(url, number);
    DownloadRecord rec;
    rec.url = url;
    rec.fileName = name;
    rec.savePath = uniquePath(DOWNLOAD_FOLDER, name);
    rec.status = DownloadStatus::Queued;
    db.save(rec);
    return runDownload(db, rec);
}

static void downloadAllFromFile(Database& db) {
    vector<string> urls = loadUrls(URL_FILE);
    if (urls.empty()) {
        cout << "No URLs found in " << URL_FILE << '\n';
        return;
    }
    int succeeded = 0;
    for (size_t i = 0; i < urls.size(); ++i) {
        cout << '[' << (i + 1) << '/' << urls.size() << "] ";
        if (downloadNew(db, urls[i], static_cast<int>(i + 1))) ++succeeded;
    }
    cout << "\nDone: " << succeeded << " of " << urls.size() << " downloads succeeded.\n";
}

static void resumeUnfinished(Database& db) {
    vector<DownloadRecord> all = db.loadAll();
    int resumed = 0;
    for (DownloadRecord& rec : all) {
        if (rec.status != DownloadStatus::Paused && rec.status != DownloadStatus::Failed)
            continue;
        cout << "Resuming " << rec.fileName << " from " << partSize(rec.savePath)
                  << " bytes...\n";
        if (runDownload(db, rec)) ++resumed;
    }
    if (all.empty())
        cout << "No downloads recorded yet.\n";
    else
        cout << "Resumed/finished " << resumed << " download(s).\n";
}

static void showHistory(Database& db) {
    vector<DownloadRecord> all = db.loadAll();
    if (all.empty()) {
        cout << "(no downloads recorded yet)\n";
        return;
    }
    cout << "ID  | status     | bytes/total           | file\n"
              << "----+------------+-----------------------+------------------------\n";
    for (const DownloadRecord& r : all) {
        cout << r.id << "\t| " << statusToText(r.status);
        for (size_t i = statusToText(r.status).size(); i < 11; ++i) cout << ' ';
        cout << "| " << r.bytes << " / "
                  << (r.totalBytes ? to_string(r.totalBytes) : string("?"))
                  << "\t| " << r.fileName << '\n';
    }
}

static void showUrlList() {
    vector<string> urls = loadUrls(URL_FILE);
    if (urls.empty()) {
        cout << "(no URLs saved)\n";
        return;
    }
    for (size_t i = 0; i < urls.size(); ++i) {
        cout << (i + 1) << ". " << urls[i] << '\n';
    }
}

static string askLine(const string& prompt) {
    cout << prompt;
    string line;
    getline(cin, line);
    return line;
}

int main() {
    if (!initNetwork()) {
        cout << "Could not start libcurl.\n";
        return 1;
    }
    ensureFolder("data");
    ensureFolder(DOWNLOAD_FOLDER);

    Database db;
    if (!db.open(DB_FILE)) {
        cout << "Could not open the database: " << db.lastError() << '\n';
        cleanupNetwork();
        return 1;
    }

    int choice = 0;
    do {
        cout << "\n===== Parallel Segmented File Downloader =====\n"
                  << "1. Download a single URL\n"
                  << "2. Add a URL to the list (" << URL_FILE << ")\n"
                  << "3. Show the URL list\n"
                  << "4. Download every URL in the list\n"
                  << "5. Show download history (database)\n"
                  << "6. Resume paused / failed downloads\n"
                  << "0. Exit\n"
                  << "Choice: ";

        if (!(cin >> choice)) {          // letters typed instead of a number
            if (cin.eof()) break;
            cin.clear();
            choice = -1;
        }
        cin.ignore(numeric_limits<streamsize>::max(), '\n');

        switch (choice) {
            case 1: {
                string url = askLine("Enter URL: ");
                if (!url.empty() && confirmIfWebPage(url)) downloadNew(db, url, 1);
                break;
            }
            case 2: {
                string url = askLine("Enter URL to save: ");
                if (!url.empty() && saveUrl(url, URL_FILE)) cout << "Saved.\n";
                else cout << "Nothing saved.\n";
                break;
            }
            case 3: showUrlList();        break;
            case 4: downloadAllFromFile(db); break;
            case 5: showHistory(db);      break;
            case 6: resumeUnfinished(db); break;
            case 0: cout << "Goodbye.\n"; break;
            default: cout << "Please enter a number from the menu.\n";
        }
    } while (choice != 0);

    db.close();
    cleanupNetwork();
    return 0;
}
