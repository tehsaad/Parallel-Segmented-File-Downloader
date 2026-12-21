// MainWindow.cpp  -  ui: the main window (shared work)

#include "ui/MainWindow.h"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <cstdio>       // remove
#include <filesystem>
#include <thread>

#include "core/DownloadTask.h"
#include "files/FileManager.h"
#include "network/Downloader.h"
#include "network/MultipartDownloader.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace fs = std::filesystem;
using namespace std;
using namespace ui;

static const int kParts = kMaxParts;  // the most segment files a download can have

static QString qs(const string& s) { return QString::fromStdString(s); }

MainWindow::MainWindow(const QString& dbPath, const QString& downloadFolder, QWidget* parent)
    : QMainWindow(parent), defaultFolder_(downloadFolder) {
    setWindowTitle("Parallel Segmented File Downloader");
    resize(1280, 800);
    setMinimumSize(1060, 640);

    model_ = new TaskTableModel(this);
    state_.queue = &model_->queue();
    state_.settings = AppSettings::load(defaultFolder_);
    ensureFolder(state_.settings.folder.toStdString());

    // ---- layout: sidebar | (toolbar / pages / status band) ----
    auto* central = new QWidget(this);
    central->setObjectName("central");
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildSidebar());

    auto* right = new QWidget(central);
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(0);
    rv->addWidget(buildToolbar());

    stack_ = new QStackedWidget(right);
    downloads_ = new DownloadsPage(&state_, stack_);
    details_ = new DetailsPage(&state_, stack_);
    queuePage_ = new QueuePage(&state_, stack_);
    settingsPage_ = new SettingsPage(defaultFolder_, stack_);
    stack_->addWidget(downloads_);
    stack_->addWidget(details_);
    stack_->addWidget(queuePage_);
    stack_->addWidget(settingsPage_);
    rv->addWidget(stack_, 1);
    rv->addWidget(buildStatusBand());
    root->addWidget(right, 1);
    setCentralWidget(central);

    // ---- page signals ----
    for (PageBase* p : {static_cast<PageBase*>(downloads_), static_cast<PageBase*>(details_),
                        static_cast<PageBase*>(queuePage_)}) {
        connect(p, &PageBase::pauseReq, this, &MainWindow::pauseTask);
        connect(p, &PageBase::resumeReq, this, &MainWindow::resumeTask);
        connect(p, &PageBase::cancelReq, this, &MainWindow::cancelTask);
        connect(p, &PageBase::removeReq, this, &MainWindow::removeTask);
        connect(p, &PageBase::openFolderReq, this, &MainWindow::openFolderOf);
        connect(p, &PageBase::copyUrlReq, this, &MainWindow::copyUrlOf);
        connect(p, &PageBase::detailsReq, this, &MainWindow::showDetails);
    }
    connect(details_, &DetailsPage::retryReq, this, &MainWindow::resumeTask);
    connect(queuePage_, &QueuePage::startQueueReq, this, &MainWindow::resumeAll);
    settingsPage_->load(state_.settings);
    connect(settingsPage_, &SettingsPage::saved, this, [this](const AppSettings& s) {
        state_.settings = s;
        state_.settings.save();
        ensureFolder(s.folder.toStdString());
        log("Settings saved");
        refreshAll();
    });

    // ---- open the database and load any previous downloads ----
    if (!db_.open(dbPath.toStdString())) {
        QMessageBox::critical(this, "Database", "Could not open " + dbPath + ":\n" +
                                                    qs(db_.lastError()));
    } else {
        vector<DownloadTask> tasks;
        for (const DownloadRecord& r : db_.loadAll()) {
            DownloadTask t = DownloadTask::fromRecord(r);
            // A paused download's real progress is what is already on disk.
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

    // ---- background worker ----
    worker_ = new DownloadWorker();  // no parent: it is moved to another thread
    worker_->moveToThread(&workerThread_);
    connect(&workerThread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(this, &MainWindow::startTask, worker_, &DownloadWorker::process);
    connect(worker_, &DownloadWorker::progress, this, &MainWindow::onProgress);
    connect(worker_, &DownloadWorker::finished, this, &MainWindow::onFinished);
    connect(worker_, &DownloadWorker::cancelled, this, &MainWindow::onCancelled);
    workerThread_.start();

    // ---- live numbers a few times a second ----
    auto* tick = new QTimer(this);
    connect(tick, &QTimer::timeout, this, &MainWindow::refreshTick);
    tick->start(250);

    log("App opened");
    refreshAll();
    showPage(0);
    if (state_.settings.startQueueOnOpen) QTimer::singleShot(300, this, &MainWindow::resumeAll);
}

MainWindow::~MainWindow() {
    // If a download is running, ask it to stop so process() returns and the
    // worker thread can exit. The row loads as Paused next time, .part kept.
    if (busy_) worker_->requestPause(runningId_);
    workerThread_.quit();
    workerThread_.wait();
    db_.close();
}

// ===========================================================================
// Building the window
// ===========================================================================

QWidget* MainWindow::buildSidebar() {
    auto* side = new QWidget(this);
    side->setObjectName("sidebar");
    side->setFixedWidth(228);
    auto* v = new QVBoxLayout(side);
    v->setContentsMargins(15, 17, 15, 15);
    v->setSpacing(4);

    // brand
    auto* brand = new QHBoxLayout();
    brand->setSpacing(10);
    auto* mark = new QLabel(side);
    mark->setObjectName("brandMark");
    mark->setFixedSize(34, 34);
    mark->setAlignment(Qt::AlignCenter);
    mark->setPixmap(iconPixmap("download", theme::terra(), 18));
    brand->addWidget(mark);
    auto* names = new QVBoxLayout();
    names->setSpacing(1);
    auto* bn = new QLabel("Parallel Segmented", side);
    bn->setObjectName("brandName");
    brandState_ = new QLabel("● Idle", side);
    brandState_->setObjectName("brandState");
    names->addWidget(bn);
    names->addWidget(brandState_);
    brand->addLayout(names, 1);
    v->addLayout(brand);
    v->addSpacing(14);

    auto navButton = [side](const QString& text, const QString& icon, const char* obj) {
        auto* b = new QPushButton(text, side);
        b->setObjectName(obj);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        QPixmap off = iconPixmap(icon, theme::body(), 16), on = iconPixmap(icon, theme::terra(), 16);
        QIcon ic;
        ic.addPixmap(off, QIcon::Normal, QIcon::Off);
        ic.addPixmap(on, QIcon::Normal, QIcon::On);
        b->setIcon(ic);
        b->setIconSize(QSize(16, 16));
        return b;
    };

    // main navigation
    nav_ = new QButtonGroup(this);
    const char* navNames[] = {"Downloads", "Download details", "Queue", "Settings"};
    const char* navIcons[] = {"download", "file", "queue", "settings"};
    for (int i = 0; i < 4; ++i) {
        auto* b = navButton(navNames[i], navIcons[i], "nav");
        b->setFixedHeight(35);
        nav_->addButton(b, i);
        v->addWidget(b);
    }
    connect(nav_, &QButtonGroup::idClicked, this, [this](int id) {
        // "Download details" from the sidebar shows the running download, if any.
        if (id == 1 && busy_) details_->showTask(runningId_);
        showPage(id);
    });
    v->addSpacing(14);

    auto head = [side](const QString& t) {
        auto* l = new QLabel(t, side);
        l->setObjectName("sideHead");
        return l;
    };
    auto countPill = [side]() {
        auto* l = new QLabel("0", side);
        l->setObjectName("kbd");
        l->setAlignment(Qt::AlignCenter);
        l->setMinimumWidth(24);
        return l;
    };

    // status filters
    v->addWidget(head("STATUS"));
    statusGroup_ = new QButtonGroup(this);
    const char* stNames[] = {"All downloads", "Downloading", "Completed", "Failed"};
    const char* stIcons[] = {"download", "down", "check", "x"};
    QLabel** counts[] = {&countAll_, &countActive_, &countDone_, &countFailed_};
    for (int i = 0; i < 4; ++i) {
        auto* b = navButton(stNames[i], stIcons[i], "filter");
        b->setFixedHeight(29);
        b->setChecked(i == 0);
        auto* bl = new QHBoxLayout(b);
        bl->setContentsMargins(0, 0, 8, 0);
        bl->addStretch();
        *counts[i] = countPill();
        (*counts[i])->setAttribute(Qt::WA_TransparentForMouseEvents);
        bl->addWidget(*counts[i]);
        statusGroup_->addButton(b, i);
        v->addWidget(b);
    }
    connect(statusGroup_, &QButtonGroup::idClicked, this, [this]() {
        showPage(0);
        applyFilter();
    });
    v->addSpacing(12);

    // categories
    v->addWidget(head("CATEGORIES"));
    catGroup_ = new QButtonGroup(this);
    catGroup_->setExclusive(false);
    const char* catNames[] = {"Video", "Software", "Archives", "Documents"};
    const Category cats[] = {Category::Video, Category::Software, Category::Archive, Category::Document};
    for (int i = 0; i < 4; ++i) {
        auto* b = navButton(catNames[i], categoryIcon(cats[i]), "filter");
        b->setFixedHeight(27);
        catGroup_->addButton(b, static_cast<int>(cats[i]));
        v->addWidget(b);
    }
    // One category at a time; clicking the chosen one again clears it.
    connect(catGroup_, &QButtonGroup::idClicked, this, [this](int id) {
        for (QAbstractButton* b : catGroup_->buttons())
            if (catGroup_->id(b) != id) b->setChecked(false);
        typeBox_->blockSignals(true);
        typeBox_->setCurrentIndex(catGroup_->button(id)->isChecked() ? typeBox_->findData(id) : 0);
        typeBox_->blockSignals(false);
        showPage(0);
        applyFilter();
    });

    v->addStretch();

    // storage card
    auto* st = new QFrame(side);
    st->setObjectName("storage");
    auto* sv = new QVBoxLayout(st);
    sv->setContentsMargins(11, 10, 11, 11);
    sv->setSpacing(7);
    auto* sh = new QHBoxLayout();
    sh->setSpacing(7);
    sh->addWidget(iconLabel("box", theme::body(), 13, st));
    auto* stl = new QLabel("Storage", st);
    stl->setStyleSheet("font-size: 12px; font-weight: 600;");
    sh->addWidget(stl);
    sh->addStretch();
    sv->addLayout(sh);
    storageBar_ = new ProgressLine(5, st);
    sv->addWidget(storageBar_);
    storageText_ = new QLabel(st);
    storageText_->setObjectName("meta");
    sv->addWidget(storageText_);
    v->addWidget(st);
    return side;
}

QWidget* MainWindow::buildToolbar() {
    auto* bar = new QWidget(this);
    bar->setObjectName("toolbar");
    bar->setFixedHeight(64);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(24, 0, 24, 0);
    h->setSpacing(9);

    search_ = new QLineEdit(bar);
    search_->setObjectName("search");
    search_->setPlaceholderText("Search downloads");
    search_->setFixedWidth(302);
    search_->setClearButtonEnabled(true);
    auto* sIcon = iconLabel("search", theme::muted(), 14, search_);
    sIcon->move(11, 9);
    auto* kbd = new QLabel("Ctrl K", search_);
    kbd->setObjectName("kbd");
    kbd->adjustSize();
    connect(search_, &QLineEdit::textChanged, this, [this, kbd](const QString& t) {
        kbd->setVisible(t.isEmpty());
        if (stack_->currentIndex() != 0) showPage(0);
        applyFilter();
    });
    QTimer::singleShot(0, kbd, [kbd, this]() { kbd->move(search_->width() - kbd->width() - 9, 8); });
    auto* sc = new QShortcut(QKeySequence("Ctrl+K"), this);
    connect(sc, &QShortcut::activated, search_, [this]() { search_->setFocus(); search_->selectAll(); });
    h->addWidget(search_);

    typeBox_ = new QComboBox(bar);
    typeBox_->addItem("All file types", static_cast<int>(Category::Any));
    typeBox_->addItem("Video", static_cast<int>(Category::Video));
    typeBox_->addItem("Software", static_cast<int>(Category::Software));
    typeBox_->addItem("Archives", static_cast<int>(Category::Archive));
    typeBox_->addItem("Documents", static_cast<int>(Category::Document));
    typeBox_->addItem("Other", static_cast<int>(Category::Other));
    typeBox_->setFixedWidth(140);
    connect(typeBox_, &QComboBox::currentIndexChanged, this, [this]() {
        const int c = typeBox_->currentData().toInt();
        for (QAbstractButton* b : catGroup_->buttons()) b->setChecked(catGroup_->id(b) == c);
        showPage(0);
        applyFilter();
    });
    h->addWidget(typeBox_);
    h->addStretch();

    speedChip_ = new QLabel(bar);
    speedChip_->setObjectName("speedChip");
    h->addWidget(speedChip_, 0, Qt::AlignVCenter);
    h->addSpacing(6);

    auto* add = button("New download", "plus", Btn::Primary, bar);
    auto* resume = button("Resume all", "play", Btn::Normal, bar);
    auto* pause = button("Pause all", "pause", Btn::Normal, bar);
    connect(add, &QPushButton::clicked, this, &MainWindow::addUrl);
    connect(resume, &QPushButton::clicked, this, &MainWindow::resumeAll);
    connect(pause, &QPushButton::clicked, this, &MainWindow::pauseAll);
    h->addWidget(resume);
    h->addWidget(pause);
    h->addWidget(add);
    auto* nsc = new QShortcut(QKeySequence::New, this);
    connect(nsc, &QShortcut::activated, this, &MainWindow::addUrl);
    return bar;
}

QWidget* MainWindow::buildStatusBand() {
    auto* band = new QWidget(this);
    band->setObjectName("statusBand");
    band->setFixedHeight(34);
    auto* h = new QHBoxLayout(band);
    h->setContentsMargins(24, 0, 24, 0);
    h->setSpacing(8);
    statusDot_ = new QLabel("●", band);
    h->addWidget(statusDot_);
    statusText_ = new QLabel(band);
    statusText_->setObjectName("statusText");
    h->addWidget(statusText_);
    h->addStretch();
    h->addWidget(iconLabel("pulse", theme::muted(), 13, band));
    statusSpeed_ = new QLabel(band);
    statusSpeed_->setObjectName("statusSpeed");
    h->addWidget(statusSpeed_);
    return band;
}

void MainWindow::showPage(int index) {
    stack_->setCurrentIndex(index);
    if (QAbstractButton* b = nav_->button(index)) b->setChecked(true);
    if (index == 1) details_->rebuild();
}

void MainWindow::applyFilter() {
    const auto status = static_cast<StatusFilter>(qMax(0, statusGroup_->checkedId()));
    downloads_->setFilter(status, static_cast<Category>(typeBox_->currentData().toInt()),
                          search_->text());
}

// ===========================================================================
// Refreshing
// ===========================================================================

void MainWindow::log(const QString& text) {
    state_.activity.prepend(QDateTime::currentDateTime().toString("HH:mm") + "   " + text);
    while (state_.activity.size() > 20) state_.activity.removeLast();
}

void MainWindow::refreshAll() {
    state_.runningId = runningId_;
    state_.speed = speed_;
    applyFilter();  // rebuilds the Downloads page
    details_->rebuild();
    queuePage_->rebuild();
    refreshTick();
}

void MainWindow::refreshTick() {
    state_.runningId = runningId_;
    state_.speed = busy_ ? speed_ : 0.0;
    downloads_->tick();
    details_->tick();
    queuePage_->tick();

    int all = 0, active = 0, done = 0, failed = 0, waiting = 0;
    for (const DownloadTask& t : model_->queue().tasks()) {
        ++all;
        if (t.status == DownloadStatus::Completed) ++done;
        else if (t.status == DownloadStatus::Failed) ++failed;
        else ++active;
        if (t.status == DownloadStatus::Queued) ++waiting;
    }
    countAll_->setText(QString::number(all));
    countActive_->setText(QString::number(active));
    countDone_->setText(QString::number(done));
    countFailed_->setText(QString::number(failed));

    const QString spd = speedText(state_.speed);
    brandState_->setText(busy_ ? "● Downloading" : "● Idle");
    brandState_->setStyleSheet(QString("color: %1;").arg(busy_ ? theme::terra().name() : theme::muted().name()));
    speedChip_->setText("↓  " + spd);
    statusSpeed_->setText(spd);
    statusDot_->setStyleSheet(QString("color: %1; font-size: 10px;")
                                  .arg(busy_ ? theme::green().name() : theme::faint().name()));
    QString line = busy_ ? QString("Queue running") : QString("Queue stopped");
    line += QString("  ·  %1 downloading").arg(busy_ ? 1 : 0);
    if (waiting) line += QString("  ·  %1 waiting").arg(waiting);
    if (const DownloadTask* t = find(runningId_)) line += "  ·  " + qs(t->fileName);
    statusText_->setText(line);

    QStorageInfo disk(state_.settings.folder);
    if (disk.isValid() && disk.bytesTotal() > 0) {
        const auto total = static_cast<uint64_t>(disk.bytesTotal());
        const auto freeB = static_cast<uint64_t>(disk.bytesAvailable());
        storageBar_->setValue(static_cast<double>(total - freeB) / static_cast<double>(total));
        storageText_->setText(bytesText(freeB) + " free of " + bytesText(total));
    }
}

// ===========================================================================
// Data helpers
// ===========================================================================

const DownloadTask* MainWindow::find(long long id) const {
    if (id == 0) return nullptr;
    return model_->taskAt(model_->rowOfId(id));
}

void MainWindow::saveRecord(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    DownloadRecord r = t->toRecord();
    db_.save(r);
    model_->setTimes(id, r.createdAt, r.updatedAt);  // keep the times the database filled in
}

string MainWindow::freeSavePath(const string& fileName) const {
    fs::path folder(state_.settings.folder.toStdString());
    string stem = fs::path(fileName).stem().string();
    string ext = fs::path(fileName).extension().string();

    // A path is taken if the final file or its .part exists on disk, or if
    // another task in the queue is already heading for it.
    auto taken = [&](const fs::path& candidate) {
        error_code ec;
        if (fs::exists(candidate, ec)) return true;
        if (fs::exists(partPath(candidate.string()), ec)) return true;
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
        if (string("\\/:*?\"<>|").find(c) != string::npos || static_cast<unsigned char>(c) < 32)
            c = '_';
    }
    if (name.empty() || name == "." || name == "..") return autoName;
    string ext = fs::path(autoName).extension().string();
    if (fs::path(name).extension().empty() && !ext.empty()) name += ext;
    return name;
}

// ===========================================================================
// Adding a download
// ===========================================================================

void MainWindow::addUrl() {
    QDialog dlg(this);
    dlg.setWindowTitle("New download");
    auto* form = new QFormLayout(&dlg);
    form->setContentsMargins(20, 18, 20, 16);
    form->setSpacing(10);
    auto* urlEdit = new QLineEdit(&dlg);
    auto* nameEdit = new QLineEdit(&dlg);
    urlEdit->setPlaceholderText("https://example.com/file.zip");
    urlEdit->setMinimumWidth(440);
    nameEdit->setPlaceholderText("Leave empty to use the name from the link");
    form->addRow("URL:", urlEdit);
    form->addRow("Save as:", nameEdit);
    auto* where = muted("Saved to " + QDir::toNativeSeparators(state_.settings.folder) +
                            QString("  ·  up to %1 connections").arg(state_.settings.connections),
                        &dlg);
    form->addRow("", where);

    const int number = static_cast<int>(model_->queue().size() + 1);
    connect(urlEdit, &QLineEdit::textChanged, &dlg, [nameEdit, number](const QString& u) {
        QString t = u.trimmed();
        nameEdit->setPlaceholderText(t.isEmpty() ? QString("Leave empty to use the name from the link")
                                                 : qs(makeFileName(t.toStdString(), number)));
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(state_.settings.addMode == 1 ? "Add to queue" : "Download");
    buttons->button(QDialogButtonBox::Ok)->setObjectName("primary");
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted) return;
    QString url = urlEdit->text().trimmed();
    if (url.isEmpty()) return;
    string typedName = nameEdit->text().trimmed().toStdString();
    string urlStd = url.toStdString();

    // Ask the server what the link is (a HEAD request) on a background thread,
    // so the window does not freeze. QPointer becomes null if the window closes.
    statusText_->setText("Checking link…");
    QPointer<MainWindow> self(this);
    std::thread([self, urlStd, typedName, number]() {
        string type = probeContentType(urlStd);
        QMetaObject::invokeMethod(qApp, [self, urlStd, typedName, number, type]() {
            if (self) self->finishAdd(urlStd, typedName, number, type);
        }, Qt::QueuedConnection);
    }).detach();
}

void MainWindow::finishAdd(const string& url, const string& typedName, int number,
                           const string& contentType) {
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
            log("Not added: the link is a web page");
            refreshAll();
            return;
        }
    }

    DownloadTask t;
    t.url = url;
    t.fileName = makeFileName(t.url, number);
    if (!typedName.empty()) t.fileName = cleanUserName(typedName, t.fileName);
    t.savePath = freeSavePath(t.fileName);
    t.fileName = fs::path(t.savePath).filename().string();  // keep name and path in step
    t.status = state_.settings.addMode == 1 ? DownloadStatus::Paused : DownloadStatus::Queued;

    DownloadRecord r = t.toRecord();
    db_.save(r);  // assigns the id and the timestamps
    t.id = r.id;
    t.createdAt = r.createdAt;
    t.updatedAt = r.updatedAt;
    model_->addTask(t);
    log((t.status == DownloadStatus::Paused ? "Added to queue " : "Added ") + qs(t.fileName));
    startNextIfIdle();
    refreshAll();
}

// ===========================================================================
// Running downloads
// ===========================================================================

void MainWindow::startNextIfIdle() {
    if (busy_) return;
    int idx = model_->queue().nextQueuedIndex();
    if (idx < 0) return;
    const DownloadTask* t = model_->taskAt(idx);
    if (!t) return;

    busy_ = true;
    runningId_ = t->id;
    runTimer_.restart();
    lastBytes_ = onDiskBytes(t->savePath);  // bytes already on disk (resume)
    lastMs_ = -1;
    speed_ = 0.0;
    const QString url = qs(t->url), savePath = qs(t->savePath);
    log("Started " + qs(t->fileName));

    model_->setStatus(runningId_, DownloadStatus::Downloading);
    saveRecord(runningId_);
    emit startTask(runningId_, url, savePath, state_.settings.connections);
}

void MainWindow::pauseTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    if (busy_ && id == runningId_) {
        worker_->requestPause(id);  // aborts the transfer, keeps the parts
        return;                     // onFinished() reports it as Paused
    }
    if (t->status == DownloadStatus::Queued) {
        model_->setStatus(id, DownloadStatus::Paused);
        saveRecord(id);
        log("Paused " + qs(t->fileName));
        refreshAll();
    }
}

void MainWindow::resumeTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t || !t->isUnfinished() || id == runningId_) return;
    log((t->status == DownloadStatus::Failed ? "Retrying " : "Resumed ") + qs(t->fileName));
    model_->setStatus(id, DownloadStatus::Queued);
    saveRecord(id);
    startNextIfIdle();
    refreshAll();
}

void MainWindow::cancelTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    if (QMessageBox::question(this, "Cancel download",
                              "Cancel \"" + qs(t->fileName) + "\" and delete what was downloaded?") !=
        QMessageBox::Yes)
        return;
    if (busy_ && id == runningId_) {
        worker_->requestCancel(id);  // worker deletes the parts and emits cancelled()
        return;
    }
    string part = partPath(t->savePath);
    remove(part.c_str());
    removeSegmentFiles(part, kParts);
    log("Cancelled " + qs(t->fileName));
    db_.remove(id);
    model_->removeId(id);
    refreshAll();
}

void MainWindow::removeTask(long long id) {
    const DownloadTask* t = find(id);
    if (!t || (busy_ && id == runningId_)) return;  // don't remove the active one
    if (state_.settings.askBeforeRemove &&
        QMessageBox::question(this, "Remove download",
                              "Remove \"" + qs(t->fileName) + "\" from the list?\n"
                              "A finished file stays in its folder.") != QMessageBox::Yes)
        return;
    log("Removed " + qs(t->fileName));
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

void MainWindow::copyUrlOf(long long id) {
    if (const DownloadTask* t = find(id)) QApplication::clipboard()->setText(qs(t->url));
}

void MainWindow::showDetails(long long id) {
    if (!find(id)) return;
    details_->showTask(id);
    showPage(1);
}

void MainWindow::pauseAll() {
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.status == DownloadStatus::Queued) {
            model_->setStatus(t.id, DownloadStatus::Paused);
            saveRecord(t.id);
        }
    }
    if (busy_) worker_->requestPause(runningId_);
    log("Paused all");
    refreshAll();
}

void MainWindow::resumeAll() {
    bool any = false;
    for (const DownloadTask& t : model_->queue().tasks()) {
        if (t.status == DownloadStatus::Paused) {
            model_->setStatus(t.id, DownloadStatus::Queued);
            saveRecord(t.id);
            any = true;
        }
    }
    if (any) log("Queue started");
    startNextIfIdle();
    refreshAll();
}

void MainWindow::onProgress(qlonglong id, qulonglong bytes, qulonglong total) {
    model_->updateProgress(id, static_cast<uint64_t>(bytes), static_cast<uint64_t>(total));
    if (id != runningId_) return;
    // Current speed, not the average since the start: bytes in the last half
    // second, smoothed so the number does not jump around.
    qint64 now = runTimer_.elapsed();
    if (lastMs_ < 0 || bytes < lastBytes_) {
        lastBytes_ = bytes;
        lastMs_ = now;
    } else if (now - lastMs_ >= 500) {
        double instant = static_cast<double>(bytes - lastBytes_) * 1000.0 /
                         static_cast<double>(now - lastMs_);
        speed_ = (speed_ > 0.0) ? 0.3 * instant + 0.7 * speed_ : instant;
        lastBytes_ = bytes;
        lastMs_ = now;
        model_->setSpeed(id, speed_);
    }
}

void MainWindow::onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                            const QString& error) {
    auto status = static_cast<DownloadStatus>(statusInt);
    model_->updateProgress(id, static_cast<uint64_t>(bytes), static_cast<uint64_t>(total));
    model_->setStatus(id, status, error);
    saveRecord(id);
    if (const DownloadTask* t = find(id)) {
        const QString n = qs(t->fileName);
        if (status == DownloadStatus::Completed) log("Completed " + n);
        else if (status == DownloadStatus::Failed) log("Failed " + n + (error.isEmpty() ? "" : ": " + error));
        else if (status == DownloadStatus::Paused) log("Paused " + n);
    }
    busy_ = false;
    runningId_ = 0;
    speed_ = 0.0;
    startNextIfIdle();
    refreshAll();
}

void MainWindow::onCancelled(qlonglong id) {
    if (const DownloadTask* t = find(id)) log("Cancelled " + qs(t->fileName));
    db_.remove(id);
    model_->removeId(id);
    busy_ = false;
    runningId_ = 0;
    speed_ = 0.0;
    startNextIfIdle();
    refreshAll();
}
