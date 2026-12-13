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
    std::uint64_t bytes = 0;
    std::uint64_t totalBytes = 0;
    DownloadStatus status = DownloadStatus::Queued;
    std::string error;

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
        return r;
    }
};

#endif
