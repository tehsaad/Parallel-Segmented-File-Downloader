# Docs

Developer documentation for the Parallel Segmented File Downloader.

CS110 project documents: [SRS](SRS.md), [System Design](System-Design.md), [CS110 Concepts](CS110-Concepts.md), [Testing](Testing.md), [Progress Report](Progress-Report.md), [Final Report](Final-Report.md).

| File | What it is |
|------|------------|
| **Personal-Download-Manager-Guide.pdf** | The main deliverable — a beginner-friendly, A-to-Z guide to the whole project: every module and function, plus the HTTP Range and libcurl concepts behind them. Start here. |
| `guide.html` | The editable source the PDF is rendered from. |
| `PlayfairDisplay-400.ttf`, `PlayfairDisplay-700.ttf` | The serif title font the guide uses (SIL Open Font License), kept beside `guide.html` so it renders offline. |

## What the guide covers

1. **Orientation** — what the app does, the command-line vs desktop front-ends, the module map, how to build and run.
2. **Foundations for beginners** — HTTP in five minutes; what libcurl is and the life of one transfer; HTTP **Range requests** (with real captured 206 / `Content-Range` / 416 exchanges); how resume and parallel (4-connection) downloading work; the C++ patterns used.
3. **libcurl quick reference** — every function, option and error code the app uses, linked to its `curl.se` manual page.
4. **Function-by-function walkthrough** — every function in all source files, grouped by module.
5. **End-to-end stories** — a CLI download, a GUI parallel download, and the exact pause → resume chain.
6. **Known limitation, glossary & sources.**

## Regenerating the PDF

From this folder, with Google Chrome installed:

```bash
google-chrome --headless=new --no-pdf-header-footer \
  --print-to-pdf=Personal-Download-Manager-Guide.pdf guide.html
```

## Sources

The HTTP and libcurl facts in the guide are grounded in the official documentation:

- libcurl manual — <https://curl.se/libcurl/>
- Everything curl (the libcurl book) — <https://everything.curl.dev/libcurl/>
- MDN — HTTP range requests — <https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Range_requests>
