// FileManager.cpp  -  Part B: File handling (owner: Umais)

#include "files/FileManager.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

// Removes spaces, tabs and '\r' (Windows line endings) from both ends.
static std::string trim(const std::string& text) {
    const std::string blanks = " \t\r\n";
    size_t start = text.find_first_not_of(blanks);
    if (start == std::string::npos) return "";
    size_t end = text.find_last_not_of(blanks);
    return text.substr(start, end - start + 1);
}

static std::string currentTime() {
    std::time_t now = std::time(nullptr);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    return buffer;
}

std::vector<std::string> loadUrls(const std::string& path) {
    std::vector<std::string> urls;
    std::ifstream in(path);
    if (!in) return urls;

    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        urls.push_back(line);
    }
    return urls;
}

bool saveUrl(const std::string& url, const std::string& path) {
    std::ofstream out(path, std::ios::app);
    if (!out) return false;
    out << url << '\n';
    return static_cast<bool>(out);
}

void appendLog(const DownloadResult& result, const std::string& logPath) {
    std::ofstream out(logPath, std::ios::app);  // app = add to the end, never overwrite
    if (!out) {
        std::cerr << "Warning: could not open log file " << logPath << '\n';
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

bool printLog(const std::string& logPath) {
    std::ifstream in(logPath);
    if (!in) return false;

    std::string line;
    int count = 0;
    while (std::getline(in, line)) {
        std::cout << line << '\n';
        ++count;
    }
    if (count == 0) std::cout << "(log is empty)\n";
    return true;
}

std::string makeFileName(const std::string& url, int number) {
    std::string name = url;

    // Cut off "?query" and "#fragment".
    size_t cut = name.find_first_of("?#");
    if (cut != std::string::npos) name = name.substr(0, cut);

    // Remove "scheme://" so the host is not mistaken for a file name.
    size_t scheme = name.find("://");
    if (scheme != std::string::npos) name = name.substr(scheme + 3);

    // Keep only the part after the last '/'. No '/' means only a host was given.
    size_t slash = name.find_last_of('/');
    name = (slash == std::string::npos) ? "" : name.substr(slash + 1);

    // Replace characters Windows does not allow in file names.
    for (char& c : name) {
        if (std::string("\\/:*?\"<>|").find(c) != std::string::npos ||
            static_cast<unsigned char>(c) < 32) {
            c = '_';
        }
    }

    if (name.empty() || name == "." || name == "..") {
        name = "download_" + std::to_string(number) + ".html";
    }
    return name;
}

std::string uniquePath(const std::string& folder, const std::string& name) {
    fs::path candidate = fs::path(folder) / name;
    if (!fs::exists(candidate)) return candidate.string();

    std::string stem = fs::path(name).stem().string();
    std::string ext = fs::path(name).extension().string();
    for (int i = 1;; ++i) {
        candidate = fs::path(folder) / (stem + "(" + std::to_string(i) + ")" + ext);
        if (!fs::exists(candidate)) return candidate.string();
    }
}

bool ensureFolder(const std::string& folder) {
    std::error_code ec;
    fs::create_directories(folder, ec);
    return fs::is_directory(folder);
}

std::string partPath(const std::string& finalPath) {
    return finalPath + ".part";
}

unsigned long partSize(const std::string& finalPath) {
    std::error_code ec;
    auto size = fs::file_size(partPath(finalPath), ec);
    if (ec) return 0;
    return static_cast<unsigned long>(size);
}

bool finalizePart(const std::string& finalPath) {
    std::error_code ec;
    fs::path part = partPath(finalPath);
    if (!fs::exists(part, ec)) return false;
    fs::rename(part, finalPath, ec);
    return !ec;
}
