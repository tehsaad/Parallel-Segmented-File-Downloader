// Tests for the extension's pure logic (extension/detector.js). Run: node tests/test_extension.js
"use strict";
const assert = require("node:assert/strict");
const P = require("../extension/detector.js");

let n = 0;
function t(name, fn) {
  fn();
  n++;
  console.log("  ok   " + name);
}
const H = (o) => Object.entries(o).map(([name, value]) => ({ name, value }));

t("stream kind from the link", () => {
  assert.equal(P.streamKindFromUrl("https://a.b/v/master.m3u8?token=1"), "hls");
  assert.equal(P.streamKindFromUrl("https://a.b/x/manifest.MPD"), "dash");
  assert.equal(P.streamKindFromUrl("https://a.b/movie.mp4"), "");
  assert.equal(P.streamKindFromUrl("not a link"), "");
});

t("playlists are found by type or by name", () => {
  assert.deepEqual(P.classifyResponse("https://c.d/p", H({ "Content-Type": "application/vnd.apple.mpegurl" }), "xmlhttprequest"),
                   { kind: "hls", url: "https://c.d/p", bytes: 0 });
  assert.equal(P.classifyResponse("https://c.d/a.mpd", H({ "content-type": "text/plain" }), "xmlhttprequest").kind, "dash");
  assert.equal(P.classifyResponse("https://c.d/m", H({ "Content-Type": "application/dash+xml; charset=utf-8" }), "other").kind, "dash");
});

t("stream pieces and small media are not offered", () => {
  assert.equal(P.classifyResponse("https://c.d/seg001.ts", H({ "content-type": "video/mp2t" }), "xmlhttprequest"), null);
  assert.equal(P.classifyResponse("https://c.d/chunk-1.m4s", H({ "content-type": "video/iso.segment" }), "xmlhttprequest"), null);
  assert.equal(P.classifyResponse("https://c.d/click.mp3", H({ "content-type": "audio/mpeg", "content-length": "3000" }), "media"), null);
  assert.equal(P.classifyResponse("https://c.d/page", H({ "content-type": "text/html" }), "main_frame"), null);
  assert.equal(P.classifyResponse("blob:https://c.d/1", H({ "content-type": "video/mp4" }), "media"), null);
});

t("a video file uses the full size from Content-Range", () => {
  const r = P.classifyResponse("https://c.d/movie.mp4",
    H({ "content-type": "video/mp4", "content-length": "65536", "content-range": "bytes 0-65535/734003200" }), "media");
  assert.deepEqual(r, { kind: "file", url: "https://c.d/movie.mp4", bytes: 734003200 });
});

t("media list: newest first, no repeats, capped", () => {
  let list = [];
  for (let i = 0; i < 30; i++) list = P.addMedia(list, { url: "u" + (i % 27), kind: "hls" }, 25);
  assert.equal(list.length, 25);
  assert.equal(list[0].url, "u2");
  assert.equal(new Set(list.map((x) => x.url)).size, 25);
});

const S = { enabled: true, minSizeKB: 0, skipTypes: "", incognito: false };
const item = (o) => Object.assign({ state: "in_progress", url: "https://x.y/f.zip", filename: "", totalBytes: 0 }, o);

t("which browser downloads are taken over", () => {
  assert.equal(P.shouldTakeOver(item({}), S), true);
  assert.equal(P.shouldTakeOver(item({}), Object.assign({}, S, { enabled: false })), false);
  assert.equal(P.shouldTakeOver(item({ url: "blob:https://x.y/1" }), S), false);
  assert.equal(P.shouldTakeOver(item({ url: "data:text/plain,hi" }), S), false);
  assert.equal(P.shouldTakeOver(item({ state: "complete" }), S), false);
  assert.equal(P.shouldTakeOver(item({ byExtensionId: "abc" }), S), false);
  assert.equal(P.shouldTakeOver(item({ incognito: true }), S), false);
  assert.equal(P.shouldTakeOver(item({ incognito: true }), Object.assign({}, S, { incognito: true })), true);
  assert.equal(P.shouldTakeOver(item({ url: "blob:x", finalUrl: "https://x.y/real.iso" }), S), true);
});

t("size and type rules", () => {
  const s = Object.assign({}, S, { minSizeKB: 500, skipTypes: ".pdf, JPG;png" });
  assert.equal(P.shouldTakeOver(item({ totalBytes: 100 * 1024 }), s), false);
  assert.equal(P.shouldTakeOver(item({ totalBytes: 900 * 1024 }), s), true);
  assert.equal(P.shouldTakeOver(item({ totalBytes: 0 }), s), true); // size unknown: the app checks
  assert.equal(P.shouldTakeOver(item({ url: "https://x.y/a/report.PDF" }), s), false);
  assert.equal(P.shouldTakeOver(item({ filename: "C:\\Users\\me\\Downloads\\photo.jpg" }), s), false);
  assert.equal(P.shouldTakeOver(item({ filename: "/home/me/Downloads/movie.mkv" }), s), true);
});

t("names and labels", () => {
  assert.equal(P.baseName("C:\\a\\b\\movie.mp4"), "movie.mp4");
  assert.equal(P.baseName("/a/b/c.iso"), "c.iso");
  assert.equal(P.baseName(""), "");
  assert.equal(P.nameFromTitle('My "Trip": Day 1/2 - YouTube'), "My Trip Day 1 2");
  assert.equal(P.nameFromTitle("a".repeat(300)).length, 120);
  assert.equal(P.label("https://cdn.ex.com/v/My%20Clip/master.m3u8?t=1"), "cdn.ex.com · master.m3u8");
});

t("cookies keep only what the app needs", () => {
  const c = P.cookiesForApp([{ name: "sid", value: "1", domain: ".ex.com", hostOnly: false, path: "/", secure: true,
                               httpOnly: true, expirationDate: 123, sameSite: "lax", storeId: "0", session: false }]);
  assert.deepEqual(Object.keys(c[0]).sort(), ["domain", "expirationDate", "hostOnly", "httpOnly", "name", "path", "secure", "value"]);
  assert.deepEqual(P.cookiesForApp(undefined), []);
});

t("page links: http only, no repeats, no anchors, capped", () => {
  const links = P.cleanLinks([
    { url: "https://p.q/page#top", name: "self" },
    { url: "https://p.q/a.zip", name: "  A \n zip " },
    { url: "https://p.q/a.zip#x", name: "again" },
    { url: "javascript:void(0)", name: "js" },
    { url: "mailto:a@b.c", name: "mail" },
    { url: "http://p.q/b.iso" },
  ], "https://p.q/page", 500);
  assert.deepEqual(links, [{ url: "https://p.q/a.zip", name: "A zip" }, { url: "http://p.q/b.iso", name: "" }]);
  const many = Array.from({ length: 900 }, (_, i) => ({ url: "https://p.q/" + i }));
  assert.equal(P.cleanLinks(many, "https://p.q/", 500).length, 500);
});

console.log("\n" + n + " groups passed");
