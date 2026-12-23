# Testing and Results

This is SDLC step 4 (Testing). The tests are small C++ programs in `tests/`.
Each one prints `[PASS]` or `[FAIL]` for every check. No test framework is used.

## How to run

From the project folder, after building:

```bash
./build/test_core        # offline
./build/test_files       # offline
./build/test_network     # needs the internet
./build/test_multipart   # needs the internet
```

## 1. Unit testing (one module at a time)

| Test program | Module | What it checks |
|--------------|--------|----------------|
| `test_core` | `src/core/` | `DownloadTask` percent and status rules, record conversion, `DownloadQueue` add / find / remove / next queued. |
| `test_files` | `src/files/` | File names from URLs, unique names, `.part` paths and rename, log file, SQLite add / update / load / remove, status text round-trip. |

## 2. Integration testing (modules working together)

| Test program | Modules | What it checks |
|--------------|---------|----------------|
| `test_network` | network + files | A normal download works; 404 fails and leaves no file; an unknown host fails; resume finishes a half file to the exact same bytes; pause (abort) keeps the partial file. |
| `test_multipart` | network (parallel) | A 4-part parallel download gives a file byte-for-byte equal to a normal single download, and the temporary segment files are deleted. |

## 3. System testing (the whole app by hand)

| Step | Expected result |
|------|-----------------|
| Start the GUI, click New download, paste a file link | A new row appears with status Queued, then Downloading. |
| Watch the row | Progress bar, speed and size update; the GUI stays responsive. |
| Click Pause, then Resume | Download stops, then continues from the same percent. |
| Close the app during a download and open it again | The row is still there as Paused; Resume continues it. |
| Paste a web page link (e.g. a homepage) | The app warns that it is a web page. |
| Paste a wrong link (404) | Status becomes Failed with the reason. |
| Console: type a letter in the menu | "Please enter a number from the menu." No crash. |

## 4. Results (run on 19 Dec 2026)

Built on Linux (Ubuntu 24.04, GCC 13.3, Qt 6.4) with
`cmake -S . -B build && cmake --build build -j`. The build had no errors.

| Test program | Result |
|--------------|--------|
| `test_core` | **19 / 19 passed** |
| `test_files` | **36 / 36 passed** |
| `test_network` | **Passed** (22 Dec 2026, against a local test server) |
| `test_multipart` | **6 / 6 passed** (22 Dec 2026, against a local test server) |

**How the network tests were run:** the test machine blocks outside websites,
so the URLs in both tests (`www.example.com`, `httpbin.org/status/404`) were
pointed at two servers on the same PC: one that serves a 3 MB file with HTTP
Range support, and one that answers 404. Everything else in the tests was
unchanged. The only check that could not run is "unknown host fails", which
still passed because the blocked host also fails. On a normal PC with internet
the tests run as written: `./build/test_network` and `./build/test_multipart`
from the project folder.

## 5. Version 1.1 tests (run on 23 Dec 2026, Ubuntu 24.04, no internet)

| Test | What it checks | Result |
|---|---|---|
| `test_core` | task, queue, retry rules, schedule, SHA-256, AES-128, URL helpers | passed |
| `test_files` | file names, log, `.part`, SQLite | passed |
| `test_engine` | segment plan and splitting, journal read/write and old format, HLS and DASH readers | 168 / 168 |
| `test_local` | real downloads from the local test server: ranges, resume, dropped connections, `503` + `Retry-After`, cookies, referer, redirects to `file://` refused, web pages, servers without ranges | 53 / 53 |
| `test_extension.js` | which browser downloads are taken over, video detection, names, cookies, page links | 10 / 10 groups |
| `e2e_app.py` | the whole app driven like the browser: hand-off, cookies, 2-at-a-time limit, pause/resume, **app killed mid-download continues by itself byte for byte**, HLS and DASH videos joined by FFmpeg, one instance only, `--quit` | 34 / 34 |
| `e2e_browser.js` | a real Chromium with the extension: helper registered by the app, extension id, a browser download taken over and correct byte for byte, web page left to the browser, video found and counted, "Download video" button, page links, popup | 16 / 16 |
| `.deb` | installed with `dpkg -i`, started, helper registered at the installed path, `--quit`, removed | passed |
| AppImage | started, helper script points at the AppImage, helper answers, `--quit` | passed |

Every page of the window was also checked from screenshots, in the light and
the dark theme.

## 6. Limitations found

- The network tests depend on outside sites (`example.com`, `httpbin.org`).
  If those sites are down, the tests fail even when the code is fine.
- (Fixed in 1.1) The GUI used to run one download at a time; now 1 to 8.
- Parallel download only works when the server supports HTTP Range. Other
  servers use one normal stream.
- The Windows build is compiled and tested on GitHub's Windows machines; the
  browser extension has not yet been tried on a real Windows PC.
- The end-to-end tests drive the app through its helper and check the files;
  clicks in the window itself are still tested by hand (section 3).
- Under Playwright, Chromium names every download with a random id, so the
  browser test checks the file's content, not its name.
- (Fixed in 1.1) `test_files` now clears its folder first, so it passes when
  run twice.
