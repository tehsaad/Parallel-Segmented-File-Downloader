// FileManager.h  -  Part B: File handling (owner: Umais)
// Reads the URL list, makes safe file names, and writes the log.
// This part knows nothing about libcurl.

#ifndef FILE_MANAGER_H
#define FILE_MANAGER_H

#include <cstdint>
#include <string>
#include <vector>
#include "common/DownloadResult.h"
#include "core/Url.h"  // percentDecode, contentDispositionName

// Reads one URL per line from `path`.
// Skips empty lines and lines starting with '#'. Trims spaces.
// Returns an empty list if the file cannot be opened.
std::vector<std::string> loadUrls(const std::string& path);

// Appends one URL to the end of `path`. Returns false on error.
bool saveUrl(const std::string& url, const std::string& path);

// Appends one line describing `result` to the log file.
// Format: date time | OK/FAIL | status | bytes | saved path | url | error
void appendLog(const DownloadResult& result, const std::string& logPath);

// Prints the whole log file to the screen. Returns false if there is no log.
bool printLog(const std::string& logPath);

// Turns a URL into a safe file name, e.g.
//   "https://site.com/files/report.pdf?x=1"  ->  "report.pdf"
//   "https://site.com/my%20notes.txt"         ->  "my notes.txt"
//   "https://site.com/"                       ->  "download_<number>.html"
// The name goes through safeFileName(), so it is valid on every system.
std::string makeFileName(const std::string& url, int number);

// Makes any text safe to use as a file name on Windows, macOS and Linux:
//   * characters Windows forbids ( \ / : * ? " < > | and control codes ) -> '_'
//   * no leading dots or spaces (no hidden files, no ".."), no trailing dots or
//     spaces (Windows drops them)
//   * reserved Windows names (CON, NUL, COM1, LPT1, ...) get a '_' in front
//   * at most 180 bytes, cut at a whole UTF-8 character, keeping the extension
// Returns `fallback` if nothing usable is left.
std::string safeFileName(const std::string& name, const std::string& fallback);

// If `folder/name` already exists, returns "name(1).ext", "name(2).ext", ...
// so an earlier download is never overwritten.
std::string uniquePath(const std::string& folder, const std::string& name);

// Creates the folder (and any parent folders) if it does not exist.
bool ensureFolder(const std::string& folder);

// ---- Partial-download (.part) helpers --------------------------------------
// While a file is downloading it is written to "<finalPath>.part"; only when it
// is complete is it renamed to <finalPath>. This way a half-finished download is
// never mistaken for a finished one, and its size tells resume where to carry on.

// Returns "<finalPath>.part".
std::string partPath(const std::string& finalPath);

// Bytes already in the .part file, or 0 if there is none. This is the offset a
// resumed download should continue from.
uint64_t partSize(const std::string& finalPath);

// Renames "<finalPath>.part" to <finalPath> once the download is complete.
// Returns false if the .part file is missing or the rename fails.
bool finalizePart(const std::string& finalPath);

#endif
