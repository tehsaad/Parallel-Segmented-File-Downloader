// test_engine.cpp  -  unit tests for the engine parts that need no network:
// SHA-256, AES-128, retry rules, speed limit, schedule, segment plan / journal,
// file names, URLs, HLS and DASH readers.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "core/Aes128.h"
#include "core/RateLimiter.h"
#include "core/RetryPolicy.h"
#include "core/Schedule.h"
#include "core/SegmentPlan.h"
#include "core/Sha256.h"
#include "core/Url.h"
#include "files/FileManager.h"
#include "media/Dash.h"
#include "media/Hls.h"
#include "media/MiniXml.h"

using namespace std;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        ++checks;                                                            \
        if (!(cond)) {                                                       \
            ++failures;                                                      \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                    \
    } while (0)
#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        ++checks;                                                            \
        auto va = (a);                                                       \
        auto vb = (b);                                                       \
        if (!(va == vb)) {                                                   \
            ++failures;                                                      \
            printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);    \
        }                                                                    \
    } while (0)

static void testSha256() {
    CHECK_EQ(sha256Hex(""), string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_EQ(sha256Hex("abc"), string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_EQ(sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
             string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    Sha256 h;
    string a(1000, 'a');
    for (int i = 0; i < 1000; ++i) h.update(a.data(), a.size());
    CHECK_EQ(h.hexDigest(), string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));

    const string path = "test_engine_sha.bin";
    { ofstream(path, ios::binary) << "abc"; }
    CHECK_EQ(sha256File(path), string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    remove(path.c_str());
    CHECK_EQ(sha256File("no-such-file.bin"), string());

    CHECK(isSha256Hex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(!isSha256Hex("xyz"));
    CHECK_EQ(normalizeSha256("  BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD \n"),
             string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_EQ(normalizeSha256("abc"), string());
}

static void testAes() {
    array<uint8_t, 16> key{}, iv{};
    for (int i = 0; i < 16; ++i) key[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
    // FIPS-197 C.1: 00112233445566778899aabbccddeeff -> 69c4e0d86a7b0430d8cdb78070b4c55a
    uint8_t block[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                         0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
    Aes128Decryptor d(key);
    d.decryptBlock(block);
    const uint8_t plain[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                               0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    CHECK(equal(begin(block), end(block), begin(plain)));

    iv[15] = 7;
    for (string text : {string(""), string("hello"), string(16, 'x'), string(1000, 'q')}) {
        string data = aes128CbcEncryptForTest(key, iv, text);
        CHECK(data.size() % 16 == 0 && data.size() > text.size());
        CHECK(aes128CbcDecrypt(key, iv, data));
        CHECK_EQ(data, text);
    }
    string bad = aes128CbcEncryptForTest(key, iv, "hello");
    array<uint8_t, 16> other = key;
    other[0] ^= 1;
    CHECK(!aes128CbcDecrypt(other, iv, bad));  // wrong key -> bad padding
    string odd = "12345";
    CHECK(!aes128CbcDecrypt(key, iv, odd));

    array<uint8_t, 16> out{};
    CHECK(parseHex16("0x000102030405060708090A0B0C0D0E0F", out) && out == key);
    CHECK(parseHex16("0x1", out) && out[15] == 1 && out[0] == 0);
    CHECK(!parseHex16("0xZZ", out));
}

static void testRetry() {
    CHECK(classifyHttpStatus(503) == ErrorKind::Transient);
    CHECK(classifyHttpStatus(429) == ErrorKind::Transient);
    CHECK(classifyHttpStatus(408) == ErrorKind::Transient);
    CHECK(classifyHttpStatus(404) == ErrorKind::Permanent);
    CHECK(classifyHttpStatus(403) == ErrorKind::Permanent);
    CHECK(classifyHttpStatus(501) == ErrorKind::Permanent);
    CHECK(classifyHttpStatus(200) == ErrorKind::None);
    RetryPolicy p;
    CHECK(p.shouldRetry(ErrorKind::Transient, 0));
    CHECK(!p.shouldRetry(ErrorKind::Transient, p.maxRetries));
    CHECK(!p.shouldRetry(ErrorKind::Permanent, 0));
    CHECK(!p.shouldRetry(ErrorKind::Aborted, 0));
    CHECK_EQ(p.delaySeconds(0), 3);
    CHECK_EQ(p.delaySeconds(1), 6);
    CHECK_EQ(p.delaySeconds(20), 300);
    CHECK_EQ(p.delaySeconds(0, 60), 60);     // Retry-After wins when longer
    CHECK_EQ(p.delaySeconds(0, 99999), 300); // but is capped
    CHECK(p.delaySeconds(0, -1, 0.99) <= 4);
    p.enabled = false;
    CHECK(!p.shouldRetry(ErrorKind::Transient, 0));
}

static void testRateLimiter() {
    RateLimiter r;
    auto t0 = RateLimiter::Clock::now();
    CHECK_EQ(r.takeAt(1 << 20, t0).count(), 0);  // unlimited
    r.setLimit(100000);                           // 100 KB/s
    CHECK_EQ(r.takeAt(25000, t0).count(), 0);     // the bucket starts full (rate/4)
    auto wait = r.takeAt(100000, t0).count();     // now 100 KB in debt -> about 1 s
    CHECK(wait >= 900 && wait <= 1100);
    auto later = t0 + chrono::seconds(2);
    CHECK_EQ(r.takeAt(1000, later).count(), 0);   // paid back over time
    r.setLimit(0);
    CHECK_EQ(r.takeAt(1 << 30, later).count(), 0);
}

static void testSchedule() {
    ScheduleConfig c;
    c.enabled = true;
    c.startMinute = 23 * 60;  // 23:00
    c.stopEnabled = true;
    c.stopMinute = 6 * 60;    // 06:00 next day
    ScheduleState st;
    const long long monday = 4;  // 1970-01-05 was a Monday
    CHECK_EQ(weekdayOf(monday), 0);
    CHECK(evaluateSchedule(c, monday, 22 * 60, st, false) == ScheduleAction::None);
    CHECK(evaluateSchedule(c, monday, 23 * 60, st, false) == ScheduleAction::StartQueue);
    CHECK(evaluateSchedule(c, monday, 23 * 60 + 5, st, true) == ScheduleAction::None);  // once
    CHECK(evaluateSchedule(c, monday + 1, 3 * 60, st, true) == ScheduleAction::None);
    CHECK(evaluateSchedule(c, monday + 1, 6 * 60, st, true) == ScheduleAction::StopQueue);
    CHECK(evaluateSchedule(c, monday + 1, 6 * 60 + 1, st, false) == ScheduleAction::None);

    // Opened at 01:00, inside last night's window: starts.
    ScheduleState st2;
    CHECK(evaluateSchedule(c, monday + 1, 60, st2, false) == ScheduleAction::StartQueue);

    // Only Saturdays.
    c.daysMask = 1 << 5;
    ScheduleState st3;
    CHECK(evaluateSchedule(c, monday, 23 * 60, st3, false) == ScheduleAction::None);
    CHECK(evaluateSchedule(c, monday + 5, 23 * 60, st3, false) == ScheduleAction::StartQueue);
    CHECK_EQ(minutesUntilNextStart(c, monday + 5, 22 * 60), 60LL);
    CHECK_EQ(minuteText(5 * 60 + 7), string("05:07"));

    c.enabled = false;
    ScheduleState st4;
    CHECK(evaluateSchedule(c, monday, 23 * 60, st4, false) == ScheduleAction::None);
}

static void testSegments() {
    CHECK_EQ(segmentCountFor(0, 8), 1);
    CHECK_EQ(segmentCountFor(500, 8), 1);                // tiny file: one part
    CHECK_EQ(segmentCountFor(3ull << 20, 8), 3);         // 3 MiB: 3 parts of 1 MiB
    CHECK_EQ(segmentCountFor(1ull << 30, 8), 8);
    CHECK_EQ(segmentCountFor(1ull << 30, 99), 16);       // capped
    auto segs = planSegments(10, 3);
    CHECK_EQ(segs.size(), size_t(3));
    CHECK(segmentsCoverExactly(segs, 10));
    CHECK_EQ(segs[0].start, 0ull);
    CHECK_EQ(segs.back().end, 10ull);

    // Dynamic split takes half of what is left of the biggest range.
    vector<Segment> s = planSegments(8ull << 20, 2);   // 2 x 4 MiB
    s[0].done = s[0].length();                          // first one finished
    vector<uint64_t> busy = {s[0].end, s[1].start};
    uint64_t at = 0;
    int victim = chooseSplit(s, busy, kMinSegmentBytes, at);
    CHECK_EQ(victim, 1);
    CHECK_EQ(at, (4ull << 20) + (2ull << 20));
    busy[1] = s[1].end - 100;                           // almost all in flight
    CHECK_EQ(chooseSplit(s, busy, kMinSegmentBytes, at), -1);

    Journal j;
    j.total = 10;
    j.validator = "etag:\"abc\"";
    j.segments = segs;
    j.segments[1].done = 2;
    Journal back;
    CHECK(parseJournal(formatJournal(j), back));
    CHECK_EQ(back.total, 10ull);
    CHECK_EQ(back.validator, j.validator);
    CHECK_EQ(back.segments.size(), size_t(3));
    CHECK_EQ(back.segments[1].done, 2ull);
    CHECK(!parseJournal("PSFD-JOURNAL 2\ntotal 10\nsegments 1\n0 5 0\n", back));  // gap
    CHECK(!parseJournal("garbage", back));

    const string path = "test_engine.meta";
    CHECK(writeJournalFile(path, j));
    Journal fromFile;
    CHECK(readJournalFile(path, fromFile) && fromFile.segments.size() == 3);
    { ofstream(path) << "5000 4\n"; }  // the older format: "total parts"
    int oldParts = 0;
    CHECK(!readJournalFile(path, fromFile, &oldParts));
    CHECK_EQ(oldParts, 4);
    remove(path.c_str());
}

static void testNames() {
    CHECK_EQ(safeFileName("a:b*c.txt", "x"), string("a_b_c.txt"));
    CHECK_EQ(safeFileName("CON", "x"), string("_CON"));
    CHECK_EQ(safeFileName("com1.txt", "x"), string("_com1.txt"));
    CHECK_EQ(safeFileName("...", "fallback.bin"), string("fallback.bin"));
    CHECK_EQ(safeFileName("  name. ", "x"), string("name"));
    CHECK_EQ(safeFileName("../../etc/passwd", "x"), string("_.._etc_passwd"));
    string longName(400, 'a');
    string cut = safeFileName(longName + ".mp4", "x");
    CHECK(cut.size() <= 180 && cut.substr(cut.size() - 4) == ".mp4");
    CHECK_EQ(percentDecode("my%20file.txt"), string("my file.txt"));
    CHECK_EQ(percentDecode("bad%FF"), string("bad%FF"));
    CHECK_EQ(contentDispositionName("attachment; filename=\"report 2024.pdf\""), string("report 2024.pdf"));
    CHECK_EQ(contentDispositionName("attachment; filename=a.txt; filename*=UTF-8''r%C3%A9sum%C3%A9.pdf"),
             string("r\xC3\xA9sum\xC3\xA9.pdf"));
    CHECK_EQ(contentDispositionName("attachment; filename=\"..\\\\..\\\\evil.exe\""), string("evil.exe"));
    CHECK_EQ(contentDispositionName("inline"), string());
    CHECK_EQ(makeFileName("https://x.com/dl/my%20notes.txt?x=1", 3), string("my notes.txt"));
    CHECK_EQ(makeFileName("https://x.com/", 7), string("download_7.html"));
}

static void testUrls() {
    const string base = "https://cdn.example.com/a/b/index.m3u8?token=1";
    CHECK_EQ(resolveUrl(base, "seg1.ts"), string("https://cdn.example.com/a/b/seg1.ts"));
    CHECK_EQ(resolveUrl(base, "../c/seg.ts"), string("https://cdn.example.com/a/c/seg.ts"));
    CHECK_EQ(resolveUrl(base, "/root.ts"), string("https://cdn.example.com/root.ts"));
    CHECK_EQ(resolveUrl(base, "//other.net/x.ts"), string("https://other.net/x.ts"));
    CHECK_EQ(resolveUrl(base, "http://abs.org/y"), string("http://abs.org/y"));
    CHECK_EQ(resolveUrl(base, "?q=2"), string("https://cdn.example.com/a/b/index.m3u8?q=2"));
    CHECK(isHttpUrl("HTTPS://x.org/") && isHttpUrl("http://x"));
    CHECK(!isHttpUrl("file:///etc/passwd") && !isHttpUrl("ftp://x") && !isHttpUrl("javascript:alert(1)"));
    CHECK_EQ(urlHost("https://user:pw@Example.com:8443/x"), string("example.com"));
    CHECK_EQ(urlHost("http://[::1]:8080/"), string("[::1]"));
    CHECK_EQ(urlFileName("https://x.org/a/b%20c.zip?dl=1"), string("b c.zip"));
}

static void testHls() {
    const string master =
        "#EXTM3U\n"
        "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aud\",NAME=\"English\",DEFAULT=YES,URI=\"audio/en.m3u8\"\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360,CODECS=\"avc1.4d401e,mp4a.40.2\",AUDIO=\"aud\"\n"
        "360/index.m3u8\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080,AUDIO=\"aud\"\n"
        "1080/index.m3u8\n";
    CHECK(isHlsPlaylist(master) && isHlsMaster(master));
    HlsMaster m;
    string err;
    CHECK(parseHlsMaster(master, "https://v.example/movie/master.m3u8", m, err));
    CHECK_EQ(m.variants.size(), size_t(2));
    CHECK_EQ(m.variants[0].height, 1080);  // best first
    CHECK_EQ(m.variants[0].url, string("https://v.example/movie/1080/index.m3u8"));
    CHECK_EQ(m.audio.size(), size_t(1));
    CHECK_EQ(m.audio[0].url, string("https://v.example/movie/audio/en.m3u8"));

    const string media =
        "#EXTM3U\n#EXT-X-TARGETDURATION:10\n#EXT-X-MEDIA-SEQUENCE:5\n"
        "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x00000000000000000000000000000009\n"
        "#EXTINF:9.009,\nseg0.ts\n"
        "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n"
        "#EXTINF:9.009,\nseg1.ts\n"
        "#EXT-X-KEY:METHOD=NONE\n"
        "#EXT-X-BYTERANGE:1000@0\n#EXTINF:3.0,\nall.ts\n"
        "#EXT-X-BYTERANGE:500\n#EXTINF:3.0,\nall.ts\n"
        "#EXT-X-ENDLIST\n";
    HlsMedia hm;
    CHECK(parseHlsMedia(media, "https://v.example/movie/1080/index.m3u8", hm, err));
    CHECK(!hm.live);
    CHECK_EQ(hm.track.pieces.size(), size_t(4));
    CHECK_EQ(hm.track.pieces[0].sequence, 5ull);
    CHECK_EQ(hm.track.pieces[0].keyIndex, 0);
    CHECK(hm.track.keys[0].hasIv && hm.track.keys[0].iv[15] == 9);
    CHECK(hm.track.pieces[1].keyIndex >= 0 && !hm.track.keys[static_cast<size_t>(hm.track.pieces[1].keyIndex)].hasIv);
    CHECK_EQ(hm.track.pieces[2].keyIndex, -1);
    CHECK_EQ(hm.track.pieces[3].rangeStart, 1000LL);  // continues after the previous range
    CHECK_EQ(hm.track.pieces[3].rangeLength, 500LL);
    CHECK(hm.duration > 24.0 && hm.duration < 24.1);

    HlsMedia live;
    CHECK(!parseHlsMedia("#EXTM3U\n#EXTINF:4,\na.ts\n", "https://x/", live, err));
    CHECK_EQ(err, string(kLiveMessage));
    HlsMedia drm;
    CHECK(!parseHlsMedia("#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"skd://x\",KEYFORMAT=\"com.apple.streamingkeydelivery\"\n"
                         "#EXTINF:4,\na.ts\n#EXT-X-ENDLIST\n", "https://x/", drm, err));
    CHECK_EQ(err, string(kDrmMessage));
    HlsMedia fmp4;
    CHECK(parseHlsMedia("#EXTM3U\n#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:4,\na.m4s\n#EXTINF:4,\nb.m4s\n#EXT-X-ENDLIST\n",
                        "https://x/v/", fmp4, err));
    CHECK_EQ(fmp4.track.pieces.size(), size_t(3));
    CHECK(fmp4.track.pieces[0].isInit);
    CHECK_EQ(fmp4.track.extension, string("mp4"));
}

static void testDash() {
    CHECK_EQ(parseIsoDuration("PT1H2M3.5S"), 3723.5);
    CHECK_EQ(parseIsoDuration("PT10S"), 10.0);
    CHECK(parseIsoDuration("10S") < 0);
    CHECK_EQ(expandDashTemplate("v_$RepresentationID$_$Number%05d$.m4s", "720", 42, 0, 0), string("v_720_00042.m4s"));
    CHECK_EQ(expandDashTemplate("$Time$-$Bandwidth$-$$", "x", 0, 9000, 128000), string("9000-128000-$"));

    const string mpd = R"(<?xml version="1.0"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT20S">
  <BaseURL>media/</BaseURL>
  <Period>
    <AdaptationSet contentType="video" mimeType="video/mp4">
      <SegmentTemplate timescale="1000" duration="4000" startNumber="1"
                       initialization="$RepresentationID$/init.mp4" media="$RepresentationID$/$Number$.m4s"/>
      <Representation id="720" bandwidth="2000000" width="1280" height="720"/>
      <Representation id="1080" bandwidth="4000000" width="1920" height="1080"/>
    </AdaptationSet>
    <AdaptationSet contentType="audio" mimeType="audio/mp4">
      <Representation id="a1" bandwidth="128000">
        <SegmentTemplate timescale="48000" initialization="a/init.mp4" media="a/$Time$.m4s">
          <SegmentTimeline><S t="0" d="96000" r="4"/></SegmentTimeline>
        </SegmentTemplate>
      </Representation>
    </AdaptationSet>
    <AdaptationSet contentType="text" mimeType="text/vtt"><Representation id="sub" bandwidth="1"/></AdaptationSet>
  </Period>
</MPD>)";
    CHECK(isDashManifest(mpd));
    DashManifest m;
    string err;
    CHECK(parseDashManifest(mpd, "https://d.example/show/manifest.mpd", m, err));
    CHECK_EQ(m.representations.size(), size_t(3));  // subtitles skipped
    CHECK_EQ(m.duration, 20.0);
    const DashRepresentation* v1080 = nullptr;
    const DashRepresentation* audio = nullptr;
    for (const auto& r : m.representations) {
        if (r.id == "1080") v1080 = &r;
        if (r.isAudio) audio = &r;
    }
    CHECK(v1080 && audio);
    if (v1080) {
        CHECK_EQ(v1080->track.pieces.size(), size_t(6));  // init + 5 x 4 s
        CHECK_EQ(v1080->track.pieces[0].url, string("https://d.example/show/media/1080/init.mp4"));
        CHECK_EQ(v1080->track.pieces[5].url, string("https://d.example/show/media/1080/5.m4s"));
    }
    if (audio) {
        CHECK_EQ(audio->track.pieces.size(), size_t(6));  // init + 5 from the timeline
        CHECK_EQ(audio->track.pieces[2].url, string("https://d.example/show/media/a/96000.m4s"));
        CHECK_EQ(audio->track.extension, string("m4a"));
    }

    DashManifest live;
    CHECK(!parseDashManifest("<MPD type=\"dynamic\"><Period/></MPD>", "https://x/", live, err));
    CHECK_EQ(err, string(kLiveMessage));
    DashManifest drm;
    CHECK(!parseDashManifest("<MPD><Period duration=\"PT5S\"><AdaptationSet contentType=\"video\">"
                             "<ContentProtection schemeIdUri=\"urn:uuid:edef8ba9\"/>"
                             "<Representation id=\"1\" bandwidth=\"1\"/></AdaptationSet></Period></MPD>",
                             "https://x/", drm, err));
    CHECK_EQ(err, string(kDrmMessage));

    // SegmentList with byte ranges, and a single file.
    DashManifest list;
    CHECK(parseDashManifest("<MPD mediaPresentationDuration=\"PT4S\"><Period><AdaptationSet mimeType=\"video/mp4\">"
                            "<Representation id=\"r\" bandwidth=\"1000\" width=\"10\" height=\"10\"><BaseURL>v.mp4</BaseURL>"
                            "<SegmentList duration=\"2\"><Initialization sourceURL=\"v.mp4\" range=\"0-99\"/>"
                            "<SegmentURL mediaRange=\"100-199\"/><SegmentURL mediaRange=\"200-299\"/></SegmentList>"
                            "</Representation></AdaptationSet></Period></MPD>",
                            "https://x/y/m.mpd", list, err));
    CHECK(!list.representations.empty() && list.representations[0].track.pieces.size() == 3);
    if (!list.representations.empty()) CHECK_EQ(list.representations[0].track.pieces[2].rangeStart, 200LL);

    // Broken XML is reported, not crashed on.
    DashManifest broken;
    CHECK(!parseDashManifest("<MPD><Period>", "https://x/", broken, err));
}

static void testXml() {
    string err;
    auto n = parseXml("<?xml version='1.0'?><!-- c --><a x='1' y=\"&amp;&#65;&#x42;\"><b>t&lt;</b><![CDATA[<raw>]]></a>", &err);
    CHECK(n != nullptr);
    if (n) {
        CHECK_EQ(n->attr("y"), string("&AB"));
        CHECK(n->child("b") && n->child("b")->text == "t<");
    }
    CHECK(parseXml("<a><b></a>", &err) == nullptr);
    string deep;
    for (int i = 0; i < 200; ++i) deep += "<x>";
    CHECK(parseXml(deep, &err) == nullptr);  // too deep: refused, no stack overflow
}

int main() {
    testSha256();
    testAes();
    testRetry();
    testRateLimiter();
    testSchedule();
    testSegments();
    testNames();
    testUrls();
    testHls();
    testDash();
    testXml();
    printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
