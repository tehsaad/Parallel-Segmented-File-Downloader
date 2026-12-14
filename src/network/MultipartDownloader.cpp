// MultipartDownloader.cpp  -  Part A extension: parallel segmented download

#include "network/MultipartDownloader.h"

#include <curl/curl.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <algorithm>   // max
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace std;

namespace fs = filesystem;

namespace {

string metaPath(const string& outputPath) { return outputPath + ".meta"; }
string segPath(const string& outputPath, int i) {
    return outputPath + "." + to_string(i);
}

uint64_t fileSizeOr0(const string& path) {
    error_code ec;
    auto n = fs::file_size(path, ec);
    return ec ? 0 : static_cast<uint64_t>(n);
}

bool iStartsWith(const string& s, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) {
        if (i >= s.size()) return false;
        if (tolower(static_cast<unsigned char>(s[i])) !=
            tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    }
    return true;
}

// ---- probe: does the server support Range, and how big is the file? ----------

struct ProbeHeaders {
    long status = 0;
    string contentRange;
};

size_t probeHeaderCb(char* buffer, size_t size, size_t nitems, void* userData) {
    ProbeHeaders* h = static_cast<ProbeHeaders*>(userData);
    string line(buffer, size * nitems);
    if (iStartsWith(line, "HTTP/")) {
        // New response (redirects send their own headers): reset.
        h->status = 0;
        h->contentRange.clear();
        size_t sp = line.find(' ');
        if (sp != string::npos) h->status = strtol(line.c_str() + sp + 1, nullptr, 10);
    } else if (iStartsWith(line, "content-range:")) {
        h->contentRange = line.substr(string("content-range:").size());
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
bool probe(const string& url, uint64_t& total, string& effectiveUrl) {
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
    size_t slash = headers.contentRange.find('/');
    if (slash == string::npos) return false;
    string totalText = headers.contentRange.substr(slash + 1);
    // trim whitespace / CR
    while (!totalText.empty() && isspace(static_cast<unsigned char>(totalText.back())))
        totalText.pop_back();
    if (totalText.empty() || totalText == "*") return false;
    total = strtoull(totalText.c_str(), nullptr, 10);
    return total > 0;
}

// ---- one segment on one thread ----------------------------------------------

struct SegmentJob {
    string url;
    string file;
    uint64_t start = 0;   // absolute offset in the whole file
    uint64_t length = 0;  // bytes this segment owns
};

struct SegmentState {
    ofstream* out;
    uint64_t existing;     // bytes already written before this attempt
    uint64_t writtenNow;   // bytes written during this attempt
    uint64_t length;       // segment length (cap)
    CURL* curl;
    atomic<uint64_t>* downloaded;  // global running total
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

    s->out->write(data, static_cast<streamsize>(total));
    if (!s->out->good()) return 0;

    s->writtenNow += total;
    s->downloaded->fetch_add(total, memory_order_relaxed);
    return total;
}

int segmentXferCb(void* userData, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return *static_cast<atomic<bool>*>(userData) ? 1 : 0;  // non-zero aborts
}

void runSegment(const SegmentJob& job, atomic<uint64_t>& downloaded,
                atomic<bool>& abort, bool& ok, string& error) {
    ok = false;
    uint64_t existing = fileSizeOr0(job.file);
    if (existing == job.length) { ok = true; return; }           // already done
    if (existing > job.length) { remove(job.file.c_str()); existing = 0; }  // stale, redo

    ios::openmode mode = ios::binary | ios::out;
    mode |= (existing > 0) ? ios::app : ios::trunc;
    ofstream out(job.file, mode);
    if (!out) { error = "cannot open " + job.file; return; }

    CURL* curl = curl_easy_init();
    if (!curl) { error = "curl_easy_init failed"; return; }

    SegmentState state{&out, existing, 0, job.length, curl, &downloaded, false, false};
    char errbuf[CURL_ERROR_SIZE] = "";
    uint64_t rangeStart = job.start + existing;
    uint64_t rangeEnd = job.start + job.length - 1;
    string range = to_string(rangeStart) + "-" + to_string(rangeEnd);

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
bool combine(const string& outputPath, int parts, uint64_t total) {
    ofstream out(outputPath, ios::binary | ios::trunc);
    if (!out) return false;
    for (int i = 0; i < parts; ++i) {
        ifstream in(segPath(outputPath, i), ios::binary);
        if (!in) return false;
        out << in.rdbuf();
        if (!out.good()) return false;
    }
    out.flush();
    out.close();
    return fileSizeOr0(outputPath) == total;
}

}  // namespace

void removeSegmentFiles(const string& outputPath, int parts) {
    // Also clear any extra segments left by a run that used more parts.
    int n = max(parts, kMaxParts);
    for (int i = 0; i < n; ++i) remove(segPath(outputPath, i).c_str());
    remove(metaPath(outputPath).c_str());
}

DownloadResult fetchParallel(const string& url, const string& outputPath,
                             int parts, ProgressFn progress, int* partsUsed,
                             uint64_t minPartSize) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;
    if (parts < 1) parts = 1;

    uint64_t total = 0;
    string effectiveUrl = url;
    bool rangeOk = parts > 1 && probe(url, total, effectiveUrl);

    // ---- fallback: no Range support (or single part asked for) ----
    if (!rangeOk) {
        removeSegmentFiles(outputPath, parts);  // drop any stray segments
        if (partsUsed) *partsUsed = 1;
        return fetchResumable(url, outputPath, move(progress));
    }

    // Fewer parts for small files: each piece at least minPartSize bytes.
    if (minPartSize > 0) {
        uint64_t most = total / minPartSize;
        if (most < 1) most = 1;
        if (static_cast<uint64_t>(parts) > most) parts = static_cast<int>(most);
    }
    // Compare as 64-bit: casting a size over 2 GB to int would overflow and
    // produce a negative or zero segment count.
    if (static_cast<uint64_t>(parts) > total) parts = static_cast<int>(total);

    // The .meta file holds "total parts" from the run that started this
    // download. Same total: resume with the same split, because the segment
    // files on disk follow its boundaries. Different total: the remote file
    // changed, so the old segments are wrong and we start over.
    {
        ifstream meta(metaPath(outputPath));
        uint64_t savedTotal = 0;
        int savedParts = 0;
        if (meta && (meta >> savedTotal)) {
            if (!(meta >> savedParts)) {
                // Older .meta without a part count: count the segment files.
                savedParts = 0;
                while (savedParts < kMaxParts &&
                       fs::exists(segPath(outputPath, savedParts)))
                    ++savedParts;
            }
            if (savedTotal != total)
                removeSegmentFiles(outputPath, kMaxParts);
            else if (savedParts > 0)
                parts = savedParts;
        }
    }
    if (partsUsed) *partsUsed = parts;
    { ofstream meta(metaPath(outputPath)); meta << total << ' ' << parts; }

    // ---- plan the segments ----
    uint64_t chunk = total / static_cast<uint64_t>(parts);
    vector<SegmentJob> jobs(parts);
    for (int i = 0; i < parts; ++i) {
        jobs[i].url = effectiveUrl;
        jobs[i].file = segPath(outputPath, i);
        jobs[i].start = static_cast<uint64_t>(i) * chunk;
        jobs[i].length = (i == parts - 1) ? (total - jobs[i].start) : chunk;
    }

    atomic<uint64_t> downloaded{0};
    for (const SegmentJob& j : jobs) downloaded.fetch_add(fileSizeOr0(j.file));
    atomic<bool> abort{false};
    atomic<int> remaining{parts};

    vector<thread> threads(parts);
    vector<char> segOk(parts, 0);
    vector<string> segErr(parts);
    for (int i = 0; i < parts; ++i) {
        threads[i] = thread([&, i]() {
            bool ok = false;
            runSegment(jobs[i], downloaded, abort, ok, segErr[i]);
            segOk[i] = ok ? 1 : 0;
            remaining.fetch_sub(1, memory_order_release);
        });
    }

    // Report progress from this (calling) thread until every segment finishes.
    while (remaining.load(memory_order_acquire) > 0) {
        if (progress && !progress(downloaded.load(memory_order_relaxed), total))
            abort.store(true);
        this_thread::sleep_for(chrono::milliseconds(150));
    }
    for (thread& t : threads)
        if (t.joinable()) t.join();

    if (progress) progress(downloaded.load(), total);  // final tick

    // ---- classify ----
    bool aborted = false, failed = false;
    string firstError;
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
