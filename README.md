# Personal Download Manager  (console MVP)

A command-line download manager in C++17. It reads URLs from the keyboard or
from `data/urls.txt`, downloads each one with **libcurl**, saves it in
`downloads/`, and can **resume** an interrupted download (it writes to a
`.part` file first). Every download is recorded in a **SQLite** database
(`data/downloads.db`), so the history and any paused downloads survive closing
the program. It builds on both Windows and Linux.

(The full Qt desktop GUI lives on the `Proposed-App` branch.)

## Team and branches

| Branch          | Owner | Folder          | What it does                                  |
|-----------------|-------|-----------------|-----------------------------------------------|
| `Networking`    | Saad  | `src/network/`  | Downloads one URL to one file with libcurl    |
| `File-Handling` | Umais | `src/files/`    | Reads `urls.txt`, names files, writes the log |
| `Integration`   | Both  | `src/main.cpp`  | Menu that joins the two parts                 |

Both parts only talk to each other through `src/common/DownloadResult.h`.
Do not change that file on your own branch.

## Folder layout

```
src/
  common/DownloadResult.h     shared struct (the contract)
  network/Downloader.h/.cpp   Part A: libcurl
  files/FileManager.h/.cpp    Part B: file handling
  main.cpp                    Integration: menu (Integration branch only)
tests/
  test_network.cpp            tests Part A alone
  test_files.cpp              tests Part B alone with a fake DownloadResult
data/urls.txt                 input list of URLs
data/log.txt                  created by the program
downloads/                    downloaded files go here
```

## Request flow

1. `main.cpp` gets a URL from the user or from `loadUrls("data/urls.txt")`.
2. `makeFileName(url, n)` turns the URL into a safe file name.
3. `fetch(url, "downloads/<name>")` opens the output file, then libcurl:
   `curl_easy_init` → `curl_easy_setopt` (URL, write callback, redirects,
   timeouts) → `curl_easy_perform`. Each chunk libcurl receives goes to the
   write callback, which writes it straight into the file.
4. `curl_easy_getinfo(CURLINFO_RESPONSE_CODE)` reads the HTTP status, and
   `curl_easy_cleanup` frees the handle. A `DownloadResult` is returned.
5. `appendLog(result, "data/log.txt")` appends one line to the log.

## Build

### Linux

```bash
sudo apt install build-essential cmake libcurl4-openssl-dev libsqlite3-dev
cmake -B build
cmake --build build
./build/PersonalDownloadManager
```

### Windows (Visual Studio + vcpkg)

```bat
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install curl:x64-windows sqlite3:x64-windows

cmake -B build -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Debug
build\Debug\PersonalDownloadManager.exe
```

Run the program from the project folder so it finds `data/` and `downloads/`.

On a part branch, the same commands build `test_network` or `test_files`
instead of the full program.

## Future work (not in the MVP)

Multiple connections per file, scheduling, a download speed limit, browser
integration, torrents and other protocols.
