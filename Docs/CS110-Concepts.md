# CS110 concepts in Parallel Segmented File Downloader

Where each Fundamentals of Computer Programming topic is used in our code, so
any question in the Q&A can be answered with a real file and line. Line numbers
are for the `main` branch.

## Quick table

| # | Concept | Used? | Example | Where |
|---|---|---|---|---|
| 1 | Variables & data types | ✅ | `uint64_t bytes;` (64-bit byte counts) | `src/common/DownloadResult.h` |
| 2 | Constants | ✅ | `const int kMaxParts = 16;` | `src/network/MultipartDownloader.h:34` |
| 3 | Input / output | ✅ | `cin >> choice`, `getline(cin, line)`, `cout` | `src/main.cpp:166`, `:197` |
| 4 | Selection (`if`, `switch`) | ✅ | `switch (choice)` menu; outcome checks in `doFetch` | `src/main.cpp:204`, `src/network/Downloader.cpp` |
| 5 | Loops (`for`, `while`, `do-while`) | ✅ | menu `do { … } while (choice != 0)`; `for` each part; `while` progress loop | `src/main.cpp:223`, `src/network/MultipartDownloader.cpp:218`, `:320` |
| 6 | Functions & parameters | ✅ | `fetchResumable(url, path, progress)` | `src/network/Downloader.h` |
| 7 | Default arguments | ✅ | `ProgressFn progress = nullptr` | `src/network/Downloader.h:52` |
| 8 | Pass by reference / `const &` | ✅ | `runAttempt(const string& url, …, uint64_t& written, long& status, …)` | `src/network/Downloader.cpp:67` |
| 9 | Arrays & vectors | ✅ | `vector<SegmentJob> jobs(parts);` `vector<thread> threads(parts);` | `src/network/MultipartDownloader.cpp:294`, `:307` |
| 10 | Strings | ✅ | `makeFileName(url, number)` builds a name from a URL | `src/files/FileManager.cpp:81` |
| 11 | Structures | ✅ | `struct DownloadResult`, `struct SegmentJob` | `src/common/DownloadResult.h:13` |
| 12 | Enumerations | ✅ | `enum class DownloadStatus` | `src/files/Database.h:14` |
| 13 | Pointers | ✅ | `void* userData` → `static_cast<WriteTarget*>(userData)`; `CURL* curl` | `src/network/Downloader.cpp:31`, `:83` |
| 14 | **Dynamic memory allocation (DMA)** | ✅ | `new DownloadWorker()`, `new QWidget(this)`, `curl_easy_init()` / `curl_easy_cleanup()` | see below |
| 15 | File handling | ✅ | `ofstream file(outputPath, mode)`, `ifstream meta(...)` | `src/network/Downloader.cpp:77`, `src/network/MultipartDownloader.cpp:272` |
| 16 | Header files & modules | ✅ | `.h` declares, `.cpp` defines; `#ifndef DOWNLOADER_H` guard | `src/network/Downloader.h:5` |
| 17 | Classes & objects | ✅ | `class Database`, `class DownloadQueue` | `src/files/Database.h:42`, `src/core/DownloadQueue.h:13` |
| 18 | Constructor / destructor | ✅ | `Database::~Database()` closes the database | `src/files/Database.cpp:47` |
| 19 | Inheritance | ✅ | `class MainWindow : public QMainWindow` | `src/ui/MainWindow.h:19` |
| 20 | Error handling | ✅ | `error_code ec;`, `cin.clear()`, return codes (`CURLcode`) | `src/files/FileManager.cpp:123`, `src/main.cpp:199` |
| 21 | **Recursion** | ❌ not in our code | see below | — |
| — | Beyond the course | ✅ | threads, `atomic`, lambdas, `std::function`, libcurl, Qt, SQLite | `src/network/MultipartDownloader.cpp:302`, `:311` |

## Dynamic memory allocation (DMA)

Memory is taken from the **heap** at run time, and must be given back.

| Where | Allocated with | Freed by |
|---|---|---|
| The background download worker (`src/ui/MainWindow.cpp:186`) | `worker_ = new DownloadWorker();` | `deleteLater` when its thread ends (`:188`) |
| Every window part: buttons, labels, layouts (`src/ui/MainWindow.cpp:55` onward) | `new QWidget(this)`, `new QLabel(..., parent)` | Qt deletes a child automatically when its **parent** is deleted |
| One libcurl transfer (`src/network/Downloader.cpp:83`) | `CURL* curl = curl_easy_init();` | `curl_easy_cleanup(curl);` (`:119`) |
| The SQLite database (`src/files/Database.cpp:65`) | `sqlite3_open(...)` | `sqlite3_close(...)` in the destructor (`:94`) |
| Lists whose size is only known at run time (`src/network/MultipartDownloader.cpp:294`) | `vector<SegmentJob> jobs(parts);` (the vector uses the heap) | freed automatically when the vector goes out of scope |

**How to say it:** "Each download part, the worker and the window parts are made
at run time with `new` or a library's create function, and every one is freed:
by `delete`/`deleteLater`, by Qt's parent–child ownership, or by the library's
cleanup call. No memory is leaked."

## Recursion

Our code does **not** use recursion. Every repeated job is a loop: the menu, the
parts, the progress updates, the history list. A loop is the right tool here,
because each job is a flat list, not a problem that splits into smaller copies of
itself.

The one place recursion happens is **inside the standard library**:
`fs::create_directories(folder, ec)` (`src/files/FileManager.cpp:124`) makes
every missing folder in a path such as `downloads/2026/images`, working through
the path one parent at a time.

**How to say it:** "We didn't need recursion: our data is flat lists, so loops
are simpler and safer. Creating nested folders is recursive, but the standard
library does that for us."

## Architecture

![Architecture](architecture.png)

- **User interface:** `main.cpp` (console) and `ui/MainWindow` (Qt window).
- **Main logic:** `ui/DownloadWorker` runs downloads on a background thread and
  calls `network/MultipartDownloader` (parallel) or `network/Downloader`
  (single stream). Both use libcurl.
- **File handling:** `files/FileManager` (names, `.part` files) and
  `files/Database` (SQLite history).
- **The contract:** `common/DownloadResult.h` is the one struct the two parts
  share.

## Flowchart: one download

```mermaid
flowchart TD
    A([Start]) --> B[/User enters a link/]
    B --> C{Link empty?}
    C -- yes --> B
    C -- no --> D{Is it a web page?}
    D -- yes --> E{Download anyway?}
    E -- no --> B
    E -- yes --> F
    D -- no --> F[Make a safe file name]
    F --> G{Server supports Range?}
    G -- no --> H[Download in one stream]
    G -- yes --> I[Split into up to 16 parts]
    I --> J[Download each part on its own thread]
    H --> K{Pause pressed?}
    J --> K
    K -- yes --> L[Keep the .part file] --> M([Paused: resume later])
    K -- no --> N{All bytes arrived?}
    N -- no, error --> O[Save the error in history] --> P([Failed])
    N -- yes --> Q[Join the parts and rename .part to the file]
    Q --> R[Save to SQLite history]
    R --> S([Completed])
```
