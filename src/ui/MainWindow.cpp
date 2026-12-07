// MainWindow.cpp  -  ui: the main window (shared work)

#include "ui/MainWindow.h"

#include <QDesktopServices>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLineEdit>
#include <QMessageBox>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>
#include <QTableView>

#include <cstdio>  // std::remove

#include "core/DownloadTask.h"
#include "files/FileManager.h"

MainWindow::MainWindow(const QString& dbPath, const QString& downloadFolder,
                       QWidget* parent)
    : QMainWindow(parent), downloadFolder_(downloadFolder) {
    setWindowTitle("Personal Download Manager");
    resize(820, 420);

    ensureFolder(downloadFolder_.toStdString());

    model_ = new TaskTableModel(this);
    table_ = new QTableView(this);
    table_->setModel(model_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(TaskTableModel::ColFile, 200);
    table_->setColumnWidth(TaskTableModel::ColStatus, 100);
    table_->setColumnWidth(TaskTableModel::ColProgress, 80);
    table_->setColumnWidth(TaskTableModel::ColSize, 160);
    setCentralWidget(table_);

    QToolBar* bar = addToolBar("Actions");
    bar->addAction("Add URL", this, &MainWindow::addUrl);
    bar->addSeparator();
    bar->addAction("Pause", this, &MainWindow::pauseSelected);
    bar->addAction("Resume", this, &MainWindow::resumeSelected);
    bar->addAction("Cancel", this, &MainWindow::cancelSelected);
    bar->addSeparator();
    bar->addAction("Remove", this, &MainWindow::removeSelected);
    bar->addAction("Open folder", this, &MainWindow::openFolder);

    statusBar()->showMessage("Ready");

    // Open the database and load any previous downloads.
    if (!db_.open(dbPath.toStdString())) {
        QMessageBox::critical(this, "Database",
                              "Could not open " + dbPath + ":\n" +
                                  QString::fromStdString(db_.lastError()));
    } else {
        std::vector<DownloadTask> tasks;
        for (const DownloadRecord& r : db_.loadAll())
            tasks.push_back(DownloadTask::fromRecord(r));
        model_->setTasks(tasks);
        // Persist any Downloading->Paused conversions that loadAll() applied.
        for (const DownloadTask& t : tasks)
            if (t.status == DownloadStatus::Paused) saveRecord(t.id);
    }

    // Start the background worker.
    worker_ = new DownloadWorker();  // no parent: it is moved to another thread
    worker_->moveToThread(&workerThread_);
    connect(&workerThread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(this, &MainWindow::startTask, worker_, &DownloadWorker::process);
    connect(worker_, &DownloadWorker::progress, this, &MainWindow::onProgress);
    connect(worker_, &DownloadWorker::finished, this, &MainWindow::onFinished);
    connect(worker_, &DownloadWorker::cancelled, this, &MainWindow::onCancelled);
    workerThread_.start();

    // Nothing starts downloading by itself; the user presses Resume/Add.
}

MainWindow::~MainWindow() {
    workerThread_.quit();
    workerThread_.wait();
    db_.close();
}

long long MainWindow::selectedId() const {
    QModelIndexList sel = table_->selectionModel()->selectedRows();
    if (sel.isEmpty()) return 0;
    const DownloadTask* t = model_->taskAt(sel.first().row());
    return t ? t->id : 0;
}

void MainWindow::saveRecord(long long id) {
    int row = model_->rowOfId(id);
    const DownloadTask* t = model_->taskAt(row);
    if (!t) return;
    DownloadRecord r = t->toRecord();
    db_.save(r);
}

void MainWindow::addUrl() {
    bool ok = false;
    QString url = QInputDialog::getText(this, "Add download",
                                        "URL:", QLineEdit::Normal, QString(), &ok);
    url = url.trimmed();
    if (!ok || url.isEmpty()) return;

    DownloadTask t;
    t.url = url.toStdString();
    t.fileName = makeFileName(t.url, static_cast<int>(model_->queue().size() + 1));
    t.savePath = uniquePath(downloadFolder_.toStdString(), t.fileName);
    t.status = DownloadStatus::Queued;

    DownloadRecord r = t.toRecord();
    db_.save(r);          // assigns the id
    t.id = r.id;
    model_->addTask(t);
    startNextIfIdle();
}

void MainWindow::startNextIfIdle() {
    if (busy_) return;
    int idx = model_->queue().nextQueuedIndex();
    if (idx < 0) {
        statusBar()->showMessage("Idle");
        return;
    }
    const DownloadTask* t = model_->taskAt(idx);
    if (!t) return;

    busy_ = true;
    runningId_ = t->id;
    QString url = QString::fromStdString(t->url);
    QString savePath = QString::fromStdString(t->savePath);

    model_->setStatus(runningId_, DownloadStatus::Downloading);
    saveRecord(runningId_);
    statusBar()->showMessage("Downloading " + QString::fromStdString(t->fileName));

    emit startTask(runningId_, url, savePath);
}

void MainWindow::pauseSelected() {
    long long id = selectedId();
    if (id == 0) return;
    if (busy_ && id == runningId_) {
        worker_->requestPause(id);  // aborts the running transfer, keeps .part
    } else {
        // A queued task: just mark it paused so it is skipped.
        const DownloadTask* t = model_->taskAt(model_->rowOfId(id));
        if (t && t->status == DownloadStatus::Queued) {
            model_->setStatus(id, DownloadStatus::Paused);
            saveRecord(id);
        }
    }
}

void MainWindow::resumeSelected() {
    long long id = selectedId();
    if (id == 0) return;
    const DownloadTask* t = model_->taskAt(model_->rowOfId(id));
    if (!t || !t->isUnfinished() || id == runningId_) return;
    model_->setStatus(id, DownloadStatus::Queued);
    saveRecord(id);
    startNextIfIdle();
}

void MainWindow::cancelSelected() {
    long long id = selectedId();
    if (id == 0) return;
    if (busy_ && id == runningId_) {
        worker_->requestCancel(id);  // worker deletes .part and emits cancelled()
        return;
    }
    // Not running: drop it, delete any .part, remove the record.
    const DownloadTask* t = model_->taskAt(model_->rowOfId(id));
    if (t) std::remove(partPath(t->savePath).c_str());
    db_.remove(id);
    model_->removeId(id);
}

void MainWindow::removeSelected() {
    long long id = selectedId();
    if (id == 0 || (busy_ && id == runningId_)) return;  // don't remove the active one
    db_.remove(id);
    model_->removeId(id);
}

void MainWindow::openFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(downloadFolder_));
}

void MainWindow::onProgress(qlonglong id, qulonglong bytes, qulonglong total) {
    model_->updateProgress(id, static_cast<unsigned long>(bytes),
                           static_cast<unsigned long>(total));
}

void MainWindow::onFinished(qlonglong id, int statusInt, qulonglong bytes,
                            qulonglong total, const QString& error) {
    DownloadStatus status = static_cast<DownloadStatus>(statusInt);
    model_->updateProgress(id, static_cast<unsigned long>(bytes),
                           static_cast<unsigned long>(total));
    model_->setStatus(id, status, error);
    saveRecord(id);

    busy_ = false;
    runningId_ = 0;
    startNextIfIdle();
}

void MainWindow::onCancelled(qlonglong id) {
    db_.remove(id);
    model_->removeId(id);
    busy_ = false;
    runningId_ = 0;
    startNextIfIdle();
}
