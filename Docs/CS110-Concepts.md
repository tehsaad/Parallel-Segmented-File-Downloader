# CS110 topics in Parallel Segmented File Downloader

This file follows the **CS110 course outline, week by week**. For each lecture
topic it says if our code uses it, and where (file and line on the `main`
branch). Use it to answer "where did you use X?" in the viva.

✅ used · 🟡 partly / only through a library · ❌ not used

## Summary

| | Count |
|---|---|
| ✅ Used | 38 of 42 lectures |
| 🟡 Partly | 2 (L27 searching yes / sorting no; L31 2-D arrays) |
| ❌ Not used | 2 (L32 matrix algebra; L38 pointer arithmetic written as `p + i`) |

Lectures 22–24 (revision), the mid-semester break and Week 17 have no topic of their own.

The topics we did not use are explained at the end, with a short answer for
the viva.

---

## Weeks 1–2: Basics

| Lecture | Topic | | Where in our code |
|---|---|---|---|
| 1 | Introduction to programming | ✅ | The whole project |
| 2 | IDEs | ✅ | VS Code + CMake (`.vscode/`, `CMakeLists.txt`) |
| 3 | Structure of a C++ program | ✅ | `#include`, `using namespace std;`, `int main()` in `src/main.cpp:170` |
| 4 | Variables, data types, input/output | ✅ | `uint64_t bytes` (`src/common/DownloadResult.h:13`); `cin >> choice` (`src/main.cpp:197`); `getline(cin, line)` (`:166`); `cout` (`:30`) |
| 5 | Arithmetic operators, **modulo** | ✅ | `(s % 3600) / 60` turns seconds into minutes left (`src/ui/Widgets.cpp:316`) |
| 6 | Expressions and precedence | ✅ | `(bytes * 100) / totalBytes` for the percent (`src/core/DownloadTask.h:37`); `i * chunk` part start (`src/network/MultipartDownloader.cpp:298`) |

## Weeks 3–5: Control structures

| Lecture | Topic | | Where in our code |
|---|---|---|---|
| 7 | Algorithms, flowchart, pseudocode | ✅ | Flowcharts in [System-Design.md](System-Design.md) and at the end of this file |
| 8 | Decision making | ✅ | `if (!db.open(DB_FILE))` (`src/main.cpp:179`) |
| 9 | if-else, else-if, switch, **ternary** | ✅ | `else if` (`src/ui/MainWindow.cpp:434`); ternary `status == 206 ? size * nitems : 0` (`src/network/MultipartDownloader.cpp:72`) and last part's length (`:299`) |
| 10 | `while` loop | ✅ | Read the URL file line by line: `while (getline(in, line))` (`src/files/FileManager.cpp:36`) |
| 11 | `do-while` loop | ✅ | The console menu `do { … } while (choice != 0);` (`src/main.cpp:186–223`) |
| 12 | `for` loop | ✅ | Plan each part `for (int i = 0; i < parts; ++i)` (`src/network/MultipartDownloader.cpp:295`) |
| 13 | Nested loops | ✅ | History table padding (`src/main.cpp:143–145`); pixel grid `for y` / `for x` (`src/ui/Widgets.cpp:37–40`) |
| 14 | `break` and `continue` | ✅ | `if (cin.eof()) break;` (`src/main.cpp:198`); `continue` to skip rows (`src/ui/Pages.cpp:368`) |
| 15 | `switch` statement | ✅ | Menu `switch (choice)` with `default:` for wrong input (`src/main.cpp:204`) |

## Weeks 6–7: Functions

| Lecture | Topic | | Where in our code |
|---|---|---|---|
| 16 | Modular / procedural programming | ✅ | Each module is its own `.h`/`.cpp` pair: `network/`, `files/`, `core/`, `ui/` |
| 17 | User-defined vs library functions | ✅ | Ours: `makeFileName()` (`src/files/FileManager.cpp:81`). Library: `tolower()`, `isspace()` (`src/network/MultipartDownloader.cpp:39`, `:116`), `curl_easy_perform()` |
| 18 | Function definition and use | ✅ | `fetchResumable()` declared in `src/network/Downloader.h:50`, defined in `Downloader.cpp`, called from `src/main.cpp` |
| 19 | Prototype, return value, parameters | ✅ | Prototype `static string askLine(const string& prompt);` before its definition (`src/main.cpp:80`); default argument `progress = nullptr` (`src/network/Downloader.h:52`) |
| 20 | Scope: local vs global | ✅ | Global constants `URL_FILE`, `LOG_FILE`, `DB_FILE` (`src/main.cpp:21–23`); local `int choice = 0` inside `main` (`:185`) |
| 21 | Call by value and by reference | ✅ | By value: `int number` in `makeFileName` (`src/files/FileManager.cpp:81`). By reference: `uint64_t& written, long& status` in `runAttempt` (`src/network/Downloader.cpp:67`) |

## Weeks 10–13: Arrays, recursion, strings, enums

| Lecture | Topic | | Where in our code |
|---|---|---|---|
| 25 | Introduction to arrays | ✅ | `const char* navNames[] = {"Downloads", …}` (`src/ui/MainWindow.cpp:208`); `char buffer[32]` (`src/files/FileManager.cpp:25`) |
| 26 | Indexing and accessing elements | ✅ | `navNames[i]` (`src/ui/MainWindow.cpp:211`); `jobs[i].start = …` (`src/network/MultipartDownloader.cpp:298`) |
| 27 | Searching and sorting | 🟡 / ❌ | **Searching** ✅: linear search for a download by id, `DownloadQueue::indexOfId()` (`src/core/DownloadQueue.h:25`). **Sorting** ❌: SQLite sorts the history for us with `ORDER BY id DESC` (`src/files/Database.cpp:173`), so we never write our own sort |
| 28–30 | Recursion | ✅ | `clearLayout()` calls itself to clear a layout inside a layout (`src/ui/Pages.cpp:109–112`). The base case is "no more items": the `while` loop ends |
| 31 | Multidimensional arrays | 🟡 | No `int a[3][4]`, but a 2-D pixel grid is walked with nested loops (`src/ui/Widgets.cpp:37–40`) |
| 32 | Matrix algebra with 2-D arrays | ❌ | Not needed: a downloader does no matrix maths |
| 33 | Character arrays and strings | ✅ | `std::string` everywhere (`makeFileName`, `src/files/FileManager.cpp:81`); one real char array `char buffer[32]` filled by `strftime` (`:25–26`) |
| 34–35 | Text processing with built-in libraries | ✅ | `substr()` (`src/files/FileManager.cpp:20`), `find()`, `tolower()`, `isspace()`; replace bad characters in a file name `for (char& c : name)` (`:97`) |
| 36 | Enums | ✅ | `enum class DownloadStatus { Queued, Downloading, Paused, Completed, Failed }` (`src/files/Database.h:14`) |

## Weeks 14–16: Pointers, structures, files

| Lecture | Topic | | Where in our code |
|---|---|---|---|
| 37 | Pointers: define, initialise, operators | ✅ | `CURL* curl = curl_easy_init();` (`src/network/Downloader.cpp:83`); `void*` cast back `static_cast<WriteTarget*>(userData)` (`:31`); `&now` and `&db` with the address operator |
| 38 | Pointer arithmetic | ❌ | Not written as `p + i` or `p++`, see below |
| 39 | Dynamic memory (heap vs stack) | ✅ | `new DownloadWorker()` freed by `deleteLater` (`src/ui/MainWindow.cpp:130–132`); `delete it;` (`src/ui/Pages.cpp:113`); details below |
| 40 | Pointers and arrays | ✅ | A row pointer used like an array: `const QRgb* src = …scanLine(y);` then `src[x]` (`src/ui/Widgets.cpp:38–41`); the array `buffer` passed to `strftime` as a pointer (`src/files/FileManager.cpp:26`); `prefix[i]` on a `const char*` (`src/network/MultipartDownloader.cpp:37`) |
| 41–42 | Structures | ✅ | `struct DownloadResult` (`src/common/DownloadResult.h:13`), `struct SegmentJob` (`src/network/MultipartDownloader.cpp:125`), `struct DownloadTask` with member functions (`src/core/DownloadTask.h`) |
| 43 | Basic file handling | ✅ | `.part` files, log file, URL list, segment files (`src/files/FileManager.cpp`) |
| 44 | Reading from a file | ✅ | `ifstream in(path); while (getline(in, line))` (`src/files/FileManager.cpp:32–36`); `ifstream meta(...)` (`src/network/MultipartDownloader.cpp:272`) |
| 45 | Writing to a file | ✅ | `ofstream out(logPath, ios::app)` adds to the log (`src/files/FileManager.cpp:52`); join parts `out << in.rdbuf()` (`src/network/MultipartDownloader.cpp:216–221`) |

## Beyond the outline (extra, not in CS110)

| Topic | Where |
|---|---|
| Classes, constructor and destructor | `class Database`, `Database::~Database()` closes the DB (`src/files/Database.h:42`, `Database.cpp:47`) |
| Inheritance and virtual functions | `class PageBase : public QWidget` with `virtual void rebuild() = 0;` and `override` in each page (`src/ui/Pages.h:54–83`) |
| Threads and atomics | `vector<thread> threads(parts)`, `atomic<uint64_t> downloaded` (`src/network/MultipartDownloader.cpp:302–311`) |
| Lambdas and `std::function` | `thread([&, i]() { … })` (`:311`); `using ProgressFn = std::function<…>` (`src/network/Downloader.h:25`) |
| External libraries | libcurl (HTTP), Qt 6 (GUI), SQLite (database) |

---

## Dynamic memory allocation (DMA)

Memory is taken from the **heap** at run time and must be given back.
Normal local variables (like `int choice`) live on the **stack** and are freed
automatically when the function ends.

| Where | Allocated with | Freed by |
|---|---|---|
| The background download worker (`src/ui/MainWindow.cpp:130`) | `worker_ = new DownloadWorker();` | `deleteLater` when its thread ends (`:132`) |
| Window parts: labels, buttons (`src/ui/MainWindow.cpp:174` onward) | `new QLabel(side)` | Qt deletes a child when its **parent** is deleted |
| Rows removed from a page (`src/ui/Pages.cpp:113`) | `new …` | `delete it;` |
| One libcurl transfer (`src/network/Downloader.cpp:83`) | `curl_easy_init()` | `curl_easy_cleanup(curl);` (`:119`) |
| The SQLite database (`src/files/Database.cpp:65`) | `sqlite3_open(...)` | `sqlite3_close(...)` |
| Lists sized at run time (`src/network/MultipartDownloader.cpp:294`) | `vector<SegmentJob> jobs(parts);` (the vector uses the heap) | freed when the vector goes out of scope |

**Viva answer:** "The worker, the window parts and each libcurl transfer are
made at run time on the heap, and each one is freed: by `delete` /
`deleteLater`, by Qt's parent–child rule, or by the library's cleanup call."

## Recursion

```cpp
static void clearLayout(QLayout* l) {              // src/ui/Pages.cpp:109
    while (QLayoutItem* it = l->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        if (QLayout* c = it->layout()) clearLayout(c);   // calls itself
        delete it;
    }
}
```

A page's layout can hold smaller layouts, which can hold even smaller ones.
`clearLayout` empties one layout, and when it finds a layout inside, it calls
**itself** on that smaller layout. It stops when a layout has no items left
(the base case). The standard library also uses recursion for us in
`fs::create_directories` (`src/files/FileManager.cpp:124`), which makes every
missing parent folder.

**Viva answer:** "Recursion is in `clearLayout`: a layout can contain layouts,
so the function calls itself on each inner one until nothing is left."

## Topics we did not use, and why

| Topic | Why not | Viva answer |
|---|---|---|
| **Sorting** (L27) | SQLite already returns the history in order. | "The database gives us sorted rows, so we didn't need our own sort." |
| **Matrix algebra** (L32) | No maths on tables of numbers in this app. | "A downloader has no matrices." |
| **Pointer arithmetic** (L38) | We use `vector`, `string` and indexes like `jobs[i]`, which are safer than `p + i`. | "Indexing does the same job with fewer bugs. `src[x]` on a pointer (`Widgets.cpp:41`) is really `*(src + x)`, pointer arithmetic underneath." |
| **2-D arrays** (L31, partly) | No `int a[r][c]` table needed. | "The closest is the pixel grid walked with nested loops in `Widgets.cpp`." |

## Architecture

![Architecture](architecture.png)

- **User interface:** `main.cpp` (console) and `ui/MainWindow` with four pages:
  Downloads, Download details, Queue and Settings (`ui/Pages.h`).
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
