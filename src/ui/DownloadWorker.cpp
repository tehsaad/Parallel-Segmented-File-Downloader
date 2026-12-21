// DownloadWorker.cpp  -  ui: background download worker (shared work)

#include "ui/DownloadWorker.h"

#include <cstdio>  // remove

#include "common/DownloadResult.h"
#include "files/Database.h"     // DownloadStatus
#include "files/FileManager.h"  // partPath, finalizePart
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"

using namespace std;

// Split a download into up to kMaxParts (16) parallel segments, as Haul does,
// but never into pieces smaller than 1 MiB. Many servers limit the speed of
// each connection, so more connections means a faster download.
static const int kParts = kMaxParts;
static const uint64_t kMinPartSize = 1024 * 1024;

void DownloadWorker::requestPause(long long id) {
    if (currentId_.load() == id) control_.store(PauseReq);
}

void DownloadWorker::requestCancel(long long id) {
    if (currentId_.load() == id) control_.store(CancelReq);
}

void DownloadWorker::process(qlonglong id, const QString& url, const QString& savePath,
                             int parts) {
    control_.store(Run);
    currentId_.store(id);

    const string path = savePath.toStdString();
    const string part = partPath(path);

    DownloadResult result = fetchParallel(
        url.toStdString(), part, (parts >= 1 && parts <= kParts) ? parts : kParts,
        [this, id](uint64_t now, uint64_t total) {
            emit progress(id, static_cast<qulonglong>(now), static_cast<qulonglong>(total));
            return control_.load() == Run;  // false aborts (pause/cancel)
        },
        nullptr, kMinPartSize);

    const int ctrl = control_.load();
    currentId_.store(0);

    // Cancelled: throw away the partial file and all segment files, then tell the
    // window to drop the row.
    if (!result.ok && result.error == "aborted" && ctrl == CancelReq) {
        remove(part.c_str());
        removeSegmentFiles(part, kParts);
        emit cancelled(id);
        return;
    }

    DownloadStatus status;
    QString error;
    qulonglong total = result.totalBytes;

    if (result.ok) {
        if (finalizePart(path)) {
            status = DownloadStatus::Completed;
        } else {
            status = DownloadStatus::Failed;
            error = "could not rename .part file";
        }
    } else if (result.error == "aborted") {
        // Paused: the .part file is kept so it can be resumed later.
        status = DownloadStatus::Paused;
    } else {
        status = DownloadStatus::Failed;
        error = QString::fromStdString(result.error);
    }

    emit finished(id, static_cast<int>(status),
                  static_cast<qulonglong>(result.bytes), total, error);
}
