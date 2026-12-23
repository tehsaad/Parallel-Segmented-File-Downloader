// DownloadTask.h  -  core: one download's state (shared work)
// Plain data + helpers, no Qt and no libcurl, so it can be unit tested on its
// own. It mirrors the database's DownloadRecord and converts to/from it.

#ifndef DOWNLOAD_TASK_H
#define DOWNLOAD_TASK_H

#include <cstdint>
#include <string>

#include "files/Database.h"  // DownloadStatus, DownloadRecord

struct DownloadTask {
    long long id = 0;
    std::string url;
    std::string fileName;
    std::string savePath;
    uint64_t bytes = 0;
    uint64_t totalBytes = 0;
    DownloadStatus status = DownloadStatus::Queued;
    std::string error;
    std::string createdAt;  // from the database: when it was first added
    std::string updatedAt;  // from the database: last change
    int priority = 1;            // 0 low, 1 normal, 2 high
    long long position = 0;      // queue order, smaller first
    std::string expectedSha256;  // to verify against, "" = none
    std::string sha256;          // of the finished file, "" = not computed
    std::string referer;
    std::string userAgent;
    std::string kind = "file";   // "file", "hls", "dash"
    std::string quality;         // stream quality id, "" = best

    // ---- Runtime only, never saved ----
    // Cookies from the browser (Netscape format). Kept in memory only, so a
    // login is never written to disk; after a restart the download continues
    // without them.
    std::string cookies;
    int retries = 0;             // automatic retries done after failures
    long long retryAtMs = 0;     // a Queued task waits until this time (ms since epoch)
    std::string stage;           // extra state text: "Merging video and audio"

    // Runtime-only, not saved to the database: current speed in bytes/second
    // while the task is downloading (0 when idle).
    double speedBytesPerSec = 0.0;

    // Runtime-only: the progress bar's displayed percent, eased toward percent()
    // for a smooth fill. -1 means "not initialised yet".
    double animPercent = -1.0;

    // Percentage 0..100, or -1 when the total size is not known yet.
    int percent() const {
        if (totalBytes == 0) return -1;
        if (bytes >= totalBytes) return 100;
        return static_cast<int>((bytes * 100) / totalBytes);
    }

    // A task can be (re)started if it is not finished and not already running.
    bool isStream() const { return kind == "hls" || kind == "dash"; }

    bool isUnfinished() const {
        return status == DownloadStatus::Queued ||
               status == DownloadStatus::Paused ||
               status == DownloadStatus::Failed;
    }

    static DownloadTask fromRecord(const DownloadRecord& r) {
        DownloadTask t;
        t.id = r.id;
        t.url = r.url;
        t.fileName = r.fileName;
        t.savePath = r.savePath;
        t.bytes = r.bytes;
        t.totalBytes = r.totalBytes;
        t.status = r.status;
        t.error = r.error;
        t.createdAt = r.createdAt;
        t.updatedAt = r.updatedAt;
        t.priority = r.priority;
        t.position = r.position;
        t.expectedSha256 = r.expectedSha256;
        t.sha256 = r.sha256;
        t.referer = r.referer;
        t.userAgent = r.userAgent;
        t.kind = r.kind;
        t.quality = r.quality;
        return t;
    }

    DownloadRecord toRecord() const {
        DownloadRecord r;
        r.id = id;
        r.url = url;
        r.fileName = fileName;
        r.savePath = savePath;
        r.bytes = bytes;
        r.totalBytes = totalBytes;
        r.status = status;
        r.error = error;
        r.createdAt = createdAt;
        r.updatedAt = updatedAt;
        r.priority = priority;
        r.position = position;
        r.expectedSha256 = expectedSha256;
        r.sha256 = sha256;
        r.referer = referer;
        r.userAgent = userAgent;
        r.kind = kind;
        r.quality = quality;
        return r;
    }
};

#endif
