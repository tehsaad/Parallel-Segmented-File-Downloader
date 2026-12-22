# Every slide explained

Simple notes for presenting. For each slide: **why it is there** and **what it
means**. The last section explains how libcurl helped us.

---

## 1 · Title

**Why:** the brief asks for a title slide.
**Means:** the project name, the two of us, and the course. The coloured
ball is the logo: four quarters = four parts of one file.
"One file. Four connections. Resume from any byte." is the whole project in
one line.

## 2 · What we built, and why

**Why:** the brief asks for Introduction and Motivation. They were saying the
same thing, so they share one slide.

**Means:** each row is a real problem and the feature that fixes it.

- **Connection drops? Resume from the exact byte.** The half file stays on
  disk. Next time we ask the server only for the bytes we don't have
  (an HTTP *Range* request), so nothing is downloaded twice.
- **One stream is slow? 4 parts at once.** The file is cut into 4 pieces and
  4 threads download them together.
- **Link is a web page? The app warns you first.** We ask the server what
  type the link is. If it says `text/html`, it's a page, not a file.
- **App closed? SQLite remembers every download.** The list is saved in a
  small database file, so it is still there after a restart.
- **Two apps:** the console menu (`main.cpp`) and the Qt window.

The four numbers around the ball:

| Number | Meaning |
|--------|---------|
| 4 | connections on one file (`MultipartDownloader.cpp`) |
| 60 s | if no data arrives for 60 seconds, we stop and keep the bytes (`CURLOPT_LOW_SPEED_TIME`) |
| 64-bit | sizes are `uint64_t`, so files over 4 GB work |
| 0 B | bytes downloaded twice, thanks to resume |

## 3 · What it's made of (tools and technologies)

**Why:** the brief asks for tools and technologies.

| Tool | What it does for us |
|------|---------------------|
| **libcurl** | talks to the internet: HTTP/HTTPS, Range requests, timeouts |
| **Qt 6 Widgets** | the desktop window; `QThread` keeps the window from freezing |
| **SQLite 3** | one small database file with the download history |
| **C++17** | the language of both apps; `std::thread` and atomics for the 4 parts |
| **CMake** | one build file that builds on Linux and Windows |
| **Git & GitHub** | one branch per part: Networking, File-Handling, GUI, main |
| **VS Code** | editing, building, debugging |

Colour code used on every slide: **orange = networking, gold = threads,
teal = disk, green = user interface.**

## 4 · Three layers, one flow (system architecture)

**Why:** the brief asks for a system architecture diagram.

**Means:** the program is split into three layers. Each layer only talks to
the one next to it.

1. **User interface** – the console app and the Qt window. Both hand the job
   to the **Download worker**, so there is one starting point.
2. **Main logic** – the **Parallel engine** splits the file and runs the
   threads. If the server can't send pieces, the plain **Downloader** does it
   in one stream. Both use **libcurl**.
3. **File handling** – the **File manager** joins the parts and renames the
   `.part` file. **SQLite** remembers it. **Disk** is where bytes land.

The dots moving from the **Web server** into libcurl are the 4 byte ranges
arriving at the same time.

`common/DownloadResult.h` is the "contract": a small struct
(url, ok, bytes, error) that the networking and file parts both use, so the
two halves could be built separately.

## 5 · One download, start to finish (flowchart)

**Why:** the brief asks for a flow diagram; this shows the decisions.

**Means:** follow one link:

1. Paste a link.
2. **Empty or a web page?** Yes → stop, or warn.
3. **Range supported?** No → download as one stream.
4. Yes → split into up to 4 parts.
5. One thread per part.
6. **All bytes arrived?** No → the `.part` files are kept, resume later.
7. Yes → join the parts and rename.
8. Save to SQLite.
9. Completed ✓

Rounded = start/end, diamond = decision, box = step, red = error path.

## 6 · Ask, split, download, join

**Why:** it is the heart of the project, shown step by step.

| Step | In simple words | Code |
|------|-----------------|------|
| 1 Probe | Ask the server how big the file is and if it can send pieces | `probe()` asks for byte 0 only |
| 2 Split | Cut the file into 4 equal pieces | `Range: a-b` for each piece |
| 3 Download | 4 workers download the 4 pieces at the same time | `runSegment()`, one libcurl handle per thread |
| 4 Join | Put the pieces together in order | `combine()` appends `.part.0` … `.part.3` |
| 5 Finish | Give the file its real name, save it in history | `finalizePart()` |

If the server can't send pieces, we download it as one piece.

## 7 · Two parts, one contract (work distribution)

**Why:** the brief asks who did what.

- **Saad Rizwan – networking and integration:** the libcurl downloader
  (one stream, pause and resume), the parallel engine (threads, Range),
  connecting everything in the console app and the GUI worker, and testing the
  hard cases (2 GB, 4 GB, stalled servers).
- **Hafiz Muhammad Umais Amjad – file handling:** file names and folders,
  `.part` files, no overwrites (`file(1).zip`, `file(2).zip`), the SQLite
  history, URL list, download log and file tests.
- **Together:** the Qt GUI.
- **The contract:** `DownloadResult`, the struct both halves agreed on.

## 8 · The app, live (demonstration)

**Why:** the brief asks for a demo.

Switch to the real app and do the 6 steps:

1. Add URL – paste a download link.
2. Watch four parts download together.
3. Pause – every byte stays on disk.
4. Resume – it continues from the same byte.
5. Close and reopen – the history is still there.
6. Try a bad link – it shows "Failed" with the reason.

Have a file of a few hundred MB ready, and one broken link.

## 9 · Built for a messy network and bad input (reliability and errors)

**Why:** the course asks for input validation and error handling. This shows
we thought about what goes wrong.

| What happens | Code / sign | What we do |
|--------------|-------------|------------|
| Resume after pause | HTTP **206** (partial content) | add the new bytes after the old ones |
| File already complete | HTTP **416** (range not possible) | mark it done, download nothing |
| Server ignores Range | HTTP **200** after a Range request | start over cleanly, never a broken file |
| Connection stalls | no data for **60 s** | stop, keep the partial file |
| Server or network error | **404**, no internet | mark "Failed" with the reason |
| Link is a web page | **text/html** | check first, warn |
| Letters typed at the menu | `abc ↵` | clear the input, show the menu again |
| Disk full | can't write | libcurl stops cleanly, no crash |

`uint64_t` = 64-bit sizes, for files over 4 GB. `error_code` = file errors
come back as a value instead of crashing the program.

## 10 · Checked part by part, then as a whole (testing)

**Why:** the course asks for testing and results.

- **Unit testing – 55 checks, passed.** Each part tested alone:
  `test_core` (19) and `test_files` (36).
- **Integration testing – passed.** *Integration* means testing parts
  **together**: here the network part and the file part. `test_network`
  checks a normal download, a 404, a bad host, resume and pause.
  `test_multipart` checks that a 4-part download gives exactly the same file
  as a one-stream download. Both passed on a local test server.
- **System testing – passed.** The whole app used like a real user, with
  3 GB and 5 GB files, checked byte for byte.

Details: [Docs/Testing.md](../Docs/Testing.md).

## 11 · The SDLC, step by step

**Why:** the course (lecture on the Software Development Life Cycle) asks us
to follow it.

| Step | What we did |
|------|-------------|
| 1 Requirement analysis | Downloads break and are slow; we need resume, parallel parts, history (SRS) |
| 2 System design | Architecture, data flow, `DownloadResult` contract |
| 3 Implementation | C++17, one Git branch per part |
| 4 Testing | Unit, integration, system |
| 5 Deployment | AppImage, `.deb`, Windows installer, code on GitHub |
| 6 Maintenance | Fixed the 2 GB crash, added the stall guard and up to 16 parts |

It is a *cycle*: every bug found in testing went back to design and code.

## 12 · Next: Haul, the full product (future work)

**Why:** the brief asks for future work.

Haul is the full version: up to 16 connections, many downloads at once with a
queue, a scheduler, automatic retry, a speed limit, SHA-256 checks, crash
recovery, safe defaults, browser and video support, themes and a speed graph.

## 13 · Open-source release

**Why:** to end with something to look forward to.

On **15 January 2027** the project is released as open source, as **Haul**,
for anyone to test: github.com/tehsaad/Haul.

---

## How libcurl helped us

libcurl is a free C library that does the hard internet work. Without it we
would have to write HTTP, HTTPS encryption and connection handling ourselves,
which is thousands of lines.

What we use from it:

| libcurl feature | What it gave us |
|-----------------|-----------------|
| `curl_easy_init()` / `curl_easy_perform()` | one call to download a URL |
| HTTPS (through OpenSSL) | secure downloads for free |
| `CURLOPT_RANGE` / `CURLOPT_RESUME_FROM_LARGE` | ask for only some bytes: this makes **resume** and **4 parts** possible |
| `CURLOPT_WRITEFUNCTION` (our `writeChunk`) | libcurl hands us each chunk of bytes; we write it to the file |
| `CURLOPT_XFERINFOFUNCTION` (our `progressHook`) | libcurl tells us the progress; we update the bar, and return "stop" to **pause** |
| `CURLOPT_LOW_SPEED_LIMIT` / `_TIME` | the **60-second stall guard** |
| `CURLOPT_FOLLOWLOCATION` | follows redirects to the real file |
| `CURLINFO_RESPONSE_CODE`, `CURLINFO_CONTENT_TYPE` | the 200 / 206 / 404 / 416 codes, and spotting web pages |
| one handle per thread | 4 handles run in 4 threads at once |

In short: **libcurl moves the bytes; our code decides which bytes to ask
for, where to put them, and what to do when something goes wrong.**
