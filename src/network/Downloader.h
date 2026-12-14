// Downloader.h  -  Part A: Networking (owner: Saad)
// Downloads one URL into one file using libcurl.
// This part knows nothing about urls.txt or log.txt.

#ifndef DOWNLOADER_H
#define DOWNLOADER_H

#include <cstdint>
#include <functional>
#include <string>
#include "common/DownloadResult.h"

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

// Asks the server what `url` is without downloading it (an HTTP HEAD request,
// following redirects, at most 10 seconds). Returns the Content-Type without
// extras such as "; charset=utf-8", e.g. "text/html" or "image/jpeg".
// Returns "" when the server does not say, refuses HEAD, or cannot be reached.
std::string probeContentType(const std::string& url);

// True when contentType is a web page (HTML) rather than a file.
bool isWebPage(const std::string& contentType);

// Downloads `url` and saves it to `outputPath`, always starting fresh.
// On failure the partial file is deleted and result.error says why.
// Kept for the simple console MVP.
DownloadResult fetch(const std::string& url, const std::string& outputPath);

// Resumable download.
//   * If `outputPath` already holds some bytes, continues from its current size
//     with an HTTP Range request (CURLINFO 206). The partial file is KEPT if the
//     connection drops, so a later call finishes it.
//   * If the server ignores Range and answers 200, the file is truncated and the
//     download restarts cleanly instead of corrupting it.
//   * A 416 reply (range past end) means the file is already complete.
// `progress` may be null. If it returns false the transfer is aborted and the
// partial file is kept (result.ok == false, result.error == "aborted").
DownloadResult fetchResumable(const std::string& url,
                              const std::string& outputPath,
                              ProgressFn progress = nullptr);

#endif
