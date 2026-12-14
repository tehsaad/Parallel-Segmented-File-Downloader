// MainWindow.cpp  -  ui: the main window (shared work)

#include "ui/MainWindow.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cstdio>       // remove
#include <filesystem>
#include <thread>

namespace fs = std::filesystem;

#include "core/DownloadTask.h"
#include "files/FileManager.h"
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"
#include "ui/TableDelegates.h"
#include "ui/Theme.h"

using namespace std;

// The most segments a download can use (DownloadWorker splits into up to this).
static const int kParts = kMaxParts;

MainWindow::MainWindow(const QString& dbPath, const QString& downloadFolder,
                       QWidget* parent)
    : QMainWindow(parent), downloadFolder_(downloadFolder) {
    setWindowTitle("Personal Download Manager");
    resize(1000, 640);
    setMinimumSize(780, 460);

    ensureFolder(downloadFolder_.toStdString());

    auto* central = new QWidget(this);
    central->setObjectName("central");
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // --- Header bar (serif title, subtitle, parallel badge) ------------------
    auto* headerBar = new QWidget(central);
    headerBar->setObjectName("headerBar");
    auto* hl = new QHBoxLayout(headerBar);
    hl->setContentsMargins(40, 24, 40, 18);
    auto* titles = new QVBoxLayout();
    titles->setSpacing(3);
    auto* title = new QLabel("Downloads", headerBar);
    title->setObjectName("appTitle");
    title->setFont(theme::serif(34, true));
    auto* sub = new QLabel("Multi-connection downloads, paused & resumed with care.", headerBar);
    sub->setObjectName("appSub");
    titles->addWidget(title);
    titles->addWidget(sub);
    hl->addLayout(titles);
    hl->addStretch();
    auto* badge = new QLabel(QString("● UP TO %1 PARALLEL").arg(kParts), headerBar);
    badge->setObjectName("appBadge");
    hl->addWidget(badge, 0, Qt::AlignVCenter);
    root->addWidget(headerBar);

    // hairline under the header (inset to match the list)
    auto* ruleWrap = new QWidget(central);
    auto* rl = new QHBoxLayout(ruleWrap);
    rl->setContentsMargins(40, 0, 40, 0);
    rl->setSpacing(0);
    auto* rule = new QFrame(ruleWrap);
    rule->setFixedHeight(1);
    rule->setStyleSheet("background:#e3dacb;");
    rl->addWidget(rule);
    root->addWidget(ruleWrap);

    // --- Actions row ---------------------------------------------------------
    auto* actions = new QWidget(central);
    actions->setObjectName("actionsRow");
    auto* al = new QHBoxLayout(actions);
    al->setContentsMargins(40, 14, 40, 14);
    al->setSpacing(8);
    auto mkBtn = [&](const QString& text, void (MainWindow::*slot)(), bool primary) {
        auto* b = new QToolButton(actions);
        b->setText(text);
        b->setCursor(Qt::PointingHandCursor);
        if (primary) b->setObjectName("primaryAction");
        connect(b, &QToolButton::clicked, this, slot);
        return b;
    };
    auto vsep = [&]() {
        auto* s = new QFrame(actions);
        s->setFixedSize(1, 22);
        s->setStyleSheet("background:#e3dacb;");
        return s;
    };
    al->addWidget(mkBtn("+   Add URL", &MainWindow::addUrl, true));
    al->addSpacing(6);
    al->addWidget(vsep());
    al->addSpacing(6);
    al->addWidget(mkBtn("Pause", &MainWindow::pauseSelected, false));
    al->addWidget(mkBtn("Resume", &MainWindow::resumeSelected, false));
    al->addWidget(mkBtn("Cancel", &MainWindow::cancelSelected, false));
    al->addSpacing(6);
    al->addWidget(vsep());
    al->addSpacing(6);
    al->addWidget(mkBtn("Remove", &MainWindow::removeSelected, false));
    al->addStretch();
    al->addWidget(mkBtn("Folder…", &MainWindow::chooseFolder, false));
    al->addWidget(mkBtn("Open folder", &MainWindow::openFolder, false));
    root->addWidget(actions);

    // --- List (an airy three-part row, no column headers) --------------------
    model_ = new TaskTableModel(this);
    table_ = new DownloadTableView(this);
    table_->setModel(model_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setFocusPolicy(Qt::NoFocus);
    table_->setWordWrap(false);
    table_->horizontalHeader()->setVisible(false);
    table_->verticalHeader()->setVisible(false);
    table_->verticalHeader()->setDefaultSectionSize(72);
    for (int c : {TaskTableModel::ColSpeed, TaskTableModel::ColSize, TaskTableModel::ColUrl})
        table_->setColumnHidden(c, true);
    table_->setItemDelegateForColumn(TaskTableModel::ColFile, new NameDelegate(this));
    table_->setItemDelegateForColumn(TaskTableModel::ColProgress, new ProgressBarDelegate(this));
    table_->setItemDelegateForColumn(TaskTableModel::ColStatus, new StatusWordDelegate(this));
    table_->horizontalHeader()->setSectionResizeMode(TaskTableModel::ColFile, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(TaskTableModel::ColProgress, QHeaderView::Fixed);
    table_->horizontalHeader()->setSectionResizeMode(TaskTableModel::ColStatus, QHeaderView::Fixed);
    table_->setColumnWidth(TaskTableModel::ColProgress, 300);
    table_->setColumnWidth(TaskTableModel::ColStatus, 150);
    root->addWidget(table_, 1);
    setCentralWidget(central);

    // --- Liveliness: ease progress bars and pulse the active dot -------------
    auto* animTimer = new QTimer(this);
    connect(animTimer, &QTimer::timeout, this, [this]() { model_->tickAnimations(); });
    animTimer->start(33);  // ~30 fps

    statusBar()->showMessage("Ready");

    // Open the database and load any previous downloads.
    if (!db_.open(dbPath.toStdString())) {
        QMessageBox::critical(this, "Database",
                              "Could not open " + dbPath + ":\n" +
                                  QString::fromStdString(db_.lastError()));
    } else {
        vector<DownloadTask> tasks;
        for (const DownloadRecord& r : db_.loadAll()) {
            DownloadTask t = DownloadTask::fromRecord(r);
            // A paused download's real progress is what is already on disk: its
            // .part file plus any parallel-segment files.
            if (t.status == DownloadStatus::Paused) {
                uint64_t onDisk = onDiskBytes(t.savePath);
                if (onDisk > t.bytes) t.bytes = onDisk;
            }
            tasks.push_back(t);
        }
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
    // If a download is running, ask it to stop so process() returns and the
    // worker thread's event loop can exit; otherwise quit()/wait() would block
    // until the whole file finished. The row stays 'downloading' in the DB and
    // loads as Paused next time, with its .part kept.
    if (busy_) worker_->requestPause(runningId_);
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

string MainWindow::freeSavePath(const string& fileName) const {
    fs::path folder(downloadFolder_.toStdString());
    string stem = fs::path(fileName).stem().string();
    string ext = fs::path(fileName).extension().string();

    // A path is already taken if the final file or its .part exists on disk, or
    // if another task in the queue is already heading for it.
    auto taken = [&](const fs::path& candidate) {
        error_code ec;
        if (fs::exists(candidate, ec)) return true;
        if (fs::exists(partPath(candidate.string()), ec)) return true;
        // A multipart download in progress leaves segment files, not a .part yet.
        if (fs::exists(partPath(candidate.string()) + ".0", ec)) return true;
        for (const DownloadTask& t : model_->queue().tasks())
            if (t.savePath == candidate.string()) return true;
        return false;
    };

    fs::path candidate = folder / fileName;
    for (int i = 1; taken(candidate); ++i)
        candidate = folder / (stem + "(" + to_string(i) + ")" + ext);
    return candidate.string();
}

uint64_t MainWindow::onDiskBytes(const string& savePath) const {
    uint64_t sum = partSize(savePath);  // the <savePath>.part file, if any
    string part = partPath(savePath);
    for (int i = 0; i < kParts; ++i) {
        error_code ec;
        auto n = fs::file_size(part + "." + to_string(i), ec);
        if (!ec) sum += static_cast<uint64_t>(n);
    }
    return sum;
}

// Turns what the user typed into a safe file name: the same characters that
// makeFileName replaces become '_'. If the user gave no extension, the one
// from the URL's own name is kept (so "report" becomes "report.pdf").
static string cleanUserName(const string& typed, const string& autoName) {
    string name = typed;
    for (char& c : name) {
        if (string("\\/:*?\"<>|").find(c) != string::npos ||
            static_cast<unsigned char>(c) < 32) {
            c = '_';
        }
    }
    if (name.empty() || name == "." || name == "..") return autoName;
    string ext = fs::path(autoName).extension().string();
    if (fs::path(name).extension().empty() && !ext.empty()) name += ext;
    return name;
}

void MainWindow::addUrl() {
    // A small dialog with two fields: the link, and an optional file name.
    QDialog dlg(this);
    dlg.setWindowTitle("Add download");
    auto* form = new QFormLayout(&dlg);
    auto* urlEdit = new QLineEdit(&dlg);
    auto* nameEdit = new QLineEdit(&dlg);
    urlEdit->setPlaceholderText("https://example.com/file.zip");
    urlEdit->setMinimumWidth(420);
    nameEdit->setPlaceholderText("Leave empty to use the name from the link");
    form->addRow("URL:", urlEdit);
    form->addRow("Save as:", nameEdit);

    const int number = static_cast<int>(model_->queue().size() + 1);
    // While the user types the link, show the name it would get by default.
    connect(urlEdit, &QLineEdit::textChanged, &dlg, [nameEdit, number](const QString& u) {
        QString t = u.trimmed();
        nameEdit->setPlaceholderText(t.isEmpty()
            ? QString("Leave empty to use the name from the link")
            : QString::fromStdString(makeFileName(t.toStdString(), number)));
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText("Download");
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted) return;
    QString url = urlEdit->text().trimmed();
    if (url.isEmpty()) return;
    string typedName = nameEdit->text().trimmed().toStdString();
    string urlStd = url.toStdString();

    // Ask the server what the link is (a HEAD request) on a background thread,
    // so the window does not freeze while it answers. QPointer becomes null if
    // the window is closed before the answer comes back.
    statusBar()->showMessage("Checking link...");
    QPointer<MainWindow> self(this);
    std::thread([self, urlStd, typedName, number]() {
        string type = probeContentType(urlStd);
        QMetaObject::invokeMethod(qApp, [self, urlStd, typedName, number, type]() {
            if (self) self->finishAdd(urlStd, typedName, number, type);
        }, Qt::QueuedConnection);
    }).detach();
}

void MainWindow::finishAdd(const string& url, const string& typedName,
                           int number, const string& contentType) {
    statusBar()->clearMessage();
    if (isWebPage(contentType)) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle("This link is a web page");
        box.setText("This link opens a web page, not a file.");
        box.setInformativeText(
            "You will get the page's HTML, not the images or files on it.\n\n"
            "To download a picture, right-click it in your browser and choose "
            "\"Copy image address\", then paste that link instead.");
        box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        box.button(QMessageBox::Yes)->setText("Download page anyway");
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Yes) {
            statusBar()->showMessage("Not added: the link is a web page");
            return;
        }
    }

    DownloadTask t;
    t.url = url;
    t.fileName = makeFileName(t.url, number);
    if (!typedName.empty()) t.fileName = cleanUserName(typedName, t.fileName);
    t.savePath = freeSavePath(t.fileName);
    t.fileName = fs::path(t.savePath).filename().string();  // keep name and path in step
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
    runStartBytes_ = onDiskBytes(t->savePath);  // bytes already on disk (resume)
    runTimer_.restart();
    lastBytes_ = runStartBytes_;
    lastMs_ = -1;
    speed_ = 0.0;
    QString url = QString::fromStdString(t->url);
    QString savePath = QString::fromStdString(t->savePath);

    model_->setStatus(runningId_, DownloadStatus::Downloading);
    saveRecord(runningId_);
    statusBar()->showMessage("Downloading " + QString::fromStdString(t->fileName) +
                             QString(" (up to %1 parts)").arg(kParts));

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
    // Not running: drop it, delete any .part and segment files, remove the record.
    const DownloadTask* t = model_->taskAt(model_->rowOfId(id));
    if (t) {
        string part = partPath(t->savePath);
        remove(part.c_str());
        removeSegmentFiles(part, kParts);
    }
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

void MainWindow::chooseFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, "Choose download folder",
                                                    downloadFolder_);
    if (dir.isEmpty()) return;
    downloadFolder_ = dir;
    ensureFolder(downloadFolder_.toStdString());
    statusBar()->showMessage("New downloads will be saved to " + downloadFolder_);
}

void MainWindow::onProgress(qlonglong id, qulonglong bytes, qulonglong total) {
    model_->updateProgress(id, static_cast<uint64_t>(bytes),
                           static_cast<uint64_t>(total));
    if (id == runningId_) {
        // Current speed, not the average since the start: connecting, the
        // size probe and any slow start would otherwise pull the number down.
        qint64 now = runTimer_.elapsed();
        if (lastMs_ < 0 || bytes < lastBytes_) {   // first sample, or restarted
            lastBytes_ = bytes;
            lastMs_ = now;
        } else if (now - lastMs_ >= 500) {         // sample every half second
            double instant = static_cast<double>(bytes - lastBytes_) * 1000.0 /
                             static_cast<double>(now - lastMs_);
            speed_ = (speed_ > 0.0) ? 0.3 * instant + 0.7 * speed_ : instant;
            lastBytes_ = bytes;
            lastMs_ = now;
            model_->setSpeed(id, speed_);
        }
    }
}

void MainWindow::onFinished(qlonglong id, int statusInt, qulonglong bytes,
                            qulonglong total, const QString& error) {
    DownloadStatus status = static_cast<DownloadStatus>(statusInt);
    model_->updateProgress(id, static_cast<uint64_t>(bytes),
                           static_cast<uint64_t>(total));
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
