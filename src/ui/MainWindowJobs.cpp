// MainWindowJobs.cpp  -  ui: adding downloads, running several at once,
// pause / resume / cancel, automatic retry and the daily schedule.

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QThread>
#include <QTimer>
#include <QTime>
#include <QUrl>

#include <algorithm>
#include <filesystem>

#include "core/DownloadTask.h"
#include "core/RetryPolicy.h"
#include "core/Sha256.h"
#include "core/Url.h"
#include "files/FileManager.h"
#include "network/MultipartDownloader.h"
#include "network/StreamDownloader.h"
#include "ui/Background.h"
#include "ui/MainWindow.h"

namespace fs = std::filesystem;
using namespace std;
using namespace ui;

static QString qs(const string& s) { return QString::fromStdString(s); }
static long long nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

// What the user typed, made safe; with no extension the one from `autoName` is kept.
static string cleanUserName(const string& typed, const string& autoName) {
    string name = safeFileName(typed, autoName);
    const string ext = fs::path(autoName).extension().string();
    if (fs::path(name).extension().empty() && !ext.empty()) name += ext;
    return name;
}

// ===========================================================================
// Adding a download
// ===========================================================================

void MainWindow::openAddDialog(const AddRequest& prefill) {
    // Not modal: several can be open (the browser can send more while one is).
    auto* dlg = new AddDialog(state_.settings, isVisible() && !isMinimized() ? this : nullptr);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    if (!dlg->parentWidget()) dlg->setWindowFlag(Qt::WindowStaysOnTopHint);  // over the browser
    dlg->prefill(prefill);
    connect(dlg, &QDialog::accepted, this, [this, dlg]() { addRequest(dlg->request()); });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void MainWindow::pasteLink() {
    const QString text = QApplication::clipboard()->text().trimmed();
    AddRequest r;
    // A copied link, maybe with spaces or more text around it: take the first link.
    for (const QString& word : text.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts))
        if (isHttpUrl(word.toStdString())) {
            r.url = word;
            break;
        }
    showWindow();
    openAddDialog(r);
}

void MainWindow::addFromOutside(const AddRequest& r) {
    if (r.fromBrowser && !state_.settings.confirmBrowserDownloads) {
        AddRequest direct = r;
        direct.startNow = state_.settings.addMode != 1;
        direct.pageConfirmed = true;  // the browser already decided it is a download
        addRequest(direct);
        return;
    }
    openAddDialog(r);
}

void MainWindow::addRequest(AddRequest r) {
    if (r.report || (r.kind == "file" && !r.fileName.isEmpty() && r.pageConfirmed)) {
        finishAdd(r);
        return;
    }
    // Look at the link first (name, size, type), on a background thread.
    if (statusText_) statusText_->setText("Checking link…");
    NetOptions net;
    net.referer = r.referer.toStdString();
    net.cookies = r.cookies.toStdString();
    net.userAgent = r.userAgent.toStdString();
    net.retry.maxRetries = 1;
    const string url = r.url.toStdString();
    QPointer<MainWindow> self(this);
    bg::run([self, r, url, net]() mutable {
        r.report = std::make_shared<LinkReport>(inspectLink(url, net));
        QMetaObject::invokeMethod(qApp, [self, r]() {
            if (self) self->finishAdd(r);
        }, Qt::QueuedConnection);
    });
}

void MainWindow::finishAdd(AddRequest r) {
    const string url = r.url.toStdString();
    if (!isHttpUrl(url)) return;
    const LinkReport* rep = r.report ? r.report.get() : nullptr;
    const bool known = rep && rep->ok;

    if (known && rep->webPage && !r.pageConfirmed) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle("This link is a web page");
        box.setText("This link opens a web page, not a file.");
        box.setInformativeText("You will get the page's HTML, not the pictures or files on it.\n\n"
                               "To download a picture, right-click it in the browser, choose "
                               "\"Copy image address\" and paste that link instead. With the browser "
                               "extension, right-click it and choose \"Download with Parallel Segmented\".");
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.button(QMessageBox::Yes)->setText("Download the page anyway");
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Yes) {
            log("Not added: the link is a web page");
            refreshAll();
            return;
        }
    }

    // Already in the list and not finished? Offer to resume that one instead.
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.url != url || !t.isUnfinished()) continue;
        QMessageBox box(this);
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle("Already in the list");
        box.setText("\"" + qs(t.fileName) + "\" from this link is already in the list.");
        auto* resume = box.addButton("Resume that one", QMessageBox::AcceptRole);
        box.addButton("Download again", QMessageBox::DestructiveRole);
        auto* cancel = box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(resume);
        box.exec();
        if (box.clickedButton() == cancel) return;
        if (box.clickedButton() == resume) {
            if (!r.cookies.isEmpty())
                if (DownloadTask* m = mutableTask(t.id)) m->cookies = r.cookies.toStdString();
            resumeTask(t.id);
            showDetails(t.id);
            return;
        }
        break;
    }

    DownloadTask t;
    t.url = url;
    t.kind = known ? rep->kind : (r.kind.isEmpty() ? string("file") : r.kind.toStdString());
    t.quality = r.quality.toStdString();
    t.referer = r.referer.toStdString();
    t.userAgent = r.userAgent.toStdString();
    t.cookies = r.cookies.toStdString();
    t.expectedSha256 = r.expectedSha256.toStdString();
    const int number = static_cast<int>(model_->queue().size() + 1);

    // The name: typed > the server's (Content-Disposition) > the link's.
    string autoName = makeFileName(url, number);
    if (known && t.kind == "file" && !rep->info.fileName.empty()) autoName = safeFileName(rep->info.fileName, autoName);
    if (known && t.kind == "file" && fs::path(autoName).extension().empty()) {
        const QString ext = extensionForType(qs(rep->info.contentType));
        if (!ext.isEmpty()) autoName += ext.toStdString();
    }
    if (t.isStream()) {
        string base = fs::path(r.fileName.isEmpty() ? autoName : r.fileName.toStdString()).stem().string();
        if (base.empty() || base == "index" || base == "master" || base == "playlist" || base == "manifest")
            base = "video " + to_string(number);
        t.fileName = safeFileName(base, "video") + ".mp4";
    } else {
        t.fileName = r.fileName.isEmpty() ? autoName : cleanUserName(r.fileName.toStdString(), autoName);
    }
    const QString folder = r.folder.isEmpty() ? state_.settings.folder : r.folder;
    if (!ensureFolder(folder.toStdString())) {
        QMessageBox::warning(this, "Folder", "Could not create the folder " + QDir::toNativeSeparators(folder));
        return;
    }
    t.savePath = freeSavePath(folder, t.fileName);
    t.fileName = fs::path(t.savePath).filename().string();  // keep name and path in step
    if (known && t.kind == "file") t.totalBytes = rep->info.totalBytes;
    t.status = r.startNow ? DownloadStatus::Queued : DownloadStatus::Paused;
    t.position = model_->queue().nextPosition();

    DownloadRecord rec = t.toRecord();
    db_.save(rec);  // assigns the id and the timestamps
    t.id = rec.id;
    t.createdAt = rec.createdAt;
    t.updatedAt = rec.updatedAt;
    model_->addTask(t);
    QString how = t.status == DownloadStatus::Paused ? "Added for later " : "Added ";
    if (r.fromBrowser) how += "from the browser ";
    log(how + qs(t.fileName));
    startNext();
    refreshAll();
}

void MainWindow::addLinks(const QStringList& urls, bool startNow, const AddRequest& common) {
    int added = 0;
    long long position = model_->queue().nextPosition();
    for (const QString& u : urls) {
        const string url = u.toStdString();
        if (!isHttpUrl(url)) continue;
        DownloadTask t;
        t.url = url;
        t.referer = common.referer.toStdString();
        t.userAgent = common.userAgent.toStdString();
        t.cookies = common.cookies.toStdString();
        t.fileName = makeFileName(url, static_cast<int>(model_->queue().size() + 1));
        t.savePath = freeSavePath(state_.settings.folder, t.fileName);
        t.fileName = fs::path(t.savePath).filename().string();
        t.status = startNow ? DownloadStatus::Queued : DownloadStatus::Paused;
        t.position = position++;
        DownloadRecord rec = t.toRecord();
        db_.save(rec);
        t.id = rec.id;
        t.createdAt = rec.createdAt;
        t.updatedAt = rec.updatedAt;
        model_->addTask(t);
        ++added;
    }
    if (added) log(QString("Added %1 link%2 from the page").arg(added).arg(added == 1 ? "" : "s"));
    startNext();
    refreshAll();
}

// ===========================================================================
// Running downloads
// ===========================================================================

MainWindow::Job* MainWindow::job(long long id) {
    auto it = jobs_.find(id);
    return it == jobs_.end() ? nullptr : &it.value();
}

void MainWindow::startNext() {
    if (quitting_) return;
    bool started = false;
    while (jobs_.size() < state_.settings.maxSimultaneous) {
        const int idx = model_->queue().nextQueuedIndex(nowMs());
        if (idx < 0) break;
        const DownloadTask* t = model_->taskAt(idx);
        if (!t) break;
        startJob(t->id);
        started = true;
    }
    // The pages show each download's state: rebuild them once, after this event.
    if (started && !refreshQueued_) {
        refreshQueued_ = true;
        QTimer::singleShot(0, this, [this]() {
            refreshQueued_ = false;
            refreshAll();
        });
    }
}

void MainWindow::startJob(long long id) {
    DownloadTask* t = mutableTask(id);
    if (!t || jobs_.contains(id)) return;

    JobSpec spec;
    spec.id = id;
    spec.url = qs(t->url);
    spec.savePath = qs(t->savePath);
    spec.connections = state_.settings.connections;
    spec.referer = qs(t->referer);
    spec.userAgent = qs(t->userAgent);
    spec.cookies = qs(t->cookies);
    spec.kind = qs(t->kind);
    spec.quality = qs(t->quality);
    spec.expectedSha256 = qs(t->expectedSha256);
    spec.computeSha256 = state_.settings.computeSha256;
    spec.mergeStreams = state_.settings.mergeStreams;
    spec.ffmpeg = state_.ffmpeg;

    Job j;
    j.thread = new QThread(this);
    j.worker = new DownloadWorker(spec);  // no parent: it lives on the job's thread
    j.worker->moveToThread(j.thread);
    j.clock.start();
    j.lastBytes = t->bytes;
    connect(j.thread, &QThread::started, j.worker, &DownloadWorker::run);
    connect(j.worker, &DownloadWorker::progress, this, &MainWindow::onProgress);
    connect(j.worker, &DownloadWorker::stage, this, &MainWindow::onStage);
    connect(j.worker, &DownloadWorker::finished, this, &MainWindow::onFinished);
    connect(j.worker, &DownloadWorker::cancelled, this, &MainWindow::onCancelled);
    connect(j.thread, &QThread::finished, j.worker, &QObject::deleteLater);
    connect(j.thread, &QThread::finished, j.thread, &QObject::deleteLater);
    jobs_.insert(id, j);
    state_.running.push_back(id);
    state_.stages.remove(id);

    t->retryAtMs = 0;
    t->status = DownloadStatus::Downloading;
    t->error.clear();
    model_->setStatus(id, DownloadStatus::Downloading);
    saveRecord(id);
    log((t->retries > 0 ? QString("Retry %1: ").arg(t->retries) : QString("Started ")) + qs(t->fileName));
    j.thread->start();
}

void MainWindow::endJob(long long id) {
    auto it = jobs_.find(id);
    if (it == jobs_.end()) return;
    it.value().thread->quit();  // the worker's run() has returned; let the thread end
    jobs_.erase(it);
    state_.running.erase(std::remove(state_.running.begin(), state_.running.end(), id), state_.running.end());
    state_.speeds.remove(id);
    state_.stages.remove(id);
}

void MainWindow::onProgress(qlonglong id, qulonglong bytes, qulonglong total) {
    model_->updateProgress(id, static_cast<uint64_t>(bytes), static_cast<uint64_t>(total));
    Job* j = job(id);
    if (!j) return;
    // Current speed, not the average since the start: bytes in the last half
    // second, smoothed so the number does not jump around.
    const qint64 now = j->clock.elapsed();
    if (j->lastMs < 0 || bytes < j->lastBytes) {
        j->lastBytes = bytes;
        j->lastMs = now;
    } else if (now - j->lastMs >= 500) {
        const double instant =
            static_cast<double>(bytes - j->lastBytes) * 1000.0 / static_cast<double>(now - j->lastMs);
        j->speed = j->speed > 0.0 ? 0.3 * instant + 0.7 * j->speed : instant;
        j->lastBytes = bytes;
        j->lastMs = now;
        state_.speeds.insert(id, j->speed);
        model_->setSpeed(id, j->speed);
    }
}

void MainWindow::onStage(qlonglong id, const QString& text) {
    if (text.isEmpty()) state_.stages.remove(id);
    else state_.stages.insert(id, text);
}

void MainWindow::onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total, const QString& error,
                            int errorKind, int retryAfter, const QString& sha256, const QString& finalPath) {
    const bool userPaused = job(id) && job(id)->userPaused;
    endJob(id);
    DownloadTask* t = mutableTask(id);
    if (!t) {
        startNext();
        return;
    }
    auto status = static_cast<DownloadStatus>(statusInt);
    t->bytes = static_cast<uint64_t>(bytes);
    if (total) t->totalBytes = static_cast<uint64_t>(total);
    if (!finalPath.isEmpty() && finalPath.toStdString() != t->savePath) {
        t->savePath = finalPath.toStdString();
        t->fileName = fs::path(t->savePath).filename().string();
    }
    if (!sha256.isEmpty()) t->sha256 = sha256.toStdString();
    t->error = error.toStdString();
    const QString name = qs(t->fileName);

    if (status == DownloadStatus::Completed) {
        t->retries = 0;
        t->error.clear();
        if (t->totalBytes == 0) t->totalBytes = t->bytes;
        log("Completed " + name);
        notify("Download complete", name, id);
    } else if (status == DownloadStatus::Failed) {
        const AppSettings& s = state_.settings;
        const bool temporary = static_cast<ErrorKind>(errorKind) == ErrorKind::Transient;
        if (temporary && !userPaused && s.autoRetry && t->retries < s.retryAttempts) {
            // Wait, then try again: 10 s, 20 s, 40 s ... (at most 10 minutes),
            // or what the server asked for with Retry-After (at most an hour).
            ++t->retries;
            long long delay = static_cast<long long>(s.retryDelaySeconds) << std::min(t->retries - 1, 10);
            delay = std::min<long long>(delay, 600);
            if (retryAfter > delay) delay = std::min(retryAfter, 3600);
            t->retryAtMs = nowMs() + delay * 1000;
            status = DownloadStatus::Queued;
            log(QString("Will retry %1 in %2 s: %3").arg(name).arg(delay).arg(error));
        } else {
            log("Failed " + name + (error.isEmpty() ? QString() : ": " + error));
            notify("Download failed", name + (error.isEmpty() ? QString() : "\n" + error), id);
        }
    } else if (status == DownloadStatus::Paused) {
        log("Paused " + name);
    }
    t->status = status;
    model_->setStatus(id, status, qs(t->error));
    saveRecord(id);
    startNext();
    refreshAll();
}

void MainWindow::onCancelled(qlonglong id) {
    endJob(id);
    if (const DownloadTask* t = find(id)) log("Cancelled " + qs(t->fileName));
    db_.remove(id);
    model_->removeId(id);
    startNext();
    refreshAll();
}

void MainWindow::housekeeping() {
    // Total speed and its history, for the graph.
    double total = 0;
    for (long long id : state_.running) total += state_.speedOf(id);
    state_.speed = total;
    state_.history.push_back(total);
    while (state_.history.size() > 120) state_.history.removeFirst();

    // Downloads waiting for an automatic retry: count down, start when due.
    const long long now = nowMs();
    bool due = false;
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.status != DownloadStatus::Queued || t.retryAtMs <= 0) continue;
        if (t.retryAtMs <= now) {
            due = true;
            state_.stages.remove(t.id);
        } else {
            const long long secs = (t.retryAtMs - now + 999) / 1000;
            state_.stages.insert(t.id, QString("Retrying in %1 (try %2 of %3)")
                                           .arg(secs >= 120 ? QString("%1 min").arg(secs / 60) : QString("%1 s").arg(secs))
                                           .arg(t.retries)
                                           .arg(state_.settings.retryAttempts));
        }
    }
    if (due) startNext();

    // The daily schedule, about every 20 seconds.
    if (++scheduleTick_ >= 20) {
        scheduleTick_ = 0;
        const ScheduleConfig& c = state_.settings.schedule;
        const QDateTime nowDt = QDateTime::currentDateTime();
        const long long day = QDate(1970, 1, 1).daysTo(nowDt.date());
        const int minute = nowDt.time().hour() * 60 + nowDt.time().minute();
        bool queueRunning = !jobs_.isEmpty();
        for (const DownloadTask& t : model_->queue().tasks())
            if (t.status == DownloadStatus::Queued) queueRunning = true;
        switch (evaluateSchedule(c, day, minute, schedule_, queueRunning)) {
            case ScheduleAction::StartQueue:
                log("Schedule: starting the queue");
                resumeAll();
                break;
            case ScheduleAction::StopQueue:
                log("Schedule: pausing the queue");
                pauseAll();
                break;
            case ScheduleAction::None:
                break;
        }
        QString text;
        if (c.enabled) {
            const long long wait = minutesUntilNextStart(c, day, minute);
            if (wait >= 0) {
                const QDateTime at = nowDt.addSecs(wait * 60);
                const QString when = at.date() == nowDt.date() ? QString("today")
                                   : at.date() == nowDt.date().addDays(1) ? QString("tomorrow")
                                   : at.toString("ddd");
                text = "Next start " + when + " " + qs(minuteText(c.startMinute));
            }
            if (c.stopEnabled) text += (text.isEmpty() ? "" : ", ") + QString("pauses at ") + qs(minuteText(c.stopMinute));
        }
        state_.scheduleText = text;
    }
    updateTray();
}

// ===========================================================================
// Actions on one download
// ===========================================================================

void MainWindow::pauseTask(long long id) {
    DownloadTask* t = mutableTask(id);
    if (!t) return;
    if (Job* j = job(id)) {
        j->userPaused = true;
        j->worker->requestPause();  // stops the transfer, keeps the parts
        state_.stages.insert(id, "Pausing…");
        return;                     // onFinished() reports it as Paused
    }
    if (t->status == DownloadStatus::Queued) {
        t->retryAtMs = 0;
        state_.stages.remove(id);
        model_->setStatus(id, DownloadStatus::Paused);
        saveRecord(id);
        log("Paused " + qs(t->fileName));
        refreshAll();
    }
}

void MainWindow::resumeTask(long long id) {
    DownloadTask* t = mutableTask(id);
    if (!t || !t->isUnfinished() || jobs_.contains(id)) return;
    if (t->status == DownloadStatus::Queued && t->retryAtMs == 0) return;  // already waiting
    log((t->status == DownloadStatus::Failed ? "Retrying " : "Resumed ") + qs(t->fileName));
    t->retryAtMs = 0;
    t->retries = 0;  // the user asked: a fresh set of automatic retries
    state_.stages.remove(id);
    model_->setStatus(id, DownloadStatus::Queued);
    saveRecord(id);
    startNext();
    refreshAll();
}

void MainWindow::cancelTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    if (QMessageBox::question(this, "Cancel download",
                              "Cancel \"" + qs(t->fileName) + "\" and delete what was downloaded?") != QMessageBox::Yes)
        return;
    if (Job* j = job(id)) {
        j->worker->requestCancel();  // the worker deletes its files and emits cancelled()
        state_.stages.insert(id, "Cancelling…");
        return;
    }
    DownloadWorker::removeWorkFiles(qs(t->savePath));
    removeStreamJournal(partPath(t->savePath));
    log("Cancelled " + qs(t->fileName));
    db_.remove(id);
    model_->removeId(id);
    refreshAll();
}

void MainWindow::removeTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t || jobs_.contains(id)) return;  // stop it first
    const bool finished = t->status == DownloadStatus::Completed;
    const QString path = qs(t->savePath);
    bool deleteFile = false;
    if (state_.settings.askBeforeRemove || finished) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle("Remove download");
        box.setText("Remove \"" + qs(t->fileName) + "\" from the list?");
        QCheckBox* del = nullptr;
        if (finished && QFileInfo::exists(path)) {
            del = new QCheckBox("Also delete the file from the disk", &box);
            box.setCheckBox(del);
        } else if (!finished) {
            box.setInformativeText("The parts downloaded so far are deleted.");
        }
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Yes);
        if (state_.settings.askBeforeRemove || del) {
            if (box.exec() != QMessageBox::Yes) return;
        }
        deleteFile = del && del->isChecked();
    }
    if (!finished) DownloadWorker::removeWorkFiles(path);
    if (deleteFile) QFile::remove(path);
    log("Removed " + qs(t->fileName) + (deleteFile ? " and its file" : ""));
    if (auto it = shaJobs_.find(id); it != shaJobs_.end()) it.value()->store(true);
    db_.remove(id);
    model_->removeId(id);
    refreshAll();
    if (stack_->currentIndex() == 1) showPage(0);
}

void MainWindow::openFolderOf(long long id) {
    QString folder = state_.settings.folder;
    if (const DownloadTask* t = find(id)) folder = qs(fs::path(t->savePath).parent_path().string());
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(folder).absoluteFilePath()));
}

void MainWindow::openFileOf(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    const QString path = qs(t->savePath);
    if (!QFileInfo::exists(path)) {
        QMessageBox::information(this, "Open file", "The file is not there any more:\n" + QDir::toNativeSeparators(path));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()));
}

void MainWindow::copyUrlOf(long long id) {
    if (const DownloadTask* t = find(id)) QApplication::clipboard()->setText(qs(t->url));
}

void MainWindow::showDetails(long long id) {
    if (!find(id)) return;
    details_->showTask(id);
    showPage(1);
}

void MainWindow::setPriority(long long id, int priority) {
    DownloadTask* t = mutableTask(id);
    if (!t) return;
    t->priority = std::clamp(priority, 0, 2);
    saveRecord(id);
    static const char* names[] = {"low", "normal", "high"};
    log(QString("Priority of %1: %2").arg(qs(t->fileName), names[t->priority]));
    startNext();
    refreshAll();
}

void MainWindow::moveTask(long long id, int direction) {
    const long long other = model_->queueRef().move(id, direction);
    if (!other) return;
    for (const DownloadTask& t : model_->queue().tasks()) saveRecord(t.id);  // positions were renumbered
    refreshAll();
}

void MainWindow::computeSha(long long id) {
    const DownloadTask* t = find(id);
    if (!t || shaJobs_.contains(id)) return;
    const string path = t->savePath;
    auto stop = std::make_shared<std::atomic<bool>>(false);
    shaJobs_.insert(id, stop);
    state_.checking.insert(id, 0);
    log("Computing SHA-256 of " + qs(t->fileName));
    QPointer<MainWindow> self(this);
    bg::run([self, id, path, stop]() {
        auto report = [self, id](int pct) {
            QMetaObject::invokeMethod(qApp, [self, id, pct]() {
                if (self && self->state_.checking.contains(id)) self->state_.checking.insert(id, pct);
            }, Qt::QueuedConnection);
        };
        int last = -1;
        const string hex = sha256File(path, stop.get(), [&](uint64_t done, uint64_t total) {
            const int pct = total ? static_cast<int>(done * 100 / total) : 0;
            if (pct != last) {
                last = pct;
                report(pct);
            }
        });
        QMetaObject::invokeMethod(qApp, [self, id, hex]() {
            if (!self) return;
            self->shaJobs_.remove(id);
            self->state_.checking.remove(id);
            DownloadTask* t = self->mutableTask(id);
            if (!t) return;
            if (hex.empty()) {
                self->log("Could not read " + qs(t->fileName) + " for the SHA-256");
            } else {
                t->sha256 = hex;
                self->saveRecord(id);
                const bool match = t->expectedSha256.empty() || t->expectedSha256 == hex;
                self->log("SHA-256 of " + qs(t->fileName) + (match ? ": done" : ": DOES NOT MATCH"));
            }
            self->refreshAll();
        }, Qt::QueuedConnection);
    });
}

void MainWindow::pauseAll() {
    int n = 0;
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.status == DownloadStatus::Queued) {
            if (DownloadTask* m = mutableTask(t.id)) m->retryAtMs = 0;
            state_.stages.remove(t.id);
            model_->setStatus(t.id, DownloadStatus::Paused);
            saveRecord(t.id);
            ++n;
        }
    }
    for (auto it = jobs_.begin(); it != jobs_.end(); ++it) {
        it.value().userPaused = true;
        it.value().worker->requestPause();
        state_.stages.insert(it.key(), "Pausing…");
        ++n;
    }
    if (n) log("Paused all");
    refreshAll();
}

void MainWindow::resumeAll() {
    bool any = false;
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.status == DownloadStatus::Paused) {
            if (DownloadTask* m = mutableTask(t.id)) m->retries = 0;
            model_->setStatus(t.id, DownloadStatus::Queued);
            saveRecord(t.id);
            any = true;
        }
    }
    if (any) log("Queue started");
    startNext();
    refreshAll();
}
