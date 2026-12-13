// MultipartDownloader.cpp  -  Part A extension: parallel segmented download

#include "network/MultipartDownloader.h"

#include <curl/curl.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string metaPath(const std::string& outputPath) { return outputPath + ".meta"; }
std::string segPath(const std::string& outputPath, int i) {
    return outputPath + "." + std::to_string(i);
}

std::uint64_t fileSizeOr0(const std::string& path) {
    std::error_code ec;
    auto n = fs::file_size(path, ec);
    return ec ? 0 : static_cast<std::uint64_t>(n);
}

bool iStartsWith(const std::string& s, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) {
        if (i >= s.size()) return false;
        if (std::tolower(static_cast<unsigned char>(s[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    }
    return true;
}

// ---- probe: does the server support Range, and how big is the file? ----------

struct ProbeHeaders {
    long status = 0;
    std::string contentRange;
};

size_t probeHeaderCb(char* buffer, size_t size, size_t nitems, void* userData) {
    ProbeHeaders* h = static_cast<ProbeHeaders*>(userData);
    std::string line(buffer, size * nitems);
    if (iStartsWith(line, "HTTP/")) {
        // New response (redirects send their own headers): reset.
        h->status = 0;
        h->contentRange.clear();
        size_t sp = line.find(' ');
        if (sp != std::string::npos) h->status = std::strtol(line.c_str() + sp + 1, nullptr, 10);
    } else if (iStartsWith(line, "content-range:")) {
        h->contentRange = line.substr(std::string("content-range:").size());
    }
    return size * nitems;
}

// For the probe we only want headers. Returning 0 stops the body; but a 206
// sends a single byte we can accept so perform() succeeds cleanly.
size_t probeWriteCb(char*, size_t size, size_t nitems, void* userData) {
    long status = *static_cast<long*>(userData);
    return status == 206 ? size * nitems : 0;  // 0 stops a 200 flooding us the whole file
}

void applyCommonOpts(CURL* curl) {
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    // Stall guard: give up if less than 1 byte/s arrives for 60 seconds.
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PersonalDownloadManager/1.0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
}

// Returns true and fills total/effectiveUrl if the server supports Range.
bool probe(const std::string& url, std::uint64_t& total, std::string& effectiveUrl) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    ProbeHeaders headers;
    applyCommonOpts(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_RANGE, "0-0");
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, probeHeaderCb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, probeWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &headers.status);

    curl_easy_perform(curl);  // CURLE_WRITE_ERROR on a 200 is expected and fine

    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    char* eff = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff);
    if (eff) effectiveUrl = eff;
    curl_easy_cleanup(curl);

    if (status != 206) return false;  // server ignored Range

    // Content-Range looks like: "bytes 0-0/123456"
    std::size_t slash = headers.contentRange.find('/');
    if (slash == std::string::npos) return false;
    std::string totalText = headers.contentRange.substr(slash + 1);
    // trim whitespace / CR
    while (!totalText.empty() && std::isspace(static_cast<unsigned char>(totalText.back())))
        totalText.pop_back();
    if (totalText.empty() || totalText == "*") return false;
    total = std::strtoull(totalText.c_str(), nullptr, 10);
    return total > 0;
}

// ---- one segment on one thread ----------------------------------------------

struct SegmentJob {
    std::string url;
    std::string file;
    std::uint64_t start = 0;   // absolute offset in the whole file
    std::uint64_t length = 0;  // bytes this segment owns
};

struct SegmentState {
    std::ofstream* out;
    std::uint64_t existing;     // bytes already written before this attempt
    std::uint64_t writtenNow;   // bytes written during this attempt
    std::uint64_t length;       // segment length (cap)
    CURL* curl;
    std::atomic<std::uint64_t>* downloaded;  // global running total
    bool checkedStatus;
    bool statusOk;
};

size_t segmentWriteCb(char* data, size_t size, size_t count, void* userData) {
    SegmentState* s = static_cast<SegmentState*>(userData);
    size_t total = size * count;

    if (!s->checkedStatus) {
        s->checkedStatus = true;
        long status = 0;
        curl_easy_getinfo(s->curl, CURLINFO_RESPONSE_CODE, &status);
        s->statusOk = (status == 206);
        if (!s->statusOk) return 0;  // a 200 would be the whole file, not our range
    }

    // Never write past this segment's share.
    if (s->existing + s->writtenNow + total > s->length)
        return 0;  // overshoot -> stop; the length check afterwards fails

    s->out->write(data, static_cast<std::streamsize>(total));
    if (!s->out->good()) return 0;

    s->writtenNow += total;
    s->downloaded->fetch_add(total, std::memory_order_relaxed);
    return total;
}

int segmentXferCb(void* userData, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return *static_cast<std::atomic<bool>*>(userData) ? 1 : 0;  // non-zero aborts
}

void runSegment(const SegmentJob& job, std::atomic<std::uint64_t>& downloaded,
                std::atomic<bool>& abort, bool& ok, std::string& error) {
    ok = false;
    std::uint64_t existing = fileSizeOr0(job.file);
    if (existing == job.length) { ok = true; return; }           // already done
    if (existing > job.length) { std::remove(job.file.c_str()); existing = 0; }  // stale, redo

    std::ios::openmode mode = std::ios::binary | std::ios::out;
    mode |= (existing > 0) ? std::ios::app : std::ios::trunc;
    std::ofstream out(job.file, mode);
    if (!out) { error = "cannot open " + job.file; return; }

    CURL* curl = curl_easy_init();
    if (!curl) { error = "curl_easy_init failed"; return; }

    SegmentState state{&out, existing, 0, job.length, curl, &downloaded, false, false};
    char errbuf[CURL_ERROR_SIZE] = "";
    std::uint64_t rangeStart = job.start + existing;
    std::uint64_t rangeEnd = job.start + job.length - 1;
    std::string range = std::to_string(rangeStart) + "-" + std::to_string(rangeEnd);

    applyCommonOpts(curl);
    curl_easy_setopt(curl, CURLOPT_URL, job.url.c_str());
    curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, segmentWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &state);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, segmentXferCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &abort);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

    CURLcode code = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    out.flush();
    out.close();

    if (code == CURLE_ABORTED_BY_CALLBACK) { error = "aborted"; return; }
    if (code != CURLE_OK) { error = errbuf[0] ? errbuf : curl_easy_strerror(code); return; }
    if (!state.statusOk) { error = "server did not honour Range (206)"; return; }
    if (fileSizeOr0(job.file) != job.length) { error = "segment wrong size"; return; }
    ok = true;
}

// Concatenate the segment files, in order, into outputPath.
bool combine(const std::string& outputPath, int parts, std::uint64_t total) {
    std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    for (int i = 0; i < parts; ++i) {
        std::ifstream in(segPath(outputPath, i), std::ios::binary);
        if (!in) return false;
        out << in.rdbuf();
        if (!out.good()) return false;
    }
    out.flush();
    out.close();
    return fileSizeOr0(outputPath) == total;
}

}  // namespace

void removeSegmentFiles(const std::string& outputPath, int parts) {
    for (int i = 0; i < parts; ++i) std::remove(segPath(outputPath, i).c_str());
    std::remove(metaPath(outputPath).c_str());
}

DownloadResult fetchParallel(const std::string& url, const std::string& outputPath,
                             int parts, ProgressFn progress, int* partsUsed) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;
    if (parts < 1) parts = 1;

    std::uint64_t total = 0;
    std::string effectiveUrl = url;
    bool rangeOk = parts > 1 && probe(url, total, effectiveUrl);

    // ---- fallback: no Range support (or single part asked for) ----
    if (!rangeOk) {
        removeSegmentFiles(outputPath, parts);  // drop any stray segments
        if (partsUsed) *partsUsed = 1;
        return fetchResumable(url, outputPath, std::move(progress));
    }

    // Compare as 64-bit: casting a size over 2 GB to int would overflow and
    // produce a negative or zero segment count.
    if (static_cast<std::uint64_t>(parts) > total) parts = static_cast<int>(total);
    if (partsUsed) *partsUsed = parts;

    // If a previous run left segments for a different total, the remote file
    // changed; its old boundaries are wrong, so start over.
    {
        std::ifstream meta(metaPath(outputPath));
        std::uint64_t savedTotal = 0;
        if (meta && (meta >> savedTotal) && savedTotal != total)
            removeSegmentFiles(outputPath, parts);
    }
    { std::ofstream meta(metaPath(outputPath)); meta << total; }

    // ---- plan the segments ----
    std::uint64_t chunk = total / static_cast<std::uint64_t>(parts);
    std::vector<SegmentJob> jobs(parts);
    for (int i = 0; i < parts; ++i) {
        jobs[i].url = effectiveUrl;
        jobs[i].file = segPath(outputPath, i);
        jobs[i].start = static_cast<std::uint64_t>(i) * chunk;
        jobs[i].length = (i == parts - 1) ? (total - jobs[i].start) : chunk;
    }

    std::atomic<std::uint64_t> downloaded{0};
    for (const SegmentJob& j : jobs) downloaded.fetch_add(fileSizeOr0(j.file));
    std::atomic<bool> abort{false};
    std::atomic<int> remaining{parts};

    std::vector<std::thread> threads(parts);
    std::vector<char> segOk(parts, 0);
    std::vector<std::string> segErr(parts);
    for (int i = 0; i < parts; ++i) {
        threads[i] = std::thread([&, i]() {
            bool ok = false;
            runSegment(jobs[i], downloaded, abort, ok, segErr[i]);
            segOk[i] = ok ? 1 : 0;
            remaining.fetch_sub(1, std::memory_order_release);
        });
    }

    // Report progress from this (calling) thread until every segment finishes.
    while (remaining.load(std::memory_order_acquire) > 0) {
        if (progress && !progress(downloaded.load(std::memory_order_relaxed), total))
            abort.store(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    for (std::thread& t : threads)
        if (t.joinable()) t.join();

    if (progress) progress(downloaded.load(), total);  // final tick

    // ---- classify ----
    bool aborted = false, failed = false;
    std::string firstError;
    for (int i = 0; i < parts; ++i) {
        if (segOk[i]) continue;
        if (segErr[i] == "aborted") aborted = true;
        else { failed = true; if (firstError.empty()) firstError = segErr[i]; }
    }

    result.totalBytes = total;
    result.resumedFrom = 0;

    if (aborted && !failed) {
        result.bytes = downloaded.load();
        result.error = "aborted";       // keep the segment files for resume
        return result;
    }
    if (failed || aborted) {
        result.bytes = downloaded.load();
        result.error = firstError.empty() ? "download aborted" : firstError;
        return result;                  // keep segments so resume can finish them
    }

    // ---- all segments complete: join them ----
    if (!combine(outputPath, parts, total)) {
        result.error = "could not combine the downloaded parts";
        return result;
    }
    removeSegmentFiles(outputPath, parts);
    result.bytes = total;
    result.httpStatus = 206;
    result.ok = true;
    return result;
}
