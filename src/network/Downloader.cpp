// Downloader.cpp  -  Part A: Networking (owner: Saad)

#include "network/Downloader.h"

#include <curl/curl.h>

#include <cctype>      // tolower
#include <cstdio>       // remove
#include <filesystem>
#include <fstream>

using namespace std;

namespace fs = filesystem;

// Everything the write callback needs, passed to libcurl as one pointer.
struct WriteTarget {
    ofstream* file;      // the open output file
    uint64_t written;    // bytes written during THIS attempt
};

// Passed to the progress callback.
struct ProgressState {
    ProgressFn fn;
    uint64_t resumedFrom;  // bytes already on disk before this attempt
};

// libcurl calls this every time a chunk of data arrives. It must return the
// number of bytes it handled; returning anything else stops the transfer.
static size_t writeChunk(char* data, size_t size, size_t count, void* userData) {
    WriteTarget* t = static_cast<WriteTarget*>(userData);
    size_t total = size * count;

    if (!t->file->good()) return 0;  // disk error: make libcurl stop
    t->file->write(data, static_cast<streamsize>(total));
    if (!t->file->good()) return 0;

    t->written += static_cast<uint64_t>(total);
    return total;
}

// libcurl calls this periodically so we can report progress and allow aborting.
static int progressHook(void* userData,
                        curl_off_t dltotal, curl_off_t dlnow,
                        curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    ProgressState* p = static_cast<ProgressState*>(userData);
    if (!p->fn) return 0;
    uint64_t now = p->resumedFrom + static_cast<uint64_t>(dlnow < 0 ? 0 : dlnow);
    uint64_t full = dltotal > 0
                             ? p->resumedFrom + static_cast<uint64_t>(dltotal)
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
static CURLcode runAttempt(const string& url, const string& outputPath,
                           uint64_t resumeFrom, const ProgressFn& progress,
                           uint64_t& written, long& status,
                           string& errorText) {
    written = 0;
    status = 0;

    // Resume -> append; fresh -> truncate.
    ios::openmode mode = ios::binary | ios::out;
    mode |= (resumeFrom > 0) ? ios::app : ios::trunc;
    ofstream file(outputPath, mode);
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

string probeContentType(const string& url) {
    CURL* curl = curl_easy_init();
    if (!curl) return "";
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);           // HEAD: headers only
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PersonalDownloadManager/1.0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    string type;
    long status = 0;
    if (curl_easy_perform(curl) == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        char* ct = nullptr;
        curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &ct);
        if (status >= 200 && status < 300 && ct) type = ct;
    }
    curl_easy_cleanup(curl);

    // "text/html; charset=utf-8" -> "text/html", lower case.
    type = type.substr(0, type.find(';'));
    while (!type.empty() && type.back() == ' ') type.pop_back();
    for (char& ch : type) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    return type;
}

bool isWebPage(const string& contentType) {
    return contentType == "text/html" || contentType == "application/xhtml+xml";
}

// Shared core for both fetch() and fetchResumable().
static DownloadResult doFetch(const string& url, const string& outputPath,
                              bool allowResume, ProgressFn progress) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;

    // How many bytes do we already have? Only when resuming is asked for.
    uint64_t existing = 0;
    if (allowResume) {
        error_code ec;
        auto size = fs::file_size(outputPath, ec);
        if (!ec) existing = static_cast<uint64_t>(size);
    }

    long status = 0;
    uint64_t written = 0;
    string errorText;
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
        error_code ec;
        auto size = fs::file_size(outputPath, ec);
        result.bytes = ec ? (existing + written) : static_cast<uint64_t>(size);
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
            remove(outputPath.c_str());
            result.bytes = 0;
        }
        return result;
    }

    if (status >= 400) {
        // The server answered with an error page, not the file. Never keep it.
        result.error = "server returned HTTP " + to_string(status);
        remove(outputPath.c_str());
        result.bytes = 0;
        return result;
    }

    result.ok = true;
    result.totalBytes = result.bytes;
    return result;
}

DownloadResult fetch(const string& url, const string& outputPath) {
    return doFetch(url, outputPath, /*allowResume=*/false, nullptr);
}

DownloadResult fetchResumable(const string& url, const string& outputPath,
                              ProgressFn progress) {
    return doFetch(url, outputPath, /*allowResume=*/true, move(progress));
}
