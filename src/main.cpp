// main.cpp  -  Integration: joins Part A (network) and Part B (files).
// Run from the project folder so data/ and downloads/ are found.

#include <iostream>
#include <limits>
#include <string>

#include "common/DownloadResult.h"
#include "files/FileManager.h"
#include "network/Downloader.h"

const std::string URL_FILE = "data/urls.txt";
const std::string LOG_FILE = "data/log.txt";
const std::string DOWNLOAD_FOLDER = "downloads";

// Downloads one URL, prints the result and writes it to the log.
// `number` is only used to name pages that have no file name in the URL.
static bool downloadOne(const std::string& url, int number) {
    std::string name = makeFileName(url, number);
    std::string path = uniquePath(DOWNLOAD_FOLDER, name);

    std::cout << "Downloading " << url << " ...\n";
    DownloadResult result = fetch(url, path);   // Part A
    appendLog(result, LOG_FILE);                // Part B

    if (result.ok) {
        std::cout << "  Saved " << result.bytes << " bytes to " << result.savedPath
                  << " (HTTP " << result.httpStatus << ")\n";
    } else {
        std::cout << "  Failed: " << result.error << '\n';
    }
    return result.ok;
}

static void downloadAllFromFile() {
    std::vector<std::string> urls = loadUrls(URL_FILE);
    if (urls.empty()) {
        std::cout << "No URLs found in " << URL_FILE << '\n';
        return;
    }

    int succeeded = 0;
    for (size_t i = 0; i < urls.size(); ++i) {
        std::cout << '[' << (i + 1) << '/' << urls.size() << "] ";
        if (downloadOne(urls[i], static_cast<int>(i + 1))) ++succeeded;
    }
    std::cout << "\nDone: " << succeeded << " of " << urls.size() << " downloads succeeded.\n";
}

static void showUrlList() {
    std::vector<std::string> urls = loadUrls(URL_FILE);
    if (urls.empty()) {
        std::cout << "(no URLs saved)\n";
        return;
    }
    for (size_t i = 0; i < urls.size(); ++i) {
        std::cout << (i + 1) << ". " << urls[i] << '\n';
    }
}

static std::string askLine(const std::string& prompt) {
    std::cout << prompt;
    std::string line;
    std::getline(std::cin, line);
    return line;
}

int main() {
    if (!initNetwork()) {
        std::cout << "Could not start libcurl.\n";
        return 1;
    }
    ensureFolder("data");
    ensureFolder(DOWNLOAD_FOLDER);

    int choice = 0;
    do {
        std::cout << "\n===== Personal Download Manager =====\n"
                  << "1. Download a single URL\n"
                  << "2. Add a URL to the list (" << URL_FILE << ")\n"
                  << "3. Show the URL list\n"
                  << "4. Download every URL in the list\n"
                  << "5. Show the download log\n"
                  << "0. Exit\n"
                  << "Choice: ";

        if (!(std::cin >> choice)) {          // letters typed instead of a number
            if (std::cin.eof()) break;
            std::cin.clear();
            choice = -1;
        }
        std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        switch (choice) {
            case 1: {
                std::string url = askLine("Enter URL: ");
                if (!url.empty()) downloadOne(url, 1);
                break;
            }
            case 2: {
                std::string url = askLine("Enter URL to save: ");
                if (!url.empty() && saveUrl(url, URL_FILE)) std::cout << "Saved.\n";
                else std::cout << "Nothing saved.\n";
                break;
            }
            case 3:
                showUrlList();
                break;
            case 4:
                downloadAllFromFile();
                break;
            case 5:
                if (!printLog(LOG_FILE)) std::cout << "No downloads logged yet.\n";
                break;
            case 0:
                std::cout << "Goodbye.\n";
                break;
            default:
                std::cout << "Please enter a number from the menu.\n";
        }
    } while (choice != 0);

    cleanupNetwork();
    return 0;
}
