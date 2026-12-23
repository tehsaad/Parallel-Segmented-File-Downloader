// End-to-end test in a real Chromium: the extension takes a browser download
// over and the app finishes it; videos a page loads are found.
//
//   node tests/e2e_browser.js build/PersonalDownloadManagerGUI
//
// The app registers the helper itself (as on a user's PC) in a temporary HOME,
// and Chromium's profile is that HOME's ~/.config/chromium, so the real
// registration is what Chromium reads. Needs Playwright with Chromium.
"use strict";
const { chromium } = require("playwright");
const { spawn, execFileSync } = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");
const net = require("net");

const GUI = path.resolve(process.argv[2] || "build/PersonalDownloadManagerGUI");
const HERE = __dirname;
const EXT = path.resolve(HERE, "../extension");
let failures = 0, checks = 0;
const check = (cond, what) => {
  checks++;
  console.log((cond ? "  ok   " : "  FAIL ") + what);
  if (!cond) failures++;
};
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function freePort() {
  return new Promise((resolve) => {
    const s = net.createServer();
    s.listen(0, "127.0.0.1", () => {
      const p = s.address().port;
      s.close(() => resolve(p));
    });
  });
}

async function waitFor(fn, ms, step = 200) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    const v = await fn();
    if (v) return v;
    await sleep(step);
  }
  return null;
}

(async () => {
  const work = fs.mkdtempSync(path.join(os.tmpdir(), "psfd-browser-"));
  const home = path.join(work, "home");
  const profile = path.join(home, ".config", "chromium");
  const dl = path.join(work, "downloads");
  const browserDl = path.join(work, "browser-downloads");
  const stat = path.join(work, "static");
  for (const d of [profile, dl, browserDl, stat]) fs.mkdirSync(d, { recursive: true });
  const conf = path.join(home, ".config", "Unknown Organization");
  fs.mkdirSync(conf, { recursive: true });
  fs.writeFileSync(path.join(conf, "Parallel Segmented File Downloader.conf"),
    `[General]\nfolder=${dl}\nconfirmBrowserDownloads=false\nbrowserIntegration=true\nmaxSimultaneous=3\n`);

  const env = Object.assign({}, process.env, {
    HOME: home,
    XDG_CONFIG_HOME: path.join(home, ".config"),
    XDG_DATA_HOME: path.join(home, ".local", "share"),
    QT_QPA_PLATFORM: "offscreen",
    PSFD_INSTANCE: "browser-" + process.pid,
    PSFD_APP: GUI,
    NO_PROXY: "127.0.0.1,localhost",
    no_proxy: "127.0.0.1,localhost",
  });
  for (const k of ["http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "all_proxy"]) delete env[k];

  const port = await freePort();
  const base = `http://127.0.0.1:${port}`;
  const server = spawn("python3", [path.join(HERE, "server.py"), String(port), stat], { stdio: "ignore" });
  await waitFor(async () => {
    try {
      return (await fetch(base + "/file/1")).ok;
    } catch (e) {
      return false;
    }
  }, 10000, 100);

  // A page that loads a video playlist, and a page with links.
  fs.writeFileSync(path.join(stat, "video.html"),
    `<!doctype html><title>Holiday Film - YouTube</title><video width="640" height="360" controls></video>
     <script>fetch("/static/clip/master.m3u8").then(r => r.text());</script>`);
  fs.mkdirSync(path.join(stat, "clip"));
  fs.writeFileSync(path.join(stat, "clip", "master.m3u8"), "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1\nmedia.m3u8\n");
  fs.writeFileSync(path.join(stat, "links.html"),
    `<!doctype html><title>Links</title><a href="/file/1000">one</a> <a href="/file/2000">two</a>
     <a href="#top">anchor</a> <a href="mailto:a@b.c">mail</a> <img src="/file/3000" alt="pic">`);

  let app, context;
  try {
    // 1. The app registers the helper for the browsers it finds.
    app = spawn(GUI, ["--background"], { env, cwd: work, stdio: "ignore" });
    const manifest = path.join(profile, "NativeMessagingHosts", "io.github.tehsaad.psfd.json");
    check(await waitFor(() => fs.existsSync(manifest), 15000), "the app registered its helper for Chromium");
    const m = JSON.parse(fs.readFileSync(manifest, "utf8"));
    check(m.allowed_origins.includes("chrome-extension://pncpobacpklniacenehpambdkahlcikp/") && fs.existsSync(m.path),
          "manifest names the extension and a helper that exists");

    // 2. Chromium with the extension.
    context = await chromium.launchPersistentContext(profile, {
      channel: "chromium",
      headless: true,
      env,
      acceptDownloads: true,
      downloadsPath: browserDl,
      args: [`--disable-extensions-except=${EXT}`, `--load-extension=${EXT}`],
    });
    let [worker] = context.serviceWorkers();
    if (!worker) worker = await context.waitForEvent("serviceworker", { timeout: 15000 });
    const extId = new URL(worker.url()).host;
    check(extId === "pncpobacpklniacenehpambdkahlcikp", "extension id comes from its key: " + extId);

    const ping = await worker.evaluate(() => new Promise((r) =>
      chrome.runtime.sendNativeMessage("io.github.tehsaad.psfd", { type: "ping" }, (x) =>
        r(x || { error: chrome.runtime.lastError && chrome.runtime.lastError.message }))));
    check(ping && ping.ok === true && ping.running === true, "the browser reaches the helper and the app: " + JSON.stringify(ping));

    // 3. A normal browser download is taken over.
    const page = await context.newPage();
    const size = 6000000;
    await page.goto(base + "/static/links.html");
    await page.evaluate((u) => {
      const a = document.createElement("a");
      a.href = u;
      document.body.appendChild(a);
      a.click();
    }, base + `/slow/${size}`);
    // (Under Playwright, Chromium names every download with a random id instead of
    // "taken.bin"; a normal Chrome passes the real name. So look for the content.)
    const takenName = await waitFor(() => fs.readdirSync(dl).find((f) => !f.includes(".part") &&
                                          fs.statSync(path.join(dl, f)).size === size), 40000);
    check(!!takenName, "the app downloaded the file the browser was asked for: " + fs.readdirSync(dl).join(", "));
    const want = Buffer.alloc(size);
    for (let i = 0; i < size; i++) want[i] = ((i % (251 * 64)) * 31) % 251;
    check(takenName && fs.readFileSync(path.join(dl, takenName)).equals(want), "its bytes are exactly right");
    const left = await worker.evaluate(() => chrome.downloads.search({}));
    check(left.length === 0, "the browser's own copy was cancelled and removed from its list (" + left.length + ")");
    check(fs.readdirSync(browserDl).length === 0, "nothing was saved by the browser");

    // 4. A web page link stays in the browser (here: the download is resumed).
    await page.evaluate((u) => {
      const a = document.createElement("a");
      a.href = u;
      a.download = "page.html";
      document.body.appendChild(a);
      a.click();
    }, base + "/page");
    const kept = await waitFor(async () => {
      const items = await worker.evaluate(() => chrome.downloads.search({}));
      return items.find((i) => i.state === "complete" && i.url.endsWith("/page"));
    }, 15000);
    check(!!kept, "a web page is left to the browser, which finishes it");
    check(!fs.existsSync(path.join(dl, "page.html")), "the app did not take the web page");

    // 5. Videos the page loads are found and counted on the button.
    await page.goto(base + "/static/video.html");
    const tabId = await worker.evaluate(async () => (await chrome.tabs.query({ active: true }))[0].id);
    const media = await waitFor(async () => {
      const got = await worker.evaluate((id) => chrome.storage.session.get("media:" + id), tabId);
      const list = got["media:" + tabId] || [];
      return list.length ? list : null;
    }, 10000);
    check(media && media[0].kind === "hls" && media[0].url.endsWith("/clip/master.m3u8"), "the HLS playlist was found");
    const badge = await worker.evaluate((id) => chrome.action.getBadgeText({ tabId: id }), tabId);
    check(badge === "1", "the button shows 1 video (" + badge + ")");

    // 6. The floating button appears over a big video.
    await page.hover("video");
    const shown = await waitFor(() => page.evaluate(() =>
      [...document.documentElement.children].some((e) => e.tagName === "DIV" && e.shadowRoot === null &&
                                                         e.style.display === "block" && e.style.zIndex === "2147483647")), 5000);
    check(!!shown, "the \"Download video\" button appears over the video");

    // 7. "Download all links": the page's links, cleaned.
    await page.goto(base + "/static/links.html");
    const tab2 = await worker.evaluate(async () => (await chrome.tabs.query({ active: true }))[0]);
    const links = await worker.evaluate(async (t) =>
      PSFD.cleanLinks(await chrome.tabs.sendMessage(t.id, { type: "collectLinks" }), t.url, 500), tab2);
    check(links.length === 3 && links.every((l) => l.url.startsWith(base + "/file/")),
          "page links collected: " + links.map((l) => l.url.replace(base, "")).join(" "));

    // 8. The popup shows the app's downloads.
    const popup = await context.newPage();
    await popup.goto(`chrome-extension://${extId}/popup.html`);
    const row = await waitFor(async () => {
      const names = await popup.evaluate(() => [...document.querySelectorAll("#downloads .name")].map((e) => e.textContent));
      return names.length ? names : null;
    }, 8000);
    check(row && row.includes(takenName), "popup lists the download: " + JSON.stringify(row));
    const state = await popup.textContent("#state");
    check(/App running/.test(state), "popup says the app is running: " + state);
  } catch (e) {
    console.log("  FAIL " + (e && e.stack || e));
    failures++;
  } finally {
    if (context) await context.close().catch(() => {});
    try {
      execFileSync(GUI, ["--quit"], { env, timeout: 15000 });
    } catch (e) {
      /* already gone */
    }
    if (app) setTimeout(() => app.kill("SIGKILL"), 3000).unref();
    server.kill();
    await sleep(500);
    fs.rmSync(work, { recursive: true, force: true });
  }
  console.log(`\n${checks} checks, ${failures} failed`);
  process.exit(failures ? 1 : 0);
})();
