// Downloader.cpp  -  Part A: Networking (owner: Saad)

#include "network/Downloader.h"

#include <curl/curl.h>

#include <cstdio>       // std::remove
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

// Everything the write callback needs, passed to libcurl as one pointer.
struct WriteTarget {
    std::ofstream* file;      // the open output file
    std::uint64_t written;    // bytes written during THIS attempt
};

// Passed to the progress callback.
struct ProgressState {
    ProgressFn fn;
    std::uint64_t resumedFrom;  // bytes already on disk before this attempt
};

// libcurl calls this every time a chunk of data arrives. It must return the
// number of bytes it handled; returning anything else stops the transfer.
static size_t writeChunk(char* data, size_t size, size_t count, void* userData) {
    WriteTarget* t = static_cast<WriteTarget*>(userData);
    size_t total = size * count;

    if (!t->file->good()) return 0;  // disk error: make libcurl stop
    t->file->write(data, static_cast<std::streamsize>(total));
    if (!t->file->good()) return 0;

    t->written += static_cast<std::uint64_t>(total);
    return total;
}

// libcurl calls this periodically so we can report progress and allow aborting.
static int progressHook(void* userData,
                        curl_off_t dltotal, curl_off_t dlnow,
                        curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    ProgressState* p = static_cast<ProgressState*>(userData);
    if (!p->fn) return 0;
    std::uint64_t now = p->resumedFrom + static_cast<std::uint64_t>(dlnow < 0 ? 0 : dlnow);
    std::uint64_t full = dltotal > 0
                             ? p->resumedFrom + static_cast<std::uint64_t>(dltotal)
                             : 0;
    // Returning non-zero tells libcurl to abort (CURLE_ABORTED_BY_CALLBACK).
    return p->fn(now, full) ? 0 : 1;
}

bool initNetwork() {
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void cleanupNetwork() {
    curl_global_cleanup();
}

// Runs one transfer attempt, appending to (or creating) `outputPath`.
// `resumeFrom` is how many bytes are already on disk; when > 0 we ask the server
// for the rest with a Range request. Fills `written` and `status`.
static CURLcode runAttempt(const std::string& url, const std::string& outputPath,
                           std::uint64_t resumeFrom, const ProgressFn& progress,
                           std::uint64_t& written, long& status,
                           std::string& errorText) {
    written = 0;
    status = 0;

    // Resume -> append; fresh -> truncate.
    std::ios::openmode mode = std::ios::binary | std::ios::out;
    mode |= (resumeFrom > 0) ? std::ios::app : std::ios::trunc;
    std::ofstream file(outputPath, mode);
    if (!file) {
        errorText = "cannot open file " + outputPath;
        return CURLE_WRITE_ERROR;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        errorText = "curl_easy_init failed";
        return CURLE_FAILED_INIT;
    }

    WriteTarget target{&file, 0};
    ProgressState progressState{progress, resumeFrom};
    char errorBuffer[CURL_ERROR_SIZE] = "";

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeChunk);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &target);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);   // follow redirects
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);  // seconds
    // Stall guard: give up if less than 1 byte/s arrives for 60 seconds, so a
    // server that stops sending cannot hang the download forever. The partial
    // file is kept, so the download can be resumed later.
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PersonalDownloadManager/1.0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);         // safe on worker threads

    if (resumeFrom > 0) {
        curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE,
                         static_cast<curl_off_t>(resumeFrom));
    }

    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressHook);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &progressState);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);

    file.flush();
    file.close();

    written = target.written;
    if (code != CURLE_OK)
        errorText = errorBuffer[0] != '\0' ? errorBuffer : curl_easy_strerror(code);
    return code;
}

// Shared core for both fetch() and fetchResumable().
static DownloadResult doFetch(const std::string& url, const std::string& outputPath,
                              bool allowResume, ProgressFn progress) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;

    // How many bytes do we already have? Only when resuming is asked for.
    std::uint64_t existing = 0;
    if (allowResume) {
        std::error_code ec;
        auto size = fs::file_size(outputPath, ec);
        if (!ec) existing = static_cast<std::uint64_t>(size);
    }

    long status = 0;
    std::uint64_t written = 0;
    std::string errorText;
    CURLcode code = runAttempt(url, outputPath, existing, progress, written, status, errorText);

    // The server ignored our Range request and wants to send the whole file.
    // libcurl reports this as CURLE_RANGE_ERROR (or, rarely, a plain 200). Start
    // over from zero so the file is rebuilt cleanly instead of corrupted.
    if (existing > 0 && (code == CURLE_RANGE_ERROR ||
                         (code == CURLE_OK && status == 200))) {
        existing = 0;
        code = runAttempt(url, outputPath, 0, progress, written, status, errorText);
    }

    result.resumedFrom = existing;

    // Record what actually ended up on disk.
    {
        std::error_code ec;
        auto size = fs::file_size(outputPath, ec);
        result.bytes = ec ? (existing + written) : static_cast<std::uint64_t>(size);
    }

    // ----- classify the outcome -----

    if (code == CURLE_ABORTED_BY_CALLBACK) {
        // Paused or cancelled by the caller. Keep the partial file so it can be
        // resumed; the caller decides whether to delete it (cancel).
        result.error = "aborted";
        return result;
    }

    // A 416 while resuming means "range past end" -> the file is already whole.
    if (existing > 0 && status == 416) {
        result.ok = true;
        result.httpStatus = status;
        result.totalBytes = result.bytes;
        return result;
    }

    result.httpStatus = status;

    if (code != CURLE_OK) {
        // Network-level failure (timeout, reset, DNS...). A resumable download
        // KEEPS the partial file so a later resume can finish it; a plain
        // fetch() does not resume, so it leaves nothing half-written behind.
        result.error = errorText.empty() ? curl_easy_strerror(code) : errorText;
        if (!allowResume) {
            std::remove(outputPath.c_str());
            result.bytes = 0;
        }
        return result;
    }

    if (status >= 400) {
        // The server answered with an error page, not the file. Never keep it.
        result.error = "server returned HTTP " + std::to_string(status);
        std::remove(outputPath.c_str());
        result.bytes = 0;
        return result;
    }

    result.ok = true;
    result.totalBytes = result.bytes;
    return result;
}

DownloadResult fetch(const std::string& url, const std::string& outputPath) {
    return doFetch(url, outputPath, /*allowResume=*/false, nullptr);
}

DownloadResult fetchResumable(const std::string& url, const std::string& outputPath,
                              ProgressFn progress) {
    return doFetch(url, outputPath, /*allowResume=*/true, std::move(progress));
}
