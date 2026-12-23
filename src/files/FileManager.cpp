// FileManager.cpp  -  Part B: File handling (owner: Umais)

#include "files/FileManager.h"

#include <cctype>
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

// Cuts `s` to at most `maxBytes` without breaking a UTF-8 character.
static string cutUtf8(const string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) >> 6) == 2) --n;  // continuation byte
    return s.substr(0, n);
}

string safeFileName(const string& name, const string& fallback) {
    string s = name;
    for (char& c : s) {
        unsigned char u = static_cast<unsigned char>(c);
        if (string("\\/:*?\"<>|").find(c) != string::npos || u < 32 || u == 127) c = '_';
    }
    // No leading dots/spaces, no trailing dots/spaces.
    size_t a = s.find_first_not_of(". ");
    s = (a == string::npos) ? "" : s.substr(a);
    while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
    if (s.empty() || s.find_first_not_of('_') == string::npos) return fallback;

    // Reserved device names on Windows, with or without an extension.
    string stem = s.substr(0, s.find('.'));
    for (char& c : stem) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    static const char* reserved[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    bool isReserved = false;
    for (const char* r : reserved) isReserved = isReserved || stem == r;
    if (stem.size() == 4 && (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) &&
        stem[3] >= '0' && stem[3] <= '9')
        isReserved = true;
    if (isReserved) s = "_" + s;

    // Length: keep the extension (if it is short), cut the rest.
    const size_t maxBytes = 180;
    if (s.size() > maxBytes) {
        size_t dot = s.rfind('.');
        string ext = (dot != string::npos && s.size() - dot <= 16) ? s.substr(dot) : "";
        string base = s.substr(0, s.size() - ext.size());
        s = cutUtf8(base, maxBytes - ext.size()) + ext;
    }
    return s;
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

    return safeFileName(percentDecode(name), "download_" + to_string(number) + ".html");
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
