// DownloadWorker.h  -  ui: runs one download on its own background thread
//
// MainWindow starts one worker per running download (up to the "downloads at
// the same time" setting), each on its own QThread, so the window stays
// responsive. Pause and Cancel are requested from the UI thread through an
// atomic that the progress hook reads.

#ifndef DOWNLOAD_WORKER_H
#define DOWNLOAD_WORKER_H

#include <atomic>

#include <QObject>
#include <QString>

// Everything one download needs. Copied into the worker, so the UI can change
// the task meanwhile without any locking.
struct JobSpec {
    qlonglong id = 0;
    QString url;
    QString savePath;          // the final file; work goes into "<savePath>.part"
    int connections = 8;
    QString referer, userAgent, cookies;
    QString kind = "file";     // "file", "hls", "dash"
    QString quality;           // stream quality id, "" = best
    QString expectedSha256;    // verify against this, "" = none
    bool computeSha256 = false;
    bool mergeStreams = true;
    QString ffmpeg;            // path to ffmpeg, "" = not available
};

class DownloadWorker : public QObject {
    Q_OBJECT
public:
    explicit DownloadWorker(const JobSpec& job, QObject* parent = nullptr)
        : QObject(parent), job_(job) {}

    // Called from the UI thread; only touch atomics here.
    void requestPause() { control_.store(PauseReq); }
    void requestCancel() { control_.store(CancelReq); }
    qlonglong id() const { return job_.id; }

    // The temporary files a download of `savePath` uses (for cancel / cleanup).
    static QStringList workFiles(const QString& savePath);
    // Deletes them.
    static void removeWorkFiles(const QString& savePath);

public slots:
    void run();  // on the worker thread

signals:
    void progress(qlonglong id, qulonglong bytes, qulonglong total);
    // Extra state while the bytes are done: "Joining video and sound", "Checking SHA-256 40%".
    void stage(qlonglong id, const QString& text);
    // statusInt is a DownloadStatus cast to int (Completed / Paused / Failed).
    // errorKind is an ErrorKind; finalPath is where the file ended up (it can
    // differ from savePath for a video: .mkv / two files without ffmpeg).
    void finished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                  const QString& error, int errorKind, int retryAfter,
                  const QString& sha256, const QString& finalPath);
    void cancelled(qlonglong id);

private:
    enum Control { Run = 0, PauseReq = 1, CancelReq = 2 };
    bool keepGoing() const { return control_.load() == Run; }
    void runFile();
    void runStream();
    // After the bytes are on disk: checksum, then report Completed / Failed.
    void complete(const QString& finalPath, qulonglong bytes, const QString& note);

    JobSpec job_;
    std::atomic<int> control_{Run};
};

#endif
