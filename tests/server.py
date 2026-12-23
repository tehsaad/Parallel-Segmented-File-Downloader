#!/usr/bin/env python3
"""Local test server for test_local.cpp (no internet needed).

    python3 tests/server.py PORT STATIC_DIR

Routes (SIZE in bytes; the content is a fixed pattern, so tests can check it):
  /file/SIZE          byte ranges, ETag and Last-Modified
  /ver/SIZE?v=N       like /file but the content and ETag depend on N
  /norange/SIZE       ignores Range (always 200 with the whole file)
  /flaky/SIZE         every second request drops the connection half-way
  /busy/SIZE          the first two requests get 503 + Retry-After: 1
  /slow/SIZE          about 2 MB/s per connection
  /named              Content-Disposition: attachment; filename="report final.pdf"
  /page               an HTML page
  /missing            404
  /cookie/SIZE        403 unless the Cookie header has sid=abc
  /ref/SIZE           403 unless Referer is https://site.example/page
  /to-file            redirects to file:///etc/passwd (must be refused)
  /static/PATH        files from STATIC_DIR (with byte ranges)
"""

import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

STATIC = ""
lock = threading.Lock()
counters = {}


def pattern(size, seed=0):
    block = bytes(((i * 31 + seed * 7) % 251) for i in range(251 * 64))
    reps = size // len(block) + 1
    return (block * reps)[:size]


cache = {}


def content(size, seed=0):
    key = (size, seed)
    if key not in cache:
        cache[key] = pattern(size, seed)
    return cache[key]


def count(name):
    with lock:
        counters[name] = counters.get(name, 0) + 1
        return counters[name]


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def send_body(self, data, etag=None, ranges=True, ctype="application/octet-stream",
                  extra=None, drop_half=False, rate=0):
        start, end, status = 0, len(data) - 1, 200
        rng = self.headers.get("Range")
        if ranges and rng and rng.startswith("bytes="):
            a, _, b = rng[6:].partition("-")
            start = int(a) if a else 0
            end = min(int(b), len(data) - 1) if b else len(data) - 1
            if start >= len(data):
                self.send_response(416)
                self.send_header("Content-Range", "bytes */%d" % len(data))
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            status = 206
        body = data[start:end + 1]
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        if ranges:
            self.send_header("Accept-Ranges", "bytes")
        if status == 206:
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, end, len(data)))
        if etag:
            self.send_header("ETag", etag)
            self.send_header("Last-Modified", "Mon, 01 Jan 2024 00:00:00 GMT")
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command == "HEAD":
            return
        try:
            if drop_half and len(body) > 4096:
                self.wfile.write(body[: len(body) // 2])
                self.wfile.flush()
                self.close_connection = True
                self.connection.shutdown(2)
                return
            if rate:
                step = 64 * 1024
                for i in range(0, len(body), step):
                    self.wfile.write(body[i:i + step])
                    time.sleep(step / rate)
            else:
                self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        u = urlparse(self.path)
        parts = u.path.strip("/").split("/")
        q = parse_qs(u.query)
        head = parts[0]
        size = int(parts[1]) if len(parts) > 1 and parts[1].isdigit() else 0
        if head == "file":
            self.send_body(content(size), etag='"v0"')
        elif head == "ver":
            v = int(q.get("v", ["1"])[0])
            self.send_body(content(size, v), etag='"v%d"' % v)
        elif head == "norange":
            self.send_body(content(size), ranges=False)
        elif head == "flaky":
            n = count("flaky")
            self.send_body(content(size), etag='"f"', drop_half=(n % 2 == 0))
        elif head == "busy":
            n = count("busy")
            if n <= 2:
                self.send_response(503)
                self.send_header("Retry-After", "1")
                self.send_header("Content-Length", "0")
                self.end_headers()
            else:
                self.send_body(content(size), etag='"b"')
        elif head == "slow":
            self.send_body(content(size), etag='"s"', rate=2 * 1024 * 1024)
        elif head == "named":
            self.send_body(b"%PDF-1.4 test", extra={
                "Content-Disposition": 'attachment; filename="report final.pdf"'},
                ctype="application/pdf")
        elif head == "page":
            self.send_body(b"<!doctype html><html><body>hi</body></html>", ranges=False,
                           ctype="text/html; charset=utf-8")
        elif head == "cookie":
            if "sid=abc" in (self.headers.get("Cookie") or ""):
                self.send_body(content(size), etag='"c"')
            else:
                self.forbidden()
        elif head == "ref":
            if self.headers.get("Referer") == "https://site.example/page":
                self.send_body(content(size), etag='"r"')
            else:
                self.forbidden()
        elif head == "to-file":
            self.send_response(302)
            self.send_header("Location", "file:///etc/passwd")
            self.send_header("Content-Length", "0")
            self.end_headers()
        elif head == "static":
            path = os.path.normpath(os.path.join(STATIC, *parts[1:]))
            if not path.startswith(os.path.abspath(STATIC)) or not os.path.isfile(path):
                return self.not_found()
            with open(path, "rb") as f:
                data = f.read()
            ctype = "application/vnd.apple.mpegurl" if path.endswith(".m3u8") else (
                "application/dash+xml" if path.endswith(".mpd") else (
                    "text/html; charset=utf-8" if path.endswith(".html") else "application/octet-stream"))
            self.send_body(data, etag='"st"', ctype=ctype)
        else:
            self.not_found()

    def forbidden(self):
        self.send_response(403)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def not_found(self):
        body = b"not found"
        self.send_response(404)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def main():
    global STATIC
    port = int(sys.argv[1])
    STATIC = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.getcwd()
    class Server(ThreadingHTTPServer):
        daemon_threads = True

        def handle_error(self, request, client_address):
            pass  # clients that hang up (pause, cancel) are expected

    Server(("127.0.0.1", port), Handler).serve_forever()


if __name__ == "__main__":
    main()
