// Downloader.h  -  Part A: Networking (owner: Saad)
// Downloads one URL into one file using libcurl, and asks servers about links.
// This part knows nothing about urls.txt or log.txt.

#ifndef DOWNLOADER_H
#define DOWNLOADER_H

#include <cstdint>
#include <functional>
#include <string>

#include "common/DownloadResult.h"
#include "core/RetryPolicy.h"
#include "network/NetOptions.h"

// Call once at the start of main(), before any fetch().
bool initNetwork();

// Call once at the end of main().
void cleanupNetwork();

// Progress / cancellation hook.
//   bytesNow   - total bytes on disk so far (resumed bytes + bytes this attempt)
//   totalBytes - full expected size, or 0 when the server did not report it
// Return true to keep going, false to abort the transfer. Returning false is
// how the GUI implements Pause and Cancel. The hook is called from the thread
// that runs the download.
using ProgressFn = std::function<bool(uint64_t bytesNow, uint64_t totalBytes)>;

// What the server says about a link, without downloading it. One small GET for
// the first 1 KB (many servers answer HEAD wrongly), following redirects.
struct LinkInfo {
    bool ok = false;            // the server answered with success
    long httpStatus = 0;
    std::string error;          // why not, when ok is false
    ErrorKind kind = ErrorKind::None;
    int retryAfterSeconds = -1;
    std::string contentType;    // "video/mp4" (lower case, no "; charset")
    std::string fileName;       // Content-Disposition name, else from the final URL ("" if none)
    uint64_t totalBytes = 0;    // 0 = unknown
    bool rangeOk = false;       // can be split and resumed
    std::string effectiveUrl;   // after redirects
    std::string validator;      // ETag, else Last-Modified ("" if none)
    std::string head;           // the first bytes (up to 1 KB), to tell what the file really is
};
LinkInfo probeLink(const std::string& url, const NetOptions& options = NetOptions());

// Downloads a small resource (a playlist, a key, one stream piece) into memory.
// `rangeStart`/`rangeLength` (>= 0) ask for part of it. Retries transient errors
// as options.retry says. At most `maxBytes`.
bool fetchToMemory(const std::string& url, const NetOptions& options, std::string& body,
                   std::string& error, ErrorKind* kind = nullptr, std::string* effectiveUrl = nullptr,
                   int64_t rangeStart = -1, int64_t rangeLength = -1,
                   uint64_t maxBytes = 64ull << 20);

// The Content-Type of a link ("text/html", "image/jpeg"), "" if unknown.
std::string probeContentType(const std::string& url);

// True when contentType is a web page (HTML) rather than a file.
bool isWebPage(const std::string& contentType);

// Downloads `url` and saves it to `outputPath`, always starting fresh.
// On failure the partial file is deleted and result.error says why.
// Kept for the simple console MVP.
DownloadResult fetch(const std::string& url, const std::string& outputPath);

// Resumable download.
//   * If `outputPath` already holds some bytes, continues from its current size
//     with an HTTP Range request (206). The partial file is KEPT if the
//     connection drops, so a later call finishes it.
//   * If the server ignores Range and answers 200, the file is truncated and the
//     download restarts cleanly instead of corrupting it.
//   * A 416 reply (range past end) means the file is already complete.
//   * Transient errors are retried as options.retry says, continuing where the
//     file stopped.
// `progress` may be null. If it returns false the transfer is aborted and the
// partial file is kept (result.ok == false, result.error == "aborted").
DownloadResult fetchResumable(const std::string& url, const std::string& outputPath,
                              ProgressFn progress = nullptr);
DownloadResult fetchResumable(const std::string& url, const std::string& outputPath,
                              const NetOptions& options, ProgressFn progress);

// ---- shared with MultipartDownloader / StreamDownloader --------------------

// Safe defaults for every request: only http/https (also after redirects), TLS
// certificates checked, at most 10 redirects, a stall guard, a user agent,
// referer and cookies from `options`.
void applyNetOptions(void* curlHandle, const NetOptions& options);

// ErrorKind for a libcurl result code (a CURLcode as int).
ErrorKind classifyCurlCode(int code);

// A plain explanation for a libcurl error.
std::string friendlyCurlError(int code, const std::string& detail);

// Sleeps `ms` in short steps; returns false early if `abort` becomes true.
bool sleepUnlessAborted(long long ms, const std::atomic<bool>* abort);

#endif
