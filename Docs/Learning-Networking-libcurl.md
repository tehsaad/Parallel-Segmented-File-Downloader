# Learning Networking & libcurl: Personal Download Manager

A study sheet for the **networking part** of the app, with a short file-handling
section at the end. Every function gets the same layout:

> **In simple words**: what it does, with no jargon
> **File**: where to find it
> **Signature & parameters**: what you pass in
> **What it does**: step by step
> **Response**: what it returns, and what each possible answer means

The data-flow picture is in [`architecture.png`](architecture.png).

---

## 0. Ten words you must know first

| Word | Simple meaning |
|---|---|
| **HTTP request** | Your program asks a server, "please send me this URL." |
| **HTTP response** | The server answers with a **status code**, some **headers** and a **body** (the file bytes). |
| **Status 200 OK** | "Here is the whole file." |
| **Status 206 Partial Content** | "Here is only the byte range you asked for." This is what resume and parallel downloading depend on. |
| **Status 416 Range Not Satisfiable** | "You asked for bytes past the end." For us that means *you already have the whole file.* |
| **Status 404 / 4xx / 5xx** | Error. The body is an error page, not your file. |
| **Range header** | `Range: bytes=500-999` asks for only those bytes. |
| **Content-Range header** | The server's reply to a range request: `bytes 0-0/123456`. The number after the `/` is the full file size. |
| **Callback** | A function *you* write that *libcurl* calls for you, e.g. "here's a chunk of data, save it." |
| **Thread** | A second worker running at the same time inside the same program. |
| **Atomic** (`std::atomic`) | A variable many threads can read and write safely without corrupting it. |

---

## 1. libcurl in one picture

libcurl is a C library that does the HTTP work for you. **Every** download in
this app follows the same six steps:

```
curl_global_init()        once, at program start
   │
curl_easy_init()          make a "handle" = control panel for ONE transfer
   │
curl_easy_setopt() × N    turn the knobs: URL, callbacks, timeouts, range...
   │
curl_easy_perform()       DO IT: connect, send request, receive data.
   │                        while running, libcurl calls YOUR callbacks:
   │                        write callback    -> "here are some bytes"
   │                        progress callback -> "this much so far, continue?"
   │                        header callback   -> "here is one header line"
curl_easy_getinfo()       ask afterwards: which status code? final URL?
   │
curl_easy_cleanup()       free the handle
   │
curl_global_cleanup()     once, at program end
```

### 1.1 The libcurl functions themselves

| Function | In simple words | Parameters | Response |
|---|---|---|---|
| `curl_global_init(CURL_GLOBAL_DEFAULT)` | Wake the library up (sets up SSL, sockets). Call **once, before any threads start**. | flags: what to initialise | `CURLcode`: `CURLE_OK` (0) on success |
| `curl_global_cleanup()` | Shut the library down. | none | nothing (`void`) |
| `curl_easy_init()` | Create one *easy handle*, a fresh control panel for one transfer. | none | `CURL*` pointer, or `nullptr` if it failed |
| `curl_easy_setopt(handle, OPTION, value)` | Set one option on the handle. | handle, option name, value | `CURLcode` (we ignore it; options rarely fail) |
| `curl_easy_perform(handle)` | Run the transfer **now**, and wait until it ends. | handle | `CURLcode`: `CURLE_OK` or an error code (table below) |
| `curl_easy_getinfo(handle, INFO, &out)` | Ask a question after the transfer. | handle, what to ask, where to store it | `CURLcode`; the answer goes into `out` |
| `curl_easy_cleanup(handle)` | Free the handle. | handle | nothing |
| `curl_easy_strerror(code)` | Turn an error code into readable text. | `CURLcode` | `const char*`, e.g. `"Couldn't resolve host name"` |

### 1.2 The options (`CURLOPT_*`) this app uses

| Option | Value we give | Why |
|---|---|---|
| `CURLOPT_URL` | `url.c_str()` | What to download. |
| `CURLOPT_WRITEFUNCTION` | `writeChunk` / `segmentWriteCb` / `probeWriteCb` | The function that receives body bytes. |
| `CURLOPT_WRITEDATA` | pointer to our struct | Passed as the last argument (`userData`) of the write callback. |
| `CURLOPT_HEADERFUNCTION` | `probeHeaderCb` | Receives each header line (only used in `probe`). |
| `CURLOPT_HEADERDATA` | `&headers` | `userData` for the header callback. |
| `CURLOPT_XFERINFOFUNCTION` | `progressHook` / `segmentXferCb` | Called often during the transfer; returning non-zero **aborts**. |
| `CURLOPT_XFERINFODATA` | pointer | `userData` for the progress callback. |
| `CURLOPT_NOPROGRESS` | `0L` | Must be 0, or the progress callback is never called. |
| `CURLOPT_ERRORBUFFER` | `char[CURL_ERROR_SIZE]` | libcurl writes a detailed error message here. |
| `CURLOPT_FOLLOWLOCATION` | `1L` | Follow redirects (301/302) automatically. |
| `CURLOPT_MAXREDIRS` | `10L` | ...but at most 10 of them. |
| `CURLOPT_CONNECTTIMEOUT` | `15L` | Give up connecting after 15 seconds. |
| `CURLOPT_LOW_SPEED_LIMIT` + `CURLOPT_LOW_SPEED_TIME` | `1L`, `60L` | **Stall guard:** if less than 1 byte/s arrives for 60 s, stop with `CURLE_OPERATION_TIMEDOUT` ("Operation too slow"). The partial file is kept, so the download can be resumed later. |
| `CURLOPT_USERAGENT` | `"PersonalDownloadManager/1.0"` | Tells the server who we are. |
| `CURLOPT_NOSIGNAL` | `1L` | Don't use Unix signals for timeouts. **Required when running on threads.** |
| `CURLOPT_RESUME_FROM_LARGE` | bytes already on disk | Makes libcurl send `Range: bytes=N-` (resume). |
| `CURLOPT_RANGE` | `"0-0"` or `"start-end"` | Ask for an exact byte range (probe and parallel segments). |

### 1.3 The info (`CURLINFO_*`) we read back

| Info | Type | Meaning |
|---|---|---|
| `CURLINFO_RESPONSE_CODE` | `long` | HTTP status: 200, 206, 404, 416... (0 = no answer) |
| `CURLINFO_EFFECTIVE_URL` | `char*` | The final URL after redirects. |

### 1.4 Error codes (`CURLcode`) you will see

| Code | Meaning in this app |
|---|---|
| `CURLE_OK` | Transfer finished. **It does not mean HTTP 200**: a 404 is also `CURLE_OK`, so always check the status code too. |
| `CURLE_ABORTED_BY_CALLBACK` | Our progress callback returned non-zero, i.e. **Pause or Cancel**. |
| `CURLE_WRITE_ERROR` | Our write callback returned a different number than it received (disk error, or we deliberately stopped). |
| `CURLE_RANGE_ERROR` | We asked to resume, but the server ignored the Range header. |
| `CURLE_COULDNT_RESOLVE_HOST` | Bad domain name or no DNS. |
| `CURLE_COULDNT_CONNECT`, `CURLE_OPERATION_TIMEDOUT` | Network down, or the server stalled (no data for 60 s, from the stall guard). |
| `CURLE_FAILED_INIT` | `curl_easy_init` failed. |

---

## 2. The shared contract: `DownloadResult`

**File:** `src/common/DownloadResult.h`

**In simple words:** the "report card" every download function returns. All byte counts are `std::uint64_t` (always 64-bit), because `unsigned long` is only 32-bit on Windows and would break above 4 GB. The
networking part fills it in, and the file-handling part and the GUI read it.
It is the **only** thing the two parts share, so neither may change it alone.

| Field | Type | Meaning |
|---|---|---|
| `url` | `string` | The URL that was requested. |
| `httpStatus` | `long` | 200, 206, 404... `0` if the server never answered. |
| `bytes` | `uint64_t` | Bytes now on disk (resumed + new). |
| `savedPath` | `string` | Where the file was written. |
| `ok` | `bool` | `true` **only** if the whole download succeeded. |
| `error` | `string` | Short reason when `ok == false`. The special value **`"aborted"`** means Pause or Cancel. |
| `resumedFrom` | `uint64_t` | Bytes that were already on disk when this attempt began. |
| `totalBytes` | `uint64_t` | Full file size if known, else 0. |

---

## 3. `Downloader`: one connection, with resume

**Files:** `src/network/Downloader.h` (what it offers) and `src/network/Downloader.cpp` (how it works).

### 3.1 `initNetwork()`
- **In simple words:** turns libcurl on for the whole program.
- **File:** `Downloader.cpp` (declared in `Downloader.h`).
- **Signature:** `bool initNetwork()`. No parameters.
- **What it does:** calls `curl_global_init(CURL_GLOBAL_DEFAULT)`.
- **Response:** `true` if libcurl started. `false` if it didn't, and then the program must quit.
- **Who calls it:** `main()` in `main.cpp` (console) and `gui_main.cpp` (GUI), once, before any download.

### 3.2 `cleanupNetwork()`
- **In simple words:** turns libcurl off at the end.
- **Signature:** `void cleanupNetwork()`.
- **What it does:** calls `curl_global_cleanup()`.
- **Response:** nothing.

### 3.3 `ProgressFn` (a type, not a function)
- **In simple words:** the shape of the "how far along are we, and should we keep going?" function that the **caller** gives us.
- **File:** `Downloader.h`
- **Definition:** `std::function<bool(uint64_t bytesNow, uint64_t totalBytes)>`
- **Parameters:** `bytesNow` is the bytes on disk so far. `totalBytes` is the full size, or 0 if unknown.
- **Response it must give:** `true` means keep downloading. **`false` means stop now** (that's how Pause and Cancel work).
- **Where it comes from:** `main.cpp` passes `showProgress` (prints a % bar). The GUI's `DownloadWorker::process` passes a lambda that emits a Qt signal and returns `control_ == Run`.

### 3.4 `writeChunk(...)`: the write callback (private, `static`)
- **In simple words:** libcurl hands us a piece of the file, and we write it to disk.
- **Signature:** `size_t writeChunk(char* data, size_t size, size_t count, void* userData)`
- **Parameters:**
  - `data` is the received bytes.
  - `size * count` is how many bytes there are.
  - `userData` is our `WriteTarget*` (the open `ofstream` and a byte counter), set via `CURLOPT_WRITEDATA`.
- **What it does:** checks the file is OK, writes the bytes, adds them to `written`.
- **Response:**
  - `total`, the number of bytes handled, means everything is fine and the download continues.
  - **`0`** means a disk problem. libcurl then **stops** with `CURLE_WRITE_ERROR`.
  - *Rule:* return anything other than what you received, and libcurl aborts.

### 3.5 `progressHook(...)`: the progress callback (private, `static`)
- **In simple words:** libcurl asks us every so often "here's the progress, shall I continue?"
- **Signature:** `int progressHook(void* userData, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)`
- **Parameters:**
  - `userData` is our `ProgressState*` (the caller's `ProgressFn` plus `resumedFrom`).
  - `dltotal` and `dlnow` are the download size and progress **for this attempt only**.
  - `ultotal` and `ulnow` are for uploads, which we ignore.
- **What it does:** adds `resumedFrom` so the numbers cover the *whole* file (if we resumed at 40 MB, progress starts at 40 MB, not 0), then calls the caller's `ProgressFn`.
- **Response:**
  - `0` means continue.
  - `1` (the caller's function said `false`) makes libcurl abort with **`CURLE_ABORTED_BY_CALLBACK`**.

### 3.6 `runAttempt(...)`: one real transfer (private, `static`)
- **In simple words:** does **one** attempt at downloading, either fresh or continuing.
- **Signature:**
  `CURLcode runAttempt(const string& url, const string& outputPath, uint64_t resumeFrom, const ProgressFn& progress, uint64_t& written, long& status, string& errorText)`
- **Parameters:**
  - `url` and `outputPath` say what to download and where to put it.
  - `resumeFrom`: if it's 0, start fresh; if it's N, continue from byte N.
  - `progress` is the caller's hook.
  - `written`, `status` and `errorText` are **output parameters** (passed by `&`), which the function fills in.
- **What it does:**
  1. Opens the file. If `resumeFrom > 0` it opens in **append** mode (add to the end); otherwise **truncate** (start empty).
  2. `curl_easy_init()`
  3. `setopt`: URL, write callback, error buffer, redirects, 15 s connect timeout, 60 s stall guard, user agent, `NOSIGNAL`.
  4. If resuming, `CURLOPT_RESUME_FROM_LARGE = resumeFrom`, which sends `Range: bytes=resumeFrom-`.
  5. `setopt` for the progress callback.
  6. `curl_easy_perform()`, then `getinfo(RESPONSE_CODE)`, then `cleanup()`, then close the file.
- **Response:** returns the `CURLcode`, and also fills `written` (bytes this attempt), `status` (HTTP code) and `errorText`.

### 3.7 `doFetch(...)`: the brain (private, `static`)
- **In simple words:** decides whether to resume, runs the attempt, retries once if the server refuses to resume, then gives the result a verdict.
- **Signature:** `DownloadResult doFetch(const string& url, const string& outputPath, bool allowResume, ProgressFn progress)`
- **What it does:**
  1. If `allowResume` is set, reads the existing file size and stores it in `existing`.
  2. `runAttempt(url, outputPath, existing, ...)`.
  3. If we tried to resume but got `CURLE_RANGE_ERROR`, or a 200 instead of 206, the server ignored Range. In that case it **starts over from 0** so the file isn't corrupted.
  4. Records the real file size on disk.
  5. Classifies the outcome (table below).
- **Response:** a `DownloadResult`. This is the table to memorise:

| Situation | `ok` | `error` | `httpStatus` | File on disk |
|---|---|---|---|---|
| Finished, 200 or 206 | `true` | `""` | 200 / 206 | kept, complete |
| Progress callback said stop (Pause/Cancel) | `false` | `"aborted"` | 0 | **kept** (for resume) |
| Resume asked, server says 416 | `true` | `""` | 416 | kept: it was already complete |
| Network error (timeout, DNS...), resumable | `false` | libcurl's message | 0 or last code | **kept** (so resume can finish it) |
| Network error, plain `fetch()` | `false` | libcurl's message | 0 | **deleted** |
| Server error 4xx / 5xx | `false` | `"server returned HTTP 404"` | 404... | **deleted** (it's an error page) |

### 3.8 `fetch(url, outputPath)`: public
- **In simple words:** download, always from scratch, with no progress reporting.
- **Signature:** `DownloadResult fetch(const string& url, const string& outputPath)`
- **What it does:** `doFetch(url, outputPath, false, nullptr)`.
- **Response:** a `DownloadResult` (see table). If it fails, the partial file is deleted.

### 3.9 `fetchResumable(url, outputPath, progress)`: public
- **In simple words:** download, **continuing** where we left off if part of the file is already there, and report progress.
- **Signature:** `DownloadResult fetchResumable(const string& url, const string& outputPath, ProgressFn progress = nullptr)`
- **What it does:** `doFetch(url, outputPath, true, progress)`.
- **Response:** a `DownloadResult`. The partial file is kept on abort or network failure.
- **Who calls it:** `main.cpp` (console download, writing into `file.part`) and `fetchParallel` (as its fallback).

---

## 4. `MultipartDownloader`: four connections at once

**Files:** `src/network/MultipartDownloader.h` and `src/network/MultipartDownloader.cpp`

**In simple words:** split the file into 4 byte ranges, download all 4 **at the
same time on 4 threads** (each into its own file `name.0` ... `name.3`), then
glue them together in order.

```
file = 1000 bytes, parts = 4  ->  chunk = 250
 seg 0: bytes   0-249  -> out.0   (thread 1)
 seg 1: bytes 250-499  -> out.1   (thread 2)
 seg 2: bytes 500-749  -> out.2   (thread 3)
 seg 3: bytes 750-999  -> out.3   (thread 4; the last one also takes any remainder)
 out.meta  = "1000"  (remembers the total, so a later resume can check the file didn't change)
 all done? -> combine out.0+out.1+out.2+out.3 -> out, delete the pieces
```

### 4.1 Small helpers (private, in an anonymous `namespace`)

| Function | Simple words | Response |
|---|---|---|
| `metaPath(outputPath)` | Name of the sidecar file. | `"<outputPath>.meta"` |
| `segPath(outputPath, i)` | Name of segment *i*. | `"<outputPath>.<i>"`, e.g. `file.part.2` |
| `fileSizeOr0(path)` | Size of a file, or 0 if it doesn't exist. | `uint64_t` |
| `iStartsWith(s, prefix)` | Does `s` start with `prefix`, ignoring upper/lower case? Header names can be either case. | `bool` |
| `applyCommonOpts(curl)` | Sets the options every handle needs: redirects, max 10, 15 s connect timeout, 60 s stall guard, user agent, `NOSIGNAL`. | nothing |

### 4.2 `probeHeaderCb(...)`: header callback for the probe
- **In simple words:** reads each response header line and remembers the status and the `Content-Range` value.
- **Signature:** `size_t probeHeaderCb(char* buffer, size_t size, size_t nitems, void* userData)`, where `userData` is a `ProbeHeaders*` (`status`, `contentRange`).
- **What it does:**
  - A line starting with `HTTP/` (e.g. `HTTP/1.1 206 Partial Content`) means a **new** response. It resets, then reads the status number. Redirects send several responses, and we want only the last one.
  - A line starting with `content-range:` is saved into `contentRange`.
- **Response:** `size * nitems`, meaning "handled everything, continue."

### 4.3 `probeWriteCb(...)`: body callback for the probe
- **In simple words:** we only wanted headers. If the server politely sent 1 byte (206), we accept it. If it started sending the *whole file* (200), we stop it immediately.
- **Response:** on a 206, `size * nitems` (accept). On anything else, `0`, which stops the transfer and is the intended outcome.

### 4.4 `probe(url, total, effectiveUrl)`
- **In simple words:** "Hi server, send me only byte 0." The reply tells us whether ranges work **and** how big the file is.
- **Signature:** `bool probe(const string& url, uint64_t& total, string& effectiveUrl)`, where `total` and `effectiveUrl` are **outputs**.
- **What it does:**
  1. Makes a handle, applies the common options, sets `CURLOPT_RANGE = "0-0"`, and attaches the header and write callbacks.
  2. `perform`. A `CURLE_WRITE_ERROR` is fine here.
  3. Reads `RESPONSE_CODE` and `EFFECTIVE_URL` (the final URL after redirects, so the 4 threads don't each redo the redirects).
  4. If status ≠ 206, returns `false`.
  5. Parses `Content-Range: bytes 0-0/123456` and keeps the number after `/`, which is the total size.
- **Response:**
  - `true` means ranges are supported, and `total` and `effectiveUrl` are filled in.
  - `false` means the server ignored Range, the size is unknown (`/*`), or the request failed.

### 4.5 `SegmentJob` and `SegmentState` (structs)
- `SegmentJob` is **the plan** for one piece: `url`, `file` (e.g. `out.2`), `start` (offset in the whole file), `length`.
- `SegmentState` is what the write callback needs while running: the open file, `existing` bytes, `writtenNow`, the `length` cap, the `curl` handle (to check the status), a pointer to the shared **atomic** total `downloaded`, and `checkedStatus`/`statusOk`.

### 4.6 `segmentWriteCb(...)`: write callback for one segment
- **In simple words:** saves a segment's bytes, but only if the server really sent a range, and never more than this segment's share.
- **What it does:**
  1. On the first chunk only: asks libcurl for the status. If it isn't **206**, returns 0 (stop), because a 200 would be the whole file, not our piece.
  2. If writing this chunk would go **past** the segment's `length`, returns 0 (stop).
  3. Writes to the file and adds to `writtenNow`.
  4. Calls `downloaded->fetch_add(total)` to add to the **shared atomic counter**, which all 4 threads update safely.
- **Response:** `total` to continue, `0` to stop.

### 4.7 `segmentXferCb(...)`: progress callback for one segment
- **In simple words:** each segment thread keeps checking a shared **abort flag**.
- **`userData`:** a `std::atomic<bool>* abort`.
- **Response:** `1` if `abort` is true (stop with `CURLE_ABORTED_BY_CALLBACK`), otherwise `0`.

### 4.8 `runSegment(job, downloaded, abort, ok, error)`: what one thread does
- **In simple words:** downloads one piece, continuing from whatever part of that piece is already on disk.
- **Parameters:**
  - `job` is the plan.
  - `downloaded` is the shared atomic total.
  - `abort` is the shared atomic stop flag.
  - `ok` and `error` are outputs.
- **What it does:**
  1. Checks the existing size of `out.i`. If it **equals** `length`, the piece is already done and `ok = true`. If it's **bigger**, the file is stale, so it's deleted and redone.
  2. Opens in append (resume) or truncate (fresh) mode.
  3. Range = `(start+existing)-(start+length-1)`, e.g. `"250-499"`.
  4. `setopt`: common options, URL, `RANGE`, write callback, error buffer, progress callback with `&abort`.
  5. `perform`, `cleanup`, close.
- **Response (through `ok` / `error`):**

| Outcome | `ok` | `error` |
|---|---|---|
| Piece complete and exact size | `true` | `""` |
| Abort flag was set | `false` | `"aborted"` |
| Network error | `false` | libcurl message |
| Server sent 200, not 206 | `false` | `"server did not honour Range (206)"` |
| Wrong final size | `false` | `"segment wrong size"` |
| Can't open file / init failed | `false` | `"cannot open ..."` / `"curl_easy_init failed"` |

### 4.9 `combine(outputPath, parts, total)`
- **In simple words:** glues `out.0 + out.1 + out.2 + out.3` into `out`, in order.
- **What it does:** opens `out` (truncate), and for each piece copies it in with `out << in.rdbuf()`. Then checks the final size equals `total`.
- **Response:** `true` if it joined and the size is right. `false` if a piece is missing, a write failed, or the size is wrong.

### 4.10 `removeSegmentFiles(outputPath, parts)`: public
- **In simple words:** deletes `out.0`...`out.(parts-1)` and `out.meta`.
- **Response:** nothing.
- **Who calls it:** `fetchParallel` (after combining, or when falling back), and in the GUI `DownloadWorker::process` on **Cancel** and `MainWindow` on Remove.

### 4.11 `fetchParallel(url, outputPath, parts, progress, partsUsed)`: public, the main one
- **In simple words:** the parallel downloader. If the server supports ranges, it uses 4 threads. If not, it quietly falls back to `fetchResumable`.
- **Signature:** `DownloadResult fetchParallel(const string& url, const string& outputPath, int parts = 4, ProgressFn progress = nullptr, int* partsUsed = nullptr)`
- **Parameters:**
  - `parts` is how many segments to use (the GUI uses 4).
  - `progress` is the caller's hook. It is called **from the calling thread**, never from the segment threads.
  - `partsUsed` is an optional output: how many segments were really used (`parts`, or `1` on fallback).
- **What it does:**
  1. `probe()`. If it fails, `removeSegmentFiles` then **`return fetchResumable(...)`** (the fallback).
  2. If the file is tiny, `parts` is reduced so no piece is empty. The comparison is done in 64-bit (`uint64_t`): casting a size over 2 GB to `int` would overflow and crash.
  3. Reads `out.meta`. If the saved total ≠ the new total, the remote file changed, so old pieces are deleted. Then the new total is written to `.meta`.
  4. **Plans** the segments: `chunk = total / parts`, and the last one takes the remainder.
  5. Creates the shared atomics: `downloaded` (starts at the bytes already on disk, for resume), `abort = false`, `remaining = parts`.
  6. **Starts `parts` threads**, each running `runSegment(...)`. When a thread finishes it does `remaining.fetch_sub(1)`.
  7. **Progress loop** (on the calling thread): while `remaining > 0`, calls `progress(downloaded, total)`. If that returns `false`, sets `abort = true` and **all 4 threads stop**. It sleeps 150 ms between checks.
  8. `join()` on every thread, then one final progress tick.
  9. Classifies the result. If everything is OK, `combine()`, then `removeSegmentFiles()`.
- **Response (`DownloadResult`):**

| Situation | `ok` | `error` | `httpStatus` | Files left |
|---|---|---|---|---|
| All pieces OK and combined | `true` | `""` | **206** | only `outputPath` |
| Paused / cancelled | `false` | `"aborted"` | 0 | pieces + `.meta` kept (for resume) |
| A piece failed | `false` | first piece's error | 0 | pieces kept |
| Combine failed | `false` | `"could not combine the downloaded parts"` | 0 | pieces kept |
| No Range support | whatever `fetchResumable` returns | | | `outputPath` only |

---

## 5. Threading in this app (simple words)

| Thing | Where | What it means here |
|---|---|---|
| `std::thread` | `fetchParallel` | Starts the 4 segment downloads at the same time. |
| `t.join()` | `fetchParallel` | "Wait until this thread has finished." |
| `std::atomic<uint64_t> downloaded` | `fetchParallel` → `segmentWriteCb` | All 4 threads add their byte counts here without clashing. |
| `std::atomic<bool> abort` | `fetchParallel` → `segmentXferCb` | One flag that stops all 4 threads. |
| `std::atomic<int> remaining` | `fetchParallel` | Counts down as threads finish, so the progress loop knows when to stop. |
| `memory_order_relaxed / acquire / release` | same | Speed and ordering hints. *Relaxed* = "just count". *Release/acquire* = "when I see remaining hit 0, I also see everything that thread wrote." |
| `CURLOPT_NOSIGNAL = 1` | every handle | libcurl's default timeouts use Unix signals, which are unsafe on threads. |
| One handle per thread | `runSegment` | A `CURL*` must **never** be shared between threads. Each segment makes its own. |
| `QThread` + `moveToThread` | GUI `MainWindow` | The whole download runs on a worker thread so the window doesn't freeze. |
| `std::atomic<int> control_` | GUI `DownloadWorker` | The Pause/Cancel button sets it, and the `ProgressFn` lambda reads it and returns `false`. |

**Pause in 5 steps (GUI):** Pause button → `worker_->requestPause(id)` sets
`control_ = PauseReq` → next progress tick the lambda returns `false` →
`fetchParallel` sets `abort = true` → every `segmentXferCb` returns 1 →
`CURLE_ABORTED_BY_CALLBACK` → result `error = "aborted"` → status **Paused**,
pieces kept. **Resume** = start the same task again: `runSegment` sees each
piece's size and asks only for the rest.

---

## 6. Who calls the networking code

| Caller | File | Calls | With what |
|---|---|---|---|
| Console `main()` | `src/main.cpp` | `initNetwork`, `fetchResumable`, `cleanupNetwork` | URL, `downloads/<name>.part`, `showProgress` |
| GUI `main()` | `src/gui_main.cpp` | `initNetwork`, `cleanupNetwork` | |
| `DownloadWorker::process` | `src/ui/DownloadWorker.cpp` | `fetchParallel(url, part, 4, lambda)`, `removeSegmentFiles` | lambda emits `progress` signal and returns `control_ == Run` |
| `MainWindow` | `src/ui/MainWindow.cpp` | `removeSegmentFiles` | on Remove |
| tests | `tests/test_network.cpp`, `tests/test_multipart.cpp` | everything | |

---

## 7. A bit of file handling (the parts networking touches)

**File:** `src/files/FileManager.h` / `.cpp` (teammate's part)

| Function | Simple words | Response |
|---|---|---|
| `makeFileName(url, number)` | Turns `https://x.com/a/report.pdf?x=1` into `report.pdf`. Strips `?query`, `#frag`, the scheme and folders, and replaces characters Windows forbids with `_`. | `string`; if there's no name, `download_<number>.html` |
| `uniquePath(folder, name)` | Avoids overwriting: `report.pdf` → `report(1).pdf` → `report(2).pdf`... | full path `string` |
| `ensureFolder(folder)` | Creates the folder (and its parents) if missing. | `bool`: does it exist now? |
| `partPath(finalPath)` | Name used **while** downloading. | `finalPath + ".part"` |
| `partSize(finalPath)` | How many bytes of the `.part` we already have, which is the resume point. | `uint64_t`, 0 if none |
| `finalizePart(finalPath)` | Download finished, so rename `x.part` → `x`. | `bool`: did the rename work? |
| `loadUrls(path)` | Reads `data/urls.txt`, skipping blank lines and `#` comments. | `vector<string>` |
| `appendLog(result, logPath)` | Adds one line to `data/log.txt`: time, OK/FAIL, status, bytes, path, URL. | nothing |

**The `.part` trick:** we always download into `name.part`. Only on success is it
renamed to `name`. So a file without `.part` is **always** complete, and a
`.part` file is something we can resume.

`Database` (`src/files/Database.cpp`, SQLite) remembers each download's
`url`, `savePath`, `bytes`, `totalBytes` and `status` (Queued / Downloading / Paused /
Completed / Failed), so the list survives a restart. Its functions: `open`, `save`, `loadAll`, `remove`, `close`.

---

## 8. Self-test: answer these out loud

1. What are the 6 libcurl steps, and which one actually talks to the network?
2. Why does `writeChunk` return `total`? What happens if it returns 0?
3. `curl_easy_perform` returned `CURLE_OK` but the file is an error page. How? How does `doFetch` catch it?
4. What does `CURLOPT_RESUME_FROM_LARGE` send to the server? What answer do we hope for?
5. What does a 416 mean when resuming, and what does our code do?
6. What does `probe` ask for, and which two facts does it learn?
7. File = 1003 bytes, 4 parts. What are the 4 ranges?
8. Why does each thread need its own `CURL*`?
9. Which variables are atomic in `fetchParallel`, and why each one?
10. Trace a Pause click all the way down to libcurl and back.
11. Why do we download to `.part`, and when is it renamed?
12. What is `.meta` for?

*(Answer to 7: chunk = 250 → 0-249, 250-499, 500-749, 750-1002.)*
