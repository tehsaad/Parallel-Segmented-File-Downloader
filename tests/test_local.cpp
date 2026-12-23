// test_local.cpp  -  downloads against the local test server (tests/server.py).
// No internet needed. Run with tests/run_local_tests.sh, or by hand:
//   python3 tests/server.py 8765 <dir> &   ./test_local http://127.0.0.1:8765 <dir>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/Aes128.h"
#include "core/RateLimiter.h"
#include "core/SegmentPlan.h"
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"
#include "network/StreamDownloader.h"

using namespace std;
namespace fs = filesystem;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        ++checks;                                                            \
        if (!(cond)) {                                                       \
            ++failures;                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                    \
    } while (0)

static string base, dir;

// The same pattern the server sends.
static string pattern(size_t size, int seed = 0) {
    string block;
    block.reserve(251 * 64);
    for (size_t i = 0; i < 251 * 64; ++i) block += static_cast<char>((i * 31 + static_cast<size_t>(seed) * 7) % 251);
    string out;
    out.reserve(size + block.size());
    while (out.size() < size) out += block;
    out.resize(size);
    return out;
}

static string readAll(const string& path) {
    ifstream in(path, ios::binary);
    return string((istreambuf_iterator<char>(in)), {});
}

static void writeFile(const string& path, const string& data) {
    fs::create_directories(fs::path(path).parent_path());
    ofstream(path, ios::binary | ios::trunc) << data;
}

static string out(const string& name) { return dir + "/out/" + name; }

static NetOptions quickRetry() {
    NetOptions o;
    o.retry.enabled = true;
    o.retry.baseDelaySeconds = 1;
    o.retry.maxDelaySeconds = 2;
    o.retry.maxRetries = 6;
    return o;
}

static bool noLeftovers(const string& path) {
    return !fs::exists(path + ".meta") && !fs::exists(path + ".0") && !fs::exists(path + ".smeta");
}

static void testProbe() {
    LinkInfo a = probeLink(base + "/file/5000000");
    CHECK(a.ok && a.rangeOk && a.totalBytes == 5000000 && a.validator == "etag:\"v0\"");
    LinkInfo n = probeLink(base + "/named");
    CHECK(n.ok && n.fileName == "report final.pdf" && n.contentType == "application/pdf");
    LinkInfo p = probeLink(base + "/page");
    CHECK(p.ok && isWebPage(p.contentType) && p.head.find("<html>") != string::npos);
    LinkInfo m = probeLink(base + "/missing");
    CHECK(!m.ok && m.httpStatus == 404 && m.kind == ErrorKind::Permanent);
    LinkInfo f = probeLink(base + "/to-file");
    CHECK(!f.ok && f.kind == ErrorKind::Permanent);
    LinkInfo bad = probeLink("file:///etc/passwd");
    CHECK(!bad.ok && bad.kind == ErrorKind::Permanent);
    LinkInfo nr = probeLink(base + "/norange/3000");
    CHECK(nr.ok && !nr.rangeOk && nr.totalBytes == 3000);

    string body, err;
    CHECK(fetchToMemory(base + "/file/1000", NetOptions(), body, err, nullptr, nullptr, 100, 100));
    CHECK(body == pattern(1000).substr(100, 100));
}

static void testParallel() {
    const string o1 = out("big.bin");
    int parts = 0;
    DownloadResult r = fetchParallel(base + "/file/20000000", o1, ParallelOptions(), nullptr, &parts);
    CHECK(r.ok && r.bytes == 20000000 && parts >= 8);
    if (!r.ok || parts < 8) printf("  big: ok=%d bytes=%llu parts=%d %s\n", r.ok, (unsigned long long)r.bytes, parts, r.error.c_str());
    CHECK(readAll(o1) == pattern(20000000));
    CHECK(noLeftovers(o1));

    const string o2 = out("norange.bin");
    r = fetchParallel(base + "/norange/3000000", o2, ParallelOptions());
    CHECK(r.ok && readAll(o2) == pattern(3000000));

    // Dropped connections: each range is retried by itself.
    ParallelOptions po;
    po.net = quickRetry();
    const string o3 = out("flaky.bin");
    r = fetchParallel(base + "/flaky/8000000", o3, po);
    CHECK(r.ok && readAll(o3) == pattern(8000000));
    if (!r.ok) printf("  flaky: %s\n", r.error.c_str());

    // 503 + Retry-After, then the file.
    const string o4 = out("busy.bin");
    r = fetchParallel(base + "/busy/2000000", o4, po);
    CHECK(r.ok && readAll(o4) == pattern(2000000));

    // Without retries a permanent error is reported plainly.
    r = fetchParallel(base + "/missing", out("missing.bin"), ParallelOptions());
    CHECK(!r.ok && r.errorKind == static_cast<int>(ErrorKind::Permanent) && !fs::exists(out("missing.bin")));
}

static void testPauseResume() {
    const string o = out("slow.bin");
    const size_t size = 16000000;
    DownloadResult r = fetchParallel(base + "/slow/16000000", o, ParallelOptions(),
                                     [](uint64_t now, uint64_t) { return now < 3000000; });
    CHECK(!r.ok && r.error == "aborted");
    CHECK(fs::exists(o + ".meta"));
    const uint64_t partial = partialBytesOnDisk(o);
    CHECK(partial >= 3000000 && partial < size);
    uint64_t total = 0;
    CHECK(!readSegmentsOnDisk(o, &total).empty() && total == size);

    r = fetchParallel(base + "/slow/16000000", o, ParallelOptions());
    CHECK(r.ok && r.resumedFrom >= 3000000);
    CHECK(readAll(o) == pattern(size));
    CHECK(noLeftovers(o));
}

static void testChangedOnServer() {
    const string o = out("ver.bin");
    DownloadResult r = fetchParallel(base + "/ver/8000000?v=1", o, ParallelOptions(),
                                     [](uint64_t, uint64_t) { return false; });
    CHECK(!r.ok && fs::exists(o + ".meta"));
    r = fetchParallel(base + "/ver/8000000?v=2", o, ParallelOptions());
    CHECK(r.ok && r.resumedFrom == 0 && readAll(o) == pattern(8000000, 2));
}

static void testDynamicSplit() {
    const string o = out("split.bin");
    const uint64_t size = 12000000;
    { ofstream(o, ios::binary | ios::trunc); }
    fs::resize_file(o, size);
    Journal j;
    j.total = size;
    j.validator = "etag:\"s\"";
    Segment a, b;
    a.start = 0; a.end = 10000000;
    b.start = 10000000; b.end = size;
    j.segments = {a, b};
    CHECK(writeJournalFile(o + ".meta", j));
    ParallelOptions po;
    po.connections = 4;
    int parts = 0;
    DownloadResult r = fetchParallel(base + "/slow/12000000", o, po, nullptr, &parts);
    CHECK(r.ok && parts >= 4);
    CHECK(readAll(o) == pattern(size));
}

static void testMigrations() {
    // Older version: one file per part plus "total parts".
    const string o = out("old.bin");
    const uint64_t size = 6000000;
    const string want = pattern(size);
    vector<Segment> plan = planSegments(size, 3);
    for (size_t i = 0; i < plan.size(); ++i)
        writeFile(o + "." + to_string(i), want.substr(plan[i].start, plan[i].length() / 2));
    writeFile(o + ".meta", to_string(size) + " 3");
    DownloadResult r = fetchParallel(base + "/file/6000000", o, ParallelOptions());
    CHECK(r.ok && r.resumedFrom > 0 && readAll(o) == want && noLeftovers(o));
    if (!r.ok || r.resumedFrom == 0 || !noLeftovers(o)) printf("  old: ok=%d resumed=%llu same=%d left=%d %s\n", r.ok, (unsigned long long)r.resumedFrom, readAll(o) == want, !noLeftovers(o), r.error.c_str());

    // A partial single-stream file: its bytes are kept.
    const string s = out("single.bin");
    writeFile(s, want.substr(0, 1500000));
    r = fetchParallel(base + "/file/6000000", s, ParallelOptions());
    CHECK(r.ok && r.resumedFrom == 1500000 && readAll(s) == want);
}

static void testSpeedLimit() {
    RateLimiter limiter;
    limiter.setLimit(4 * 1024 * 1024);
    ParallelOptions po;
    po.net.limiter = &limiter;
    auto t0 = chrono::steady_clock::now();
    DownloadResult r = fetchParallel(base + "/file/8000000", out("limited.bin"), po);
    double secs = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    CHECK(r.ok && secs > 1.4 && secs < 4.0);
    if (r.ok) printf("  8 MB at a 4 MiB/s limit took %.2f s\n", secs);
}

static void testSingleStream() {
    const string o = out("resumable.bin");
    DownloadResult r = fetchResumable(base + "/flaky/3000000", o, quickRetry(), nullptr);
    CHECK(r.ok && readAll(o) == pattern(3000000));
    r = fetch(base + "/missing", out("m.bin"));
    CHECK(!r.ok && r.httpStatus == 404 && !fs::exists(out("m.bin")));
}

static void testCookiesAndReferer() {
    DownloadResult r = fetchParallel(base + "/cookie/2000000", out("nocookie.bin"), ParallelOptions());
    CHECK(!r.ok && r.httpStatus == 403);
    ParallelOptions po;
    po.net.cookies = "127.0.0.1\tFALSE\t/\tFALSE\t0\tsid\tabc";
    r = fetchParallel(base + "/cookie/2000000", out("cookie.bin"), po);
    CHECK(r.ok && readAll(out("cookie.bin")) == pattern(2000000));
    ParallelOptions pr;
    pr.net.referer = "https://site.example/page";
    r = fetchParallel(base + "/ref/2000000", out("ref.bin"), pr);
    CHECK(r.ok);
}

// ---- streams --------------------------------------------------------------

static string piece(int track, int i) { return pattern(200000 + static_cast<size_t>(i) * 1000, track * 10 + i); }

static void makeFixtures() {
    const string s = dir + "/static";
    // HLS: master with one video quality and separate audio.
    writeFile(s + "/hls/master.m3u8",
              "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"en\",DEFAULT=YES,URI=\"audio/a.m3u8\"\n"
              "#EXT-X-STREAM-INF:BANDWIDTH=2000000,RESOLUTION=1280x720,AUDIO=\"a\"\nvideo/v.m3u8\n");
    string v = "#EXTM3U\n#EXT-X-TARGETDURATION:4\n", a = v;
    for (int i = 0; i < 6; ++i) {
        v += "#EXTINF:4.0,\ns" + to_string(i) + ".ts\n";
        a += "#EXTINF:4.0,\na" + to_string(i) + ".aac\n";
        writeFile(s + "/hls/video/s" + to_string(i) + ".ts", piece(1, i));
        writeFile(s + "/hls/audio/a" + to_string(i) + ".aac", piece(2, i));
    }
    writeFile(s + "/hls/video/v.m3u8", v + "#EXT-X-ENDLIST\n");
    writeFile(s + "/hls/audio/a.m3u8", a + "#EXT-X-ENDLIST\n");

    // HLS with AES-128: an explicit IV first, then the sequence number as IV.
    array<uint8_t, 16> key{};
    for (int i = 0; i < 16; ++i) key[static_cast<size_t>(i)] = static_cast<uint8_t>(0xA0 + i);
    writeFile(s + "/enc/key.bin", string(key.begin(), key.end()));
    string e = "#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:7\n#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x0102030405060708090a0b0c0d0e0f10\n"
               "#EXTINF:4,\ne0.ts\n#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n";
    array<uint8_t, 16> iv{};
    for (int i = 0; i < 16; ++i) iv[static_cast<size_t>(i)] = static_cast<uint8_t>(i + 1);
    writeFile(s + "/enc/e0.ts", aes128CbcEncryptForTest(key, iv, piece(3, 0)));
    for (int i = 1; i < 4; ++i) {
        e += "#EXTINF:4,\ne" + to_string(i) + ".ts\n";
        array<uint8_t, 16> seqIv{};
        seqIv[15] = static_cast<uint8_t>(7 + i);
        writeFile(s + "/enc/e" + to_string(i) + ".ts", aes128CbcEncryptForTest(key, seqIv, piece(3, i)));
    }
    writeFile(s + "/enc/enc.m3u8", e + "#EXT-X-ENDLIST\n");

    // DASH: SegmentTemplate with $Number$ for video, a timeline for audio.
    writeFile(s + "/dash/manifest.mpd", R"(<?xml version="1.0"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT12S">
 <Period>
  <AdaptationSet contentType="video" mimeType="video/mp4">
   <SegmentTemplate timescale="1" duration="4" startNumber="1" initialization="$RepresentationID$-init.mp4" media="$RepresentationID$-$Number%03d$.m4s"/>
   <Representation id="hd" bandwidth="3000000" width="1280" height="720"/>
   <Representation id="sd" bandwidth="800000" width="640" height="360"/>
  </AdaptationSet>
  <AdaptationSet contentType="audio" mimeType="audio/mp4">
   <SegmentTemplate timescale="1000" initialization="aud-init.mp4" media="aud-$Time$.m4s">
    <SegmentTimeline><S t="0" d="4000" r="2"/></SegmentTimeline>
   </SegmentTemplate>
   <Representation id="aud" bandwidth="128000"/>
  </AdaptationSet>
 </Period>
</MPD>)");
    writeFile(s + "/dash/hd-init.mp4", piece(4, 9));
    for (int i = 1; i <= 3; ++i) {
        char n[8];
        snprintf(n, sizeof(n), "%03d", i);
        writeFile(s + "/dash/hd-" + n + ".m4s", piece(4, i));
        writeFile(s + "/dash/aud-" + to_string((i - 1) * 4000) + ".m4s", piece(5, i));
    }
    writeFile(s + "/dash/aud-init.mp4", piece(5, 9));
}

static void testHls() {
    StreamManifest m;
    string err;
    CHECK(loadStreamManifest(base + "/static/hls/master.m3u8", NetOptions(), m, err));
    if (m.choices.empty()) { printf("  hls: %s\n", err.c_str()); return; }
    CHECK(m.kind == "hls" && m.duration == 24.0 && m.choices.size() == 2);
    StreamChoice c = *findChoice(m, "");
    CHECK(c.quality.height == 720);
    CHECK(resolveStreamChoice(c, NetOptions(), err) && c.tracks.size() == 2);
    vector<string> outs = {out("hls.v.ts"), out("hls.a.aac")};
    uint64_t lastTotal = 0;
    DownloadResult r = fetchStreamTracks(c.tracks, outs, 4, NetOptions(),
                                         [&](uint64_t, uint64_t t) { lastTotal = t; return true; });
    string wantV, wantA;
    for (int i = 0; i < 6; ++i) { wantV += piece(1, i); wantA += piece(2, i); }
    CHECK(r.ok && readAll(outs[0]) == wantV && readAll(outs[1]) == wantA);
    CHECK(r.bytes == wantV.size() + wantA.size() && lastTotal > 0);
    CHECK(noLeftovers(outs[0]) && noLeftovers(outs[1]));

    // Pause after the first pieces, then resume.
    vector<string> outs2 = {out("hls2.v.ts"), out("hls2.a.aac")};
    r = fetchStreamTracks(c.tracks, outs2, 1, NetOptions(), [](uint64_t done, uint64_t) { return done < 300000; });
    CHECK(!r.ok && r.error == "aborted" && fs::exists(outs2[0] + ".smeta"));
    r = fetchStreamTracks(c.tracks, outs2, 4, NetOptions());
    CHECK(r.ok && r.resumedFrom > 0 && readAll(outs2[0]) == wantV && readAll(outs2[1]) == wantA);
}

static void testHlsAes() {
    StreamManifest m;
    string err;
    CHECK(loadStreamManifest(base + "/static/enc/enc.m3u8", NetOptions(), m, err));
    if (m.choices.empty()) { printf("  aes: %s\n", err.c_str()); return; }
    StreamChoice c = m.choices[0];
    CHECK(resolveStreamChoice(c, NetOptions(), err));
    DownloadResult r = fetchStreamTracks(c.tracks, {out("enc.ts")}, 3, NetOptions());
    string want;
    for (int i = 0; i < 4; ++i) want += piece(3, i);
    CHECK(r.ok && readAll(out("enc.ts")) == want);
    if (!r.ok) printf("  aes: %s\n", r.error.c_str());
}

static void testDash() {
    StreamManifest m;
    string err;
    CHECK(loadStreamManifest(base + "/static/dash/manifest.mpd", NetOptions(), m, err));
    if (m.choices.empty()) { printf("  dash: %s\n", err.c_str()); return; }
    CHECK(m.kind == "dash" && m.choices.size() == 3);  // hd, sd, audio only
    StreamChoice c = *findChoice(m, "hd");
    CHECK(c.tracks.size() == 2);
    vector<string> outs = {out("dash.mp4"), out("dash.m4a")};
    DownloadResult r = fetchStreamTracks(c.tracks, outs, 4, NetOptions());
    string wantV = piece(4, 9), wantA = piece(5, 9);
    for (int i = 1; i <= 3; ++i) { wantV += piece(4, i); wantA += piece(5, i); }
    CHECK(r.ok && readAll(outs[0]) == wantV && readAll(outs[1]) == wantA);
    if (!r.ok) printf("  dash: %s\n", r.error.c_str());
    StreamInfo info = describeManifest(m);
    CHECK(info.ok && info.qualities.size() == 3 && info.qualities[0].estimatedBytes > 0);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        printf("usage: test_local BASE_URL DIR\n");
        return 2;
    }
    base = argv[1];
    dir = argv[2];
    fs::remove_all(dir + "/out");
    fs::create_directories(dir + "/out");
    initNetwork();
    makeFixtures();
    struct { const char* name; void (*fn)(); } tests[] = {
        {"probe", testProbe},           {"parallel", testParallel},
        {"pause/resume", testPauseResume}, {"changed on server", testChangedOnServer},
        {"dynamic split", testDynamicSplit}, {"migrations", testMigrations},
        {"speed limit", testSpeedLimit}, {"single stream", testSingleStream},
        {"cookies/referer", testCookiesAndReferer}, {"hls", testHls},
        {"hls aes-128", testHlsAes},    {"dash", testDash},
    };
    for (auto& t : tests) {
        int before = failures;
        auto t0 = chrono::steady_clock::now();
        t.fn();
        printf("%-18s %s (%.1f s)\n", t.name, failures == before ? "ok" : "FAILED",
               chrono::duration<double>(chrono::steady_clock::now() - t0).count());
    }
    cleanupNetwork();
    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
