# Fetchly

[![Build Windows .exe](https://github.com/tehsaad/Fetchly/actions/workflows/build-windows.yml/badge.svg)](https://github.com/tehsaad/Fetchly/actions/workflows/build-windows.yml)
[![Build Linux packages](https://github.com/tehsaad/Fetchly/actions/workflows/build-linux.yml/badge.svg)](https://github.com/tehsaad/Fetchly/actions/workflows/build-linux.yml)
[![Latest release](https://img.shields.io/github/v/release/tehsaad/Fetchly)](https://github.com/tehsaad/Fetchly/releases/latest)


A desktop download manager in C++17 for Windows and Linux. It splits a file
into parts and downloads them over **several connections at once** with
**libcurl**, can **pause and resume** (even after a crash or a power cut),
remembers every download in a **SQLite** database, and has a **Qt 6** window, a
tray icon, a console version and a **browser extension**.

> Fetchly was called **Parallel Segmented File Downloader** up to version 1.1,
> when it was our CS110 semester project at SEECS, NUST. The course documents in
> `Docs/` and `Presentation/` keep that name.

### What it can do

| Feature | In short |
|---|---|
| Parallel parts | Up to 16 connections per file. When a part finishes early it takes half of the biggest part left, so all connections stay busy to the end. |
| Pause / resume | One `.part` file plus a small journal. Resume continues every part where it stopped, also after a crash or a power cut. If the file on the server changed, it starts again instead of mixing two versions. |
| Many downloads at once | 1 to 8 at the same time, with a queue, priorities (high / normal / low) and ▲▼ order. |
| Automatic retry | Timeouts, dropped connections and busy servers are retried (10 s, 20 s, 40 s ...), and the server's `Retry-After` is honoured. Errors like 404 or a full disk are not retried. |
| Speed limit | One limit for all downloads together. |
| Schedule | Start the queue at a time of day and pause it again later, on chosen days. |
| SHA-256 | Check a file against the checksum the website lists, or just compute it. |
| Videos | HLS (`.m3u8`, also AES-128 encrypted) and DASH (`.mpd`) videos, with a quality choice. FFmpeg joins picture and sound into one `.mp4`. |
| Browser extension | Chrome, Edge, Brave, Vivaldi, Chromium and Firefox: takes over browser downloads (with the page's cookies, so links that need a login work), adds right-click menu items, finds videos on pages, and shows your downloads in its popup. |
| Background | Closing the window keeps downloads running in the tray (Windows and Linux). It can start in the tray when you sign in. |
| Safe | Only `http://` and `https://`, safe file names, a disk-space check before a big download, web pages are detected and you are warned. |
| Look | Light "warm paper" theme (default) and a dark theme, a live speed graph, keyboard shortcuts. |

## Download

Get the newest version from **[Releases](https://github.com/tehsaad/Fetchly/releases/latest)**. Every release
has the Windows and the Linux files, built from the same code on the same day.

| Your computer | File | How to install |
|---|---|---|
| Windows 10 / 11 (64-bit) | the one ending in `-win64.exe` | Run it and click through the installer. Until the installer is signed, Windows may say "Windows protected your PC": click **More info → Run anyway**. |
| Windows, without installing | the one ending in `-win64.zip` | Unzip it anywhere, open the `bin` folder and run `fetchly.exe`. |
| Ubuntu 22.04 or newer, Linux Mint 21+, Pop!_OS 22.04+, Debian 12+ | the one ending in `_amd64.deb` | `sudo apt install ./fetchly_1.2_amd64.deb` (use the file's real name), then open Fetchly from the app menu. |
| Any other 64-bit Linux | the one ending in `.AppImage` | `chmod +x Fetchly-1.2-x86_64.AppImage`, then run it. Nothing to install. |

**Coming from Parallel Segmented File Downloader 1.1?** Install Fetchly. At its
first start it moves your history, settings and "start at sign-in" over by
itself. Then:

* **Windows:** uninstall "Parallel Segmented File Downloader" in Settings → Apps.
* **Ubuntu / Debian:** nothing to do; installing the Fetchly `.deb` removes the
  old package.
* **Browser:** remove the old extension and load the Fetchly one (below).

Then add the browser extension once: see [Browser extension](#browser-extension).

**Coming: `sudo apt install fetchly`.** Fetchly is on its way into Debian, and
from there into Ubuntu. The Debian package is ready and builds on Debian and
Ubuntu in GitHub Actions; the request to Debian is the next step. Progress:
[packaging/DEBIAN.md](packaging/DEBIAN.md).

**Coming: a signed Windows installer.** Fetchly is applying for free code
signing from SignPath Foundation; the workflow is ready
([packaging/SIGNING.md](packaging/SIGNING.md)). See the
[Code signing policy](#code-signing-policy).

Source code:

```bash
git clone https://github.com/tehsaad/Fetchly.git
```

## Team and branches

| Branch          | Owner | Folder          | What it holds                                       |
|-----------------|-------|-----------------|-----------------------------------------------------|
| `main`          | Both  | everything      | the full app: GUI, console program, tests, docs     |
| `Networking`    | Saad  | `src/network/`  | libcurl download, **HTTP Range resume**, parallel segmented download |
| `File-Handling` | Umais | `src/files/`    | file names, log, **SQLite records**, `.part` files  |
| `GUI`           | Both  | `src/ui/`, `src/core/` | **Qt GUI**: task table, worker thread, pause/resume/cancel |
| `Release`       | Both  | everything      | a copy of `main`; pushing here builds the Windows and Linux packages |

New work goes to `main` first. After each release `main` is merged into
`Networking`, `File-Handling` and `GUI`, so all branches hold the same code.

Both parts only talk to each other through `src/common/DownloadResult.h`.
Do not change that file alone on a part branch.

## Folder layout

```
src/
  common/DownloadResult.h       shared struct (the contract between the parts)
  network/Downloader.*          Part A: libcurl, one stream, resume, link checks
  network/MultipartDownloader.* Part A: parallel parts with a journal (fetchParallel)
  network/StreamDownloader.*    HLS and DASH videos, piece by piece
  network/LinkInspector.*       what a link is: file, web page or video
  network/RateLimiter / NetOptions.h   speed limit, cookies, referer, user agent
  files/FileManager.*           Part B: file names, log, .part helpers
  files/Database.*              Part B: SQLite download records
  core/                         plain C++: task, queue, retry rules, schedule,
                                SHA-256, AES-128, URL helpers, segment plan
  media/                        HLS and DASH playlist readers
  host/NativeHost.*             the browser's helper (talks to the extension)
  host/Ipc.*                    the local socket between the helper and the app
  host/SystemIntegration.*      registers the helper with browsers, start at sign-in
  ui/                           the Qt window: pages, dialogs, worker threads, tray
  main.cpp                      console program
  gui_main.cpp                  Qt program (also the helper, inside the AppImage)
extension/                      the browser extension (Manifest V3)
packaging/linux/                .deb and AppImage scripts, menu entry, manual
                                pages, AppStream description
packaging/windows/              icon, version details, UTF-8 manifest, what
                                SignPath signs
packaging/DEBIAN.md             the road into Debian and Ubuntu
packaging/SIGNING.md            Windows code signing with SignPath
debian/                         the Debian source package
.github/workflows/              Windows .exe, Linux packages, Debian package
                                (Release branch and version tags only)
LICENSE, NOTICE                 Apache License 2.0
tests/                          unit, local-server and end-to-end tests
assets/fonts/                   Playfair Display (OFL) for the titles
```

## Look & feel

The GUI uses an **editorial "warm paper" theme**: a cream background, ink text, a
single terracotta accent and a Playfair Display serif title. Downloads are shown
as an airy list — each row has the file name over a plain-language line, a thin
progress bar in the status colour (olive = done, terracotta = downloading,
ochre = paused), and the status word. Progress bars **ease** toward their value
and the active download shows a gently **pulsing** dot. The whole look lives in
`ui/Theme.h` (palette + stylesheet) and `ui/Widgets.cpp` (painted parts);
the title font is bundled under `assets/fonts/` (SIL Open Font License), with a
fallback to an installed serif if it is missing.

## How a download works

1. **Check the link.** A first request reads the size, the name the server
   gives (`Content-Disposition`), the type, and whether it accepts byte ranges
   (HTTP `206`). A web page or a video playlist is recognised here.
2. **Plan the parts.** The file is split into up to 16 byte ranges. One
   `<file>.part` file is made at the full size, and every part writes at its own
   place in it. A small journal `<file>.part.meta` records how far each part got
   and the server's `ETag` / `Last-Modified`.
3. **Download.** Every part has its own libcurl connection on its own thread.
   When a part finishes early, it takes over half of the biggest part left.
   A part that fails is retried on its own first.
4. **Finish.** When all parts are done, `<file>.part` is renamed to `<file>`
   and the journal is deleted. A half-finished file is never mistaken for a
   finished one.
5. **Resume.** The journal says what is already on disk, so only the missing
   bytes are asked for. If the file on the server has changed, the old parts are
   thrown away. A server without byte ranges gets one resumable stream instead.

Pause stops all connections and keeps the `.part` file; Cancel deletes it.

## Browser extension

The app registers its helper with every browser it finds, each time it starts
(Settings → Browser & video → "Register again" does it by hand). Then load the
extension once:

* **Chrome, Edge, Brave, Vivaldi, Chromium:** open `chrome://extensions`
  (`edge://extensions`), turn on **Developer mode**, click **Load unpacked**
  and choose the extension folder (Settings → Browser & video → "Show extension
  folder"; it is `~/.local/share/Fetchly/extension`, on Windows
  `%LOCALAPPDATA%\Fetchly\extension`).
* **Firefox:** `about:debugging` → This Firefox → **Load Temporary Add-on** →
  pick `manifest.json` in that folder.

What it does:

* A download you start in the browser is paused, checked, and handed to the app
  with the page's cookies; the browser's copy is cancelled. Web pages, and
  links that only work once, stay in the browser.
* Right-click a link, picture or video: **Download with Fetchly**.
  Right-click the page: **Download all links on this page…** (you pick which).
  **Download link in the browser instead** keeps one download in the browser.
* Videos the page loads (HLS, DASH, video files) are counted on the toolbar
  button, and a **Download video** button appears over big videos.
* The popup shows the app's downloads live, with pause and resume, and the
  options: on / off, a minimum size, file types to leave to the browser.

The extension only talks to the helper `io.github.tehsaad.fetchly`, and the helper
only answers this extension (its id comes from the key in `manifest.json`).

## Running in the background

Closing the window keeps the app in the tray (Windows notification area, Linux
top bar) and downloads keep going; the window's timers stop while it is hidden,
so it uses almost no CPU. **Quit** in the tray menu (or `Ctrl+Q`) stops it:
running downloads are saved as paused. "Start in the tray when I sign in"
(Settings → Behavior & appearance) adds it to the system's start-up list.
Only one copy runs: starting it again just shows the window.

Command line:

```bash
fetchly                    # open the window
fetchly --background       # start hidden in the tray
fetchly https://...        # add a link (to the copy that is running)
fetchly --quit             # stop the running copy
fetchly-cli                # the console version
```

## Dependencies

### Libraries

| Library | Version we built with | What we use it for | Where in the code | Licence | Install (Ubuntu / vcpkg) |
|---|---|---|---|---|---|
| **libcurl** | 8.5.0 | HTTP/HTTPS downloads, Range requests (resume, parallel parts), progress and write callbacks, timeouts | `src/network/` | curl licence (MIT-style) | `libcurl4-openssl-dev` / `curl` |
| **OpenSSL** (used by libcurl) | 3.0.13 | Encryption for `https://` links | inside libcurl | Apache 2.0 | comes with `libcurl4-openssl-dev` / with `curl` |
| **Qt 6** (Core, Gui, Widgets, Network) | 6.4.2 (CI: 6.7.3) | The window, dialogs, worker threads, signals, tray icon; Network: the local socket between the browser helper and the app | `src/ui/`, `src/host/`, `src/gui_main.cpp` | LGPL v3 | `qt6-base-dev` / `qtbase` |
| **SQLite 3** | 3.45.1 | The download-history database (`downloads.db`) | `src/files/Database.cpp` | Public domain | `libsqlite3-dev` / `sqlite3` |
| **C++17 standard library** | with g++ 13.3 | `std::thread`, `std::atomic` (parallel parts), `std::filesystem` (files and folders), `std::function`, `fstream`, `vector`, `string` | everywhere | part of the compiler | `build-essential` / Visual Studio |
| **Threads** (pthreads on Linux) | system | Runs the download parts at the same time | `src/network/MultipartDownloader.cpp`, `src/ui/DownloadWorker.cpp` | part of the system | `build-essential` / built in |
| **FFmpeg** (optional, a separate program) | any | Joins a video's picture and sound into one `.mp4`. Without it you get two files. | `src/ui/DownloadWorker.cpp` | LGPL / GPL | `ffmpeg` / ffmpeg.org |

### Other resources

| Resource | What for | Licence |
|---|---|---|
| **Playfair Display** font | The serif title font in the GUI (`assets/fonts/`) | SIL Open Font License (`assets/fonts/OFL.txt`) |

### Build tools

| Tool | Version | What for |
|---|---|---|
| **CMake** | 3.16 or newer (we used 3.28) | Finds the libraries and builds every program |
| **CPack** (comes with CMake) | same | Makes the `.deb` and the Windows installer |
| **g++** / Visual Studio | g++ 13.3 (C++17) | Compiles the code |
| **linuxdeploy** + its Qt plugin | downloaded by `packaging/linux/make-appdir.sh` | Copies the libraries next to the app (AppImage and .deb) |
| **dpkg-deb**, **dpkg-shlibdeps** | from `dpkg-dev` | Make the `.deb` and work out its dependencies |
| **Python 3**, **Node.js** (tests only) | any recent | The local test server and end-to-end tests; the extension's tests |
| **NSIS** (Windows only) | any | Makes the `.exe` installer |

Install everything on Ubuntu with:

```bash
sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev qt6-base-dev
```

## Build (Linux)

```bash
sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev qt6-base-dev
cmake -B build
cmake --build build

./build/fetchly                        # the Qt GUI
./build/fetchly-cli                    # the console program
```

Qt is optional: if `qt6-base-dev` is not installed, CMake skips the GUI and the
console program still builds. On a part branch the same commands build that
branch's test program (`test_network`, `test_files`) instead.

## Build (Windows, Visual Studio + vcpkg)

```bat
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install curl:x64-windows sqlite3:x64-windows qtbase:x64-windows

cmake -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Debug
build\Debug\fetchly.exe
```

Run the program from the project folder so it finds `data/` and `downloads/`.

## Packaging: `.deb` (Linux) and `.exe` installer (Windows)

CMake's packager, **CPack**, turns the built app into one file you can hand to
anyone. `install()` rules in `CMakeLists.txt` list which files go where; CPack
wraps them up.

**Linux packages.** Both carry their own Qt 6, libcurl, OpenSSL and SQLite, so
they never ask `apt` for Qt packages (whose names differ between Ubuntu
versions; that is what broke the first `.deb`).

```bash
bash packaging/linux/make-deb.sh        # build-linux/fetchly_1.2_amd64.deb
bash packaging/linux/make-appimage.sh   # build-linux/Fetchly-1.2-x86_64.AppImage
```

* **`.deb`** (Ubuntu, Debian, Linux Mint, Pop!_OS): installs into
  `/opt/fetchly`, adds the menu entry and the commands `fetchly` and
  `fetchly-cli`.
  It only depends on basic libraries every desktop has (glibc, fontconfig,
  X11/OpenGL ...), worked out by `dpkg-shlibdeps`, and accepts both the old and
  the new (`t64`) package names.

  ```bash
  sudo apt install ./fetchly_1.2_amd64.deb
  sudo apt remove fetchly
  ```

* **AppImage** (any 64-bit Linux, nothing to install): right-click →
  Properties → "Allow executing as program", then double-click it.

A package built on Ubuntu 22.04 runs on 22.04 and everything newer; one built
on 24.04 needs 24.04 or newer (it needs the newer glibc). The GitHub workflow
below builds on 22.04.

**Linux packages without building them yourself (GitHub Actions).**
`.github/workflows/build-linux.yml` builds both on GitHub's Ubuntu 22.04
machines, runs the tests, installs the `.deb` once to check it starts, and
uploads both as **Fetchly-Linux**. Like the Windows
workflow it runs only on the `Release` branch, a `v*` tag, or "Run workflow".

**Windows `.exe` installer** (on a Windows PC, after the vcpkg steps above, plus
the free [NSIS](https://nsis.sourceforge.io) tool for the installer)

```bat
cmake -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
cd build && cpack -C Release
```

This makes `fetchly-1.2-win64.exe` (an installer with a
Start-menu shortcut and an uninstaller) and a `.zip` of the same files. Both
carry every DLL the app needs: libcurl and SQLite from vcpkg, and Qt copied by
Qt's own deploy tool.

**Windows `.exe` without a Windows PC (GitHub Actions).** The workflow
`.github/workflows/build-windows.yml` builds the installer and the `.zip` on
GitHub's Windows machines. It runs **only** on the `Release` branch, so
commits to `main`, `Networking`, `File-Handling` and `GUI` never start it.

```bash
git checkout Release
git merge main
git push origin Release
```

This starts both workflows. Then open **Actions → Build Windows .exe** (or
**Build Linux packages**) **→ the latest run → Artifacts**. The first run takes
about 15 minutes; later runs are faster because Qt and the libraries are cached.

### Making a release

A release puts the Windows and the Linux files on one page. Both are built at
the same time from the same commit.

1. Raise the version in `CMakeLists.txt` (`project(... VERSION 1.2)`) and in
   `extension/manifest.json`, commit and push to `main`.
2. Tag that commit and push the tag:

   ```bash
   git tag v1.2
   git push origin v1.2
   ```

Release notes end with this line (SignPath asks for it on release pages):
`Code signing policy: https://github.com/tehsaad/Fetchly#code-signing-policy`

Both workflows start, run every test, and upload their files to the release
`v1.2`: the `.exe` and `.zip` from Windows, the `.deb` and AppImage from Linux.
On Windows the files are signed first, once SignPath is set up
([packaging/SIGNING.md](packaging/SIGNING.md)). A third workflow,
**Build Debian package**, builds the Debian source package on Debian unstable,
Debian 13 and Ubuntu 24.04 and checks it with lintian.
Whichever finishes first creates the release. If a test fails, that workflow
uploads nothing, so a release never holds a broken build.

**Where the installed app keeps its files:** downloads go to your `Downloads`
folder and the history to `~/.local/share/Fetchly/`
(Windows: `%APPDATA%\Fetchly`). Started from the
project folder (which has `data/`), it keeps using `data/` and `downloads/`.

## Running the tests

```bash
./build/test_core                                   # task, queue, names, retry, schedule, SHA-256, AES, URLs
./build/test_files                                  # names, log, .part, SQLite
./build/test_engine                                 # segment plan, journal, HLS/DASH readers (168 checks)
tests/run_local_tests.sh ./build/test_local         # real downloads from a local test server (53 checks)
node tests/test_extension.js                        # the extension's rules
python3 tests/e2e_app.py build/fetchly build/fetchly-native-host
                                                    # the whole app, driven like the browser does (34 checks)
node tests/e2e_browser.js build/fetchly
                                                    # a real Chromium with the extension (16 checks, needs Playwright)
./build/test_network                                # needs the internet
./build/test_multipart                              # needs the internet
```

The local tests need no internet: `tests/server.py` serves files with byte
ranges, dropped connections, busy replies with `Retry-After`, cookies, redirects,
web pages and slow transfers. The end-to-end test also kills the app in the
middle of a download and checks that it continues by itself, byte for byte.

Results of the last run are in [Docs/Testing.md](Docs/Testing.md).

## Project documents (CS110)

| Document | What it is |
|----------|------------|
| [Docs/SRS.md](Docs/SRS.md) | Requirements (SDLC step 1) |
| [Docs/System-Design.md](Docs/System-Design.md) | Architecture, data flow, flowcharts, database and interface (step 2) |
| [Docs/CS110-Concepts.md](Docs/CS110-Concepts.md) | Every CS110 concept and where it is in the code |
| [Docs/Testing.md](Docs/Testing.md) | Unit, integration and system tests, results, limitations (step 4) |
| [Docs/Progress-Report.md](Docs/Progress-Report.md) | Milestone 2 |
| [Docs/Final-Report.md](Docs/Final-Report.md) | Milestone 3 final report |
| [Presentation/README.md](Presentation/README.md) | The 15-slide presentation: link, slide list and source files |
| [Presentation/Slides-Explained.md](Presentation/Slides-Explained.md) | Every slide explained in simple words, and how libcurl helped |

## Versions

**1.2** (23 December 2026)

* New name: **Fetchly** (was Parallel Segmented File Downloader). History,
  settings and "start at sign-in" move over by themselves at the first start.
* Open source under the Apache License 2.0.
* A Debian source package (`debian/`), manual pages and an AppStream
  description, on the way into Debian and Ubuntu.
* Windows programs carry their name, version and copyright; the installer
  shows the licence; the workflow can sign with SignPath.

**1.1** (23 December 2026)

* Up to 16 connections per file (8 by default) in one `.part` file with a
  journal; parts that finish early take over work from the others.
* 1 to 8 downloads at the same time, a queue with priorities, a daily schedule
  and one speed limit for all of them.
* Automatic retry with longer waits each time, crash recovery, SHA-256 checks.
* HLS and DASH videos.
* The browser extension and its helper, for Chrome, Edge, Brave, Vivaldi,
  Chromium and Firefox.
* Tray icon, closing to the tray, start at sign-in, one copy at a time.
* Dark theme, speed graph, keyboard shortcuts, a new Add dialog that checks the
  link first.
* A self-contained `.deb` and an AppImage for Linux, built on GitHub like the
  Windows installer. File names with non-English letters now work on Windows.

**1.0** (December 2026): the CS110 semester project: 4 parallel parts, pause and
resume, the SQLite history, the Qt window, the console program and the Windows
installer.

## Future work

Done in version 1.1: several downloads at once, a queue with priorities,
scheduling, a speed limit, automatic retry, crash recovery, checksums,
HLS/DASH videos, the browser extension and the tray. Still open: FTP and
torrents, publishing the extension in the Chrome Web Store and Firefox Add-ons
(so Developer mode is not needed). In progress: the Debian and Ubuntu package
and the signed Windows installer.

## Licence

Fetchly is open source under the **Apache License 2.0**: see [LICENSE](LICENSE)
and [NOTICE](NOTICE). You may use, change and share it, also commercially, as
long as you keep the copyright and licence notices. The bundled Playfair Display
font keeps its own SIL Open Font License (`assets/fonts/OFL.txt`).

## Code signing policy

Windows releases will be signed by SignPath Foundation, once its application
is approved:
free code signing provided by [SignPath.io](https://signpath.io),
certificate by [SignPath Foundation](https://signpath.org).

* **Committers and reviewers:** [Saad Rizwan (TehSaad)](https://github.com/tehsaad),
  Hafiz Muhammad Umais Amjad
* **Approvers:** [Saad Rizwan (TehSaad)](https://github.com/tehsaad)

Only files built by this repository's GitHub workflow from its own source code
are signed, and each signing is approved by hand.

**Privacy:** this program will not transfer any information to other
networked systems unless specifically requested by the user or the person
installing or operating it. Fetchly only connects to the addresses you give
it to download, and the browser extension only talks to Fetchly on your own
computer.

## Acknowledgements

This project uses these open-source libraries and resources. We thank their
authors. Versions and licences are in the **Dependencies** section above.

- **libcurl** (curl licence) for HTTP/HTTPS downloads, with **OpenSSL** for HTTPS.
- **Qt 6** (LGPL v3) for the desktop window.
- **SQLite** (public domain) for the download history.
- **Playfair Display** font by The Playfair Display Project Authors (SIL Open Font License).
- The idea of up to 16 parts per file and a short-window speed meter came
  from the **Haul** download manager. No code was copied from it.

References we learned from:

- libcurl manual: https://curl.se/libcurl/ and Everything curl: https://everything.curl.dev/
- MDN, HTTP range requests: https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Range_requests
- Qt 6 documentation: https://doc.qt.io/qt-6/
- SQLite documentation: https://www.sqlite.org/docs.html
- cppreference: https://en.cppreference.com/
