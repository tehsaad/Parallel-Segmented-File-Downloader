// DownloadWorker.cpp  -  ui: background download worker

#include "ui/DownloadWorker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

#include <cstdio>  // remove

#include "common/DownloadResult.h"
#include "core/RateLimiter.h"
#include "core/Sha256.h"
#include "files/Database.h"     // DownloadStatus
#include "files/FileManager.h"  // partPath, finalizePart, uniquePath
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"
#include "network/StreamDownloader.h"

using namespace std;

static string s(const QString& q) { return q.toStdString(); }
static QString qs(const string& t) { return QString::fromStdString(t); }

static NetOptions netOptions(const JobSpec& job, const atomic<bool>* abort) {
    NetOptions o;
    o.referer = s(job.referer);
    o.userAgent = s(job.userAgent);
    o.cookies = s(job.cookies);
    o.limiter = &globalRateLimiter();
    // Each connection retries by itself first (short waits); MainWindow
    // retries the whole download later if it still fails.
    o.retry.enabled = true;
    o.retry.maxRetries = 4;
    o.retry.baseDelaySeconds = 2;
    o.retry.maxDelaySeconds = 30;
    o.abort = abort;
    return o;
}

QStringList DownloadWorker::workFiles(const QString& savePath) {
    QStringList out;
    for (const QString& p : {savePath + ".part", savePath + ".v.part", savePath + ".a.part"}) {
        out << p << p + ".meta" << p + ".meta.tmp" << p + ".smeta" << p + ".smeta.tmp";
        for (int i = 0; i < kMaxParts; ++i) out << p + "." + QString::number(i);  // older format
    }
    out << savePath + ".merge.tmp";
    return out;
}

void DownloadWorker::removeWorkFiles(const QString& savePath) {
    for (const QString& f : workFiles(savePath)) QFile::remove(f);
}

void DownloadWorker::run() {
    if (job_.kind == "hls" || job_.kind == "dash") runStream();
    else runFile();
}

void DownloadWorker::runFile() {
    const string path = s(job_.savePath);
    const string part = partPath(path);
    atomic<bool> abort{false};
    ParallelOptions po;
    po.connections = job_.connections;
    po.net = netOptions(job_, &abort);
    const qlonglong id = job_.id;
    DownloadResult r = fetchParallel(s(job_.url), part, po, [this, id, &abort](uint64_t now, uint64_t total) {
        emit progress(id, now, total);
        if (!keepGoing()) abort.store(true);
        return keepGoing();
    });

    if (control_.load() == CancelReq) {
        removeWorkFiles(job_.savePath);
        emit cancelled(id);
        return;
    }
    if (r.ok) {
        if (!finalizePart(path)) {
            emit finished(id, static_cast<int>(DownloadStatus::Failed), r.bytes, r.totalBytes,
                          "could not rename the .part file", static_cast<int>(ErrorKind::Permanent), -1, "",
                          job_.savePath);
            return;
        }
        complete(job_.savePath, r.bytes, "");
        return;
    }
    const DownloadStatus st = r.errorKind == static_cast<int>(ErrorKind::Aborted) ? DownloadStatus::Paused
                                                                                    : DownloadStatus::Failed;
    emit finished(id, static_cast<int>(st), r.bytes, r.totalBytes, st == DownloadStatus::Paused ? "" : qs(r.error),
                  r.errorKind, r.retryAfterSeconds, "", job_.savePath);
}

// Runs ffmpeg and waits, stopping it if the download is cancelled.
static bool runFfmpeg(const QString& ffmpeg, const QStringList& args, const atomic<int>& control,
                      QString& error) {
    QProcess p;
    p.setProgram(ffmpeg);
    p.setArguments(args);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start();
    if (!p.waitForStarted(10000)) {
        error = "ffmpeg did not start: " + p.errorString();
        return false;
    }
    while (!p.waitForFinished(200)) {
        if (control.load() == 2) {  // cancel
            p.kill();
            p.waitForFinished(3000);
            error = "aborted";
            return false;
        }
        if (p.state() == QProcess::NotRunning) break;
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QString out = QString::fromLocal8Bit(p.readAll()).trimmed();
        error = "ffmpeg could not join the video: " + out.right(300);
        return false;
    }
    return true;
}

void DownloadWorker::runStream() {
    const qlonglong id = job_.id;
    atomic<bool> abort{false};
    const NetOptions net = netOptions(job_, &abort);

    emit stage(id, "Reading the video's playlist");
    StreamManifest manifest;
    string error;
    if (!loadStreamManifest(s(job_.url), net, manifest, error)) {
        emit stage(id, "");
        const bool stop = !keepGoing();
        if (control_.load() == CancelReq) { removeWorkFiles(job_.savePath); emit cancelled(id); return; }
        emit finished(id, static_cast<int>(stop ? DownloadStatus::Paused : DownloadStatus::Failed), 0, 0,
                      stop ? "" : qs(error), static_cast<int>(stop ? ErrorKind::Aborted : ErrorKind::Transient), -1,
                      "", job_.savePath);
        return;
    }
    const StreamChoice* found = findChoice(manifest, s(job_.quality));
    if (!found) {
        emit stage(id, "");
        emit finished(id, static_cast<int>(DownloadStatus::Failed), 0, 0, "the playlist lists no video",
                      static_cast<int>(ErrorKind::Permanent), -1, "", job_.savePath);
        return;
    }
    StreamChoice choice = *found;
    if (!resolveStreamChoice(choice, net, error)) {
        emit stage(id, "");
        emit finished(id, static_cast<int>(DownloadStatus::Failed), 0, 0, qs(error),
                      static_cast<int>(ErrorKind::Permanent), -1, "", job_.savePath);
        return;
    }
    emit stage(id, "");

    vector<string> outs;
    if (choice.tracks.size() == 1) outs.push_back(s(job_.savePath + ".part"));
    else {
        outs.push_back(s(job_.savePath + ".v.part"));
        outs.push_back(s(job_.savePath + ".a.part"));
    }
    DownloadResult r = fetchStreamTracks(choice.tracks, outs, job_.connections, net,
                                         [this, id, &abort](uint64_t now, uint64_t total) {
                                             emit progress(id, now, total);
                                             if (!keepGoing()) abort.store(true);
                                             return keepGoing();
                                         });
    if (control_.load() == CancelReq) {
        removeWorkFiles(job_.savePath);
        emit cancelled(id);
        return;
    }
    if (!r.ok) {
        const DownloadStatus st = r.errorKind == static_cast<int>(ErrorKind::Aborted) ? DownloadStatus::Paused
                                                                                        : DownloadStatus::Failed;
        emit finished(id, static_cast<int>(st), r.bytes, r.totalBytes, st == DownloadStatus::Paused ? "" : qs(r.error),
                      r.errorKind, r.retryAfterSeconds, "", job_.savePath);
        return;
    }

    // ---- put the pieces together ----
    const QFileInfo target(job_.savePath);
    const QString folder = target.absolutePath();
    const QString base = target.completeBaseName();
    auto ext = [](const StreamTrack& t) { return QString::fromStdString(t.extension); };
    bool anyWebm = false, allWebm = true;
    for (const StreamTrack& t : choice.tracks) {
        const bool w = t.extension == "webm" || t.extension == "weba";
        anyWebm = anyWebm || w;
        allWebm = allWebm && w;
    }
    const QString container = allWebm ? "webm" : anyWebm ? "mkv" : "mp4";
    const bool canMerge = job_.mergeStreams && !job_.ffmpeg.isEmpty();
    auto freePath = [&](const QString& name) { return qs(uniquePath(s(folder), s(name))); };

    if (canMerge) {
        emit stage(id, choice.tracks.size() > 1 ? "Joining video and sound" : "Saving as ." + container);
        const QString out = job_.savePath + ".merge.tmp";
        QStringList args = {"-hide_banner", "-loglevel", "error", "-nostdin", "-y"};
        for (const string& o : outs) args << "-i" << qs(o);
        if (choice.tracks.size() > 1) args << "-map" << "0:v:0" << "-map" << "1:a:0";
        args << "-c" << "copy";
        bool adts = false;
        for (const StreamTrack& t : choice.tracks) adts = adts || t.extension == "ts" || t.extension == "aac";
        if (adts && container == "mp4") args << "-bsf:a" << "aac_adtstoasc";
        args << "-f" << (container == "mkv" ? "matroska" : container) << out;
        QString ferr;
        if (runFfmpeg(job_.ffmpeg, args, control_, ferr)) {
            const QString finalPath = target.suffix().compare(container, Qt::CaseInsensitive) == 0 &&
                                              !QFile::exists(job_.savePath)
                                          ? job_.savePath
                                          : freePath(base + "." + container);
            if (QFile::rename(out, finalPath)) {
                for (const string& o : outs) { QFile::remove(qs(o)); removeStreamJournal(o); }
                emit stage(id, "");
                complete(finalPath, static_cast<qulonglong>(QFileInfo(finalPath).size()), "");
                return;
            }
            ferr = "could not move the joined file into place";
        }
        QFile::remove(out);
        emit stage(id, "");
        if (ferr == "aborted") {
            removeWorkFiles(job_.savePath);
            emit cancelled(id);
            return;
        }
        // ffmpeg failed: keep the separate files rather than lose the download.
        QStringList kept;
        for (size_t i = 0; i < outs.size(); ++i) {
            const QString role = outs.size() == 1 ? "" : (i == 0 ? ".video" : ".audio");
            const QString dst = freePath(base + role + "." + ext(choice.tracks[i]));
            QFile::rename(qs(outs[i]), dst);
            kept << QFileInfo(dst).fileName();
        }
        complete(folder + "/" + kept.first(), r.bytes, ferr + " — kept as: " + kept.join(", "));
        return;
    }

    // No ffmpeg (or joining is off): save each track as its own file.
    QStringList kept;
    QString first;
    for (size_t i = 0; i < outs.size(); ++i) {
        const QString role = outs.size() == 1 ? "" : (i == 0 ? ".video" : ".audio");
        const QString dst = freePath(base + role + "." + ext(choice.tracks[i]));
        if (!QFile::rename(qs(outs[i]), dst)) {
            emit finished(id, static_cast<int>(DownloadStatus::Failed), r.bytes, r.totalBytes,
                          "could not move the downloaded video into place", static_cast<int>(ErrorKind::Permanent),
                          -1, "", job_.savePath);
            return;
        }
        if (first.isEmpty()) first = dst;
        kept << QFileInfo(dst).fileName();
    }
    complete(first, r.bytes,
             outs.size() > 1 ? "Video and sound saved as two files (" + kept.join(", ") +
                                   "). Install ffmpeg to get them joined into one."
                             : "");
}

void DownloadWorker::complete(const QString& finalPath, qulonglong bytes, const QString& note) {
    const qlonglong id = job_.id;
    QString sha;
    if (!job_.expectedSha256.isEmpty() || job_.computeSha256) {
        emit stage(id, "Checking SHA-256");
        atomic<bool> stop{false};
        int lastPct = -1;
        const string got = sha256File(s(finalPath), &stop, [&](uint64_t done, uint64_t total) {
            if (control_.load() == CancelReq) stop.store(true);
            const int pct = total ? static_cast<int>(done * 100 / total) : 0;
            if (pct != lastPct) {
                lastPct = pct;
                emit stage(id, QString("Checking SHA-256  %1%").arg(pct));
            }
        });
        emit stage(id, "");
        sha = qs(got);
        if (!job_.expectedSha256.isEmpty() && !sha.isEmpty() && sha != job_.expectedSha256) {
            emit finished(id, static_cast<int>(DownloadStatus::Failed), bytes, bytes,
                          "SHA-256 does not match: expected " + job_.expectedSha256.left(12) + "…, got " +
                              sha.left(12) + "… The file may be damaged or changed; it was kept so you can check it.",
                          static_cast<int>(ErrorKind::Permanent), -1, sha, finalPath);
            return;
        }
    }
    emit finished(id, static_cast<int>(DownloadStatus::Completed), bytes, bytes, note, 0, -1, sha, finalPath);
}
