// StreamDownloader.cpp  -  network: HLS / DASH downloads

#include "network/StreamDownloader.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "core/Aes128.h"
#include "media/Dash.h"
#include "media/Hls.h"
#include "network/MultipartDownloader.h"

using namespace std;

namespace fs = filesystem;

// ---------------------------------------------------------------------------
// Manifests
// ---------------------------------------------------------------------------

static uint64_t estimate(uint64_t bandwidth, double seconds) {
    return seconds > 0 ? static_cast<uint64_t>(static_cast<double>(bandwidth) * seconds / 8.0) : 0;
}

static bool parseHls(const string& body, const string& url, const NetOptions& net, StreamManifest& out,
                     string& error) {
    out.kind = "hls";
    if (!isHlsMaster(body)) {
        HlsMedia media;
        if (!parseHlsMedia(body, url, media, error)) return false;
        StreamChoice c;
        c.quality.id = "main";
        c.quality.bandwidth = media.track.bandwidth;
        c.quality.label = "Original quality";
        c.videoPlaylist = url;
        c.tracks.push_back(media.track);
        out.duration = media.duration;
        out.choices.push_back(c);
        return true;
    }
    HlsMaster master;
    if (!parseHlsMaster(body, url, master, error)) return false;
    if (master.drm) { error = kDrmMessage; return false; }
    if (master.variants.empty()) { error = "the playlist lists no videos"; return false; }

    auto audioFor = [&](const string& group) -> string {
        const HlsAudio* pick = nullptr;
        for (const HlsAudio& a : master.audio) {
            if (a.groupId != group || a.url.empty()) continue;
            if (!pick || (a.isDefault && !pick->isDefault)) pick = &a;
        }
        return pick ? pick->url : "";
    };

    int n = 0;
    for (const HlsVariant& v : master.variants) {
        StreamChoice c;
        c.quality.id = "v" + to_string(n++);
        c.quality.width = v.width;
        c.quality.height = v.height;
        c.quality.bandwidth = v.bandwidth;
        const bool audioOnlyVariant = v.width == 0 && v.height == 0 &&
                                      v.codecs.find("avc") == string::npos && v.codecs.find("hvc") == string::npos &&
                                      v.codecs.find("hev") == string::npos && v.codecs.find("vp") == string::npos &&
                                      v.codecs.find("av01") == string::npos && v.codecs.find("mp4a") != string::npos;
        c.quality.audioOnly = audioOnlyVariant;
        c.videoPlaylist = v.url;
        c.audioPlaylist = audioFor(v.audioGroup);
        out.choices.push_back(c);
    }
    // An audio-only choice when the audio is separate.
    for (const HlsAudio& a : master.audio) {
        if (a.url.empty()) continue;
        StreamChoice c;
        c.quality.id = "audio";
        c.quality.audioOnly = true;
        c.quality.bandwidth = 128000;
        c.audioPlaylist = a.url;
        out.choices.push_back(c);
        break;
    }
    // Load the best one to learn the length (and to check it is not live or DRM).
    if (!resolveStreamChoice(out.choices.front(), net, error)) return false;
    for (const StreamTrack& t : out.choices.front().tracks) out.duration = max(out.duration, t.duration());
    return true;
}

static bool parseDash(const string& body, const string& url, StreamManifest& out, string& error) {
    out.kind = "dash";
    DashManifest m;
    if (!parseDashManifest(body, url, m, error)) return false;
    out.duration = m.duration;
    vector<const DashRepresentation*> video, audio, muxed;
    for (const DashRepresentation& r : m.representations) {
        if (r.isVideo) video.push_back(&r);
        else if (r.isAudio) audio.push_back(&r);
        else muxed.push_back(&r);
    }
    auto better = [](const DashRepresentation* a, const DashRepresentation* b) {
        if (a->height != b->height) return a->height > b->height;
        return a->bandwidth > b->bandwidth;
    };
    sort(video.begin(), video.end(), better);
    sort(muxed.begin(), muxed.end(), better);
    sort(audio.begin(), audio.end(), [](auto* a, auto* b) { return a->bandwidth > b->bandwidth; });
    const DashRepresentation* bestAudio = audio.empty() ? nullptr : audio.front();

    for (const DashRepresentation* v : video) {
        StreamChoice c;
        c.quality.id = v->id.empty() ? "v" + to_string(out.choices.size()) : v->id;
        c.quality.width = v->width;
        c.quality.height = v->height;
        c.quality.bandwidth = v->bandwidth + (bestAudio ? bestAudio->bandwidth : 0);
        c.tracks.push_back(v->track);
        if (bestAudio) c.tracks.push_back(bestAudio->track);
        out.choices.push_back(c);
    }
    for (const DashRepresentation* x : muxed) {
        StreamChoice c;
        c.quality.id = x->id.empty() ? "m" + to_string(out.choices.size()) : x->id;
        c.quality.width = x->width;
        c.quality.height = x->height;
        c.quality.bandwidth = x->bandwidth;
        c.tracks.push_back(x->track);
        out.choices.push_back(c);
    }
    if (bestAudio) {
        StreamChoice c;
        c.quality.id = bestAudio->id.empty() ? "audio" : bestAudio->id;
        c.quality.audioOnly = true;
        c.quality.bandwidth = bestAudio->bandwidth;
        c.tracks.push_back(bestAudio->track);
        out.choices.push_back(c);
    }
    if (out.choices.empty()) { error = "the manifest has no audio or video"; return false; }
    return true;
}

bool parseStreamManifest(const string& body, const string& url, const NetOptions& net, StreamManifest& out,
                         string& error) {
    out = StreamManifest{};
    bool ok;
    if (isHlsPlaylist(body)) ok = parseHls(body, url, net, out, error);
    else if (isDashManifest(body)) ok = parseDash(body, url, out, error);
    else { error = "this is not a video playlist"; return false; }
    if (!ok) return false;
    for (StreamChoice& c : out.choices) {
        c.quality.estimatedBytes = estimate(c.quality.bandwidth, out.duration);
        c.quality.label = c.quality.label.empty()
                              ? qualityLabel(c.quality.width, c.quality.height, c.quality.bandwidth, c.quality.audioOnly)
                              : c.quality.label;
    }
    return true;
}

bool loadStreamManifest(const string& url, const NetOptions& net, StreamManifest& out, string& error) {
    string body, effective;
    if (!fetchToMemory(url, net, body, error, nullptr, &effective, -1, -1, 16ull << 20)) return false;
    return parseStreamManifest(body, effective.empty() ? url : effective, net, out, error);
}

StreamInfo describeManifest(const StreamManifest& m) {
    StreamInfo info;
    info.ok = !m.choices.empty();
    info.kind = m.kind;
    info.duration = m.duration;
    for (const StreamChoice& c : m.choices) info.qualities.push_back(c.quality);
    return info;
}

const StreamChoice* findChoice(const StreamManifest& m, const string& id) {
    if (m.choices.empty()) return nullptr;
    for (const StreamChoice& c : m.choices)
        if (c.quality.id == id) return &c;
    return &m.choices.front();
}

static bool loadMedia(const string& url, const NetOptions& net, StreamTrack& track, string& error) {
    string body, effective;
    if (!fetchToMemory(url, net, body, error, nullptr, &effective, -1, -1, 16ull << 20)) return false;
    HlsMedia media;
    if (!parseHlsMedia(body, effective.empty() ? url : effective, media, error)) return false;
    track = media.track;
    return true;
}

bool resolveStreamChoice(StreamChoice& c, const NetOptions& net, string& error) {
    if (!c.tracks.empty()) return true;
    if (!c.videoPlaylist.empty()) {
        StreamTrack t;
        if (!loadMedia(c.videoPlaylist, net, t, error)) return false;
        if (c.audioPlaylist.empty()) t.role = c.quality.audioOnly ? StreamTrack::Audio : StreamTrack::Muxed;
        else t.role = StreamTrack::Video;
        c.tracks.push_back(t);
    }
    if (!c.audioPlaylist.empty()) {
        StreamTrack a;
        if (!loadMedia(c.audioPlaylist, net, a, error)) return false;
        a.role = StreamTrack::Audio;
        c.tracks.push_back(a);
    }
    if (c.tracks.empty()) { error = "nothing to download in this quality"; return false; }
    return true;
}

// ---------------------------------------------------------------------------
// Downloading the pieces
// ---------------------------------------------------------------------------

namespace {

string journalPath(const string& out) { return out + ".smeta"; }

struct StreamJournal {
    size_t pieces = 0, next = 0;
    uint64_t bytes = 0;
};

bool readStreamJournal(const string& out, StreamJournal& j) {
    ifstream in(journalPath(out));
    string magic;
    if (!getline(in, magic) || magic != "PSFD-STREAM 1") return false;
    string key;
    while (in >> key) {
        if (key == "pieces") in >> j.pieces;
        else if (key == "next") in >> j.next;
        else if (key == "bytes") in >> j.bytes;
        else return false;
    }
    return j.pieces > 0 && j.next <= j.pieces;
}

void writeStreamJournal(const string& out, const StreamJournal& j) {
    const string tmp = journalPath(out) + ".tmp";
    {
        ofstream f(tmp, ios::trunc);
        f << "PSFD-STREAM 1\npieces " << j.pieces << "\nnext " << j.next << "\nbytes " << j.bytes << "\n";
        if (!f) return;
    }
    error_code ec;
    fs::rename(tmp, journalPath(out), ec);
}

// A single whole-file piece (DASH SegmentBase / plain BaseURL): a normal file.
bool isWholeFile(const StreamTrack& t) {
    return t.pieces.size() == 1 && t.pieces[0].rangeStart < 0 && t.pieces[0].keyIndex < 0;
}

struct Job {
    const StreamTrack* track;
    string out;
    NetOptions net;
    int connections;
    atomic<bool> abort{false};

    mutex m;
    condition_variable cv;
    size_t nextToFetch = 0;      // next piece a worker takes
    size_t nextToWrite = 0;      // next piece the writer needs
    map<size_t, string> ready;   // fetched, waiting to be written
    uint64_t readyBytes = 0;
    bool failed = false;
    string error;
    int errorKind = 0;
    size_t window = 8;

    mutex keyMutex;
    map<int, array<uint8_t, 16>> keys;
};

bool getKey(Job& job, int index, array<uint8_t, 16>& key, string& error) {
    {
        lock_guard<mutex> lock(job.keyMutex);
        auto it = job.keys.find(index);
        if (it != job.keys.end()) { key = it->second; return true; }
    }
    const PieceKey& k = job.track->keys[static_cast<size_t>(index)];
    string body;
    if (!fetchToMemory(k.uri, job.net, body, error, nullptr, nullptr, -1, -1, 1024)) {
        error = "could not get the video's decryption key: " + error;
        return false;
    }
    if (body.size() != 16) { error = "the video's decryption key is not 16 bytes"; return false; }
    copy(body.begin(), body.end(), key.begin());
    lock_guard<mutex> lock(job.keyMutex);
    job.keys[index] = key;
    return true;
}

void fail(Job& job, const string& error, ErrorKind kind) {
    lock_guard<mutex> lock(job.m);
    if (!job.failed) {
        job.failed = true;
        job.error = error;
        job.errorKind = static_cast<int>(kind);
    }
    job.abort.store(true);
    job.cv.notify_all();
}

void worker(Job& job) {
    const vector<Piece>& pieces = job.track->pieces;
    for (;;) {
        size_t i;
        {
            unique_lock<mutex> lock(job.m);
            job.cv.wait(lock, [&] {
                return job.abort.load() || job.nextToFetch >= pieces.size() ||
                       job.nextToFetch < job.nextToWrite + job.window;
            });
            if (job.abort.load() || job.nextToFetch >= pieces.size()) return;
            i = job.nextToFetch++;
        }
        const Piece& p = pieces[i];
        string body, error;
        ErrorKind kind = ErrorKind::None;
        if (!fetchToMemory(p.url, job.net, body, error, &kind, nullptr, p.rangeStart, p.rangeLength, 256ull << 20)) {
            if (kind == ErrorKind::Aborted || job.abort.load()) return;
            fail(job, "piece " + to_string(i + 1) + " of " + to_string(pieces.size()) + ": " + error, kind);
            return;
        }
        if (p.keyIndex >= 0) {
            array<uint8_t, 16> key{};
            if (!getKey(job, p.keyIndex, key, error)) { fail(job, error, ErrorKind::Transient); return; }
            const PieceKey& k = job.track->keys[static_cast<size_t>(p.keyIndex)];
            array<uint8_t, 16> iv{};
            if (k.hasIv) iv = k.iv;
            else for (int b = 0; b < 8; ++b) iv[15 - b] = static_cast<uint8_t>((p.sequence >> (8 * b)) & 0xff);
            if (!aes128CbcDecrypt(key, iv, body)) {
                fail(job, "piece " + to_string(i + 1) + " could not be decrypted (wrong key?)", ErrorKind::Permanent);
                return;
            }
        }
        lock_guard<mutex> lock(job.m);
        job.readyBytes += body.size();
        job.ready.emplace(i, move(body));
        job.cv.notify_all();
    }
}

}  // namespace

void removeStreamJournal(const string& outPath) {
    remove(journalPath(outPath).c_str());
    remove((journalPath(outPath) + ".tmp").c_str());
}

// Downloads one track. `base` and `estimateRest` turn its progress into the
// progress of all tracks together.
static DownloadResult fetchOneTrack(const StreamTrack& track, const string& out, int connections,
                                    const NetOptions& net, const ProgressFn& progress, uint64_t base,
                                    uint64_t estimateRest, uint64_t trackEstimate) {
    DownloadResult r;
    r.savedPath = out;
    r.url = track.pieces.empty() ? "" : track.pieces[0].url;

    if (isWholeFile(track)) {
        ParallelOptions po;
        po.connections = connections;
        po.net = net;
        ProgressFn wrapped = [&](uint64_t now, uint64_t total) {
            return !progress || progress(base + now, base + (total ? total : trackEstimate) + estimateRest);
        };
        return fetchParallel(track.pieces[0].url, out, po, wrapped);
    }

    Job job;
    job.track = &track;
    job.out = out;
    job.net = net;
    job.net.abort = &job.abort;
    job.connections = clamp(connections, 1, 16);
    job.window = static_cast<size_t>(job.connections) * 2;

    // Resume where the notes say, if they match this list of pieces.
    StreamJournal j;
    error_code ec;
    const uint64_t onDisk = fs::exists(out, ec) ? static_cast<uint64_t>(fs::file_size(out, ec)) : 0;
    if (readStreamJournal(out, j) && j.pieces == track.pieces.size() && onDisk >= j.bytes) {
        if (onDisk > j.bytes) fs::resize_file(out, j.bytes, ec);
    } else {
        j = StreamJournal{};
        j.pieces = track.pieces.size();
        ofstream(out, ios::binary | ios::trunc).close();
    }
    job.nextToFetch = job.nextToWrite = j.next;
    r.resumedFrom = j.bytes;

    ofstream file(out, ios::binary | ios::app);
    if (!file) {
        r.error = "cannot open " + out;
        r.errorKind = static_cast<int>(ErrorKind::Permanent);
        return r;
    }

    vector<thread> threads;
    for (int t = 0; t < job.connections; ++t) threads.emplace_back([&job] { worker(job); });

    bool userStop = false;
    auto lastSave = chrono::steady_clock::now();
    const size_t total = track.pieces.size();
    for (;;) {
        string piece;
        bool have = false;
        {
            unique_lock<mutex> lock(job.m);
            job.cv.wait_for(lock, chrono::milliseconds(150), [&] {
                return job.abort.load() || job.ready.count(job.nextToWrite) > 0 || job.nextToWrite >= total;
            });
            if (job.nextToWrite >= total || job.failed) break;
            auto it = job.ready.find(job.nextToWrite);
            if (it != job.ready.end()) {
                piece = move(it->second);
                job.readyBytes -= piece.size();
                job.ready.erase(it);
                have = true;
            }
        }
        if (have) {
            file.write(piece.data(), static_cast<streamsize>(piece.size()));
            file.flush();
            if (!file) { fail(job, "could not write to the disk (is it full?)", ErrorKind::Permanent); break; }
            lock_guard<mutex> lock(job.m);
            j.bytes += piece.size();
            j.next = ++job.nextToWrite;
            job.cv.notify_all();
        }
        const auto now = chrono::steady_clock::now();
        if (now - lastSave >= chrono::milliseconds(500)) {
            writeStreamJournal(out, j);
            lastSave = now;
        }
        if (progress) {
            uint64_t done, pending;
            size_t piecesDone;
            {
                lock_guard<mutex> lock(job.m);
                done = j.bytes;
                pending = job.readyBytes;
                piecesDone = job.nextToWrite + job.ready.size();
            }
            const uint64_t have = done + pending;
            uint64_t est = piecesDone > 0 ? have / piecesDone * total : trackEstimate;
            est = max(est, have);
            if (!progress(base + have, base + est + estimateRest)) {
                userStop = true;
                job.abort.store(true);
                job.cv.notify_all();
                break;
            }
        }
    }
    job.abort.store(true);
    job.cv.notify_all();
    for (thread& t : threads) t.join();
    file.close();
    writeStreamJournal(out, j);

    r.bytes = j.bytes;
    if (job.failed) {
        r.error = job.error;
        r.errorKind = job.errorKind;
        return r;
    }
    if (userStop || job.nextToWrite < total) {
        r.error = "aborted";
        r.errorKind = static_cast<int>(ErrorKind::Aborted);
        return r;
    }
    removeStreamJournal(out);
    r.ok = true;
    r.totalBytes = r.bytes;
    r.httpStatus = 200;
    return r;
}

DownloadResult fetchStreamTracks(const vector<StreamTrack>& tracks, const vector<string>& outPaths,
                                 int connections, const NetOptions& net, ProgressFn progress) {
    DownloadResult all;
    if (tracks.empty() || tracks.size() != outPaths.size()) {
        all.error = "nothing to download";
        all.errorKind = static_cast<int>(ErrorKind::Permanent);
        return all;
    }
    all.savedPath = outPaths[0];
    vector<uint64_t> est(tracks.size());
    for (size_t i = 0; i < tracks.size(); ++i) est[i] = estimate(tracks[i].bandwidth, tracks[i].duration());

    uint64_t base = 0;
    for (size_t i = 0; i < tracks.size(); ++i) {
        uint64_t rest = 0;
        for (size_t k = i + 1; k < tracks.size(); ++k) rest += est[k];
        DownloadResult r = fetchOneTrack(tracks[i], outPaths[i], connections, net, progress, base, rest, est[i]);
        all.httpStatus = r.httpStatus;
        all.resumedFrom += r.resumedFrom;
        if (!r.ok) {
            all.bytes = base + r.bytes;
            all.error = r.error;
            all.errorKind = r.errorKind;
            all.retryAfterSeconds = r.retryAfterSeconds;
            return all;
        }
        base += r.bytes;
    }
    all.ok = true;
    all.bytes = all.totalBytes = base;
    return all;
}
