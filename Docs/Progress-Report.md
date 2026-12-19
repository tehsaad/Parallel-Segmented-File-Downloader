# Milestone 2: Progress Report

**Project:** Parallel Segmented File Downloader
**Course:** CS110 Fundamentals of Computer Programming, SEECS, NUST
**Instructor:** Dr. Shah Khalid
**Team:** Saad Rizwan, Hafiz Muhammad Umais Amjad
**Repository:** https://github.com/tehsaad/Parallel-Segmented-File-Downloader

---

## 1. Summary of the approved project

A desktop download manager in C++17. It downloads files over HTTP/HTTPS,
splits a file into parts that download at the same time, can pause and
resume, and keeps a history of all downloads in a SQLite database.

Planned functionality: single and list downloads, resume after failure,
parallel parts, a desktop GUI, a download history, and a log file.
Full list: [SRS.md](SRS.md).

## 2. Development work completed so far

Work started on 24 Nov 2026. The repository has more than 40 commits.

| Stage | What was done |
|-------|---------------|
| Setup | Git repo, CMake build, folder layout, shared `DownloadResult` contract. |
| Networking (Saad) | libcurl download, HTTP Range resume, pause (abort), parallel download (first 4 parts, now up to 16), stall timeout, web-page check. |
| File handling (Umais) | URL list file, safe file names, log file, `.part` files, SQLite history. |
| Console app | Menu that joins both parts. |
| GUI | Qt window with a task table, background worker thread, pause / resume / cancel, speed, "Save as" name. |
| Packaging | `.deb`, AppImage, Windows installer setup (CPack + NSIS) and a GitHub Actions workflow for the Windows build. |
| Docs | Developer guide (PDF), libcurl study guide, architecture diagram, CS110 concepts table, SRS, System Design, Testing. |

## 3. Implementation status of modules

| Module | Folder | Status |
|--------|--------|--------|
| Shared contract | `src/common/` | Done |
| Networking | `src/network/` | Done |
| File handling | `src/files/` | Done |
| Core (task + queue) | `src/core/` | Done |
| Console app | `src/main.cpp` | Done |
| Qt GUI | `src/ui/`, `src/gui_main.cpp` | Done |
| Tests | `tests/` | Done (offline tests pass; network tests need internet) |
| Windows installer | `packaging/`, `.github/workflows/` | Set up, not yet tested on a Windows PC |

## 4. Programming concepts implemented

The full table with file and line numbers is in
[CS110-Concepts.md](CS110-Concepts.md). In short:

| Concept | Practical use in the app |
|---------|--------------------------|
| Variables, constants, data types | 64-bit byte counts (`uint64_t`) so files over 4 GB work; `kMaxParts = 16`. |
| Input / output | Console menu with `cin` / `cout`. |
| Selection and loops | `switch` menu; loops over parts, URLs and history rows. |
| Functions, references, default arguments | `fetchResumable(url, path, progress = nullptr)`. |
| Arrays / vectors, strings | List of parts and threads; building file names from URLs. |
| Structures, enums | `DownloadResult`, `SegmentJob`; `enum class DownloadStatus`. |
| Pointers and dynamic memory | libcurl handles, callback `void*` data, Qt widgets made with `new`. |
| File handling | `.part` files, log file, URL list, segment files. |
| Classes, constructor/destructor, inheritance | `Database`, `DownloadQueue`; destructor closes the DB; `MainWindow : QMainWindow`. |
| Error handling | Return codes, error messages, `cin.clear()`, `error_code`. |
| Beyond the course | Threads, `std::atomic`, lambdas, `std::function`, external libraries. |

## 5. Challenges and how we solved them

| Challenge | Solution |
|-----------|----------|
| Two members working on different parts at the same time | Separate Git branches (`Networking`, `File-Handling`, `GUI`) and one shared struct, `DownloadResult`, as the only link between them. |
| Download starts again from zero after a failure | HTTP Range requests: ask the server only for the missing bytes. |
| Half-finished files looked like full ones | Write to `name.part` and rename only when complete. |
| GUI froze during a download | Moved the download to a background `QThread`; it sends progress with signals. |
| App crashed on files of 2 GB or more | Changed all byte counts to 64-bit (`uint64_t`). |
| Download hung forever on a dead connection | Stall timeout: stop if less than 1 byte/s for 60 s. |
| Users pasted web-page links by mistake | Check the `Content-Type` first and warn if it is HTML. |
| App hung when closing during a download | Ask the worker to stop and wait for its thread before closing. |
| Same file name used twice | `uniquePath()` adds a number to the name. |

## 6. Remaining tasks and plan

| Task | Who |
|------|-----|
| Run the network tests on a normal internet connection and record the results in [Testing.md](Testing.md) | Saad |
| Test the Windows installer on a real Windows PC | Both |
| Practise the demo and the presentation; each member explains the other's module too | Both |
| Write the final report ([Final-Report.md](Final-Report.md)) and submit the GitHub link on LMS | Both |
