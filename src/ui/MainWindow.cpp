// MainWindow.cpp  -  ui: the main window: building it, refreshing it, the tray,
// settings and the local socket (shared work). The download work itself is in
// MainWindowJobs.cpp.

#include "ui/MainWindow.h"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <filesystem>

#include "core/DownloadTask.h"
#include "core/RateLimiter.h"
#include "core/Url.h"
#include "files/FileManager.h"
#include "host/Ipc.h"
#include "host/SystemIntegration.h"
#include "network/MultipartDownloader.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

namespace fs = std::filesystem;
using namespace std;
using namespace ui;

static QString qs(const string& s) { return QString::fromStdString(s); }

MainWindow::MainWindow(const QString& dbPath, const QString& downloadFolder, QWidget* parent)
    : QMainWindow(parent), defaultFolder_(downloadFolder) {
    setWindowTitle("Parallel Segmented File Downloader");
    setWindowIcon(appIcon());
    resize(1280, 820);
    setMinimumSize(1080, 660);

    model_ = new TaskTableModel(this);
    state_.queue = &model_->queue();
    state_.settings = AppSettings::load(defaultFolder_);
    ensureFolder(state_.settings.folder.toStdString());
    globalRateLimiter().setLimit(static_cast<uint64_t>(state_.settings.speedLimitKBps) * 1024);
    state_.ffmpeg = findFfmpeg();
    state_.extensionFolder = integration::extensionFolder();
    QSettings q;
    schedule_.lastStartDay = q.value("schedule/lastStartDay", -1).toLongLong();
    schedule_.lastStopDay = q.value("schedule/lastStopDay", -1).toLongLong();

    // ---- open the database and load any previous downloads ----
    int interrupted = 0;
    if (!db_.open(dbPath.toStdString())) {
        QMessageBox::critical(this, "Database", "Could not open " + dbPath + ":\n" + qs(db_.lastError()));
    } else {
        vector<DownloadTask> tasks;
        for (const DownloadRecord& r : db_.loadAll()) {
            DownloadTask t = DownloadTask::fromRecord(r);
            if (t.status == DownloadStatus::Paused || t.status == DownloadStatus::Queued) {
                // The real progress is what is already on disk.
                const uint64_t onDisk = partialBytesOnDisk(partPath(t.savePath));
                if (onDisk > 0) t.bytes = onDisk;
            }
            // Downloading when the app stopped without saying so (a crash, power
            // loss): loadAll() made it Paused; continue it if the user wants that.
            if (r.interrupted) {
                ++interrupted;
                if (state_.settings.resumeInterrupted) t.status = DownloadStatus::Queued;
            }
            tasks.push_back(t);
        }
        model_->setTasks(tasks);
        for (const DownloadTask& t : model_->queue().tasks())
            if (t.status == DownloadStatus::Paused || t.status == DownloadStatus::Queued) saveRecord(t.id);
    }

    buildUi();
    buildShortcuts();
    buildTray();
    qApp->setQuitOnLastWindowClosed(false);

    tick_ = new QTimer(this);
    connect(tick_, &QTimer::timeout, this, &MainWindow::refreshTick);
    tick_->start(250);
    house_ = new QTimer(this);
    connect(house_, &QTimer::timeout, this, &MainWindow::housekeeping);
    house_->start(1000);

    log("App opened");
    if (interrupted)
        log(QString("%1 download%2 had been cut off").arg(interrupted).arg(interrupted == 1 ? "" : "s") +
            (state_.settings.resumeInterrupted ? ": continuing" : ": paused"));
    if (state_.settings.browserIntegration) QTimer::singleShot(1500, this, &MainWindow::registerBrowsers);
    if (state_.settings.launchAtLogin != integration::launchAtLoginEnabled())
        integration::setLaunchAtLogin(state_.settings.launchAtLogin);
    refreshAll();
    showPage(0);
    if (state_.settings.startQueueOnOpen) QTimer::singleShot(300, this, &MainWindow::resumeAll);
    QTimer::singleShot(200, this, &MainWindow::startNext);
}

MainWindow::~MainWindow() {
    // Stop every download; each keeps its parts and journal, and loads as
    // Paused next time (a deliberate quit is not a crash, so no auto-resume).
    for (auto it = jobs_.begin(); it != jobs_.end(); ++it) it.value().worker->requestPause();
    for (auto it = jobs_.begin(); it != jobs_.end(); ++it) {
        it.value().thread->quit();
        it.value().thread->wait(15000);
        if (DownloadTask* t = mutableTask(it.key())) {
            t->status = DownloadStatus::Paused;
            const uint64_t onDisk = partialBytesOnDisk(partPath(t->savePath));
            if (onDisk) t->bytes = onDisk;
            saveRecord(t->id);
        }
    }
    for (auto& flag : shaJobs_) flag->store(true);
    QSettings q;
    q.setValue("schedule/lastStartDay", schedule_.lastStartDay);
    q.setValue("schedule/lastStopDay", schedule_.lastStopDay);
    if (server_) server_->close();
    db_.close();
}

// ===========================================================================
// Building the window
// ===========================================================================

void MainWindow::buildUi() {
    auto* central = new QWidget();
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
    setCentralWidget(central);  // deletes the old one after a theme change

    for (PageBase* p : {static_cast<PageBase*>(downloads_), static_cast<PageBase*>(details_),
                        static_cast<PageBase*>(queuePage_)}) {
        connect(p, &PageBase::pauseReq, this, &MainWindow::pauseTask);
        connect(p, &PageBase::resumeReq, this, &MainWindow::resumeTask);
        connect(p, &PageBase::cancelReq, this, &MainWindow::cancelTask);
        connect(p, &PageBase::removeReq, this, &MainWindow::removeTask);
        connect(p, &PageBase::openFolderReq, this, &MainWindow::openFolderOf);
        connect(p, &PageBase::openFileReq, this, &MainWindow::openFileOf);
        connect(p, &PageBase::copyUrlReq, this, &MainWindow::copyUrlOf);
        connect(p, &PageBase::detailsReq, this, &MainWindow::showDetails);
        connect(p, &PageBase::priorityReq, this, &MainWindow::setPriority);
        connect(p, &PageBase::moveReq, this, &MainWindow::moveTask);
    }
    connect(details_, &DetailsPage::retryReq, this, &MainWindow::resumeTask);
    connect(details_, &DetailsPage::computeShaReq, this, &MainWindow::computeSha);
    connect(queuePage_, &QueuePage::startQueueReq, this, &MainWindow::resumeAll);
    connect(queuePage_, &QueuePage::stopQueueReq, this, &MainWindow::pauseAll);
    connect(queuePage_, &QueuePage::settingsEdited, this, &MainWindow::applySettings);
    settingsPage_->load(state_.settings);
    settingsPage_->showStatus(state_);
    connect(settingsPage_, &SettingsPage::saved, this, &MainWindow::applySettings);
    connect(settingsPage_, &SettingsPage::registerBrowsersReq, this, [this]() {
        registerBrowsers();
        log(state_.browsers.isEmpty() ? QString("No browser found for the extension")
                                      : "Extension helper registered for " + state_.browsers.join(", "));
        refreshAll();
    });
    connect(settingsPage_, &SettingsPage::openExtensionFolderReq, this, [this]() {
        registerBrowsers();  // also copies the extension there
        QDir().mkpath(state_.extensionFolder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(state_.extensionFolder));
    });
}

QWidget* MainWindow::buildSidebar() {
    auto* side = new QWidget();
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
    nav_ = new QButtonGroup(side);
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
        if (id == 1 && !state_.running.empty()) details_->showTask(state_.running.front());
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
    statusGroup_ = new QButtonGroup(side);
    const char* stNames[] = {"All downloads", "Unfinished", "Completed", "Failed"};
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
    catGroup_ = new QButtonGroup(side);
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
    auto* bar = new QWidget();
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
    connect(add, &QPushButton::clicked, this, [this]() { openAddDialog(); });
    connect(resume, &QPushButton::clicked, this, &MainWindow::resumeAll);
    connect(pause, &QPushButton::clicked, this, &MainWindow::pauseAll);
    h->addWidget(resume);
    h->addWidget(pause);
    h->addWidget(add);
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
    if (index == 3) settingsPage_->showStatus(state_);
}

void MainWindow::applyFilter() {
    filterStatus_ = qMax(0, statusGroup_->checkedId());
    filterCategory_ = typeBox_->currentData().toInt();
    filterSearch_ = search_->text();
    downloads_->setFilter(static_cast<StatusFilter>(filterStatus_), static_cast<Category>(filterCategory_),
                          filterSearch_);
}

void MainWindow::buildShortcuts() {
    auto add = [this](const QKeySequence& keys, auto fn) {
        auto* s = new QShortcut(keys, this);
        connect(s, &QShortcut::activated, this, fn);
    };
    add(QKeySequence::New, [this]() { openAddDialog(); });
    add(QKeySequence::Paste, [this]() { pasteLink(); });  // a text box keeps Ctrl+V for itself
    add(QKeySequence("Ctrl+K"), [this]() { search_->setFocus(); search_->selectAll(); });
    add(QKeySequence("Ctrl+F"), [this]() { search_->setFocus(); search_->selectAll(); });
    add(QKeySequence("Ctrl+1"), [this]() { showPage(0); });
    add(QKeySequence("Ctrl+2"), [this]() { showPage(1); });
    add(QKeySequence("Ctrl+3"), [this]() { showPage(2); });
    add(QKeySequence("Ctrl+4"), [this]() { showPage(3); });
    add(QKeySequence("Ctrl+,"), [this]() { showPage(3); });
    add(QKeySequence("Ctrl+Shift+P"), [this]() { pauseAll(); });
    add(QKeySequence("Ctrl+Shift+R"), [this]() { resumeAll(); });
    add(QKeySequence("Ctrl+Q"), [this]() { quitting_ = true; close(); });
    add(QKeySequence(Qt::Key_Escape), [this]() {
        if (search_->hasFocus() && !search_->text().isEmpty()) search_->clear();
        else showPage(0);
    });
    add(QKeySequence(Qt::Key_Delete), [this]() {
        if (stack_->currentIndex() == 1 && details_->shownId()) removeTask(details_->shownId());
    });
}

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
    tray_ = new QSystemTrayIcon(appIcon(), this);
    trayMenu_ = new QMenu(this);
    trayMenu_->addAction("Show window", this, &MainWindow::showWindow);
    trayMenu_->addAction("New download…", this, [this]() { openAddDialog(); });
    trayMenu_->addAction("Download link from clipboard", this, &MainWindow::pasteLink);
    trayMenu_->addSeparator();
    trayMenu_->addAction("Resume all", this, &MainWindow::resumeAll);
    trayMenu_->addAction("Pause all", this, &MainWindow::pauseAll);
    trayMenu_->addSeparator();
    trayMenu_->addAction("Quit", this, [this]() {
        quitting_ = true;
        close();
    });
    tray_->setContextMenu(trayMenu_);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r != QSystemTrayIcon::Trigger && r != QSystemTrayIcon::DoubleClick) return;
        if (isVisible() && !isMinimized() && r == QSystemTrayIcon::Trigger) hide();
        else showWindow();
    });
    connect(tray_, &QSystemTrayIcon::messageClicked, this, [this]() {
        showWindow();
        if (lastNotified_ && find(lastNotified_)) showDetails(lastNotified_);
    });
    tray_->show();
    updateTray();
}

void MainWindow::showWindow() {
    if (isMinimized()) showNormal();
    else show();
    raise();
    activateWindow();
}

void MainWindow::startInBackground() {
    if (tray_ && tray_->isVisible()) {
        hide();
        return;
    }
    showMinimized();  // no tray on this desktop: stay reachable from the task bar
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!quitting_ && state_.settings.closeToTray && tray_ && tray_->isVisible()) {
        hide();
        e->ignore();
        if (!trayHintShown_ && !jobs_.isEmpty()) {
            tray_->showMessage("Still downloading",
                               "The app keeps working in the tray. Right-click its icon to quit.",
                               QSystemTrayIcon::Information, 4000);
            trayHintShown_ = true;
        }
        return;
    }
    if (!quitting_ && !jobs_.isEmpty()) {
        const auto answer = QMessageBox::question(
            this, "Quit",
            QString("%1 download%2 running. Quit and pause %3?\nThey continue from where they stopped "
                    "next time.")
                .arg(jobs_.size()).arg(jobs_.size() == 1 ? " is" : "s are").arg(jobs_.size() == 1 ? "it" : "them"));
        if (answer != QMessageBox::Yes) {
            e->ignore();
            return;
        }
    }
    quitting_ = true;
    e->accept();
    if (tray_) tray_->hide();
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

void MainWindow::showEvent(QShowEvent* e) {
    QMainWindow::showEvent(e);
    if (tick_ && !tick_->isActive()) tick_->start(250);
    refreshAll();
}

void MainWindow::hideEvent(QHideEvent* e) {
    QMainWindow::hideEvent(e);
    if (tick_) tick_->stop();  // nothing to draw: stay light in the background
}

void MainWindow::changeEvent(QEvent* e) {
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange && tick_) {
        if (isMinimized()) tick_->stop();
        else if (isVisible() && !tick_->isActive()) {
            tick_->start(250);
            refreshAll();
        }
    }
}

// ===========================================================================
// Refreshing
// ===========================================================================

void MainWindow::log(const QString& text) {
    state_.activity.prepend(QDateTime::currentDateTime().toString("HH:mm") + "   " + text);
    while (state_.activity.size() > 30) state_.activity.removeLast();
}

void MainWindow::notify(const QString& title, const QString& text, long long id) {
    if (!state_.settings.notifications || !tray_ || !tray_->isVisible()) return;
    if (isVisible() && isActiveWindow()) return;  // the user is looking already
    lastNotified_ = id;
    tray_->showMessage(title, text, QSystemTrayIcon::Information, 6000);
}

void MainWindow::refreshAll() {
    if (!isVisible() || isMinimized()) {
        updateTray();
        return;
    }
    applyFilter();  // rebuilds the Downloads page
    details_->rebuild();
    queuePage_->rebuild();
    refreshTick();
}

void MainWindow::refreshTick() {
    if (!isVisible() || isMinimized()) return;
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

    const bool busy = !jobs_.isEmpty();
    const QString spd = speedText(state_.speed);
    brandState_->setText(busy ? QString("● Downloading %1").arg(jobs_.size()) : QString("● Idle"));
    brandState_->setStyleSheet(QString("color: %1;").arg(busy ? theme::terra().name() : theme::muted().name()));
    speedChip_->setText("↓  " + spd);
    statusSpeed_->setText(spd);
    statusDot_->setStyleSheet(QString("color: %1; font-size: 10px;")
                                  .arg(busy ? theme::green().name() : theme::faint().name()));
    QString line = busy || waiting ? QString("Queue running") : QString("Queue stopped");
    line += QString("  ·  %1 downloading").arg(jobs_.size());
    if (waiting) line += QString("  ·  %1 waiting").arg(waiting);
    if (state_.settings.speedLimitKBps > 0) line += "  ·  limit " + speedText(state_.settings.speedLimitKBps * 1024.0);
    if (!state_.scheduleText.isEmpty()) line += "  ·  " + state_.scheduleText;
    statusText_->setText(line);

    QStorageInfo disk(state_.settings.folder);
    if (disk.isValid() && disk.bytesTotal() > 0) {
        const auto total = static_cast<uint64_t>(disk.bytesTotal());
        const auto freeB = static_cast<uint64_t>(disk.bytesAvailable());
        storageBar_->setValue(static_cast<double>(total - freeB) / static_cast<double>(total));
        storageText_->setText(bytesText(freeB) + " free of " + bytesText(total));
    }
}

void MainWindow::updateTray() {
    if (!tray_) return;
    QString tip = "Parallel Segmented File Downloader";
    if (!jobs_.isEmpty()) {
        uint64_t have = 0, total = 0;
        for (long long id : state_.running)
            if (const DownloadTask* t = find(id)) {
                have += t->bytes;
                total += t->totalBytes;
            }
        tip += QString("\n%1 downloading · %2").arg(jobs_.size()).arg(speedText(state_.speed));
        if (total) tip += QString(" · %1%").arg(have * 100 / total);
    } else {
        tip += "\nIdle";
    }
    tray_->setToolTip(tip);
}

// ===========================================================================
// Settings
// ===========================================================================

QString MainWindow::findFfmpeg() const {
    const QString chosen = state_.settings.ffmpegPath;
    if (!chosen.isEmpty() && QFileInfo(chosen).isExecutable()) return chosen;
    const QString here = QCoreApplication::applicationDirPath();
    for (const QString& f : {here + "/ffmpeg", here + "/ffmpeg.exe"})
        if (QFileInfo(f).isExecutable()) return f;
    return QStandardPaths::findExecutable("ffmpeg");
}

void MainWindow::registerBrowsers() {
    if (!state_.settings.browserIntegration) {
        integration::unregisterBrowserHost();
        state_.browsers.clear();
        return;
    }
    const integration::Result r = integration::registerBrowserHost();
    state_.browsers = r.browsers;
    for (const QString& e : r.errors) log("Browser helper: " + e);
    if (settingsPage_) settingsPage_->showStatus(state_);
}

void MainWindow::applyTheme(int theme) {
    theme::setDark(theme == 1);
    theme::applyColors(*qApp);
    const int page = stack_ ? stack_->currentIndex() : 0;
    const long long shown = details_ ? details_->shownId() : 0;
    const QString search = filterSearch_;
    const int type = filterCategory_;
    buildUi();
    search_->setText(search);
    typeBox_->setCurrentIndex(qMax(0, typeBox_->findData(type)));
    details_->showTask(shown);
    showPage(page);
}

void MainWindow::applySettings(const AppSettings& s) {
    const AppSettings old = state_.settings;
    state_.settings = s;
    state_.settings.save();
    ensureFolder(s.folder.toStdString());
    globalRateLimiter().setLimit(static_cast<uint64_t>(s.speedLimitKBps) * 1024);
    state_.ffmpeg = findFfmpeg();
    if (s.launchAtLogin != old.launchAtLogin) {
        QString err;
        if (!integration::setLaunchAtLogin(s.launchAtLogin, &err)) log("Could not change start at sign-in: " + err);
    }
    if (s.browserIntegration != old.browserIntegration) registerBrowsers();
    if (s.schedule.enabled != old.schedule.enabled || s.schedule.startMinute != old.schedule.startMinute ||
        s.schedule.stopMinute != old.schedule.stopMinute || s.schedule.daysMask != old.schedule.daysMask ||
        s.schedule.stopEnabled != old.schedule.stopEnabled) {
        schedule_ = ScheduleState();  // a new schedule starts fresh
        scheduleTick_ = 1000;         // check it at the next tick
    }
    if (s.theme != old.theme) {
        applyTheme(s.theme);
        log(s.theme == 1 ? "Dark theme" : "Light theme");
    } else if (sender() == settingsPage_) {
        log("Settings saved");
    }
    if (sender() != queuePage_) queuePage_->rebuild();
    settingsPage_->load(state_.settings);
    settingsPage_->showStatus(state_);
    startNext();  // more downloads may run now
    refreshTick();
}

// ===========================================================================
// The local socket: a second copy of the app, the browser helper
// ===========================================================================

bool MainWindow::startLocalServer() {
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);  // only this user may talk to it
    const QString name = ipc::serverName();
    if (!server_->listen(name)) {
        QLocalServer::removeServer(name);  // left over from a crash (Unix)
        if (!server_->listen(name)) {
            log("The browser helper cannot reach the app: " + server_->errorString());
            return false;
        }
    }
    connect(server_, &QLocalServer::newConnection, this, &MainWindow::onLocalConnection);
    return true;
}

void MainWindow::onLocalConnection() {
    while (QLocalSocket* s = server_->nextPendingConnection()) {
        auto buffer = std::make_shared<QByteArray>();
        connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QLocalSocket::readyRead, this, [this, s, buffer]() {
            buffer->append(s->readAll());
            if (buffer->size() > (4 << 20)) {  // nobody sends that much
                s->abort();
                return;
            }
            int nl;
            while ((nl = buffer->indexOf('\n')) >= 0) {
                const QByteArray line = buffer->left(nl);
                buffer->remove(0, nl + 1);
                QJsonParseError err{};
                const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
                const QJsonObject reply = (err.error == QJsonParseError::NoError && doc.isObject())
                                              ? handleMessage(doc.object())
                                              : QJsonObject{{"ok", false}, {"error", "bad message"}};
                s->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + "\n");
                s->flush();
            }
        });
        QTimer::singleShot(15000, s, [s]() { s->abort(); });  // never keep one open forever
    }
}

static AddRequest requestFrom(const QJsonObject& m) {
    AddRequest r;
    r.url = m.value("url").toString().trimmed();
    r.fileName = m.value("fileName").toString().trimmed();
    r.referer = m.value("referrer").toString();
    r.cookies = m.value("cookies").toString();
    r.userAgent = m.value("userAgent").toString();
    r.kind = m.value("kind").toString();
    if (r.kind != "hls" && r.kind != "dash" && r.kind != "file") r.kind.clear();
    r.quality = m.value("quality").toString();
    r.fromBrowser = m.value("fromBrowser").toBool();
    r.folder = m.value("folder").toString();
    return r;
}

QJsonObject MainWindow::statusJson() const {
    QJsonArray list;
    int n = 0;
    for (const DownloadTask& t : model_->queue().ordered()) {
        const bool running = state_.isRunning(t.id);
        if (!running && n >= 12) continue;
        if (!running) ++n;
        list.append(QJsonObject{{"id", static_cast<double>(t.id)},
                                {"name", qs(t.fileName)},
                                {"status", running ? QString("downloading") : qs(statusToText(t.status)).toLower()},
                                {"bytes", static_cast<double>(t.bytes)},
                                {"total", static_cast<double>(t.totalBytes)},
                                {"percent", t.percent()},
                                {"speed", state_.speedOf(t.id)},
                                {"stage", state_.stages.value(t.id)},
                                {"error", qs(t.error)}});
    }
    return {{"ok", true}, {"running", true}, {"speed", state_.speed}, {"downloads", list}};
}

QJsonObject MainWindow::handleMessage(const QJsonObject& m) {
    const QString cmd = m.value("cmd").toString();
    if (cmd == "ping") return {{"ok", true}, {"version", "1.1"}};
    if (cmd == "show") {
        QTimer::singleShot(0, this, &MainWindow::showWindow);
        return {{"ok", true}};
    }
    if (cmd == "status") return statusJson();
    if (cmd == "quit") {  // "PersonalDownloadManagerGUI --quit", and the tests
        QTimer::singleShot(0, this, [this]() {
            quitting_ = true;
            close();
        });
        return {{"ok", true}};
    }
    if (cmd == "add") {
        AddRequest r = requestFrom(m);
        if (!isHttpUrl(r.url.toStdString())) return {{"ok", false}, {"error", "not an http(s) link"}};
        if (r.fromBrowser && !state_.settings.browserIntegration)
            return {{"ok", false}, {"error", "the browser extension is turned off in the app"}};
        QTimer::singleShot(0, this, [this, r]() { addFromOutside(r); });
        return {{"ok", true}, {"accepted", true}};
    }
    if (cmd == "addMany") {
        if (!state_.settings.browserIntegration)
            return {{"ok", false}, {"error", "the browser extension is turned off in the app"}};
        QList<LinkListDialog::Link> links;
        QSet<QString> seen;
        for (const QJsonValue& v : m.value("links").toArray()) {
            const QJsonObject o = v.toObject();
            const QString url = o.value("url").toString().trimmed();
            if (!isHttpUrl(url.toStdString()) || seen.contains(url)) continue;
            seen.insert(url);
            links.append({url, o.value("name").toString().trimmed().left(200)});
        }
        if (links.isEmpty()) return {{"ok", false}, {"error", "no downloadable links"}};
        AddRequest common = requestFrom(m);
        QTimer::singleShot(0, this, [this, links, common]() {
            auto* dlg = new LinkListDialog(links, isVisible() ? this : nullptr);
            dlg->setAttribute(Qt::WA_DeleteOnClose);
            dlg->setWindowFlag(Qt::WindowStaysOnTopHint);
            connect(dlg, &QDialog::accepted, this, [this, dlg, common]() {
                addLinks(dlg->chosen(), dlg->startNow(), common);
            });
            dlg->show();
            dlg->raise();
            dlg->activateWindow();
        });
        return {{"ok", true}, {"accepted", true}, {"count", static_cast<int>(links.size())}};
    }
    if (cmd == "control") {
        const QString action = m.value("action").toString();
        const auto id = static_cast<long long>(m.value("id").toDouble());
        QTimer::singleShot(0, this, [this, action, id]() {
            if (action == "pause") pauseTask(id);
            else if (action == "resume") resumeTask(id);
            else if (action == "pauseAll") pauseAll();
            else if (action == "resumeAll") resumeAll();
            else if (action == "openFile") openFileOf(id);
            else if (action == "openFolder") openFolderOf(id);
            else if (action == "details") { showWindow(); showDetails(id); }
        });
        return {{"ok", true}};
    }
    return {{"ok", false}, {"error", "unknown command"}};
}

// ===========================================================================
// Data helpers
// ===========================================================================

const DownloadTask* MainWindow::find(long long id) const {
    if (id == 0) return nullptr;
    return model_->taskAt(model_->rowOfId(id));
}

DownloadTask* MainWindow::mutableTask(long long id) {
    return id == 0 ? nullptr : model_->queueRef().findId(id);
}

void MainWindow::saveRecord(long long id) {
    const DownloadTask* t = find(id);
    if (!t) return;
    DownloadRecord r = t->toRecord();
    db_.save(r);
    model_->setTimes(id, r.createdAt, r.updatedAt);  // keep the times the database filled in
}

string MainWindow::freeSavePath(const QString& folderText, const string& fileName) const {
    fs::path folder(folderText.toStdString());
    const string stem = fs::path(fileName).stem().string();
    const string ext = fs::path(fileName).extension().string();

    // A path is taken if the file or any of its work files exists on disk, or
    // if another download is already heading for it.
    auto taken = [&](const fs::path& candidate) {
        error_code ec;
        if (fs::exists(candidate, ec)) return true;
        for (const QString& w : DownloadWorker::workFiles(qs(candidate.string())))
            if (fs::exists(w.toStdString(), ec)) return true;
        for (const DownloadTask& t : model_->queue().tasks())
            if (t.savePath == candidate.string()) return true;
        return false;
    };

    fs::path candidate = folder / fileName;
    for (int i = 1; taken(candidate) && i < 10000; ++i) candidate = folder / (stem + "(" + to_string(i) + ")" + ext);
    return candidate.string();
}
