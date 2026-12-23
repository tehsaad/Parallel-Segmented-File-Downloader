// content.js  -  runs in web pages: a small "Download video" button over videos
// (like IDM's), and the page's links for "Download all links on this page".
"use strict";

(function () {
  if (window.__fetchlyLoaded) return;
  window.__fetchlyLoaded = true;

  // ---- "Download all links": the page's links, pictures and media ----
  chrome.runtime.onMessage.addListener((msg, sender, reply) => {
    if (msg && msg.type === "collectLinks") {
      const links = [];
      document.querySelectorAll("a[href]").forEach((a) => links.push({ url: a.href, name: a.textContent || a.title || "" }));
      document.querySelectorAll("img[src], video[src], audio[src], source[src]").forEach((m) =>
        links.push({ url: m.currentSrc || m.src, name: m.alt || m.title || "" })
      );
      reply(links.slice(0, 5000));
    }
    return false;
  });

  // ---- the floating button over videos ----
  let host = null, button = null, panel = null, current = null, hideTimer = 0;

  function build() {
    host = document.createElement("div");
    host.style.cssText = "position:absolute;z-index:2147483647;top:0;left:0;display:none;";
    const root = host.attachShadow({ mode: "closed" });
    root.innerHTML = `
      <style>
        * { box-sizing: border-box; font: 13px/1.3 system-ui, -apple-system, "Segoe UI", sans-serif; }
        .btn { display: flex; align-items: center; gap: 6px; padding: 6px 11px; border-radius: 999px;
               background: #c15f3c; color: #fff; border: 0; cursor: pointer; font-weight: 600;
               box-shadow: 0 2px 8px rgba(0,0,0,.35); }
        .btn:hover { background: #ab5131; }
        .panel { margin-top: 6px; width: 340px; max-height: 300px; overflow: auto; border-radius: 10px;
                 background: #fbf7ef; color: #2b2622; border: 1px solid #e3dacb; box-shadow: 0 6px 20px rgba(0,0,0,.3);
                 display: none; padding: 6px; }
        .row { display: flex; gap: 8px; align-items: center; padding: 7px; border-radius: 7px; cursor: pointer; }
        .row:hover { background: #f4e1d6; }
        .tag { font-size: 10px; font-weight: 700; padding: 2px 6px; border-radius: 5px; background: #f4e1d6; color: #c15f3c; }
        .url { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; flex: 1; }
        .empty { padding: 8px; color: #6b6158; }
      </style>
      <button class="btn" part="btn">⬇ Download video</button>
      <div class="panel"></div>`;
    button = root.querySelector(".btn");
    panel = root.querySelector(".panel");
    button.addEventListener("click", (e) => {
      e.preventDefault();
      e.stopPropagation();
      openPanel();
    });
    host.addEventListener("mouseenter", () => clearTimeout(hideTimer));
    host.addEventListener("mouseleave", scheduleHide);
    document.documentElement.appendChild(host);
  }

  function place(video) {
    const r = video.getBoundingClientRect();
    host.style.left = window.scrollX + r.left + 10 + "px";
    host.style.top = window.scrollY + r.top + 10 + "px";
  }

  function scheduleHide() {
    clearTimeout(hideTimer);
    hideTimer = setTimeout(() => {
      if (host) host.style.display = "none";
      if (panel) panel.style.display = "none";
      current = null;
    }, 1200);
  }

  function choices(media) {
    const out = [];
    const src = current && (current.currentSrc || current.src);
    if (src && /^https?:/i.test(src)) out.push({ url: src, kind: "file" });
    for (const m of media) if (!out.some((o) => o.url === m.url)) out.push(m);
    // Playlists first: they hold every quality.
    out.sort((a, b) => (a.kind === "file") - (b.kind === "file"));
    return out;
  }

  function download(item) {
    chrome.runtime.sendMessage({ type: "download", url: item.url, kind: item.kind,
                                 fileName: document.title, referrer: location.href }, (r) => {
      button.textContent = r && r.ok ? "✓ Sent to the app" : "✗ " + ((r && r.error) || "the app did not answer");
      setTimeout(() => (button.textContent = "⬇ Download video"), 2500);
    });
    panel.style.display = "none";
  }

  function openPanel() {
    chrome.runtime.sendMessage({ type: "getMedia" }, (r) => {
      const list = choices((r && r.media) || []);
      if (list.length === 1) return download(list[0]);
      panel.textContent = "";
      if (!list.length) {
        const e = document.createElement("div");
        e.className = "empty";
        e.textContent = "No video link found yet. Start playing the video, then try again.";
        panel.appendChild(e);
      }
      for (const item of list) {
        const row = document.createElement("div");
        row.className = "row";
        const tag = document.createElement("span");
        tag.className = "tag";
        tag.textContent = item.kind === "file" ? "FILE" : item.kind.toUpperCase();
        const url = document.createElement("span");
        url.className = "url";
        url.textContent = item.url.replace(/^https?:\/\//, "");
        url.title = item.url;
        row.append(tag, url);
        row.addEventListener("click", (e) => {
          e.stopPropagation();
          download(item);
        });
        panel.appendChild(row);
      }
      panel.style.display = "block";
    });
  }

  document.addEventListener(
    "mouseover",
    (e) => {
      const v = e.target && e.target.closest ? e.target.closest("video") : null;
      if (!v) return;
      const r = v.getBoundingClientRect();
      if (r.width < 240 || r.height < 135) return; // icons and previews
      chrome.storage.local.get({ findVideos: true }, (s) => {
        if (!s.findVideos) return;
        if (!host) build();
        current = v;
        clearTimeout(hideTimer);
        place(v);
        host.style.display = "block";
      });
      v.addEventListener("mouseleave", scheduleHide, { once: true });
    },
    true
  );
})();
