// DownloadWorker.cpp  -  ui: background download worker (shared work)

#include "ui/DownloadWorker.h"

#include <cstdio>  // std::remove

#include "common/DownloadResult.h"
#include "files/Database.h"     // DownloadStatus
#include "files/FileManager.h"  // partPath, finalizePart
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"

// How many parallel segments to split a download into.
static const int kParts = 4;

void DownloadWorker::requestPause(long long id) {
    if (currentId_.load() == id) control_.store(PauseReq);
}

void DownloadWorker::requestCancel(long long id) {
    if (currentId_.load() == id) control_.store(CancelReq);
}

void DownloadWorker::process(qlonglong id, const QString& url, const QString& savePath) {
    control_.store(Run);
    currentId_.store(id);

    const std::string path = savePath.toStdString();
    const std::string part = partPath(path);

    DownloadResult result = fetchParallel(
        url.toStdString(), part, kParts,
        [this, id](unsigned long now, unsigned long total) {
            emit progress(id, static_cast<qulonglong>(now), static_cast<qulonglong>(total));
            return control_.load() == Run;  // false aborts (pause/cancel)
        });

    const int ctrl = control_.load();
    currentId_.store(0);

    // Cancelled: throw away the partial file and all segment files, then tell the
    // window to drop the row.
    if (!result.ok && result.error == "aborted" && ctrl == CancelReq) {
        std::remove(part.c_str());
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
