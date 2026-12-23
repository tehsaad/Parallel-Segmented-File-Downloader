// Downloader.cpp  -  Part A: Networking (owner: Saad)

#include "network/Downloader.h"

#include <curl/curl.h>

#include <cctype>      // tolower
#include <chrono>
#include <cstdio>      // remove
#include <cstdlib>     // getenv
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "core/Url.h"

using namespace std;

namespace fs = filesystem;

static const char* kUserAgent =
    "Mozilla/5.0 (compatible; ParallelSegmentedDownloader/1.1; "
    "+https://github.com/tehsaad/Parallel-Segmented-File-Downloader)";

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

// Linux builds that carry their own libcurl (AppImage, the self-contained .deb)
// were made on Ubuntu, where the certificate list is in one place; other
// distributions keep it elsewhere. Find it, so HTTPS is still checked.
static string caBundle() {
    for (const char* var : {"SSL_CERT_FILE", "CURL_CA_BUNDLE"}) {
        const char* v = getenv(var);
        error_code ec;
        if (v && *v && fs::is_regular_file(v, ec)) return v;
    }
#if defined(__linux__)
    static const string found = [] {
        const char* candidates[] = {
            "/etc/ssl/certs/ca-certificates.crt",                 // Debian, Ubuntu, Arch
            "/etc/pki/tls/certs/ca-bundle.crt",                   // Fedora, RHEL
            "/etc/ssl/ca-bundle.pem",                             // openSUSE
            "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // CentOS
            "/etc/ssl/cert.pem",                                  // Alpine
        };
        for (const char* c : candidates) {
            error_code ec;
            if (fs::is_regular_file(c, ec)) return string(c);
        }
        return string();
    }();
    return found;
#else
    return "";
#endif
}

void applyNetOptions(void* handle, const NetOptions& o) {
    CURL* curl = static_cast<CURL*>(handle);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, static_cast<long>(o.connectTimeoutSeconds));
    // Stall guard: give up if less than 1 byte/s arrives for `stallSeconds`, so
    // a server that stops sending cannot hang the download forever.
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, static_cast<long>(o.stallSeconds));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);  // safe on worker threads
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, o.userAgent.empty() ? kUserAgent : o.userAgent.c_str());
    // Safe by default: certificates are always checked, and only web addresses
    // are allowed, also after a redirect (a server cannot send us to file://).
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
#if LIBCURL_VERSION_NUM >= 0x075500  // 7.85
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    const string ca = caBundle();
    if (!ca.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, ca.c_str());
    if (!o.referer.empty()) curl_easy_setopt(curl, CURLOPT_REFERER, o.referer.c_str());
    if (!o.cookies.empty()) {
        curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");  // turn the cookie engine on
        istringstream lines(o.cookies);
        string line;
        while (getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) curl_easy_setopt(curl, CURLOPT_COOKIELIST, line.c_str());
        }
    }
}

ErrorKind classifyCurlCode(int c) {
    switch (static_cast<CURLcode>(c)) {
        case CURLE_OK: return ErrorKind::None;
        case CURLE_ABORTED_BY_CALLBACK: return ErrorKind::Aborted;
        case CURLE_UNSUPPORTED_PROTOCOL:
        case CURLE_URL_MALFORMAT:
        case CURLE_TOO_MANY_REDIRECTS:
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_CERTPROBLEM:
        case CURLE_REMOTE_ACCESS_DENIED:
        case CURLE_LOGIN_DENIED:
        case CURLE_FILESIZE_EXCEEDED:
        case CURLE_WRITE_ERROR:
        case CURLE_OUT_OF_MEMORY:
        case CURLE_BAD_CONTENT_ENCODING:
        case CURLE_NOT_BUILT_IN:
        case CURLE_FUNCTION_NOT_FOUND:
            return ErrorKind::Permanent;
        default:
            return ErrorKind::Transient;  // network trouble: worth another try
    }
}

string friendlyCurlError(int c, const string& detail) {
    string why;
    switch (static_cast<CURLcode>(c)) {
        case CURLE_COULDNT_RESOLVE_HOST: why = "could not find the server (check the address or your internet)"; break;
        case CURLE_COULDNT_CONNECT: why = "could not connect to the server"; break;
        case CURLE_OPERATION_TIMEDOUT: why = "the server stopped sending data"; break;
        case CURLE_PEER_FAILED_VERIFICATION: why = "the site's security certificate is not valid"; break;
        case CURLE_UNSUPPORTED_PROTOCOL: why = "only http:// and https:// links can be downloaded"; break;
        case CURLE_TOO_MANY_REDIRECTS: why = "the link redirects too many times"; break;
        case CURLE_RECV_ERROR:
        case CURLE_SEND_ERROR:
        case CURLE_PARTIAL_FILE:
        case CURLE_GOT_NOTHING: why = "the connection was lost"; break;
        case CURLE_WRITE_ERROR: why = "could not write to the disk (is it full?)"; break;
        default: break;
    }
    if (why.empty()) return detail.empty() ? curl_easy_strerror(static_cast<CURLcode>(c)) : detail;
    return detail.empty() ? why : why + " (" + detail + ")";
}

bool sleepUnlessAborted(long long ms, const atomic<bool>* abort) {
    auto until = chrono::steady_clock::now() + chrono::milliseconds(ms);
    while (chrono::steady_clock::now() < until) {
        if (abort && abort->load()) return false;
        auto left = chrono::duration_cast<chrono::milliseconds>(until - chrono::steady_clock::now());
        this_thread::sleep_for(min(left, chrono::milliseconds(100)));
    }
    return !(abort && abort->load());
}

static double jitter() {
    thread_local mt19937 rng(random_device{}());
    return uniform_real_distribution<double>(0.0, 1.0)(rng);
}

static bool iStartsWith(const string& s, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) {
        if (i >= s.size()) return false;
        if (tolower(static_cast<unsigned char>(s[i])) != tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    }
    return true;
}

static string headerValue(const string& line, size_t nameLen) {
    string v = line.substr(nameLen);
    size_t a = v.find_first_not_of(" \t");
    size_t b = v.find_last_not_of(" \t\r\n");
    return a == string::npos ? "" : v.substr(a, b - a + 1);
}

static string mimeOnly(const char* ct) {
    string type = ct ? ct : "";
    type = type.substr(0, type.find(';'));
    while (!type.empty() && type.back() == ' ') type.pop_back();
    for (char& ch : type) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    return type;
}

bool initNetwork() {
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void cleanupNetwork() {
    curl_global_cleanup();
}

// ---------------------------------------------------------------------------
// probeLink: ask the server about a link
// ---------------------------------------------------------------------------

namespace {

struct ProbeData {
    string head;
    string disposition, contentRange, contentLength, etag, lastModified, encoding;
    long status = 0;
};

size_t probeHeader(char* buffer, size_t size, size_t n, void* user) {
    ProbeData* d = static_cast<ProbeData*>(user);
    string line(buffer, size * n);
    if (iStartsWith(line, "HTTP/")) {
        // A new response (after a redirect): forget the old headers.
        ProbeData fresh;
        fresh.head = d->head;
        *d = fresh;
        size_t sp = line.find(' ');
        if (sp != string::npos) d->status = strtol(line.c_str() + sp + 1, nullptr, 10);
    } else if (iStartsWith(line, "content-disposition:")) d->disposition = headerValue(line, 20);
    else if (iStartsWith(line, "content-range:")) d->contentRange = headerValue(line, 14);
    else if (iStartsWith(line, "content-length:")) d->contentLength = headerValue(line, 15);
    else if (iStartsWith(line, "etag:")) d->etag = headerValue(line, 5);
    else if (iStartsWith(line, "last-modified:")) d->lastModified = headerValue(line, 14);
    else if (iStartsWith(line, "content-encoding:")) d->encoding = headerValue(line, 17);
    return size * n;
}

size_t probeBody(char* data, size_t size, size_t n, void* user) {
    ProbeData* d = static_cast<ProbeData*>(user);
    const size_t total = size * n;
    const size_t room = d->head.size() < 1024 ? 1024 - d->head.size() : 0;
    d->head.append(data, min(room, total));
    if (d->head.size() >= 1024) return 0;  // enough: stop (a 200 would send the whole file)
    return total;
}

}  // namespace

LinkInfo probeLink(const string& url, const NetOptions& options) {
    LinkInfo info;
    info.effectiveUrl = url;
    if (!isHttpUrl(url)) {
        info.error = "only http:// and https:// links can be downloaded";
        info.kind = ErrorKind::Permanent;
        return info;
    }
    for (int attempt = 0;; ++attempt) {
        CURL* curl = curl_easy_init();
        if (!curl) { info.error = "curl_easy_init failed"; info.kind = ErrorKind::Permanent; return info; }
        ProbeData d;
        char errbuf[CURL_ERROR_SIZE] = "";
        applyNetOptions(curl, options);
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_RANGE, "0-1023");
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, probeHeader);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &d);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, probeBody);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &d);
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

        CURLcode code = curl_easy_perform(curl);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        char* eff = nullptr;
        curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff);
        char* ct = nullptr;
        curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &ct);
        curl_off_t retryAfter = 0;
        curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &retryAfter);
        info.effectiveUrl = eff ? eff : url;
        info.contentType = mimeOnly(ct);
        curl_easy_cleanup(curl);

        info.httpStatus = status;
        info.retryAfterSeconds = retryAfter > 0 ? static_cast<int>(retryAfter) : -1;
        const bool stoppedOnPurpose = code == CURLE_WRITE_ERROR && d.head.size() >= 1024;
        if (code != CURLE_OK && !stoppedOnPurpose) {
            info.kind = classifyCurlCode(code);
            info.error = friendlyCurlError(code, errbuf);
        } else if (status == 200 || status == 206 || status == 416) {
            info.ok = true;
            info.kind = ErrorKind::None;
            info.error.clear();
            size_t slash = d.contentRange.find('/');
            if ((status == 206 || status == 416) && slash != string::npos) {
                string t = d.contentRange.substr(slash + 1);
                if (!t.empty() && t != "*") info.totalBytes = strtoull(t.c_str(), nullptr, 10);
            } else if (status == 200 && d.encoding.empty() && !d.contentLength.empty()) {
                info.totalBytes = strtoull(d.contentLength.c_str(), nullptr, 10);
            }
            info.rangeOk = status == 206 && info.totalBytes > 0;
            info.head = d.head;
            // An ETag can confirm "same file" when resuming, but only a strong one.
            if (!d.etag.empty() && d.etag.rfind("W/", 0) != 0) info.validator = "etag:" + d.etag;
            else if (!d.lastModified.empty()) info.validator = "lm:" + d.lastModified;
            info.fileName = contentDispositionName(d.disposition);
            if (info.fileName.empty()) info.fileName = urlFileName(info.effectiveUrl);
            return info;
        } else {
            info.kind = classifyHttpStatus(status);
            info.error = describeHttpStatus(status);
        }
        if (!options.retry.shouldRetry(info.kind, attempt)) return info;
        const int wait = options.retry.delaySeconds(attempt, info.retryAfterSeconds, jitter());
        if (!sleepUnlessAborted(wait * 1000LL, options.abort)) {
            info.kind = ErrorKind::Aborted;
            info.error = "aborted";
            return info;
        }
    }
}

string probeContentType(const string& url) {
    NetOptions o;
    o.retry.enabled = false;
    LinkInfo info = probeLink(url, o);
    return info.ok ? info.contentType : "";
}

bool isWebPage(const string& contentType) {
    return contentType == "text/html" || contentType == "application/xhtml+xml";
}

// ---------------------------------------------------------------------------
// fetchToMemory: small resources (playlists, keys, stream pieces)
// ---------------------------------------------------------------------------

namespace {

struct MemoryTarget {
    string* body;
    uint64_t maxBytes;
    const atomic<bool>* abort;
    RateLimiter* limiter;
    bool tooBig = false;
};

size_t memoryWrite(char* data, size_t size, size_t n, void* user) {
    MemoryTarget* t = static_cast<MemoryTarget*>(user);
    const size_t total = size * n;
    if (t->body->size() + total > t->maxBytes) { t->tooBig = true; return 0; }
    t->body->append(data, total);
    if (t->limiter) {
        auto wait = t->limiter->take(total);
        if (wait.count() > 0 && !sleepUnlessAborted(wait.count(), t->abort)) return 0;
    }
    return total;
}

int memoryXfer(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const atomic<bool>* abort = static_cast<const atomic<bool>*>(user);
    return (abort && abort->load()) ? 1 : 0;
}

}  // namespace

bool fetchToMemory(const string& url, const NetOptions& options, string& body, string& error,
                   ErrorKind* kindOut, string* effectiveUrl, int64_t rangeStart, int64_t rangeLength,
                   uint64_t maxBytes) {
    if (!isHttpUrl(url)) {
        error = "only http:// and https:// links can be downloaded";
        if (kindOut) *kindOut = ErrorKind::Permanent;
        return false;
    }
    const bool wantRange = rangeStart >= 0 && rangeLength > 0;
    for (int attempt = 0;; ++attempt) {
        body.clear();
        CURL* curl = curl_easy_init();
        if (!curl) { error = "curl_easy_init failed"; if (kindOut) *kindOut = ErrorKind::Permanent; return false; }
        char errbuf[CURL_ERROR_SIZE] = "";
        const uint64_t cap = wantRange ? max<uint64_t>(maxBytes, static_cast<uint64_t>(rangeStart + rangeLength))
                                       : maxBytes;
        MemoryTarget target{&body, cap, options.abort, options.limiter};
        applyNetOptions(curl, options);
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        string range;
        if (wantRange) {
            range = to_string(rangeStart) + "-" + to_string(rangeStart + rangeLength - 1);
            curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
        }
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, memoryWrite);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &target);
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, memoryXfer);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<atomic<bool>*>(options.abort));
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, options.abort ? 0L : 1L);

        CURLcode code = curl_easy_perform(curl);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        curl_off_t retryAfter = 0;
        curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &retryAfter);
        char* eff = nullptr;
        curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff);
        if (effectiveUrl) *effectiveUrl = eff ? eff : url;
        curl_easy_cleanup(curl);

        ErrorKind kind = ErrorKind::None;
        if (options.abort && options.abort->load()) {
            error = "aborted";
            kind = ErrorKind::Aborted;
        } else if (target.tooBig) {
            error = "the resource is larger than expected";
            kind = ErrorKind::Permanent;
        } else if (code != CURLE_OK) {
            error = friendlyCurlError(code, errbuf);
            kind = classifyCurlCode(code);
        } else if (status == 206 && wantRange) {
            if (body.size() != static_cast<size_t>(rangeLength)) {
                error = "the server sent a different amount than asked for";
                kind = ErrorKind::Transient;
            }
        } else if (status == 200) {
            if (wantRange) {  // the server ignored Range: take our part of the whole body
                if (body.size() < static_cast<size_t>(rangeStart + rangeLength)) {
                    error = "the server ignored the byte range";
                    kind = ErrorKind::Permanent;
                } else {
                    body = body.substr(static_cast<size_t>(rangeStart), static_cast<size_t>(rangeLength));
                }
            }
        } else {
            error = describeHttpStatus(status);
            kind = classifyHttpStatus(status);
        }
        if (kind == ErrorKind::None) { error.clear(); if (kindOut) *kindOut = kind; return true; }
        if (kindOut) *kindOut = kind;
        if (!options.retry.shouldRetry(kind, attempt)) return false;
        const int wait = options.retry.delaySeconds(attempt, retryAfter > 0 ? static_cast<int>(retryAfter) : -1, jitter());
        if (!sleepUnlessAborted(wait * 1000LL, options.abort)) {
            error = "aborted";
            if (kindOut) *kindOut = ErrorKind::Aborted;
            return false;
        }
    }
}

// ---------------------------------------------------------------------------
// Single-stream download (resumable)
// ---------------------------------------------------------------------------

// Everything the write callback needs, passed to libcurl as one pointer.
struct WriteTarget {
    ofstream* file;      // the open output file
    uint64_t written;    // bytes written during THIS attempt
    RateLimiter* limiter;
    const ProgressFn* progress;
    uint64_t resumedFrom;
    bool stopped;        // the progress hook asked to stop while we waited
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

    // Speed limit: wait in short steps, asking the hook whether to stop.
    if (t->limiter) {
        long long wait = t->limiter->take(total).count();
        while (wait > 0) {
            long long step = min(wait, 100LL);
            this_thread::sleep_for(chrono::milliseconds(step));
            wait -= step;
            if (t->progress && *t->progress && !(*t->progress)(t->resumedFrom + t->written, 0)) {
                t->stopped = true;
                return 0;
            }
        }
    }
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

// Runs one transfer attempt, appending to (or creating) `outputPath`.
// `resumeFrom` is how many bytes are already on disk; when > 0 we ask the server
// for the rest with a Range request. Fills `written` and `status`.
static CURLcode runAttempt(const string& url, const string& outputPath,
                           uint64_t resumeFrom, const ProgressFn& progress,
                           const NetOptions& options, uint64_t& written, long& status,
                           int& retryAfter, string& errorText) {
    written = 0;
    status = 0;
    retryAfter = -1;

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

    WriteTarget target{&file, 0, options.limiter, &progress, resumeFrom, false};
    ProgressState progressState{progress, resumeFrom};
    char errorBuffer[CURL_ERROR_SIZE] = "";

    applyNetOptions(curl, options);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeChunk);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &target);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);

    if (resumeFrom > 0) {
        curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE,
                         static_cast<curl_off_t>(resumeFrom));
    }

    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressHook);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &progressState);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_off_t ra = 0;
    curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &ra);
    if (ra > 0) retryAfter = static_cast<int>(ra);
    curl_easy_cleanup(curl);

    file.flush();
    file.close();

    written = target.written;
    if (target.stopped) code = CURLE_ABORTED_BY_CALLBACK;
    if (code != CURLE_OK)
        errorText = friendlyCurlError(code, errorBuffer);
    return code;
}

static uint64_t sizeOnDisk(const string& path) {
    error_code ec;
    auto size = fs::file_size(path, ec);
    return ec ? 0 : static_cast<uint64_t>(size);
}

// One try: resume (or start), and classify the outcome.
static DownloadResult attemptOnce(const string& url, const string& outputPath, bool allowResume,
                                  const ProgressFn& progress, const NetOptions& options) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;

    // How many bytes do we already have? Only when resuming is asked for.
    uint64_t existing = allowResume ? sizeOnDisk(outputPath) : 0;

    long status = 0;
    uint64_t written = 0;
    int retryAfter = -1;
    string errorText;
    CURLcode code = runAttempt(url, outputPath, existing, progress, options, written, status,
                               retryAfter, errorText);

    // The server ignored our Range request and wants to send the whole file.
    // libcurl reports this as CURLE_RANGE_ERROR (or, rarely, a plain 200). Start
    // over from zero so the file is rebuilt cleanly instead of corrupted.
    if (existing > 0 && (code == CURLE_RANGE_ERROR ||
                         (code == CURLE_OK && status == 200))) {
        existing = 0;
        code = runAttempt(url, outputPath, 0, progress, options, written, status, retryAfter, errorText);
    }

    result.resumedFrom = existing;
    result.retryAfterSeconds = retryAfter;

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
        result.errorKind = static_cast<int>(ErrorKind::Aborted);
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
        result.errorKind = static_cast<int>(classifyCurlCode(code));
        if (!allowResume) {
            remove(outputPath.c_str());
            result.bytes = 0;
        }
        return result;
    }

    if (status >= 400) {
        // The server answered with an error page, not the file. Never keep it,
        // but keep what an earlier attempt already saved.
        result.error = describeHttpStatus(status);
        result.errorKind = static_cast<int>(classifyHttpStatus(status));
        if (existing == 0) {
            remove(outputPath.c_str());
            result.bytes = 0;
        } else {
            error_code ec;
            fs::resize_file(outputPath, existing, ec);  // drop the error page we appended
            result.bytes = existing;
        }
        return result;
    }

    result.ok = true;
    result.totalBytes = result.bytes;
    return result;
}

// Shared core for both fetch() and fetchResumable(): retries transient errors.
static DownloadResult doFetch(const string& url, const string& outputPath, bool allowResume,
                              const NetOptions& options, const ProgressFn& progress) {
    if (!isHttpUrl(url)) {
        DownloadResult r;
        r.url = url;
        r.savedPath = outputPath;
        r.error = "only http:// and https:// links can be downloaded";
        r.errorKind = static_cast<int>(ErrorKind::Permanent);
        return r;
    }
    for (int attempt = 0;; ++attempt) {
        DownloadResult r = attemptOnce(url, outputPath, allowResume, progress, options);
        const ErrorKind kind = static_cast<ErrorKind>(r.errorKind);
        if (r.ok || !allowResume || !options.retry.shouldRetry(kind, attempt)) return r;
        // Wait before the next try, still answering Pause/Cancel quickly.
        long long wait = options.retry.delaySeconds(attempt, r.retryAfterSeconds, jitter()) * 1000LL;
        while (wait > 0) {
            long long step = min(wait, 200LL);
            this_thread::sleep_for(chrono::milliseconds(step));
            wait -= step;
            if ((options.abort && options.abort->load()) || (progress && !progress(r.bytes, 0))) {
                r.error = "aborted";
                r.errorKind = static_cast<int>(ErrorKind::Aborted);
                return r;
            }
        }
    }
}

DownloadResult fetch(const string& url, const string& outputPath) {
    NetOptions o;
    o.retry.enabled = false;
    return doFetch(url, outputPath, /*allowResume=*/false, o, nullptr);
}

DownloadResult fetchResumable(const string& url, const string& outputPath, ProgressFn progress) {
    NetOptions o;
    o.retry.enabled = false;  // old behaviour: one attempt
    return doFetch(url, outputPath, /*allowResume=*/true, o, progress);
}

DownloadResult fetchResumable(const string& url, const string& outputPath, const NetOptions& options,
                              ProgressFn progress) {
    return doFetch(url, outputPath, /*allowResume=*/true, options, progress);
}
