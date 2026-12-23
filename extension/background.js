// background.js  -  the extension's worker: takes over downloads, the right-click
// menu, finds videos the page loads, and talks to the app through its helper
// (native messaging host "io.github.tehsaad.fetchly").
/* global Fetchly, importScripts */
"use strict";

if (typeof Fetchly === "undefined" && typeof importScripts === "function") importScripts("detector.js");

const HOST = "io.github.tehsaad.fetchly";
const DEFAULTS = { enabled: true, minSizeKB: 0, skipTypes: "", incognito: false, findVideos: true };
const bypass = new Set(); // links the user chose to download in the browser

// ---------------------------------------------------------------------------
// Talking to the app
// ---------------------------------------------------------------------------

function send(message) {
  return new Promise((resolve) => {
    try {
      chrome.runtime.sendNativeMessage(HOST, message, (reply) => {
        const err = chrome.runtime.lastError;
        if (err || !reply) resolve({ ok: false, error: err ? err.message : "no answer", noHost: !!err });
        else resolve(reply);
      });
    } catch (e) {
      resolve({ ok: false, error: String(e), noHost: true });
    }
  });
}

// Kept in memory so a new download can be paused at once, without waiting for storage.
let cached = null;
async function settings() {
  if (!cached) cached = Object.assign({}, DEFAULTS, await chrome.storage.local.get(DEFAULTS));
  return cached;
}
chrome.storage.onChanged.addListener((changes, area) => {
  if (area !== "local" || !cached) return;
  for (const k of Object.keys(changes)) if (k in DEFAULTS) cached[k] = changes[k].newValue;
});
settings();

async function cookiesFor(url, storeId) {
  try {
    const query = { url: url };
    if (storeId) query.storeId = storeId;
    return Fetchly.cookiesForApp(await chrome.cookies.getAll(query));
  } catch (e) {
    return [];
  }
}

async function addToApp(link) {
  const message = {
    type: "add",
    url: link.url,
    fileName: link.fileName || "",
    referrer: link.referrer || "",
    userAgent: navigator.userAgent,
    cookies: await cookiesFor(link.url, link.storeId),
    kind: link.kind || "",
    quality: link.quality || "",
  };
  const reply = await send(message);
  await chrome.storage.session.set({ lastError: reply.ok ? "" : reply.error || "the app did not answer" });
  flashBadge(reply.ok ? "✓" : "!", reply.ok ? "#55733f" : "#a6472f");
  return reply;
}

// A short ✓ or ! on the button (on the active tab: a tab's own count would hide it).
async function flashBadge(text, color) {
  try {
    const [tab] = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
    const where = tab ? { tabId: tab.id } : {};
    chrome.action.setBadgeBackgroundColor(Object.assign({ color: color }, where));
    chrome.action.setBadgeText(Object.assign({ text: text }, where));
    setTimeout(() => refreshBadge(tab ? tab.id : undefined), 2500);
  } catch (e) {
    /* no window */
  }
}

// ---------------------------------------------------------------------------
// Browser downloads: hand them to the app
// ---------------------------------------------------------------------------

chrome.downloads.onCreated.addListener(async (item) => {
  const url = item.finalUrl || item.url;
  if (bypass.has(url)) {
    bypass.delete(url);
    return;
  }
  // Pause first, before anything that waits: a fast download could finish meanwhile.
  // The rules (size, types) are checked after; a download they keep is resumed.
  const quick = cached || DEFAULTS;
  if (!Fetchly.shouldTakeOver(item, Object.assign({}, quick, { minSizeKB: 0, skipTypes: "" }))) return;
  const paused = chrome.downloads.pause(item.id).then(() => true, () => false);
  const resume = () => chrome.downloads.resume(item.id).catch(() => {});
  const s = await settings();
  if (!(await paused)) return; // already finished or gone: leave it to the browser
  if (!Fetchly.shouldTakeOver(item, s)) return resume();

  // Ask the helper what the link is (with the page's cookies). A link that only
  // works once (a form post) or turns out to be a page stays in the browser.
  const cookies = await cookiesFor(url);
  const info = await send({ type: "inspect", url: url, referrer: item.referrer || "", cookies: cookies,
                            userAgent: navigator.userAgent });
  if (!info.ok || info.webPage) {
    if (info.noHost) await chrome.storage.session.set({ lastError: "The app's helper is not installed: " + info.error });
    return resume();
  }
  if (s.minSizeKB > 0 && info.bytes > 0 && info.bytes < s.minSizeKB * 1024) return resume();

  // The name the browser chose (its "download" attribute, the server's name...)
  // is known only a moment after the download starts.
  let [now] = await chrome.downloads.search({ id: item.id });
  for (let i = 0; i < 10 && now && !now.filename && now.state === "in_progress"; i++) {
    await new Promise((r) => setTimeout(r, 150));
    [now] = await chrome.downloads.search({ id: item.id });
  }
  if (!now || now.state === "complete") return; // the browser already got it all

  const reply = await addToApp({
    url: url,
    fileName: Fetchly.baseName(now.filename) || Fetchly.baseName(item.filename) || info.fileName || "",
    referrer: item.referrer || "",
    kind: info.kind === "file" ? "file" : info.kind,
  });
  if (!reply.ok) return resume();
  try {
    await chrome.downloads.cancel(item.id);
    await chrome.downloads.erase({ id: item.id });
  } catch (e) {
    /* the browser may have removed it already */
  }
});

// ---------------------------------------------------------------------------
// Right-click menu
// ---------------------------------------------------------------------------

function buildMenus() {
  chrome.contextMenus.removeAll(() => {
    chrome.contextMenus.create({ id: "fetchly-link", title: "Download link with Fetchly", contexts: ["link"] });
    chrome.contextMenus.create({ id: "fetchly-media", title: "Download this with Fetchly",
                                 contexts: ["image", "video", "audio"] });
    chrome.contextMenus.create({ id: "fetchly-all", title: "Download all links on this page…", contexts: ["page"] });
    chrome.contextMenus.create({ id: "fetchly-browser", title: "Download link in the browser instead", contexts: ["link"] });
  });
}
chrome.runtime.onInstalled.addListener(buildMenus);
chrome.runtime.onStartup.addListener(buildMenus);

chrome.contextMenus.onClicked.addListener(async (info, tab) => {
  const referrer = info.pageUrl || (tab && tab.url) || "";
  const storeId = tab && tab.cookieStoreId;
  if (info.menuItemId === "fetchly-link" && info.linkUrl) {
    await addToApp({ url: info.linkUrl, referrer: referrer, storeId: storeId,
                     kind: Fetchly.streamKindFromUrl(info.linkUrl) });
  } else if (info.menuItemId === "fetchly-media" && info.srcUrl) {
    if (!Fetchly.isHttp(info.srcUrl)) {
      if (!tab) return;
      // A video drawn from pieces (blob:) has no link of its own: offer what the page loaded.
      const media = await mediaForTab(tab.id);
      if (media.length) await addToApp(Object.assign({ referrer: referrer, storeId: storeId,
                                                       fileName: Fetchly.nameFromTitle(tab.title) }, media[0]));
      else flashBadge("?", "#8f6417");
      return;
    }
    await addToApp({ url: info.srcUrl, referrer: referrer, storeId: storeId,
                     kind: Fetchly.streamKindFromUrl(info.srcUrl) });
  } else if (info.menuItemId === "fetchly-browser" && info.linkUrl) {
    bypass.add(info.linkUrl);
    chrome.downloads.download({ url: info.linkUrl }).catch(() => bypass.delete(info.linkUrl));
  } else if (info.menuItemId === "fetchly-all" && tab) {
    let links = [];
    try {
      links = await chrome.tabs.sendMessage(tab.id, { type: "collectLinks" });
    } catch (e) {
      flashBadge("!", "#a6472f");
      return;
    }
    links = Fetchly.cleanLinks(links, tab.url, 500);
    if (!links.length) return flashBadge("0", "#8f6417");
    const reply = await send({ type: "addMany", links: links, referrer: tab.url, userAgent: navigator.userAgent,
                               cookies: await cookiesFor(tab.url, storeId) });
    flashBadge(reply.ok ? "✓" : "!", reply.ok ? "#55733f" : "#a6472f");
  }
});

// ---------------------------------------------------------------------------
// Videos the page loads (HLS / DASH playlists, video files)
// ---------------------------------------------------------------------------

async function mediaForTab(tabId) {
  const key = "media:" + tabId;
  const got = await chrome.storage.session.get(key);
  return got[key] || [];
}

async function setMediaForTab(tabId, list) {
  await chrome.storage.session.set({ ["media:" + tabId]: list });
  refreshBadge(tabId);
}

async function refreshBadge(tabId) {
  try {
    if (tabId === undefined) {
      const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
      if (!tab) return;
      tabId = tab.id;
    }
    const list = await mediaForTab(tabId);
    chrome.action.setBadgeBackgroundColor({ tabId: tabId, color: "#c15f3c" });
    chrome.action.setBadgeText({ tabId: tabId, text: list.length ? String(list.length) : "" });
  } catch (e) {
    /* the tab closed */
  }
}

chrome.webRequest.onHeadersReceived.addListener(
  (details) => {
    if (details.tabId < 0 || details.statusCode >= 400) return;
    const found = Fetchly.classifyResponse(details.url, details.responseHeaders, details.type);
    if (!found) return;
    settings().then(async (s) => {
      if (!s.findVideos) return;
      const list = await mediaForTab(details.tabId);
      found.time = Date.now();
      await setMediaForTab(details.tabId, Fetchly.addMedia(list, found, 25));
    });
  },
  { urls: ["http://*/*", "https://*/*"], types: ["xmlhttprequest", "media", "other", "object"] },
  ["responseHeaders"]
);

chrome.tabs.onRemoved.addListener((tabId) => chrome.storage.session.remove("media:" + tabId));
chrome.tabs.onUpdated.addListener((tabId, change) => {
  if (change.status === "loading" && change.url) setMediaForTab(tabId, []);
});
chrome.tabs.onActivated.addListener((info) => refreshBadge(info.tabId));

// ---------------------------------------------------------------------------
// Messages from the popup and the page's floating button
// ---------------------------------------------------------------------------

chrome.runtime.onMessage.addListener((msg, sender, reply) => {
  (async () => {
    const tabId = msg.tabId !== undefined ? msg.tabId : sender.tab && sender.tab.id;
    const tab = sender.tab;
    switch (msg.type) {
      case "getMedia":
        return reply({ media: tabId !== undefined ? await mediaForTab(tabId) : [] });
      case "download": {
        const r = await addToApp({
          url: msg.url,
          kind: msg.kind || Fetchly.streamKindFromUrl(msg.url),
          fileName: msg.fileName || (tab ? Fetchly.nameFromTitle(tab.title) : ""),
          referrer: msg.referrer || (tab ? tab.url : ""),
          storeId: tab && tab.cookieStoreId,
        });
        return reply(r);
      }
      case "native":
        return reply(await send(msg.message));
      default:
        return reply({ ok: false, error: "unknown" });
    }
  })();
  return true; // the answer comes later
});
