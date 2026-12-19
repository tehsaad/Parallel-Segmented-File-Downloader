# Software Requirements Specification (SRS)

**Project:** Parallel Segmented File Downloader
**Course:** CS110 Fundamentals of Computer Programming, SEECS, NUST
**Instructor:** Dr. Shah Khalid
**Team:** Saad Rizwan (networking), Hafiz Muhammad Umais Amjad (file handling)

This is SDLC step 1 (Requirement Analysis).

---

## 1. Problem

Big files often fail to download on a slow or unstable internet connection.
A normal browser download starts again from zero when it fails. It also uses
only one connection, so it can be slow. There is also no lasting history of
what was downloaded.

## 2. Purpose of the app

A desktop download manager that:

- downloads files over HTTP/HTTPS,
- splits one file into many parts and downloads the parts at the same time,
- can pause and resume without starting again from zero,
- remembers every download in a database.

## 3. Intended users

- Students and home users with slow or unstable internet.
- Anyone who downloads large files (software, videos, datasets).

## 4. Functional requirements

| ID | Requirement |
|----|-------------|
| FR-1 | The user can type a URL and start a download. |
| FR-2 | The app splits the file into up to 16 parts (each at least 1 MiB) and downloads them in parallel, if the server supports HTTP Range. |
| FR-3 | If the server does not support Range, the app falls back to one normal stream. |
| FR-4 | The user can pause, resume and cancel a download. |
| FR-5 | After a crash or closing the app, an unfinished download continues from where it stopped (resume). |
| FR-6 | The file is written as a `.part` file first and renamed only when it is complete, so a half file is never mistaken for a full one. |
| FR-7 | Every download (URL, name, path, size, status, error) is saved in a SQLite database and shown again on the next start. |
| FR-8 | The app shows progress (%), speed and status for each download. |
| FR-9 | The app warns the user when a link is a web page (HTML) and not a file. |
| FR-10 | The app gives a safe, unique file name (no overwriting an existing file). |
| FR-11 | Console version: keep a list of URLs in `data/urls.txt` and download them all. |
| FR-12 | Every attempt is written to a log file. |

## 5. Non-functional requirements

| ID | Requirement |
|----|-------------|
| NFR-1 | Written in C++17, builds with CMake. |
| NFR-2 | Runs on Linux and Windows. |
| NFR-3 | The GUI must not freeze while downloading (the download runs on a background thread). |
| NFR-4 | A stalled connection (less than 1 byte/s for 60 s) is stopped with a clear error, not left hanging forever. |
| NFR-5 | Wrong input (letters instead of a menu number, empty URL, bad file name) never crashes the app. |
| NFR-6 | Code is split into modules, so each member can work on their own part. |

## 6. Input validation and error cases

| Case | What the app does |
|------|-------------------|
| Letters typed instead of a menu number | Shows "Please enter a number from the menu." |
| Empty URL | Nothing is downloaded. |
| Link is a web page | Asks "Download anyway?" first. |
| Bad file name typed (empty, `.`, `..`) | Uses the automatic name. |
| File already exists | Adds a number to make the name unique. |
| Server returns 404 / 500 | Marks the download Failed and saves the reason. |
| Host does not exist / no internet | Marks Failed with the curl error message. |
| Server ignores Range | Downloads as one stream instead. |
| Database cannot open | Prints the reason and exits cleanly. |

## 7. Tools and libraries

C++17, CMake, libcurl (HTTP), SQLite (database), Qt 6 Widgets (GUI), Git and
GitHub. The full list of credits is under **Acknowledgements** in the main README.

## 8. Out of scope

Download speed limit, scheduling, browser extension, torrents and other
protocols. See *Future work* in the Final Report.
