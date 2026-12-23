// detector.js  -  the extension's pure logic (no browser calls), so it can be
// tested with Node: which responses are videos, which downloads to take over,
// file names from paths, labels for the lists.
/* global module */

(function (root) {
  "use strict";

  const STREAM_TYPES = {
    "application/vnd.apple.mpegurl": "hls",
    "application/x-mpegurl": "hls",
    "audio/mpegurl": "hls",
    "audio/x-mpegurl": "hls",
    "application/dash+xml": "dash",
  };

  function isHttp(url) {
    return typeof url === "string" && /^https?:\/\//i.test(url);
  }

  function pathOf(url) {
    try {
      return new URL(url).pathname;
    } catch (e) {
      return "";
    }
  }

  // "hls", "dash" or "" from the link alone.
  function streamKindFromUrl(url) {
    const p = pathOf(url).toLowerCase();
    if (p.endsWith(".m3u8")) return "hls";
    if (p.endsWith(".mpd")) return "dash";
    return "";
  }

  function headerValue(headers, name) {
    if (!Array.isArray(headers)) return "";
    const want = name.toLowerCase();
    for (const h of headers) {
      if (h && typeof h.name === "string" && h.name.toLowerCase() === want) return String(h.value || "");
    }
    return "";
  }

  // Looks at one finished web request. Returns {kind, url, bytes} for a video
  // playlist or a direct video/audio file worth offering, or null.
  //   kind: "hls" | "dash" | "file"
  function classifyResponse(url, responseHeaders, type) {
    if (!isHttp(url)) return null;
    const ctype = headerValue(responseHeaders, "content-type").split(";")[0].trim().toLowerCase();
    const length = parseInt(headerValue(responseHeaders, "content-length"), 10) || 0;
    let kind = STREAM_TYPES[ctype] || streamKindFromUrl(url);
    if (kind) {
      // A media playlist's pieces are not offered, only playlists.
      return { kind: kind, url: url, bytes: 0 };
    }
    const p = pathOf(url).toLowerCase();
    // Pieces of a stream are never offered on their own.
    if (/\.(ts|m4s|m4v|m4a|aac|vtt|webvtt|key)$/.test(p) && type !== "media") return null;
    if ((ctype.startsWith("video/") || ctype.startsWith("audio/")) && type === "media") {
      // A range request reports the piece size: use the total from Content-Range.
      const range = headerValue(responseHeaders, "content-range");
      const m = /\/(\d+)\s*$/.exec(range);
      const total = m ? parseInt(m[1], 10) : length;
      if (total && total < 512 * 1024) return null; // small sounds, previews
      return { kind: "file", url: url, bytes: total };
    }
    return null;
  }

  // Adds `item` to a tab's list: newest first, no repeats, at most `max`.
  function addMedia(list, item, max) {
    const out = (list || []).filter((x) => x.url !== item.url);
    out.unshift(item);
    return out.slice(0, max || 25);
  }

  // "movie.mp4" from "/a/b/movie.mp4" or "C:\\Users\\me\\Downloads\\movie.mp4".
  function baseName(path) {
    if (!path) return "";
    const parts = String(path).split(/[\\/]/);
    return parts[parts.length - 1] || "";
  }

  // A file name from a page title: no characters Windows refuses, not too long.
  function nameFromTitle(title) {
    let t = String(title || "").replace(/[\\/:*?"<>|\u0000-\u001f]+/g, " ").replace(/\s+/g, " ").trim();
    t = t.replace(/\s*[-|–—]\s*(YouTube|Vimeo|Twitch|Dailymotion)$/i, "");
    if (t.length > 120) t = t.slice(0, 120).trim();
    return t;
  }

  // Short text for a list: "cdn.example.com · master.m3u8".
  function label(url) {
    try {
      const u = new URL(url);
      const last = baseName(u.pathname) || u.pathname;
      return u.host + " · " + decodeURIComponent(last);
    } catch (e) {
      return url;
    }
  }

  // Should the extension take a browser download away from the browser?
  //   item: chrome.downloads.DownloadItem   settings: {enabled, minSizeKB, skipTypes}
  function shouldTakeOver(item, settings) {
    if (!settings || !settings.enabled) return false;
    if (!item || item.state !== "in_progress") return false;
    const url = item.finalUrl || item.url;
    if (!isHttp(url)) return false; // blob:, data:, file: stay in the browser
    if (item.byExtensionId) return false; // made by an extension (also our own fallback)
    if (item.incognito && !settings.incognito) return false;
    const size = item.totalBytes > 0 ? item.totalBytes : item.fileSize > 0 ? item.fileSize : 0;
    if (settings.minSizeKB > 0 && size > 0 && size < settings.minSizeKB * 1024) return false;
    const skip = String(settings.skipTypes || "")
      .toLowerCase()
      .split(/[\s,;]+/)
      .filter(Boolean)
      .map((x) => x.replace(/^\./, ""));
    if (skip.length) {
      const name = (baseName(item.filename) || baseName(pathOf(url))).toLowerCase();
      const dot = name.lastIndexOf(".");
      if (dot >= 0 && skip.includes(name.slice(dot + 1))) return false;
    }
    return true;
  }

  // The browser's cookie objects, cut down to what the app needs.
  function cookiesForApp(cookies) {
    return (cookies || []).map((c) => ({
      name: c.name,
      value: c.value,
      domain: c.domain,
      hostOnly: !!c.hostOnly,
      path: c.path || "/",
      secure: !!c.secure,
      httpOnly: !!c.httpOnly,
      expirationDate: c.expirationDate || 0,
    }));
  }

  // Links worth listing from a page: http(s), no repeats, no page anchors.
  function cleanLinks(links, pageUrl, max) {
    const seen = new Set();
    const out = [];
    let page = "";
    try {
      page = new URL(pageUrl).href.split("#")[0];
    } catch (e) {
      /* keep "" */
    }
    for (const l of links || []) {
      if (!l || !isHttp(l.url)) continue;
      const url = l.url.split("#")[0];
      if (url === page || seen.has(url)) continue;
      seen.add(url);
      out.push({ url: url, name: String(l.name || "").replace(/\s+/g, " ").trim().slice(0, 200) });
      if (out.length >= (max || 500)) break;
    }
    return out;
  }

  const api = {
    isHttp,
    streamKindFromUrl,
    classifyResponse,
    addMedia,
    baseName,
    nameFromTitle,
    label,
    shouldTakeOver,
    cookiesForApp,
    cleanLinks,
    headerValue,
  };
  root.Fetchly = api;
  if (typeof module !== "undefined" && module.exports) module.exports = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
