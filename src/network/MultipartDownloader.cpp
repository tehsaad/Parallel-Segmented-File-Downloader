// MultipartDownloader.cpp  -  Part A extension: parallel segmented download

#include "network/MultipartDownloader.h"

#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "core/Url.h"

using namespace std;

namespace fs = filesystem;

namespace {

string metaPath(const string& outputPath) { return outputPath + ".meta"; }
string oldSegPath(const string& outputPath, int i) { return outputPath + "." + to_string(i); }

uint64_t fileSizeOr0(const string& path) {
    error_code ec;
    auto n = fs::file_size(path, ec);
    return ec ? 0 : static_cast<uint64_t>(n);
}

bool iStartsWith(const string& s, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) {
        if (i >= s.size()) return false;
        if (tolower(static_cast<unsigned char>(s[i])) != tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    }
    return true;
}

double jitter() {
    thread_local mt19937 rng(random_device{}());
    return uniform_real_distribution<double>(0.0, 1.0)(rng);
}

// Everything the connections of one download share. `m` guards the plan.
struct Shared {
    mutex m;
    vector<Segment> segs;         // not kept in order: new pieces are appended
    vector<uint64_t> busyUpTo;    // per segment: end of the write in progress
    vector<char> taken;           // per segment: a connection is working on it
    atomic<uint64_t> downloaded{0};
    atomic<bool> abort{false};    // user pause/cancel, or a fatal error
    bool userAbort = false;
    bool failed = false;
    string firstError;
    ErrorKind firstKind = ErrorKind::None;
    int retryAfter = -1;
    long lastStatus = 0;
    size_t mostSegments = 0;

    // Run-wide settings
    string url, file, validator;
    uint64_t total = 0;
    ParallelOptions opt;
};

// One connection's view while a range downloads.
struct Connection {
    Shared* sh;
    size_t idx;
    fstream* out;
    CURL* curl;
    bool checked = false;     // status checked on the first byte
    bool reachedEnd = false;  // stopped at the (possibly moved) end of the range
    bool diskError = false;
    long status = 0;
    string contentRange;
    uint64_t expectStart = 0;
};

size_t connHeader(char* buffer, size_t size, size_t n, void* user) {
    Connection* c = static_cast<Connection*>(user);
    string line(buffer, size * n);
    if (iStartsWith(line, "HTTP/")) {
        c->contentRange.clear();
        size_t sp = line.find(' ');
        c->status = sp == string::npos ? 0 : strtol(line.c_str() + sp + 1, nullptr, 10);
    } else if (iStartsWith(line, "content-range:")) {
        c->contentRange = line.substr(14);
    }
    return size * n;
}

size_t connWrite(char* data, size_t size, size_t n, void* user) {
    Connection* c = static_cast<Connection*>(user);
    Shared& sh = *c->sh;
    const size_t total = size * n;

    if (!c->checked) {
        c->checked = true;
        if (c->status != 206) return 0;  // e.g. 200: the whole file, not our range
        // "bytes 1000-1999/5000": must start where we asked, same total size.
        unsigned long long a = 0, b = 0, t = 0;
        if (sscanf(c->contentRange.c_str(), " bytes %llu-%llu/%llu", &a, &b, &t) != 3 ||
            a != c->expectStart || t != sh.total)
            return 0;
    }

    uint64_t cur, allowed;
    {
        lock_guard<mutex> lock(sh.m);
        Segment& s = sh.segs[c->idx];
        cur = s.start + s.done;
        allowed = cur < s.end ? min<uint64_t>(total, s.end - cur) : 0;
        sh.busyUpTo[c->idx] = cur + allowed;
    }
    if (allowed > 0) {
        c->out->seekp(static_cast<streamoff>(cur));
        c->out->write(data, static_cast<streamsize>(allowed));
        if (!c->out->good()) {
            c->diskError = true;
            return 0;
        }
        lock_guard<mutex> lock(sh.m);
        sh.segs[c->idx].done += allowed;
    }
    sh.downloaded.fetch_add(allowed, memory_order_relaxed);
    if (allowed < total) {        // our range ended (or another connection took the rest)
        c->reachedEnd = true;
        return 0;
    }
    if (sh.opt.net.limiter) {
        auto wait = sh.opt.net.limiter->take(total);
        if (wait.count() > 0 && !sleepUnlessAborted(wait.count(), &sh.abort)) return 0;
    }
    return total;
}

int connXfer(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<Shared*>(user)->abort.load() ? 1 : 0;
}

// Downloads what is left of segment `idx`, retrying temporary errors.
// Returns true when the segment is complete.
bool runSegment(Shared& sh, size_t idx) {
    int attempt = 0;
    for (;;) {
        uint64_t pos, end;
        {
            lock_guard<mutex> lock(sh.m);
            const Segment& s = sh.segs[idx];
            pos = s.start + s.done;
            end = s.end;
        }
        if (pos >= end) return true;
        if (sh.abort.load()) return false;

        fstream out;
        out.rdbuf()->pubsetbuf(nullptr, 0);  // unbuffered: what is written is on disk
        out.open(sh.file, ios::in | ios::out | ios::binary);
        if (!out) {
            lock_guard<mutex> lock(sh.m);
            if (!sh.failed) {
                sh.failed = true;
                sh.firstError = "cannot open " + sh.file;
                sh.firstKind = ErrorKind::Permanent;
            }
            sh.abort.store(true);
            return false;
        }

        CURL* curl = curl_easy_init();
        if (!curl) return false;
        Connection c{&sh, idx, &out, curl, false, false, false, 0, string(), 0};
        c.expectStart = pos;
        char errbuf[CURL_ERROR_SIZE] = "";
        const string range = to_string(pos) + "-" + to_string(end - 1);

        applyNetOptions(curl, sh.opt.net);
        curl_easy_setopt(curl, CURLOPT_URL, sh.url.c_str());
        curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, connHeader);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &c);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, connWrite);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &c);
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, connXfer);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &sh);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);

        CURLcode code = curl_easy_perform(curl);
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        curl_off_t ra = 0;
        curl_easy_getinfo(curl, CURLINFO_RETRY_AFTER, &ra);
        curl_easy_cleanup(curl);
        out.close();

        uint64_t nowPos, nowEnd;
        {
            lock_guard<mutex> lock(sh.m);
            nowPos = sh.segs[idx].start + sh.segs[idx].done;
            nowEnd = sh.segs[idx].end;
            sh.lastStatus = status;
        }
        if (nowPos >= nowEnd) return true;               // complete (maybe it was shortened)
        if (sh.abort.load()) return false;               // pause, cancel or another failure

        ErrorKind kind;
        string error;
        if (c.diskError) {
            kind = ErrorKind::Permanent;
            error = "could not write to the disk (is it full?)";
        } else if (status >= 400) {
            kind = classifyHttpStatus(status);
            error = describeHttpStatus(status);
        } else if (status != 0 && status != 206) {
            // Some servers answer 200 now and then under load; a few retries
            // decide. If it stays that way, the next start falls back to one stream.
            kind = ErrorKind::Transient;
            error = "the server stopped sending parts of the file (it answered HTTP " + to_string(status) + ")";
        } else if (code == CURLE_OK || (code == CURLE_WRITE_ERROR && c.checked && !c.reachedEnd)) {
            kind = ErrorKind::Transient;
            error = code == CURLE_OK ? "the connection ended early" : "the server sent the wrong part of the file";
            if (code != CURLE_OK) kind = ErrorKind::Permanent;
        } else {
            kind = classifyCurlCode(code);
            error = friendlyCurlError(code, errbuf);
        }

        // Progress during this try means the connection worked for a while:
        // count retries again from zero, so one long download survives many drops.
        if (nowPos > pos) attempt = 0;
        if (sh.opt.net.retry.shouldRetry(kind, attempt)) {
            const int wait = sh.opt.net.retry.delaySeconds(attempt, ra > 0 ? static_cast<int>(ra) : -1, jitter());
            ++attempt;
            if (!sleepUnlessAborted(wait * 1000LL, &sh.abort)) return false;
            continue;
        }
        lock_guard<mutex> lock(sh.m);
        if (!sh.failed) {
            sh.failed = true;
            sh.firstError = error;
            sh.firstKind = kind;
            sh.retryAfter = ra > 0 ? static_cast<int>(ra) : -1;
        }
        sh.abort.store(true);  // the whole download stops; its progress is saved
        return false;
    }
}

// One connection: takes free ranges (or splits a big one) until none are left.
void connectionLoop(Shared& sh) {
    for (;;) {
        size_t idx = SIZE_MAX;
        {
            lock_guard<mutex> lock(sh.m);
            if (sh.abort.load()) return;
            for (size_t i = 0; i < sh.segs.size(); ++i) {
                if (!sh.taken[i] && !sh.segs[i].finished()) {
                    idx = i;
                    break;
                }
            }
            if (idx == SIZE_MAX && sh.opt.dynamicSplit) {
                uint64_t at = 0;
                int victim = chooseSplit(sh.segs, sh.busyUpTo, sh.opt.minPartSize, at);
                if (victim >= 0) {
                    Segment piece;
                    piece.start = at;
                    piece.end = sh.segs[static_cast<size_t>(victim)].end;
                    sh.segs[static_cast<size_t>(victim)].end = at;  // its connection stops here
                    sh.segs.push_back(piece);
                    sh.busyUpTo.push_back(at);
                    sh.taken.push_back(0);
                    idx = sh.segs.size() - 1;
                    sh.mostSegments = max(sh.mostSegments, sh.segs.size());
                }
            }
            if (idx == SIZE_MAX) return;
            sh.taken[idx] = 1;
        }
        const bool ok = runSegment(sh, idx);
        {
            lock_guard<mutex> lock(sh.m);
            sh.taken[idx] = 0;
        }
        if (!ok) return;
    }
}

Journal snapshot(Shared& sh) {
    Journal j;
    lock_guard<mutex> lock(sh.m);
    j.total = sh.total;
    j.validator = sh.validator;
    j.segments = sh.segs;
    sort(j.segments.begin(), j.segments.end(), [](const Segment& a, const Segment& b) { return a.start < b.start; });
    return j;
}

// Copies the segment files of the older format into the single file.
bool migrateOldSegments(const string& file, int parts, uint64_t total, vector<Segment>& segs) {
    segs = planSegments(total, parts);
    if (static_cast<int>(segs.size()) != parts) return false;
    fstream out(file, ios::in | ios::out | ios::binary);
    if (!out) return false;
    vector<char> buf(1 << 20);
    for (int i = 0; i < parts; ++i) {
        Segment& s = segs[static_cast<size_t>(i)];
        ifstream in(oldSegPath(file, i), ios::binary);
        uint64_t copied = 0;
        while (in && copied < s.length()) {
            in.read(buf.data(), static_cast<streamsize>(min<uint64_t>(buf.size(), s.length() - copied)));
            streamsize got = in.gcount();
            if (got <= 0) break;
            out.seekp(static_cast<streamoff>(s.start + copied));
            out.write(buf.data(), got);
            if (!out) return false;
            copied += static_cast<uint64_t>(got);
        }
        s.done = copied;
    }
    return true;
}

DownloadResult failWith(DownloadResult r, const string& error, ErrorKind kind, long status = 0) {
    r.ok = false;
    r.error = error;
    r.errorKind = static_cast<int>(kind);
    if (status) r.httpStatus = status;
    return r;
}

string sizeText(uint64_t b) {
    char buf[32];
    if (b >= (1ull << 30)) snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(b) / (1ull << 30));
    else snprintf(buf, sizeof(buf), "%.0f MB", static_cast<double>(b) / (1ull << 20));
    return buf;
}

}  // namespace

void removeSegmentFiles(const string& outputPath, int parts) {
    int n = max(parts, kMaxParts);
    for (int i = 0; i < n; ++i) remove(oldSegPath(outputPath, i).c_str());
    remove(metaPath(outputPath).c_str());
    remove((metaPath(outputPath) + ".tmp").c_str());
}

vector<Segment> readSegmentsOnDisk(const string& outputPath, uint64_t* total) {
    Journal j;
    int oldParts = 0;
    if (readJournalFile(metaPath(outputPath), j, &oldParts)) {
        if (total) *total = j.total;
        return j.segments;
    }
    if (oldParts > 0 && j.total > 0) {  // older format: one file per segment
        vector<Segment> segs = planSegments(j.total, oldParts);
        for (size_t i = 0; i < segs.size(); ++i)
            segs[i].done = min(segs[i].length(), fileSizeOr0(oldSegPath(outputPath, static_cast<int>(i))));
        if (total) *total = j.total;
        return segs;
    }
    if (total) *total = 0;
    return {};
}

uint64_t partialBytesOnDisk(const string& outputPath) {
    uint64_t total = 0;
    vector<Segment> segs = readSegmentsOnDisk(outputPath, &total);
    if (!segs.empty()) return segmentsDone(segs);
    return fileSizeOr0(outputPath);
}

DownloadResult fetchParallel(const string& url, const string& outputPath, int parts, ProgressFn progress,
                             int* partsUsed, uint64_t minPartSize) {
    ParallelOptions o;
    o.connections = parts;
    o.minPartSize = minPartSize > 0 ? minPartSize : 1;
    o.net.retry.enabled = false;
    o.dynamicSplit = false;  // the old call promised exactly `parts` parts
    return fetchParallel(url, outputPath, o, move(progress), partsUsed);
}

DownloadResult fetchParallel(const string& url, const string& outputPath, const ParallelOptions& options,
                             ProgressFn progress, int* partsUsed) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;
    if (partsUsed) *partsUsed = 1;

    ParallelOptions opt = options;
    opt.connections = clamp(opt.connections, 1, kMaxParts);
    if (opt.minPartSize == 0) opt.minPartSize = 1;

    if (!isHttpUrl(url))
        return failWith(result, "only http:// and https:// links can be downloaded", ErrorKind::Permanent);

    // ---- 1. ask the server: size, byte ranges, which version of the file ----
    LinkInfo info = probeLink(url, opt.net);
    if (!info.ok) {
        if (info.kind == ErrorKind::Aborted) return failWith(result, "aborted", ErrorKind::Aborted);
        result.retryAfterSeconds = info.retryAfterSeconds;
        return failWith(result, info.error, info.kind == ErrorKind::None ? ErrorKind::Transient : info.kind,
                        info.httpStatus);
    }
    const uint64_t total = info.totalBytes;
    result.totalBytes = total;

    Journal journal;
    int oldParts = 0;
    const bool haveJournal = readJournalFile(metaPath(outputPath), journal, &oldParts);

    // ---- 2. no byte ranges: one plain stream ----
    if (!info.rangeOk) {
        if (haveJournal || oldParts > 0) {
            // The saved parts cannot be continued without ranges: start over.
            remove(outputPath.c_str());
            removeSegmentFiles(outputPath);
        }
        return fetchResumable(info.effectiveUrl, outputPath, opt.net, move(progress));
    }

    // ---- 3. resume, convert or plan ----
    Shared sh;
    sh.url = info.effectiveUrl;
    sh.file = outputPath;
    sh.total = total;
    sh.validator = info.validator;
    sh.opt = opt;

    const uint64_t onDisk = fileSizeOr0(outputPath);
    bool fresh = true;
    if (haveJournal) {
        const bool sameFile = journal.total == total && onDisk == total &&
                              (journal.validator.empty() || info.validator.empty() ||
                               journal.validator == info.validator);
        if (sameFile) {
            sh.segs = journal.segments;
            fresh = false;
        } else {
            remove(outputPath.c_str());
            removeSegmentFiles(outputPath);
        }
    } else if (oldParts > 0) {
        if (journal.total == total) {
            error_code ec;
            { ofstream create(outputPath, ios::binary | ios::app); }
            if (onDisk != total) fs::resize_file(outputPath, total, ec);
            if (!ec && fileSizeOr0(outputPath) == total &&
                migrateOldSegments(outputPath, oldParts, total, sh.segs))
                fresh = false;
        }
        removeSegmentFiles(outputPath);
        if (fresh) remove(outputPath.c_str());
    }

    if (fresh) {
        // A single-stream partial file (an older plain download) keeps its bytes.
        uint64_t have = (!haveJournal && oldParts == 0 && onDisk > 0 && onDisk < total) ? onDisk : 0;
        if (have == 0) remove(outputPath.c_str());

        // Enough free space? (Checked once, before the file is made.)
        error_code ec;
        fs::path folder = fs::absolute(fs::path(outputPath), ec).parent_path();
        fs::space_info space = fs::space(folder, ec);
        const uint64_t need = total - have;
        if (!ec && space.available != static_cast<uintmax_t>(-1) && space.available < need + (1u << 20))
            return failWith(result, "not enough free disk space: needs " + sizeText(need) + ", " +
                                        sizeText(space.available) + " free",
                            ErrorKind::Permanent);

        { ofstream create(outputPath, ios::binary | ios::app); }
        fs::resize_file(outputPath, total, ec);
        if (ec || fileSizeOr0(outputPath) != total)
            return failWith(result,
                            "could not create the file (the drive may not allow files of " + sizeText(total) + ")",
                            ErrorKind::Permanent);

        if (have > 0) {
            Segment first;
            first.start = 0;
            first.end = have;
            first.done = have;
            sh.segs.push_back(first);
            for (Segment s : planSegments(total - have, segmentCountFor(total - have, opt.connections, opt.minPartSize))) {
                s.start += have;
                s.end += have;
                sh.segs.push_back(s);
            }
        } else {
            sh.segs = planSegments(total, segmentCountFor(total, opt.connections, opt.minPartSize));
        }
    }

    sh.busyUpTo.assign(sh.segs.size(), 0);
    for (size_t i = 0; i < sh.segs.size(); ++i) sh.busyUpTo[i] = sh.segs[i].start + sh.segs[i].done;
    sh.taken.assign(sh.segs.size(), 0);
    sh.mostSegments = sh.segs.size();
    sh.downloaded.store(segmentsDone(sh.segs));
    result.resumedFrom = sh.downloaded.load();
    writeJournalFile(metaPath(outputPath), snapshot(sh));

    // ---- 4. run the connections ----
    size_t unfinished = 0;
    for (const Segment& s : sh.segs) unfinished += s.finished() ? 0 : 1;
    const uint64_t left = total - sh.downloaded.load();
    uint64_t bySize = max<uint64_t>(1, left / opt.minPartSize);
    size_t threadsWanted = static_cast<size_t>(min<uint64_t>(static_cast<uint64_t>(opt.connections),
                                                             max<uint64_t>(bySize, unfinished)));
    if (!opt.dynamicSplit) threadsWanted = min(threadsWanted, max<size_t>(unfinished, 1));
    threadsWanted = max<size_t>(threadsWanted, 1);

    atomic<int> running{static_cast<int>(threadsWanted)};
    vector<thread> threads;
    for (size_t i = 0; i < threadsWanted; ++i) {
        threads.emplace_back([&sh, &running]() {
            connectionLoop(sh);
            running.fetch_sub(1, memory_order_release);
        });
    }

    auto lastSave = chrono::steady_clock::now();
    while (running.load(memory_order_acquire) > 0) {
        if (progress && !progress(sh.downloaded.load(memory_order_relaxed), total)) {
            {
                lock_guard<mutex> lock(sh.m);
                sh.userAbort = true;
            }
            sh.abort.store(true);
        }
        auto now = chrono::steady_clock::now();
        if (now - lastSave >= chrono::milliseconds(500)) {
            writeJournalFile(metaPath(outputPath), snapshot(sh));
            lastSave = now;
        }
        this_thread::sleep_for(chrono::milliseconds(150));
    }
    for (thread& t : threads) t.join();

    const Journal finalPlan = snapshot(sh);
    writeJournalFile(metaPath(outputPath), finalPlan);
    if (partsUsed) *partsUsed = static_cast<int>(sh.mostSegments);
    result.bytes = segmentsDone(finalPlan.segments);
    if (progress) progress(result.bytes, total);  // final tick
    result.httpStatus = sh.lastStatus ? sh.lastStatus : 206;

    // ---- 5. outcome ----
    if (sh.failed) {
        result.retryAfterSeconds = sh.retryAfter;
        return failWith(result, sh.firstError.empty() ? "the download failed" : sh.firstError, sh.firstKind);
    }
    if (sh.userAbort) return failWith(result, "aborted", ErrorKind::Aborted);

    const bool complete = segmentsCoverExactly(finalPlan.segments, total) &&
                          all_of(finalPlan.segments.begin(), finalPlan.segments.end(),
                                 [](const Segment& s) { return s.finished(); }) &&
                          fileSizeOr0(outputPath) == total;
    if (!complete) return failWith(result, "some parts of the file are missing", ErrorKind::Transient);

    removeSegmentFiles(outputPath);
    result.bytes = total;
    result.ok = true;
    result.error.clear();
    result.errorKind = 0;
    return result;
}
