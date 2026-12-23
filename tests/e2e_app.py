#!/usr/bin/env python3
"""End-to-end test of the desktop app, driven the way the browser extension does it.

    python3 tests/e2e_app.py build/fetchly build/fetchly-native-host

It starts tests/server.py, then talks to fetchly-native-host over stdin/stdout with
the browser's native-messaging framing. The host starts the app hidden (offscreen,
own HOME), and every download is checked byte for byte. No internet needed.
Covers: browser hand-off, cookies, web-page and name detection, several downloads
at once with a limit, pause/resume, a crash in the middle of a download (the app
is killed and must continue by itself), and HLS / DASH videos (needs ffmpeg).
"""

import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from server import content  # noqa: E402  same bytes the server sends

GUI = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "build/fetchly")
HOST = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else "build/fetchly-native-host")
failures = []
checks = 0


def check(cond, what):
    global checks
    checks += 1
    print(("  ok   " if cond else "  FAIL ") + what, flush=True)
    if not cond:
        failures.append(what)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


work = tempfile.mkdtemp(prefix="fetchly-e2e-")
home = os.path.join(work, "home")
static = os.path.join(work, "static")
dl = os.path.join(work, "downloads")
for d in (home, static, dl):
    os.makedirs(d)

# Settings for the app, before it first starts (QSettings, INI on Linux).
conf_dir = os.path.join(home, ".config", "Unknown Organization")
os.makedirs(conf_dir)
with open(os.path.join(conf_dir, "Fetchly.conf"), "w") as f:
    f.write("[General]\n")
    f.write("folder=%s\n" % dl)
    f.write("confirmBrowserDownloads=false\n")
    f.write("browserIntegration=true\n")
    f.write("maxSimultaneous=2\n")
    f.write("connections=4\n")
    f.write("closeToTray=true\n")
    f.write("resumeInterrupted=true\n")
    f.write("retryDelaySeconds=1\n")

env = dict(os.environ)
env.update({
    "HOME": home,
    "XDG_CONFIG_HOME": os.path.join(home, ".config"),
    "XDG_DATA_HOME": os.path.join(home, ".local", "share"),
    "QT_QPA_PLATFORM": "offscreen",
    "FETCHLY_INSTANCE": "e2e-%d" % os.getpid(),
    "FETCHLY_APP": GUI,
    "FETCHLY_HOST_ANY_ORIGIN": "1",
    "NO_PROXY": "127.0.0.1,localhost",
    "no_proxy": "127.0.0.1,localhost",
})
for k in ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "all_proxy"):
    env.pop(k, None)

port = free_port()
base = "http://127.0.0.1:%d" % port
server = subprocess.Popen([sys.executable, os.path.join(HERE, "server.py"), str(port), static],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
for _ in range(100):
    try:
        urllib.request.urlopen(base + "/file/1", timeout=1)
        break
    except Exception:
        time.sleep(0.1)


class Host:
    """fetchly-native-host, spoken to like Chrome does: 4-byte length + JSON."""

    def __init__(self):
        self.p = subprocess.Popen([HOST], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env, cwd=work)

    def call(self, msg, timeout=40):
        body = json.dumps(msg).encode()
        self.p.stdin.write(struct.pack("=I", len(body)) + body)
        self.p.stdin.flush()
        head = self.p.stdout.read(4)
        if len(head) < 4:
            raise RuntimeError("host closed")
        (n,) = struct.unpack("=I", head)
        return json.loads(self.p.stdout.read(n))

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(5)
        except Exception:
            self.p.kill()


def app_pids():
    # exactly the app, not fetchly-native-host (whose path starts the same)
    out = subprocess.run(["pgrep", "-f", "^" + re.escape(GUI) + "( |$)"], capture_output=True, text=True).stdout.split()
    return [int(x) for x in out if int(x) != os.getpid()]


def status(host):
    return host.call({"type": "status"}).get("downloads", [])


def find(host, name):
    for d in status(host):
        if d["name"] == name:
            return d
    return None


def wait_for(host, name, want, timeout=60):
    end = time.time() + timeout
    d = None
    while time.time() < end:
        d = find(host, name)
        if d and d["status"] in want:
            return d
        time.sleep(0.3)
    return d


def same_file(path, size, seed=0):
    try:
        with open(path, "rb") as f:
            return f.read() == content(size, seed)
    except OSError:
        return False


try:
    host = Host()
    r = host.call({"type": "ping"})
    check(r.get("ok") and r.get("running") is False, "host answers ping before the app runs")

    # ---- 1. a browser download, handed to the app (which the host starts) ----
    print("1. browser hand-off")
    size = 3_000_000
    r = host.call({"type": "add", "url": base + "/file/%d" % size, "fileName": "big.bin",
                   "referrer": "https://site.example/page"})
    check(r.get("ok") and r.get("accepted"), "app started by the host and accepted the link: %s" % r)
    d = wait_for(host, "big.bin", {"completed", "failed"})
    check(d and d["status"] == "completed", "big.bin completed (%s)" % (d and d.get("error")))
    check(same_file(os.path.join(dl, "big.bin"), size), "big.bin is byte for byte right")
    check(not any(f.startswith("big.bin.") for f in os.listdir(dl)), "no work files left next to big.bin")
    check(len(app_pids()) == 1, "exactly one app is running")

    # ---- 2. cookies from the browser ----
    print("2. cookies")
    cookie = [{"name": "sid", "value": "abc", "domain": "127.0.0.1", "hostOnly": True, "path": "/",
               "secure": False, "httpOnly": True, "expirationDate": time.time() + 3600}]
    host.call({"type": "add", "url": base + "/cookie/200000", "fileName": "with-cookie.bin", "cookies": cookie})
    d = wait_for(host, "with-cookie.bin", {"completed", "failed"})
    check(d and d["status"] == "completed", "download that needs a login cookie works")
    check(same_file(os.path.join(dl, "with-cookie.bin"), 200000), "with-cookie.bin is right")
    host.call({"type": "add", "url": base + "/cookie/200001", "fileName": "no-cookie.bin"})
    d = wait_for(host, "no-cookie.bin", {"completed", "failed"})
    check(d and d["status"] == "failed", "without the cookie it fails (403), not retried forever")

    # ---- 3. inspect: names, pages ----
    print("3. inspect")
    r = host.call({"type": "inspect", "url": base + "/named"})
    check(r.get("ok") and r.get("fileName") == "report final.pdf", "Content-Disposition name: %s" % r.get("fileName"))
    r = host.call({"type": "inspect", "url": base + "/page"})
    check(r.get("ok") and r.get("webPage") is True, "a web page is recognised")
    r = host.call({"type": "inspect", "url": base + "/file/5000"})
    check(r.get("ok") and r.get("bytes") == 5000 and r.get("resumable") is True, "size and resume support")
    r = host.call({"type": "inspect", "url": "file:///etc/passwd"})
    check(not r.get("ok"), "file:// links are refused")

    # ---- 4. several at once, with a limit of 2 ----
    print("4. several downloads, 2 at a time")
    names = ["s%d.bin" % i for i in range(4)]
    for i, n in enumerate(names):
        host.call({"type": "add", "url": base + "/slow/%d?n=%d" % (4_000_000, i), "fileName": n})
    most = 0
    end = time.time() + 90
    while time.time() < end:
        st = [d for d in status(host) if d["name"] in names]
        most = max(most, sum(1 for d in st if d["status"] == "downloading"))
        if len(st) == 4 and all(d["status"] == "completed" for d in st):
            break
        time.sleep(0.2)
    check(most == 2, "at most 2 ran at the same time (saw %d)" % most)
    check(all(same_file(os.path.join(dl, n), 4_000_000) for n in names), "all 4 files are right")

    # ---- 5. pause and resume from the extension's popup ----
    print("5. pause / resume")
    host.call({"type": "add", "url": base + "/slow/48000000", "fileName": "pause.bin"})
    d = wait_for(host, "pause.bin", {"downloading"}, 20)
    time.sleep(1.0)
    host.call({"type": "control", "action": "pause", "id": d["id"]})
    d = wait_for(host, "pause.bin", {"paused"}, 20)
    check(d and d["status"] == "paused" and 0 < d["bytes"] < 48_000_000, "paused part-way (%s bytes)" % (d and d["bytes"]))
    host.call({"type": "control", "action": "resume", "id": d["id"]})
    d = wait_for(host, "pause.bin", {"completed", "failed"}, 60)
    check(d and d["status"] == "completed", "resumed and finished")
    check(same_file(os.path.join(dl, "pause.bin"), 48_000_000), "pause.bin is right after the pause")

    # ---- 6. the app crashes in the middle of a download ----
    print("6. crash in the middle")
    host.call({"type": "add", "url": base + "/slow/64000000", "fileName": "crash.bin"})
    wait_for(host, "crash.bin", {"downloading"}, 20)
    time.sleep(2.0)
    before = find(host, "crash.bin")
    check(before and before["status"] == "downloading", "crash.bin is downloading when the app is killed")
    for pid in app_pids():
        os.kill(pid, signal.SIGKILL)
    time.sleep(0.5)
    check(not app_pids(), "app killed")
    part = os.path.join(dl, "crash.bin.part")
    check(os.path.exists(part) and os.path.exists(part + ".meta"), "the .part file and its journal survived")
    r = host.call({"type": "open"})  # the host starts the app again
    check(r.get("ok"), "app started again")
    d = wait_for(host, "crash.bin", {"completed", "failed"}, 90)
    check(d and d["status"] == "completed", "the cut-off download continued by itself and finished")
    check(same_file(os.path.join(dl, "crash.bin"), 64_000_000), "crash.bin is byte for byte right")

    # ---- 7. videos (HLS and DASH) made with ffmpeg ----
    ffmpeg = shutil.which("ffmpeg")
    ffprobe = shutil.which("ffprobe")
    if not ffmpeg or not ffprobe:
        print("7. videos: skipped (no ffmpeg)")
    else:
        print("7. videos")
        src = ["-f", "lavfi", "-i", "testsrc=size=320x240:rate=25", "-f", "lavfi", "-i", "sine=frequency=440",
               "-t", "4", "-c:v", "libx264", "-g", "25", "-pix_fmt", "yuv420p", "-c:a", "aac"]
        hls = os.path.join(static, "hls")
        os.makedirs(hls)
        subprocess.run([ffmpeg, "-loglevel", "error", "-y", *src, "-f", "hls", "-hls_time", "1",
                        "-hls_playlist_type", "vod", "-hls_segment_filename", os.path.join(hls, "seg%03d.ts"),
                        os.path.join(hls, "media.m3u8")], check=True)
        with open(os.path.join(hls, "master.m3u8"), "w") as f:
            f.write("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=400000,RESOLUTION=320x240\nmedia.m3u8\n")
        r = host.call({"type": "inspect", "url": base + "/static/hls/master.m3u8"})
        check(r.get("ok") and r.get("kind") == "hls" and len(r.get("qualities", [])) == 1, "HLS playlist read")
        host.call({"type": "add", "url": base + "/static/hls/master.m3u8", "fileName": "My Clip", "kind": "hls"})
        d = wait_for(host, "My Clip.mp4", {"completed", "failed"}, 60)
        check(d and d["status"] == "completed", "HLS video downloaded (%s)" % (d and d.get("error")))
        out = os.path.join(dl, "My Clip.mp4")
        probe = subprocess.run([ffprobe, "-v", "error", "-show_entries", "stream=codec_type", "-of", "csv=p=0", out],
                               capture_output=True, text=True).stdout.split()
        check(sorted(probe) == ["audio", "video"], "HLS result is one .mp4 with picture and sound: %s" % probe)

        dash = os.path.join(static, "dash")
        os.makedirs(dash)
        subprocess.run([ffmpeg, "-loglevel", "error", "-y", *src, "-map", "0:v", "-map", "1:a", "-f", "dash",
                        "-seg_duration", "1", "-use_template", "1", "-use_timeline", "1",
                        os.path.join(dash, "manifest.mpd")], cwd=dash, check=True)
        r = host.call({"type": "inspect", "url": base + "/static/dash/manifest.mpd"})
        check(r.get("ok") and r.get("kind") == "dash", "DASH manifest read: %s" % r.get("error"))
        host.call({"type": "add", "url": base + "/static/dash/manifest.mpd", "fileName": "Dash Clip", "kind": "dash"})
        d = wait_for(host, "Dash Clip.mp4", {"completed", "failed"}, 60)
        check(d and d["status"] == "completed", "DASH video downloaded (%s)" % (d and d.get("error")))
        out = os.path.join(dl, "Dash Clip.mp4")
        probe = subprocess.run([ffprobe, "-v", "error", "-show_entries", "stream=codec_type", "-of", "csv=p=0", out],
                               capture_output=True, text=True).stdout.split()
        check(sorted(probe) == ["audio", "video"], "DASH video and sound joined into one .mp4: %s" % probe)

    # ---- 8. a second copy hands over and quits; --quit stops the app ----
    print("8. single instance")
    rc = subprocess.run([GUI, base + "/file/7777"], env=env, cwd=work, timeout=20).returncode
    check(rc == 0, "second copy handed its link over and ended")
    time.sleep(0.3)
    check(len(app_pids()) == 1, "still exactly one app running")
    rc = subprocess.run([GUI, "--quit"], env=env, cwd=work, timeout=20).returncode
    check(rc == 0, "--quit reached the app")
    for _ in range(100):
        if not app_pids():
            break
        time.sleep(0.1)
    check(not app_pids(), "the app stopped")
    host.close()
finally:
    for pid in app_pids():
        os.kill(pid, signal.SIGKILL)
    server.terminate()
    shutil.rmtree(work, ignore_errors=True)

print("\n%d checks, %d failed" % (checks, len(failures)))
sys.exit(1 if failures else 0)
