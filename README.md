# Personal Download Manager

A desktop download manager in C++17. It downloads files over HTTP/HTTPS with
**libcurl**, can **pause and resume** interrupted transfers, saves files safely
with a `.part` temporary file, and remembers every download in a **SQLite**
database so the list survives closing the program. It ships as both a **Qt
Widgets GUI** and a console program, and builds on Windows and Linux.

## Team and branches

| Branch          | Owner | Folder          | What it adds                                        |
|-----------------|-------|-----------------|-----------------------------------------------------|
| `Networking`    | Saad  | `src/network/`  | libcurl download, **HTTP Range resume**, progress   |
| `File-Handling` | Umais | `src/files/`    | file names, log, **SQLite records**, `.part` files  |
| `Integration`   | Both  | `src/main.cpp`  | console menu joining the two parts                  |
| `Proposed-App`  | Both  | `src/ui/`, `src/core/` | **Qt GUI**: task table, worker thread, pause/resume/cancel |
| `Parallel-Download` | Both | `src/network/MultipartDownloader.*` | **parallel segmented download**: split a file into 4 ranges, download them at once, join them |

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
  ui/TaskTableModel.h/.cpp      shows the queue in a QTableView
  ui/TableDelegates.h/.cpp      editorial cell painting (bars, status, rows)
  ui/Theme.h                    the "warm paper" palette + Qt stylesheet
  ui/MainWindow.h/.cpp          the main window and its toolbar
  main.cpp                      console program (Integration)
  gui_main.cpp                  Qt GUI program (Proposed-App)
assets/fonts/                   bundled Playfair Display (OFL) for the title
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
`ui/Theme.h` (palette + stylesheet) and `ui/TableDelegates.cpp` (row painting);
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

On the `Parallel-Download` branch the GUI downloads each file in **4 parts at the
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

## Build (Linux)

```bash
sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev qt6-base-dev
cmake -B build
cmake --build build

./build/PersonalDownloadManagerGUI     # the Qt GUI (Proposed-App branch)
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

## Running the tests

```bash
./build/test_network     # needs the internet
./build/test_multipart   # needs the internet (parallel split vs single stream)
./build/test_files
./build/test_core
```

## Future work (not in the MVP)

Multiple connections per file, scheduling, a download speed limit, browser
integration, torrents and other protocols.
