// popup.js  -  the window under the toolbar button: the app's downloads (live),
// videos found on this tab, and the options.
/* global Fetchly */
"use strict";

const $ = (id) => document.getElementById(id);
const DEFAULTS = { enabled: true, minSizeKB: 0, skipTypes: "", incognito: false, findVideos: true };
let tabId;

function native(message) {
  return new Promise((resolve) =>
    chrome.runtime.sendMessage({ type: "native", message: message }, (r) => resolve(r || { ok: false }))
  );
}

function bytes(n) {
  if (!n || n < 0) return "";
  const u = ["B", "KB", "MB", "GB", "TB"];
  let i = 0;
  while (n >= 1024 && i < u.length - 1) {
    n /= 1024;
    i++;
  }
  return (i === 0 ? n : n.toFixed(n < 10 ? 1 : 0)) + " " + u[i];
}

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

// ---- options ----
async function loadOptions() {
  const s = Object.assign({}, DEFAULTS, await chrome.storage.local.get(DEFAULTS));
  $("enabled").checked = s.enabled;
  $("findVideos").checked = s.findVideos;
  $("incognito").checked = s.incognito;
  $("minSizeKB").value = s.minSizeKB || 0;
  $("skipTypes").value = s.skipTypes || "";
  for (const id of ["enabled", "findVideos", "incognito"])
    $(id).addEventListener("change", () => chrome.storage.local.set({ [id]: $(id).checked }));
  $("minSizeKB").addEventListener("change", () =>
    chrome.storage.local.set({ minSizeKB: Math.max(0, parseInt($("minSizeKB").value, 10) || 0) })
  );
  $("skipTypes").addEventListener("change", () => chrome.storage.local.set({ skipTypes: $("skipTypes").value.trim() }));
}

// ---- videos on this tab ----
async function loadMedia() {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  if (!tab) return;
  tabId = tab.id;
  chrome.runtime.sendMessage({ type: "getMedia", tabId: tab.id }, (r) => {
    const media = (r && r.media) || [];
    $("mediaBox").hidden = media.length === 0;
    $("mediaCount").textContent = media.length || "";
    const ul = $("media");
    ul.textContent = "";
    for (const m of media) {
      const li = el("li", "item");
      const top = el("div", "top");
      top.append(el("span", "tag", m.kind === "file" ? "FILE" : m.kind.toUpperCase()));
      const name = el("span", "name", Fetchly.label(m.url));
      name.title = m.url;
      top.append(name);
      const go = el("button", "small", "Download");
      go.addEventListener("click", () => {
        go.disabled = true;
        chrome.runtime.sendMessage(
          { type: "download", url: m.url, kind: m.kind, tabId: tab.id, fileName: Fetchly.nameFromTitle(tab.title),
            referrer: tab.url },
          (res) => {
            go.textContent = res && res.ok ? "Sent ✓" : "Failed";
            if (!(res && res.ok)) showError((res && res.error) || "the app did not answer");
          }
        );
      });
      top.append(go);
      li.append(top);
      if (m.bytes) li.append(el("div", "meta", bytes(m.bytes)));
      ul.append(li);
    }
  });
}

// ---- downloads in the app ----
const STATUS_TEXT = { queued: "Waiting", downloading: "Downloading", paused: "Paused", completed: "Done", failed: "Failed" };

function renderDownloads(list) {
  const ul = $("downloads");
  ul.textContent = "";
  // Running first, then waiting, paused, failed, done; newest first in each.
  const order = { downloading: 0, queued: 1, paused: 2, failed: 3, completed: 4 };
  list = list.slice().sort((a, b) => (order[a.status] ?? 9) - (order[b.status] ?? 9) || b.id - a.id).slice(0, 12);
  $("noDownloads").hidden = list.length > 0;
  $("dlCount").textContent = list.filter((d) => d.status === "downloading").length || "";
  for (const d of list) {
    const li = el("li", "item " + d.status);
    const top = el("div", "top");
    const name = el("span", "name", d.name);
    name.title = d.name;
    top.append(name);
    const action = (label, act, title) => {
      const b = el("button", "small icon", label);
      b.title = title;
      b.addEventListener("click", async () => {
        b.disabled = true;
        await native({ type: "control", action: act, id: d.id });
        refresh();
      });
      top.append(b);
    };
    if (d.status === "downloading" || d.status === "queued") action("❚❚", "pause", "Pause");
    if (d.status === "paused" || d.status === "failed") action("▶", "resume", d.status === "failed" ? "Try again" : "Resume");
    if (d.status === "completed") {
      action("Open", "openFile", "Open the file");
      action("📁", "openFolder", "Show in folder");
    }
    li.append(top);
    const pct = d.total ? Math.min(100, Math.floor((d.bytes * 100) / d.total)) : d.status === "completed" ? 100 : 0;
    if (d.status !== "completed") {
      const bar = el("div", "bar");
      const fill = el("i");
      fill.style.width = pct + "%";
      bar.append(fill);
      li.append(bar);
    }
    const meta = el("div", "meta");
    meta.append(el("span", "", d.stage || STATUS_TEXT[d.status] || d.status));
    if (d.total) meta.append(el("span", "", (d.status === "completed" ? "" : bytes(d.bytes) + " of ") + bytes(d.total)));
    else if (d.bytes) meta.append(el("span", "", bytes(d.bytes)));
    if (d.status === "downloading" && d.speed > 0) meta.append(el("span", "", bytes(d.speed) + "/s"));
    if (d.status === "failed" && d.error) meta.append(el("span", "err", d.error));
    li.append(meta);
    li.addEventListener("dblclick", () => native({ type: "control", action: "details", id: d.id }));
    ul.append(li);
  }
}

function showError(text) {
  $("error").hidden = !text;
  $("error").textContent = text || "";
}

async function refresh() {
  const r = await native({ type: "status" });
  const state = $("state");
  if (!r.ok && r.noHost) {
    $("setup").hidden = false;
    $("setupError").textContent = r.error || "";
    state.textContent = "Not connected";
    state.className = "state off";
    for (const b of ["open", "pauseAll", "resumeAll"]) $(b).disabled = true;
    renderDownloads([]);
    return;
  }
  $("setup").hidden = true;
  for (const b of ["open", "pauseAll", "resumeAll"]) $(b).disabled = false;
  if (r.ok && r.running !== false) {
    state.textContent = "App running" + (r.version ? " · v" + r.version : "");
    state.className = "state on";
  } else {
    state.textContent = "App not running — it starts when you download";
    state.className = "state off";
  }
  renderDownloads((r && r.downloads) || []);
}

$("open").addEventListener("click", async () => {
  const r = await native({ type: "open" });
  if (!r.ok) showError(r.error || "could not start the app");
  else window.close();
});
$("pauseAll").addEventListener("click", async () => {
  await native({ type: "control", action: "pauseAll" });
  refresh();
});
$("resumeAll").addEventListener("click", async () => {
  await native({ type: "control", action: "resumeAll" });
  refresh();
});

(async () => {
  await loadOptions();
  const { lastError } = await chrome.storage.session.get({ lastError: "" });
  showError(lastError);
  chrome.storage.session.set({ lastError: "" });
  loadMedia();
  await refresh();
  setInterval(refresh, 1000);
})();
