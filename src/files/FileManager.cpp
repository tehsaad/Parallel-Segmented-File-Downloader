// FileManager.cpp  -  Part B: File handling (owner: Umais)

#include "files/FileManager.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace std;

namespace fs = filesystem;

// Removes spaces, tabs and '\r' (Windows line endings) from both ends.
static string trim(const string& text) {
    const string blanks = " \t\r\n";
    size_t start = text.find_first_not_of(blanks);
    if (start == string::npos) return "";
    size_t end = text.find_last_not_of(blanks);
    return text.substr(start, end - start + 1);
}

static string currentTime() {
    time_t now = time(nullptr);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", localtime(&now));
    return buffer;
}

vector<string> loadUrls(const string& path) {
    vector<string> urls;
    ifstream in(path);
    if (!in) return urls;

    string line;
    while (getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        urls.push_back(line);
    }
    return urls;
}

bool saveUrl(const string& url, const string& path) {
    ofstream out(path, ios::app);
    if (!out) return false;
    out << url << '\n';
    return static_cast<bool>(out);
}

void appendLog(const DownloadResult& result, const string& logPath) {
    ofstream out(logPath, ios::app);  // app = add to the end, never overwrite
    if (!out) {
        cerr << "Warning: could not open log file " << logPath << '\n';
        return;
    }
    out << currentTime() << " | "
        << (result.ok ? "OK  " : "FAIL") << " | "
        << result.httpStatus << " | "
        << result.bytes << " bytes | "
        << (result.ok ? result.savedPath : "-") << " | "
        << result.url;
    if (!result.ok) out << " | " << result.error;
    out << '\n';
}

bool printLog(const string& logPath) {
    ifstream in(logPath);
    if (!in) return false;

    string line;
    int count = 0;
    while (getline(in, line)) {
        cout << line << '\n';
        ++count;
    }
    if (count == 0) cout << "(log is empty)\n";
    return true;
}

string makeFileName(const string& url, int number) {
    string name = url;

    // Cut off "?query" and "#fragment".
    size_t cut = name.find_first_of("?#");
    if (cut != string::npos) name = name.substr(0, cut);

    // Remove "scheme://" so the host is not mistaken for a file name.
    size_t scheme = name.find("://");
    if (scheme != string::npos) name = name.substr(scheme + 3);

    // Keep only the part after the last '/'. No '/' means only a host was given.
    size_t slash = name.find_last_of('/');
    name = (slash == string::npos) ? "" : name.substr(slash + 1);

    // Replace characters Windows does not allow in file names.
    for (char& c : name) {
        if (string("\\/:*?\"<>|").find(c) != string::npos ||
            static_cast<unsigned char>(c) < 32) {
            c = '_';
        }
    }

    if (name.empty() || name == "." || name == "..") {
        name = "download_" + to_string(number) + ".html";
    }
    return name;
}

string uniquePath(const string& folder, const string& name) {
    fs::path candidate = fs::path(folder) / name;
    if (!fs::exists(candidate)) return candidate.string();

    string stem = fs::path(name).stem().string();
    string ext = fs::path(name).extension().string();
    for (int i = 1;; ++i) {
        candidate = fs::path(folder) / (stem + "(" + to_string(i) + ")" + ext);
        if (!fs::exists(candidate)) return candidate.string();
    }
}

bool ensureFolder(const string& folder) {
    error_code ec;
    fs::create_directories(folder, ec);
    return fs::is_directory(folder);
}

string partPath(const string& finalPath) {
    return finalPath + ".part";
}

uint64_t partSize(const string& finalPath) {
    error_code ec;
    auto size = fs::file_size(partPath(finalPath), ec);
    if (ec) return 0;
    return static_cast<uint64_t>(size);
}

bool finalizePart(const string& finalPath) {
    error_code ec;
    fs::path part = partPath(finalPath);
    if (!fs::exists(part, ec)) return false;
    fs::rename(part, finalPath, ec);
    return !ec;
}
