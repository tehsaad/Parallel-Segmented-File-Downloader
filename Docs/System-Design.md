# System Design Document

**Project:** Parallel Segmented File Downloader (CS110, SEECS, NUST)

This is SDLC step 2 (System Design): architecture, data flow, interface
design and flowcharts.

---

## 1. Architecture

![Architecture and data flow](architecture.png)

The app has five layers. Each folder is one module:

| Module | Folder | Owner | Job |
|--------|--------|-------|-----|
| Shared contract | `src/common/DownloadResult.h` | Both | One struct that the network part returns and the file part saves. The two parts only talk through it. |
| Networking | `src/network/` | Saad | libcurl downloads, HTTP Range resume, parallel parts, stall timeout, web-page check. |
| File handling | `src/files/` | Umais | File names, `.part` files, log file, SQLite history. |
| Core | `src/core/` | Both | `DownloadTask` (one download's state) and `DownloadQueue` (the list). No Qt, no curl, so it is easy to test. |
| User interface | `src/ui/`, `src/main.cpp`, `src/gui_main.cpp` | Both | Qt window and the console menu. |

## 2. Data flow (one download)

```mermaid
flowchart LR
    U[User types URL] --> UI[MainWindow / console menu]
    UI --> Q[DownloadQueue adds a DownloadTask]
    Q --> W[DownloadWorker on a background thread]
    W --> N[fetchParallel / fetchResumable<br/>libcurl]
    N -->|bytes| P[.part file or segment files]
    N -->|DownloadResult| F[FileManager: finalizePart + appendLog]
    F --> D[(SQLite downloads.db)]
    W -->|progress signal| UI
```

## 3. Flowchart: parallel segmented download

```mermaid
flowchart TD
    A[Start: URL + save path] --> B[Probe server:<br/>ask for byte 0-0]
    B --> C{Answer is 206<br/>and size known?}
    C -- No --> S[Single stream download<br/>fetchResumable]
    C -- Yes --> D[Split size into N parts<br/>N up to 16, each at least 1 MiB]
    D --> E[Start one std::thread per part<br/>each asks for its own Range]
    E --> F{All parts OK?}
    F -- No --> G[Keep segment files + .meta<br/>status = Paused/Failed]
    F -- Yes --> H[Join parts into one file]
    H --> I[Delete segment files]
    S --> J[Rename .part to final name]
    I --> J
    J --> K[Save record in SQLite + log]
    K --> L[End]
```

## 4. Flowchart: pause and resume

```mermaid
flowchart TD
    A[User clicks Pause] --> B[Set abort flag<br/>std::atomic bool]
    B --> C[curl progress callback returns non-zero<br/>transfer stops]
    C --> D[Partial data stays on disk<br/>status = Paused in database]
    D --> E[User clicks Resume<br/>or app restarts]
    E --> F[Read size already on disk]
    F --> G[Ask server for Range: bytes=size-]
    G --> H{Server answers 206?}
    H -- Yes --> I[Append the rest]
    H -- No, 200 --> J[Start the file again from 0]
    I --> K[Complete]
    J --> K
```

## 5. Database design

One table, `downloads`, in `downloads.db`:

| Column | Meaning |
|--------|---------|
| id | unique number |
| url | the link |
| file_name | the saved name |
| save_path | full path on disk |
| bytes | bytes downloaded so far |
| total_bytes | full size (0 if unknown) |
| status | Queued / Downloading / Paused / Completed / Failed |
| error | reason when it failed |
| created_at, updated_at | when the row was added / last changed |

## 6. Interface design

**GUI (Qt):** a sidebar with four pages (`src/ui/Pages.h`):

| Page | What it shows |
|------|---------------|
| Downloads | The active download, the download history and recent activity. Top bar: New download, Resume all, Pause all. |
| Download details | One download in full, with each parallel part (segment) and its progress. |
| Queue | What is waiting, active, paused, finished or failed. |
| Settings | The options. Features this version can't do yet are shown but turned off. |

A new download starts by itself when nothing else is running. The title uses
the Playfair Display font. The pages only show data and send signals;
`MainWindow` does the actual work.

**Console:** a numbered menu:

```
1. Download a single URL
2. Add a URL to the list
3. Show the URL list
4. Download every URL in the list
5. Show download history (database)
6. Resume paused / failed downloads
0. Exit
```

## 7. Threads

- **GUI thread:** draws the window. It never downloads, so it never freezes.
- **Worker thread (`QThread`):** runs one download at a time from the queue.
- **Segment threads (`std::thread`):** one per part, inside `fetchParallel`.
  They share a byte counter (`std::atomic<uint64_t>`) and a stop flag
  (`std::atomic<bool>`).
