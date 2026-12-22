# Parallel Segmented File Downloader

Repository: https://github.com/tehsaad/Parallel-Segmented-File-Downloader

```bash
git clone https://github.com/tehsaad/Parallel-Segmented-File-Downloader.git
```


A desktop download manager in C++17. It downloads files over HTTP/HTTPS with
**libcurl**, can **pause and resume** interrupted transfers, saves files safely
with a `.part` temporary file, and remembers every download in a **SQLite**
database so the list survives closing the program. It ships as both a **Qt
Widgets GUI** and a console program, and builds on Windows and Linux.

## Team and branches

| Branch          | Owner | Folder          | What it holds                                       |
|-----------------|-------|-----------------|-----------------------------------------------------|
| `main`          | Both  | everything      | the full app: GUI, console program, tests, docs     |
| `Networking`    | Saad  | `src/network/`  | libcurl download, **HTTP Range resume**, parallel segmented download |
| `File-Handling` | Umais | `src/files/`    | file names, log, **SQLite records**, `.part` files  |
| `GUI`           | Both  | `src/ui/`, `src/core/` | **Qt GUI**: task table, worker thread, pause/resume/cancel |

Both parts only talk to each other through `src/common/DownloadResult.h`.
Do not change that file alone on a part branch.

## Folder layout

```
src/
  common/DownloadResult.h       shared struct (the contract)
  network/Downloader.h/.cpp     Part A: libcurl + resumable fetchResumable()
  network/MultipartDownloader.* Part A: parallel 4-part download (fetchParallel)
  files/FileManager.h/.cpp      Part B: file names, log, .part helpers
  files/Database.h/.cpp         Part B: SQLite download records
  core/DownloadTask.h           one download's state (+ percent, conversions)
  core/DownloadQueue.h          the ordered list of tasks
  ui/DownloadWorker.h/.cpp      runs a download on a background thread
  ui/TaskTableModel.h/.cpp      holds the queue of downloads for the window
  ui/Pages.h/.cpp               the 4 pages: Downloads, Details, Queue, Settings
  ui/Widgets.h/.cpp             buttons, pills, cards, toggles, progress lines
  ui/Settings.h                 saved options (folder, connections, ...)
  ui/Theme.h                    the "warm paper" palette + Qt stylesheet
  ui/MainWindow.h/.cpp          sidebar, toolbar, status bar, all actions
  main.cpp                      console program
  gui_main.cpp                  Qt GUI program
assets/fonts/                   bundled Playfair Display (OFL) for the title
assets/icons/                   line icons (from the Figma design), tinted at runtime
tests/
  test_network.cpp              Part A: download, resume, abort
  test_multipart.cpp            Part A: parallel split == single stream
  test_files.cpp                Part B: names, log, .part, SQLite
  test_core.cpp                 FileNamer, DownloadTask, DownloadQueue
data/urls.txt                   input list of URLs (console)
data/downloads.db               SQLite history (created by the program)
downloads/                      downloaded files go here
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

## How resume works

* A download is written to `downloads/<file>.part`, and renamed to
  `downloads/<file>` only when it finishes. A half-finished download is never
  mistaken for a complete one.
* To continue, `fetchResumable()` sends the size of the existing `.part` file in
  an HTTP `Range` request. A server that supports it replies `206` and sends only
  the missing bytes. A server that ignores `Range` replies `200`; the file is
  then truncated and rebuilt cleanly instead of being corrupted. A `416` reply
  means the file is already complete.
* The GUI runs downloads on a worker thread, so **Pause** and **Cancel** abort
  the transfer through a progress hook. Pause keeps the `.part` file; Cancel
  deletes it.

## How parallel (segmented) download works

The GUI downloads each file in **4 parts at the
same time** (`fetchParallel`), which is much faster on servers that throttle a
single connection:

1. A probe request (`Range: bytes=0-0`) asks the server for the file's total size
   and checks it supports ranges (HTTP `206`).
2. The file is split into 4 equal byte ranges. Each range is downloaded on its own
   thread into a segment file `downloads/<file>.part.<i>`.
3. When all 4 segments are complete they are concatenated, in order, into the
   final file, and the segments plus a small `.meta` sidecar are deleted.
4. **Resume** works per segment: each thread continues its own segment from the
   bytes already on disk. **Pause/Cancel** stop all 4 threads; Pause keeps the
   segments, Cancel deletes them.
5. If the server does **not** support ranges, it falls back to a single resumable
   stream, so the download still succeeds. A `.meta` file records the expected
   total; if the remote file changes size, the old segments are discarded.

## Dependencies

### Libraries

| Library | Version we built with | What we use it for | Where in the code | Licence | Install (Ubuntu / vcpkg) |
|---|---|---|---|---|---|
| **libcurl** | 8.5.0 | HTTP/HTTPS downloads, Range requests (resume, parallel parts), progress and write callbacks, timeouts | `src/network/` | curl licence (MIT-style) | `libcurl4-openssl-dev` / `curl` |
| **OpenSSL** (used by libcurl) | 3.0.13 | Encryption for `https://` links | inside libcurl | Apache 2.0 | comes with `libcurl4-openssl-dev` / with `curl` |
| **Qt 6** (Core, Gui, Widgets) | 6.4.2 | The desktop window, table, dialogs, worker thread and signals | `src/ui/`, `src/gui_main.cpp` | LGPL v3 | `qt6-base-dev` / `qtbase` |
| **SQLite 3** | 3.45.1 | The download-history database (`downloads.db`) | `src/files/Database.cpp` | Public domain | `libsqlite3-dev` / `sqlite3` |
| **C++17 standard library** | with g++ 13.3 | `std::thread`, `std::atomic` (parallel parts), `std::filesystem` (files and folders), `std::function`, `fstream`, `vector`, `string` | everywhere | part of the compiler | `build-essential` / Visual Studio |
| **Threads** (pthreads on Linux) | system | Runs the download parts at the same time | `src/network/MultipartDownloader.cpp`, `src/ui/DownloadWorker.cpp` | part of the system | `build-essential` / built in |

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
| **linuxdeploy** + its Qt plugin | downloaded by `packaging/linux/make-appimage.sh` | Bundles the libraries into the AppImage |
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

./build/PersonalDownloadManagerGUI     # the Qt GUI
./build/PersonalDownloadManager        # the console program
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
build\Debug\PersonalDownloadManagerGUI.exe
```

Run the program from the project folder so it finds `data/` and `downloads/`.

## Packaging: `.deb` (Linux) and `.exe` installer (Windows)

CMake's packager, **CPack**, turns the built app into one file you can hand to
anyone. `install()` rules in `CMakeLists.txt` list which files go where; CPack
wraps them up.

**Linux: one file, nothing to install (AppImage). Use this one to share.**

```bash
bash packaging/linux/make-appimage.sh
```

This makes `build-appimage/Parallel_Segmented_File_Downloader-1.0-x86_64.AppImage`
(about 34 MB). It carries its own Qt 6, libcurl, OpenSSL and SQLite, so it runs
on any 64-bit Linux from 2024 on (Ubuntu 24.04+, Fedora 39+, Debian 13+)
without `apt`. To run it: right-click → Properties → "Allow executing as
program", then double-click it, or:

```bash
chmod +x Parallel_Segmented_File_Downloader-1.0-x86_64.AppImage
./Parallel_Segmented_File_Downloader-1.0-x86_64.AppImage
```

**Linux `.deb`** (installs into the system; build it on the Ubuntu version you
will install it on, because it lists that version's package names)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
cd build && cpack -G DEB
sudo apt install ./parallel-segmented-downloader_1.0_amd64.deb
```

It installs the app to `/usr/bin`, its menu entry and icon, and the title font.
`apt` installs libcurl, SQLite and Qt 6 for you (the package lists them).
Remove it with `sudo apt remove parallel-segmented-downloader`.
Build the `.deb` on the Ubuntu version you will install it on.

**Windows `.exe` installer** (on a Windows PC, after the vcpkg steps above, plus
the free [NSIS](https://nsis.sourceforge.io) tool for the installer)

```bat
cmake -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
cd build && cpack -C Release
```

This makes `parallel-segmented-downloader-1.0-win64.exe` (an installer with a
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

Then open **Actions → Build Windows .exe → the latest run → Artifacts** and
download `ParallelSegmentedDownloader-Windows`. Pushing a tag such as `v1.0`
also attaches both files to a GitHub Release. The first run takes about
15 minutes; later runs are faster because Qt and the libraries are cached.

**Where the installed app keeps its files:** downloads go to your `Downloads`
folder and the history to `~/.local/share/Parallel Segmented File Downloader/`
(Windows: `%APPDATA%\Parallel Segmented File Downloader`). Started from the
project folder (which has `data/`), it keeps using `data/` and `downloads/`.

## Running the tests

```bash
./build/test_network     # needs the internet
./build/test_multipart   # needs the internet (parallel split vs single stream)
./build/test_files
./build/test_core
```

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
| [Presentation/README.md](Presentation/README.md) | The 13-slide presentation: link, slide list and source files |
| [Presentation/Slides-Explained.md](Presentation/Slides-Explained.md) | Every slide explained in simple words, and how libcurl helped |

## Future work

Several downloads at the same time, scheduling, a download speed limit,
browser integration, checksum checks, FTP, torrents and other protocols.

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
