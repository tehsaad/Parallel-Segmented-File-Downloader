// DownloadWorker.h  -  ui: runs one download on a background thread (shared work)
// It lives in its own QThread so the window stays responsive. Pause and Cancel
// are requested from the UI thread through atomics that the progress hook reads.

#ifndef DOWNLOAD_WORKER_H
#define DOWNLOAD_WORKER_H

#include <atomic>

#include <QObject>
#include <QString>

class DownloadWorker : public QObject {
    Q_OBJECT
public:
    explicit DownloadWorker(QObject* parent = nullptr) : QObject(parent) {}

    // Called from the UI thread; only touch atomics here.
    void requestPause(long long id);
    void requestCancel(long long id);

public slots:
    // Runs on the worker thread. Downloads `url` into "<savePath>.part" using up
    // to `parts` parallel connections and finalises it on success.
    void process(qlonglong id, const QString& url, const QString& savePath, int parts);

signals:
    void progress(qlonglong id, qulonglong bytes, qulonglong total);
    // statusInt is a DownloadStatus cast to int (Completed / Paused / Failed).
    void finished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                  const QString& error);
    void cancelled(qlonglong id);

private:
    enum Control { Run = 0, PauseReq = 1, CancelReq = 2 };
    std::atomic<int> control_{Run};
    std::atomic<long long> currentId_{0};
};

#endif
