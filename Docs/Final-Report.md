# Final Project Report

**Project:** Parallel Segmented File Downloader
**Course:** CS110 Fundamentals of Computer Programming, SEECS, NUST
**Instructor:** Dr. Shah Khalid
**Team:** Saad Rizwan (networking), Hafiz Muhammad Umais Amjad (file handling)
**Source code:** https://github.com/tehsaad/Parallel-Segmented-File-Downloader

---

## 1. Introduction

Parallel Segmented File Downloader is a desktop download manager written in
C++17. It has a Qt window and a console version. It downloads files over
HTTP/HTTPS, splits one file into up to 16 parts that download at the same
time, can pause and resume, and remembers every download in a SQLite database.

## 2. Problem statement

On a slow or unstable connection, large downloads often fail. A normal
download then starts again from zero, uses only one connection, and keeps
no lasting record. This wastes time and data.

## 3. Objectives

1. Download files over HTTP/HTTPS with libcurl.
2. Resume an interrupted download from where it stopped.
3. Make downloads faster by downloading parts in parallel.
4. Never leave a broken file that looks complete.
5. Keep a history of downloads that survives closing the app.
6. Give an easy GUI that does not freeze, plus a console version.
7. Handle wrong input and network errors without crashing.

## 4. Requirements and system design

- Requirements (functional, non-functional, input validation):
  [SRS.md](SRS.md)
- Architecture, data flow, flowcharts, database and interface design:
  [System-Design.md](System-Design.md)

![Architecture](architecture.png)

## 5. Major modules and implemented features

| Module | Main files | Features |
|--------|-----------|----------|
| Networking | `Downloader.cpp`, `MultipartDownloader.cpp` | Single download, HTTP Range resume, up to 16 parallel parts (at least 1 MiB each), fallback to one stream, pause/abort, 60 s stall timeout, web-page warning. |
| File handling | `FileManager.cpp`, `Database.cpp` | Safe and unique file names, `.part` files, log file, URL list, SQLite history (add, update, load, remove). |
| Core | `DownloadTask.h`, `DownloadQueue.h` | State of one download (percent, status) and the queue of downloads. |
| GUI | `MainWindow.cpp`, `DownloadWorker.cpp`, `TaskTableModel.cpp` | Task table with progress, speed and size; Add / Pause / Resume / Cancel / Remove; choose folder; background thread. |
| Console | `main.cpp` | Numbered menu: single download, URL list, history, resume. |
| Packaging | `CMakeLists.txt`, `packaging/` | `.deb`, AppImage, Windows installer setup. |

## 6. Programming concepts used

Every CS110 topic, with an example and the exact file and line, is listed in
[CS110-Concepts.md](CS110-Concepts.md). Main examples:

- **Data types and constants:** `uint64_t` byte counts, `const int kMaxParts = 16`.
- **Selection and loops:** `switch` menu, `do-while` menu loop, `for` loop over parts.
- **Functions:** parameters by value and by `const &`, default arguments.
- **Arrays / vectors and strings:** `vector<thread>`, building file names.
- **Structures and enums:** `DownloadResult`, `enum class DownloadStatus`.
- **Pointers and dynamic memory:** `CURL*` handles, `new DownloadWorker()`, freed by cleanup calls and `deleteLater`.
- **File handling:** `ifstream` / `ofstream` for the log, URL list and parts.
- **Classes and OOP:** `Database`, `DownloadQueue`, destructor, `MainWindow : public QMainWindow`.
- **Error handling:** return codes, error messages, `cin.clear()`.
- **Beyond the course:** threads, `std::atomic`, lambdas, Qt signals and slots, SQLite.

### Course learning outcomes

The course outline lists these outcomes:

| Outcome (from the course outline) | How this project meets it |
|-----------------------------------|---------------------------|
| PLO-2: Understand the syntax and semantics of different programming constructs | Uses all main C++ constructs (see the concepts table above). |
| PLO-3: Solve a given real-world problem by applying programming concepts | Solves failed and slow downloads with resume and parallel parts. |
| PLO-5: Build a program and its documentation using an IDE and supporting tools | VS Code, CMake, Git/GitHub, tests, packaging, and the documents in `Docs/`. |
| PLO-6: Perform effectively as an individual and as a team member | Each member owned one module on their own branch; the two parts were joined through one shared struct. |

## 7. Input validation and error handling

| Situation | What the app does |
|-----------|-------------------|
| Letters typed in the menu | `cin.clear()` and "Please enter a number from the menu." |
| Empty URL | Ignored, nothing downloaded. |
| Link is a web page | Asks the user before downloading. |
| Bad "Save as" name | Falls back to the automatic name. |
| Name already used | A number is added (`uniquePath`). |
| HTTP error (404, 500) | Status Failed, reason saved in history and log. |
| No internet / unknown host | Status Failed with the libcurl message. |
| Connection stalls | Stopped after 60 s with less than 1 byte/s. |
| Server ignores Range | Falls back to one normal stream. |
| Database cannot open | Prints the reason and exits cleanly. |

## 8. Testing and results

Full details: [Testing.md](Testing.md).

- **Unit tests:** `test_core` (19/19 passed), `test_files` (36/36 passed).
- **Integration tests:** `test_network` and `test_multipart` need the
  internet. They could not run on our test sandbox (it blocks outside
  websites), so they must be run on a normal PC.
- **System testing:** done by hand with the GUI and the console (steps in
  Testing.md).

## 9. Limitations

- Parallel parts only work when the server supports HTTP Range.
- The GUI runs one download at a time (but splits it into parts).
- No speed limit, scheduling or browser integration.
- The Windows installer has not been tested on Windows yet.
- The network tests depend on outside websites.
- No automatic GUI tests.

## 10. Team contributions

| Member | Main work | Shared work |
|--------|-----------|-------------|
| Saad Rizwan | `src/network/`: libcurl, HTTP Range resume, parallel parts, stall timeout, web-page warning | GUI (`src/ui/`), core (`src/core/`), console app, tests, packaging, docs |
| Hafiz Muhammad Umais Amjad | `src/files/`: file names, `.part` files, log, SQLite history | GUI (`src/ui/`), core (`src/core/`), console app, tests, docs |

Every member must be able to explain the **whole** app, not only their own
part. Before the viva, each member should be able to answer:

1. What is an HTTP Range request, and how does resume use it? (`Downloader.cpp`)
2. How is a file split into parts, and how are the parts joined? (`MultipartDownloader.cpp`)
3. Why do we write a `.part` file first? (`FileManager.cpp`)
4. What is stored in the database, and when is it updated? (`Database.cpp`)
5. Why does the GUI use a background thread? (`DownloadWorker.cpp`)
6. What is `DownloadResult` and why do both parts share it? (`DownloadResult.h`)

## 11. Conclusion

The app meets the objectives: it downloads files, resumes after failures,
speeds up downloads with parallel parts, keeps files safe with `.part` files,
and saves a full history. It uses the main CS110 concepts in practice, and
the project followed the SDLC steps: requirements (SRS), design, coding,
testing and deployment (installers).

## 12. Future enhancements

- Run several downloads at the same time.
- Download speed limit and scheduling (download at night).
- Browser extension to send links to the app.
- More protocols (FTP, torrents).
- Check files with a checksum (SHA-256) after downloading.

## 13. Acknowledgements and references

The libraries, font and tools we used are credited in the README
(**Dependencies** and **Acknowledgements** sections).

- We used **Claude** (an AI assistant by Anthropic) for help with explaining
  concepts, debugging, writing documentation and reviewing code. We checked
  and understand all of the code and documents in this repository.

Main references:

- libcurl manual: https://curl.se/libcurl/
- Everything curl: https://everything.curl.dev/
- MDN, HTTP range requests: https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Range_requests
- Qt 6 documentation: https://doc.qt.io/qt-6/
- SQLite documentation: https://www.sqlite.org/docs.html
- cppreference (C++ standard library): https://en.cppreference.com/
