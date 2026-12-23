// Pages.cpp  -  ui: Downloads, Details, Queue and Settings screens (shared work)

#include "ui/Pages.h"

#include <algorithm>
#include <filesystem>

#include <QButtonGroup>
#include <QClipboard>
#include <QGuiApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "files/FileManager.h"  // partPath
#include "network/MultipartDownloader.h"
#include "ui/Theme.h"

namespace fs = std::filesystem;
using namespace ui;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

bool UiState::isRunning(long long id) const {
    return std::find(running.begin(), running.end(), id) != running.end();
}

SegmentInfo readSegments(const std::string& savePath) {
    SegmentInfo info;
    info.segments = readSegmentsOnDisk(partPath(savePath), &info.total);
    return info;
}

static QString qs(const std::string& s) { return QString::fromStdString(s); }

static QLabel* titleLabel(const QString& text, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setStyleSheet(QString("font-family: '%1'; font-size: 28px; font-weight: 700; color: %2;")
                         .arg(theme::serifFamily(), theme::ink().name()));
    return l;
}

// Pill text and tone for a download's state.
static void statePill(const DownloadTask& t, QString& text, Tone& tone) {
    const int pct = t.percent();
    switch (t.status) {
        case DownloadStatus::Completed:
            text = "COMPLETED · " + bytesText(t.totalBytes ? t.totalBytes : t.bytes);
            tone = Tone::Green;
            break;
        case DownloadStatus::Failed:
            text = "FAILED";
            tone = Tone::Red;
            break;
        case DownloadStatus::Paused:
            text = pct >= 0 ? QString("PAUSED · %1%").arg(pct) : QString("PAUSED");
            tone = Tone::Ochre;
            break;
        case DownloadStatus::Queued:
            text = t.retryAtMs > 0 ? QString("RETRYING") : QString("QUEUED");
            tone = t.retryAtMs > 0 ? Tone::Ochre : Tone::Neutral;
            break;
        case DownloadStatus::Downloading:
            text = pct >= 0 ? QString("DOWNLOADING · %1%").arg(pct) : QString("DOWNLOADING");
            tone = Tone::Accent;
            break;
    }
}

static void toneColors(Tone tone, QColor& fg, QColor& bg) {
    fg = theme::terra();
    bg = theme::terraWash();
    if (tone == Tone::Green) { fg = theme::green(); bg = theme::greenWash(); }
    if (tone == Tone::Red) { fg = theme::red(); bg = theme::redWash(); }
    if (tone == Tone::Ochre) { fg = theme::ochre(); bg = theme::ochreWash(); }
    if (tone == Tone::Neutral) { fg = theme::body(); bg = theme::neutralWash(); }
}

// A label that clips long file names instead of widening the window.
static QLabel* nameLabel(const QString& text, const char* objectName, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setObjectName(objectName);
    l->setToolTip(text);
    l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    l->setMinimumWidth(40);
    return l;
}

static QScrollArea* scrollWrap(QWidget* body, QWidget* parent) {
    auto* sa = new QScrollArea(parent);
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    body->setObjectName("scrollBody");
    sa->setWidget(body);
    return sa;
}

static void clearLayout(QLayout* l) {
    while (QLayoutItem* it = l->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        if (QLayout* c = it->layout()) clearLayout(c);
        delete it;
    }
}

static QString kindText(const DownloadTask& t) {
    if (t.kind == "hls") return "HLS video";
    if (t.kind == "dash") return "DASH video";
    return "File";
}

static QSpinBox* spin(int lo, int hi, const QString& suffix, QWidget* parent) {
    auto* s = new QSpinBox(parent);
    s->setRange(lo, hi);
    if (!suffix.isEmpty()) s->setSuffix(suffix);
    s->setFixedWidth(140);
    return s;
}

// The meta line under a running download: "1.2 GB of 4 GB · 8.1 MB/s · 6m left · 8 connections".
static QString runningMeta(const DownloadTask& t, double spd, const QString& stage) {
    QStringList bits;
    bits << (t.totalBytes ? bytesText(t.bytes) + " of " + bytesText(t.totalBytes) : bytesText(t.bytes));
    if (!stage.isEmpty()) {
        bits << stage;
        return bits.join("  ·  ");
    }
    bits << speedText(spd);
    const QString eta = t.totalBytes > t.bytes ? etaText(t.totalBytes - t.bytes, spd) : QString();
    if (!eta.isEmpty()) bits << eta;
    if (t.isStream()) {
        bits << kindText(t);
    } else {
        const size_t n = readSegments(t.savePath).segments.size();
        const int conns = n ? static_cast<int>(n) : 1;
        bits << QString("%1 part%2").arg(conns).arg(conns == 1 ? "" : "s");
    }
    return bits.join("  ·  ");
}

// ---------------------------------------------------------------------------
// PageBase
// ---------------------------------------------------------------------------

PageBase::PageBase(const UiState* st, QWidget* parent) : QWidget(parent), st_(st) {
    setObjectName("page");
}

const DownloadTask* PageBase::task(long long id) const {
    int i = st_->queue->indexOfId(id);
    return i < 0 ? nullptr : &st_->queue->at(static_cast<std::size_t>(i));
}

QWidget* PageBase::heading(const QString& title, const QString& sub, QWidget* right) {
    auto* w = new QWidget(this);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    auto* v = new QVBoxLayout();
    v->setSpacing(4);
    v->addWidget(titleLabel(title, w));
    auto* s = new QLabel(sub, w);
    s->setObjectName("sub");
    v->addWidget(s);
    h->addLayout(v, 1);
    if (right) h->addWidget(right, 0, Qt::AlignVCenter);
    return w;
}

QWidget* PageBase::historyRow(const DownloadTask& t, QWidget* parent, bool queueControls) {
    auto* f = new ClickFrame(parent);
    f->setObjectName("histRow");
    f->setCursor(Qt::PointingHandCursor);
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(11, 7, 11, 7);
    h->setSpacing(10);

    QString pillText;
    Tone tone;
    statePill(t, pillText, tone);
    QColor fg, bg;
    toneColors(tone, fg, bg);

    const QString name = qs(t.fileName);
    auto* chip = new QLabel(f);
    chip->setObjectName("typeChip");
    chip->setFixedSize(34, 34);
    chip->setAlignment(Qt::AlignCenter);
    chip->setStyleSheet(QString("background: %1; border-radius: 8px;").arg(bg.name()));
    chip->setPixmap(iconPixmap(t.isStream() ? QString("film") : categoryIcon(categoryOf(name)), fg, 17));
    h->addWidget(chip);

    auto* info = new QVBoxLayout();
    info->setSpacing(4);
    info->addWidget(nameLabel(name, "fileName", f));
    const QString stage = st_->stages.value(t.id);
    const bool running = st_->isRunning(t.id);
    if (running) {
        auto* m = new QLabel(runningMeta(t, st_->speedOf(t.id), stage), f);
        m->setObjectName("meta");
        m->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        info->addWidget(m);
    } else if (t.status != DownloadStatus::Completed && t.bytes > 0 && t.totalBytes > 0) {
        auto* pr = new QHBoxLayout();
        pr->setSpacing(7);
        auto* bar = new ProgressLine(4, f);
        bar->setFixedWidth(145);
        bar->setValue(static_cast<double>(t.bytes) / static_cast<double>(t.totalBytes));
        pr->addWidget(bar);
        auto* pct = new QLabel(QString("%1%  ·  %2 of %3")
                                   .arg(t.percent())
                                   .arg(bytesText(t.bytes), bytesText(t.totalBytes)),
                               f);
        pct->setObjectName("mono");
        pr->addWidget(pct);
        if (!stage.isEmpty()) {
            auto* sl = new QLabel("·  " + stage, f);
            sl->setObjectName("meta");
            pr->addWidget(sl);
        }
        pr->addStretch();
        info->addLayout(pr);
    } else if (!stage.isEmpty()) {
        auto* e = new QLabel(stage, f);
        e->setObjectName("meta");
        info->addWidget(e);
    } else if (t.status == DownloadStatus::Failed && !t.error.empty()) {
        auto* e = new QLabel(qs(t.error), f);
        e->setObjectName("meta");
        e->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        e->setToolTip(qs(t.error));
        info->addWidget(e);
    }
    h->addLayout(info, 1);
    const long long id = t.id;

    if (queueControls) {
        auto* prio = new QComboBox(f);
        prio->addItems({"Low", "Normal", "High"});
        prio->setCurrentIndex(std::clamp(t.priority, 0, 2));
        prio->setFixedWidth(92);
        prio->setToolTip("Higher priority starts first");
        connect(prio, &QComboBox::activated, this, [this, id](int p) { emit priorityReq(id, p); });
        h->addWidget(prio);
        auto* up = button("", "up", Btn::Normal, f);
        auto* down = button("", "down", Btn::Normal, f);
        up->setToolTip("Move up");
        down->setToolTip("Move down");
        if (up->icon().isNull()) up->setText("▲");
        if (down->icon().isNull()) down->setText("▼");
        connect(up, &QPushButton::clicked, this, [this, id]() { emit moveReq(id, -1); });
        connect(down, &QPushButton::clicked, this, [this, id]() { emit moveReq(id, +1); });
        h->addWidget(up);
        h->addWidget(down);
    }
    h->addWidget(pill(pillText, tone, f));

    QPushButton* act = nullptr;
    switch (t.status) {
        case DownloadStatus::Completed:
            act = button("Open", "file", Btn::Normal, f);
            connect(act, &QPushButton::clicked, this, [this, id]() { emit openFileReq(id); });
            h->addWidget(act);
            act = button("Folder", "folder", Btn::Normal, f);
            connect(act, &QPushButton::clicked, this, [this, id]() { emit openFolderReq(id); });
            break;
        case DownloadStatus::Failed:
            act = button("Retry", "retry", Btn::Normal, f);
            connect(act, &QPushButton::clicked, this, [this, id]() { emit resumeReq(id); });
            break;
        case DownloadStatus::Paused:
            act = button("Resume", "play", Btn::Normal, f);
            connect(act, &QPushButton::clicked, this, [this, id]() { emit resumeReq(id); });
            break;
        case DownloadStatus::Queued:
        case DownloadStatus::Downloading:
            act = button("Pause", "pause", Btn::Normal, f);
            connect(act, &QPushButton::clicked, this, [this, id]() { emit pauseReq(id); });
            break;
    }
    h->addWidget(act);
    connect(f, &ClickFrame::clicked, this, [this, id]() { emit detailsReq(id); });
    return f;
}

// ---------------------------------------------------------------------------
// DownloadsPage
// ---------------------------------------------------------------------------

static const size_t kMaxActiveCards = 3;  // the rest of the running downloads are rows

DownloadsPage::DownloadsPage(const UiState* st, QWidget* parent) : PageBase(st, parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);
    v->addWidget(heading("Downloads", "Track active transfers and manage your downloaded files."));

    activeBox_ = new QVBoxLayout();
    activeBox_->setSpacing(10);
    v->addLayout(activeBox_);

    // --- history heading ---
    auto* hh = new QHBoxLayout();
    hh->setSpacing(9);
    auto* ht = new QLabel("Download history", this);
    ht->setObjectName("sectionTitle");
    hh->addWidget(ht);
    hh->addStretch();
    historyCount_ = new QLabel(this);
    historyCount_->setObjectName("meta");
    hh->addWidget(historyCount_);
    auto* topB = button("↑  Top", "", Btn::Ghost, this);
    auto* olderB = button("↓  Older downloads", "", Btn::Ghost, this);
    hh->addWidget(topB);
    hh->addWidget(olderB);
    v->addLayout(hh);

    // --- history list ---
    auto* body = new QWidget(this);
    rows_ = new QVBoxLayout(body);
    rows_->setContentsMargins(0, 0, 4, 0);
    rows_->setSpacing(7);
    scroll_ = scrollWrap(body, this);
    v->addWidget(scroll_, 1);
    connect(topB, &QPushButton::clicked, this, [this]() { scroll_->verticalScrollBar()->setValue(0); });
    connect(olderB, &QPushButton::clicked, this, [this]() {
        QScrollBar* sb = scroll_->verticalScrollBar();
        sb->setValue(sb->value() + sb->pageStep());
    });

    // --- recent activity + speed graph ---
    auto* bottom = new QHBoxLayout();
    bottom->setSpacing(14);
    QVBoxLayout* cv = nullptr;
    QFrame* act = card(this, &cv);
    cv->setContentsMargins(12, 10, 12, 10);
    cv->setSpacing(5);
    auto* atl = new QHBoxLayout();
    atl->setSpacing(9);
    atl->addWidget(iconLabel("pulse", theme::terra(), 14, act));
    auto* atx = new QLabel("Recent activity", act);
    atx->setObjectName("fileName");
    atl->addWidget(atx);
    atl->addStretch();
    cv->addLayout(atl);
    activity_ = new QLabel(act);
    activity_->setObjectName("meta");
    activity_->setWordWrap(true);
    activity_->setMinimumHeight(48);
    activity_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    cv->addWidget(activity_);
    bottom->addWidget(act, 1);

    QVBoxLayout* gv = nullptr;
    QFrame* gc = card(this, &gv);
    gc->setFixedWidth(380);
    gv->setContentsMargins(12, 10, 12, 10);
    gv->setSpacing(4);
    auto* gt = new QHBoxLayout();
    gt->addWidget(iconLabel("down", theme::terra(), 14, gc));
    auto* gl = new QLabel("Speed", gc);
    gl->setObjectName("fileName");
    gt->addWidget(gl);
    gt->addStretch();
    graphText_ = new QLabel(gc);
    graphText_->setObjectName("mono");
    gt->addWidget(graphText_);
    gv->addLayout(gt);
    graph_ = new SpeedGraph(gc);
    gv->addWidget(graph_);
    bottom->addWidget(gc);
    v->addLayout(bottom);
}

void DownloadsPage::setFilter(StatusFilter s, Category c, const QString& search) {
    status_ = s;
    category_ = c;
    search_ = search.trimmed();
    rebuild();
}

bool DownloadsPage::matches(const DownloadTask& t) const {
    switch (status_) {
        case StatusFilter::All: break;
        case StatusFilter::Active:
            if (!(t.status == DownloadStatus::Queued || t.status == DownloadStatus::Downloading ||
                  t.status == DownloadStatus::Paused))
                return false;
            break;
        case StatusFilter::Completed:
            if (t.status != DownloadStatus::Completed) return false;
            break;
        case StatusFilter::Failed:
            if (t.status != DownloadStatus::Failed) return false;
            break;
    }
    if (category_ != Category::Any && categoryOf(qs(t.fileName)) != category_) return false;
    if (!search_.isEmpty() && !qs(t.fileName).contains(search_, Qt::CaseInsensitive) &&
        !qs(t.url).contains(search_, Qt::CaseInsensitive))
        return false;
    return true;
}

std::vector<long long> DownloadsPage::shownActive() const {
    std::vector<long long> ids;
    for (long long id : st_->running) {
        const DownloadTask* t = task(id);
        if (t && matches(*t)) ids.push_back(id);
        if (ids.size() == kMaxActiveCards) break;
    }
    return ids;
}

void DownloadsPage::buildActive() {
    clearLayout(activeBox_);
    active_.clear();
    activeIds_ = shownActive();
    for (long long id : activeIds_) {
        auto* card = new ClickFrame(this);
        card->setObjectName("activeCard");
        card->setCursor(Qt::PointingHandCursor);
        auto* av = new QVBoxLayout(card);
        av->setContentsMargins(14, 12, 14, 12);
        av->setSpacing(9);
        auto* ar = new QHBoxLayout();
        ar->setSpacing(12);
        ActiveView view;
        view.id = id;
        view.icon = new QLabel(card);
        view.icon->setFixedSize(42, 42);
        view.icon->setAlignment(Qt::AlignCenter);
        view.icon->setStyleSheet(QString("background: %1; border-radius: 9px;").arg(theme::terraWash().name()));
        ar->addWidget(view.icon);
        auto* ai = new QVBoxLayout();
        ai->setSpacing(6);
        view.name = nameLabel("", "activeName", card);
        ai->addWidget(view.name);
        auto* am = new QHBoxLayout();
        am->setSpacing(9);
        view.pill = pill("DOWNLOADING", Tone::Accent, card);
        am->addWidget(view.pill);
        view.meta = new QLabel(card);
        view.meta->setObjectName("meta");
        view.meta->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        am->addWidget(view.meta, 1);
        ai->addLayout(am);
        ar->addLayout(ai, 1);
        auto* pauseB = button("Pause", "pause", Btn::Normal, card);
        auto* folderB = button("Folder", "folder", Btn::Normal, card);
        auto* copyB = button("Copy link", "link", Btn::Normal, card);
        auto* cancelB = button("Cancel", "x", Btn::Normal, card);
        for (QPushButton* b : {pauseB, folderB, copyB, cancelB}) ar->addWidget(b);
        av->addLayout(ar);
        view.bar = new ProgressLine(6, card);
        av->addWidget(view.bar);
        activeBox_->addWidget(card);
        connect(pauseB, &QPushButton::clicked, this, [this, id]() { emit pauseReq(id); });
        connect(folderB, &QPushButton::clicked, this, [this, id]() { emit openFolderReq(id); });
        connect(copyB, &QPushButton::clicked, this, [this, id, copyB]() {
            emit copyUrlReq(id);
            flashConfirm(copyB, "Copied");
        });
        connect(cancelB, &QPushButton::clicked, this, [this, id]() { emit cancelReq(id); });
        connect(card, &ClickFrame::clicked, this, [this, id]() { emit detailsReq(id); });
        active_.push_back(view);
    }
}

void DownloadsPage::rebuild() {
    buildActive();
    clearLayout(rows_);
    int shown = 0, finished = 0;
    uint64_t finishedBytes = 0;
    for (const DownloadTask& t : st_->queue->tasks()) {
        if (t.status == DownloadStatus::Completed) {
            ++finished;
            finishedBytes += t.totalBytes ? t.totalBytes : t.bytes;
        }
        if (std::find(activeIds_.begin(), activeIds_.end(), t.id) != activeIds_.end() || !matches(t)) continue;
        rows_->addWidget(historyRow(t, rows_->parentWidget()));
        ++shown;
    }
    if (shown == 0 && activeIds_.empty()) {
        auto* e = muted(st_->queue->empty()
                            ? "No downloads yet. Click “New download”, paste a link (Ctrl+V), or use the browser extension."
                            : "Nothing matches this filter.",
                        rows_->parentWidget(), 13);
        e->setAlignment(Qt::AlignCenter);
        e->setWordWrap(true);
        e->setMinimumHeight(120);
        rows_->addWidget(e);
    }
    rows_->addStretch();
    historyCount_->setText(QString("%1 finished  ·  %2 total").arg(finished).arg(bytesText(finishedBytes)));
    tick();
}

void DownloadsPage::tick() {
    if (shownActive() != activeIds_) {  // a download started or stopped: new cards
        rebuild();
        return;
    }
    for (const ActiveView& v : active_) {
        const DownloadTask* t = task(v.id);
        if (!t) continue;
        const QString name = qs(t->fileName);
        if (v.name->text() != name) {
            v.name->setText(name);
            v.name->setToolTip(name);
            v.icon->setPixmap(iconPixmap(t->isStream() ? QString("film") : categoryIcon(categoryOf(name)),
                                         theme::terra(), 22));
        }
        const int pct = t->percent();
        setPill(v.pill, pct >= 0 ? QString("DOWNLOADING · %1%").arg(pct) : "DOWNLOADING", Tone::Accent);
        v.meta->setText(runningMeta(*t, st_->speedOf(v.id), st_->stages.value(v.id)));
        v.bar->setValue(t->totalBytes ? static_cast<double>(t->bytes) / t->totalBytes : -1.0);
    }
    activity_->setText(st_->activity.isEmpty() ? QString("Nothing yet.") : st_->activity.mid(0, 3).join("\n"));
    graph_->setSamples(st_->history);
    double peak = 0;
    for (double x : st_->history) peak = std::max(peak, x);
    graphText_->setText(speedText(st_->speed) + (peak > 0 ? "   peak " + speedText(peak) : QString()));
}

// ---------------------------------------------------------------------------
// DetailsPage
// ---------------------------------------------------------------------------

DetailsPage::DetailsPage(const UiState* st, QWidget* parent) : PageBase(st, parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    empty_ = new QWidget(this);
    auto* ev = new QVBoxLayout(empty_);
    ev->setContentsMargins(24, 20, 24, 16);
    ev->addWidget(heading("Download details", "Pick a download in the list to see everything about it."));
    ev->addStretch();
    outer->addWidget(empty_);

    body_ = new QWidget(this);
    auto* v = new QVBoxLayout(body_);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);
    stateTag_ = pill("", Tone::Accent, body_);
    v->addWidget(heading("Download details", "", stateTag_));
    title_ = body_->findChildren<QLabel*>("sub").value(0);
    if (title_) {
        title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }

    // --- progress card ---
    auto* pc = new QFrame(body_);
    pc->setObjectName("activeCard");
    auto* pv = new QVBoxLayout(pc);
    pv->setContentsMargins(15, 15, 15, 15);
    pv->setSpacing(12);
    auto* top = new QHBoxLayout();
    top->setSpacing(12);
    percent_ = new QLabel(pc);
    percent_->setObjectName("bigPercent");
    top->addWidget(percent_);
    sizeLine_ = new QLabel(pc);
    sizeLine_->setStyleSheet("font-size: 13px; font-weight: 600;");
    top->addWidget(sizeLine_);
    top->addStretch();
    rate_ = new QLabel(pc);
    rate_->setObjectName("mono");
    top->addWidget(rate_);
    pv->addLayout(top);
    bar_ = new ProgressLine(6, pc);
    pv->addWidget(bar_);
    auto* btns = new QHBoxLayout();
    btns->setSpacing(8);
    pause_ = button("Pause", "pause", Btn::Normal, pc);
    resume_ = button("Resume", "play", Btn::Normal, pc);
    retry_ = button("Retry", "retry", Btn::Normal, pc);
    cancel_ = button("Cancel", "x", Btn::Normal, pc);
    open_ = button("Open file", "file", Btn::Normal, pc);
    folder_ = button("Open folder", "folder", Btn::Normal, pc);
    copy_ = button("Copy URL", "link", Btn::Normal, pc);
    remove_ = button("Remove", "trash", Btn::Danger, pc);
    for (QPushButton* b : {pause_, resume_, retry_, cancel_}) btns->addWidget(b);
    btns->addStretch();
    for (QPushButton* b : {open_, folder_, copy_, remove_}) btns->addWidget(b);
    pv->addLayout(btns);
    v->addWidget(pc);
    connect(pause_, &QPushButton::clicked, this, [this]() { emit pauseReq(id_); });
    connect(resume_, &QPushButton::clicked, this, [this]() { emit resumeReq(id_); });
    connect(retry_, &QPushButton::clicked, this, [this]() { emit retryReq(id_); });
    connect(cancel_, &QPushButton::clicked, this, [this]() { emit cancelReq(id_); });
    connect(open_, &QPushButton::clicked, this, [this]() { emit openFileReq(id_); });
    connect(folder_, &QPushButton::clicked, this, [this]() { emit openFolderReq(id_); });
    connect(copy_, &QPushButton::clicked, this, [this]() {
        emit copyUrlReq(id_);
        flashConfirm(copy_, "Copied");
    });
    connect(remove_, &QPushButton::clicked, this, [this]() { emit removeReq(id_); });

    // --- error banner ---
    auto* bn = new QFrame(body_);
    bn->setObjectName("banner");
    auto* bh = new QHBoxLayout(bn);
    bh->setContentsMargins(14, 10, 14, 10);
    bh->setSpacing(10);
    bh->addWidget(iconLabel("warning", theme::ochre(), 16, bn));
    auto* bt = new QLabel("Download failed", bn);
    bt->setStyleSheet(QString("color: %1; font-weight: 700;").arg(theme::ochre().name()));
    bh->addWidget(bt);
    bannerText_ = new QLabel(bn);
    bannerText_->setWordWrap(true);
    bh->addWidget(bannerText_, 1);
    banner_ = bn;
    v->addWidget(bn);

    // --- transfer information ---
    QVBoxLayout* iv = nullptr;
    QFrame* ic = card(body_, &iv);
    iv->addWidget(cardTitle("doc", "Transfer information", ic));
    iv->addWidget(divider(ic));
    auto cell = [this, ic](const QString& key, bool upper) {
        auto* w = new QWidget(ic);
        auto* cv = new QVBoxLayout(w);
        cv->setContentsMargins(0, 0, 0, 0);
        cv->setSpacing(3);
        auto* k = new QLabel(upper ? key.toUpper() : key, w);
        k->setObjectName("infoKey");
        auto* val = new QLabel("—", w);
        val->setObjectName("infoVal");
        val->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        val->setTextInteractionFlags(Qt::TextSelectableByMouse);
        cv->addWidget(k);
        cv->addWidget(val);
        info_.insert(key, val);
        return w;
    };
    auto* g1 = new QGridLayout();
    g1->setHorizontalSpacing(24);
    g1->addWidget(cell("Source URL", true), 0, 0);
    g1->addWidget(cell("Saved to", true), 0, 1);
    g1->setColumnStretch(0, 1);
    g1->setColumnStretch(1, 1);
    iv->addLayout(g1);
    iv->addWidget(divider(ic));
    auto* g2 = new QGridLayout();
    g2->setHorizontalSpacing(24);
    g2->setVerticalSpacing(12);
    const char* keys[] = {"Downloaded", "Total size", "Current speed", "Time left",
                          "Started", "Completed", "Automatic retries", "Connections / format"};
    for (int i = 0; i < 8; ++i) g2->addWidget(cell(keys[i], false), i / 4, i % 4);
    for (int c = 0; c < 4; ++c) g2->setColumnStretch(c, 1);
    iv->addLayout(g2);
    iv->addWidget(divider(ic));
    auto* integ = new QHBoxLayout();
    integ->setSpacing(9);
    integ->addWidget(cell("Integrity (SHA-256)", false), 1);
    copySha_ = button("Copy", "link", Btn::Normal, ic);
    computeSha_ = button("Compute SHA-256", "check", Btn::Normal, ic);
    integ->addWidget(copySha_, 0, Qt::AlignBottom);
    integ->addWidget(computeSha_, 0, Qt::AlignBottom);
    iv->addLayout(integ);
    connect(computeSha_, &QPushButton::clicked, this, [this]() { emit computeShaReq(id_); });
    connect(copySha_, &QPushButton::clicked, this, [this]() {
        const DownloadTask* t = task(id_);
        if (t && !t->sha256.empty()) {
            QGuiApplication::clipboard()->setText(qs(t->sha256));
            flashConfirm(copySha_, "Copied");
        }
    });
    v->addWidget(ic);

    // --- segments ---
    QVBoxLayout* sv = nullptr;
    QFrame* sc = card(body_, &sv);
    segTag_ = pill("", Tone::Neutral, sc);
    sv->addWidget(cardTitle("queue", "Segments", sc, segTag_));
    segGrid_ = new QGridLayout();
    segGrid_->setHorizontalSpacing(9);
    segGrid_->setVerticalSpacing(9);
    sv->addLayout(segGrid_);
    segNote_ = muted("", sc);
    segNote_->setWordWrap(true);
    sv->addWidget(segNote_);
    v->addWidget(sc);
    v->addStretch();

    scrollArea_ = scrollWrap(body_, this);
    outer->addWidget(scrollArea_, 1);
    showTask(0);
}

void DetailsPage::showTask(long long id) {
    id_ = id;
    segCount_ = -1;
    rebuild();
}

void DetailsPage::rebuild() {
    const DownloadTask* t = task(id_);
    if (!t) {  // fall back to a running download, then the newest one
        if (!st_->running.empty()) t = task(st_->running.front());
        if (!t && !st_->queue->empty()) t = &st_->queue->at(0);
        if (t) { id_ = t->id; segCount_ = -1; }
    }
    empty_->setVisible(t == nullptr);
    scrollArea_->setVisible(t != nullptr);
    if (t) fill(*t);
}

void DetailsPage::tick() {
    if (!isVisible()) return;
    if (const DownloadTask* t = task(id_)) fill(*t);
}

void DetailsPage::fill(const DownloadTask& t) {
    const bool running = st_->isRunning(t.id);
    const QString name = qs(t.fileName);
    if (title_) { title_->setText(name); title_->setToolTip(name); }
    QString pt; Tone tone;
    statePill(t, pt, tone);
    setPill(stateTag_, pt.section(" · ", 0, 0), tone);

    const int pct = t.percent();
    percent_->setText(pct >= 0 ? QString("%1%").arg(pct) : QString("—"));
    sizeLine_->setText(t.totalBytes ? bytesText(t.bytes) + " of " + bytesText(t.totalBytes)
                                    : bytesText(t.bytes) + (t.bytes ? " (size unknown)" : ""));
    const double spd = running ? st_->speedOf(t.id) : 0.0;
    const QString stage = st_->stages.value(t.id);
    const QString eta = (running && t.totalBytes > t.bytes) ? etaText(t.totalBytes - t.bytes, spd) : QString();
    if (!stage.isEmpty()) rate_->setText(stage);
    else rate_->setText(running ? speedText(spd) + (eta.isEmpty() ? "" : "   ·   " + eta) : QString());
    if (t.status == DownloadStatus::Completed) bar_->setColor(theme::green());
    else bar_->setGradient();
    bar_->setValue(t.totalBytes ? static_cast<double>(t.bytes) / t.totalBytes : (running ? -1.0 : 0.0));

    const auto s = t.status;
    pause_->setEnabled(s == DownloadStatus::Downloading || s == DownloadStatus::Queued);
    resume_->setEnabled(s == DownloadStatus::Paused);
    retry_->setEnabled(s == DownloadStatus::Failed);
    cancel_->setEnabled(s != DownloadStatus::Completed);
    open_->setEnabled(s == DownloadStatus::Completed);
    remove_->setEnabled(!running);

    banner_->setVisible(s == DownloadStatus::Failed);
    bannerText_->setText(t.error.empty() ? QString("The download stopped.")
                                         : qs(t.error) + ". Press Retry to continue from where it stopped.");

    info_["Source URL"]->setText(qs(t.url));
    info_["Source URL"]->setToolTip(qs(t.url));
    {
        // A long path: keep its start and its file name, cut the middle.
        QLabel* l = info_["Saved to"];
        const QString full = QDir::toNativeSeparators(qs(t.savePath));
        const int w = l->width() > 80 ? l->width() : 480;
        l->setText(l->fontMetrics().elidedText(full, Qt::ElideMiddle, w));
        l->setToolTip(full);
    }
    info_["Downloaded"]->setText(bytesText(t.bytes));
    info_["Total size"]->setText(t.totalBytes ? bytesText(t.totalBytes) : QString("Unknown"));
    info_["Current speed"]->setText(running ? speedText(spd) : QString("—"));
    info_["Time left"]->setText(eta.isEmpty() ? QString("—") : eta.section(" left", 0, 0));
    info_["Started"]->setText(t.createdAt.empty() ? QString("—") : qs(t.createdAt));
    info_["Completed"]->setText(s == DownloadStatus::Completed && !t.updatedAt.empty() ? qs(t.updatedAt)
                                                                                     : QString("—"));
    const AppSettings& set = st_->settings;
    info_["Automatic retries"]->setText(set.autoRetry ? QString("%1 of %2 used").arg(t.retries).arg(set.retryAttempts)
                                                      : QString("Off (turn on in Settings)"));

    // Integrity
    QString integrity;
    if (st_->checking.contains(t.id)) {
        integrity = QString("Computing… %1%").arg(st_->checking.value(t.id));
    } else if (!t.sha256.empty()) {
        integrity = qs(t.sha256);
        if (!t.expectedSha256.empty())
            integrity += t.expectedSha256 == t.sha256 ? "   ✓ matches" : "   ✗ does not match " + qs(t.expectedSha256);
    } else if (!t.expectedSha256.empty()) {
        integrity = "Will be checked against " + qs(t.expectedSha256);
    } else {
        integrity = s == DownloadStatus::Completed ? "Not computed" : "Computed when the download finishes (if turned on)";
    }
    info_["Integrity (SHA-256)"]->setText(integrity);
    info_["Integrity (SHA-256)"]->setToolTip(integrity);
    computeSha_->setVisible(s == DownloadStatus::Completed && t.sha256.empty());
    computeSha_->setEnabled(!st_->checking.contains(t.id));
    copySha_->setVisible(!t.sha256.empty());

    // Segments
    SegmentInfo seg = t.isStream() ? SegmentInfo() : readSegments(t.savePath);
    const int n = static_cast<int>(seg.segments.size());
    if (t.isStream()) {
        info_["Connections / format"]->setText(kindText(t) + (t.quality.empty() ? "" : " · " + qs(t.quality)));
    } else {
        info_["Connections / format"]->setText(
            n > 1 ? QString("%1 parts").arg(n)
                  : (s == DownloadStatus::Completed ? QString("One file") : QString("1 (single stream)")));
    }
    setPill(segTag_, QString("%1 PART%2").arg(n ? n : 1).arg(n > 1 ? "S" : ""), Tone::Neutral);
    segTag_->setVisible(n > 0);

    if (n != segCount_) {  // the split changed: rebuild the chips
        clearLayout(segGrid_);
        segLabels_.clear();
        segBars_.clear();
        QWidget* host = segGrid_->parentWidget();
        for (int i = 0; i < n; ++i) {
            auto* chip = new QFrame(host);
            chip->setObjectName("segChip");
            auto* cv = new QVBoxLayout(chip);
            cv->setContentsMargins(9, 7, 9, 8);
            cv->setSpacing(6);
            auto* l = new QLabel(chip);
            l->setObjectName("mono");
            cv->addWidget(l);
            auto* b = new ProgressLine(4, chip);
            cv->addWidget(b);
            segGrid_->addWidget(chip, i / 4, i % 4);
            segLabels_.push_back(l);
            segBars_.push_back(b);
        }
        for (int c = 0; c < 4; ++c) segGrid_->setColumnStretch(c, n ? 1 : 0);
        segCount_ = n;
    }
    for (int i = 0; i < n; ++i) {
        const Segment& g = seg.segments[static_cast<size_t>(i)];
        segLabels_[i]->setText(QString("#%1  %2 / %3").arg(i + 1).arg(bytesText(g.done), bytesText(g.length())));
        segBars_[i]->setValue(g.length() ? static_cast<double>(g.done) / g.length() : 0.0);
    }
    if (t.isStream())
        segNote_->setText("A video stream is many small pieces. Several are fetched at the same time and written in order.");
    else if (n > 0)
        segNote_->setText("Each part has its own connection. When a part finishes early, it takes half of the "
                          "biggest part left, so all connections stay busy until the end.");
    else if (s == DownloadStatus::Completed)
        segNote_->setText("Finished: all parts are in the final file.");
    else
        segNote_->setText("Parts appear here once the download starts and the server allows byte ranges.");
}

// ---------------------------------------------------------------------------
// QueuePage
// ---------------------------------------------------------------------------

QueuePage::QueuePage(const UiState* st, QWidget* parent) : PageBase(st, parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);
    startStop_ = button("Start queue", "play", Btn::Primary, this);
    connect(startStop_, &QPushButton::clicked, this, [this]() {
        const bool running = !st_->running.empty() || st_->queue->nextQueuedIndex() >= 0;
        if (running) emit stopQueueReq();
        else emit startQueueReq();
    });
    v->addWidget(heading("Queue", "Control what starts next, how many run at once, and when.", startStop_));

    // --- summary banner ---
    auto* sb = new QFrame(this);
    sb->setObjectName("queueBanner");
    auto* sh = new QHBoxLayout(sb);
    sh->setContentsMargins(14, 11, 14, 11);
    sh->setSpacing(10);
    summaryTag_ = pill("QUEUE STOPPED", Tone::Accent, sb);
    sh->addWidget(summaryTag_);
    summary_ = new QLabel(sb);
    sh->addWidget(summary_, 1);
    summaryPct_ = new QLabel(sb);
    summaryPct_->setObjectName("mono");
    sh->addWidget(summaryPct_);
    summaryBar_ = new ProgressLine(5, sb);
    summaryBar_->setFixedWidth(184);
    sh->addWidget(summaryBar_);
    v->addWidget(sb);

    auto* cols = new QHBoxLayout();
    cols->setSpacing(14);

    // --- left: tabs + list ---
    QVBoxLayout* lv = nullptr;
    QFrame* left = card(this, &lv);
    auto* tabs = new QHBoxLayout();
    tabs->setSpacing(4);
    auto* group = new QButtonGroup(this);
    const char* names[] = {"Queued", "Active", "Paused", "Completed", "Failed"};
    for (int i = 0; i < 5; ++i) {
        auto* b = new QPushButton(names[i], left);
        b->setObjectName("tab");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setChecked(i == 0);
        group->addButton(b, i);
        tabs->addWidget(b);
    }
    tabs->addStretch();
    lv->addLayout(tabs);
    connect(group, &QButtonGroup::idClicked, this, [this](int id) { tab_ = id; rebuild(); });
    lv->addWidget(divider(left));

    auto* body = new QWidget(left);
    list_ = new QVBoxLayout(body);
    list_->setContentsMargins(0, 0, 4, 0);
    list_->setSpacing(7);
    listScroll_ = scrollWrap(body, left);
    lv->addWidget(listScroll_, 1);

    emptyBox_ = new QWidget(left);
    auto* ev = new QVBoxLayout(emptyBox_);
    ev->setSpacing(10);
    ev->addStretch();
    auto* eic = new QLabel(emptyBox_);
    eic->setFixedSize(54, 54);
    eic->setAlignment(Qt::AlignCenter);
    eic->setStyleSheet(QString("background: %1; border-radius: 14px;").arg(theme::terraWash().name()));
    eic->setPixmap(iconPixmap("queue", theme::terra(), 26));
    ev->addWidget(eic, 0, Qt::AlignHCenter);
    emptyTitle_ = new QLabel(emptyBox_);
    emptyTitle_->setStyleSheet("font-size: 19px; font-weight: 600;");
    ev->addWidget(emptyTitle_, 0, Qt::AlignHCenter);
    emptyText_ = muted("", emptyBox_, 13);
    emptyText_->setAlignment(Qt::AlignCenter);
    emptyText_->setWordWrap(true);
    emptyText_->setFixedWidth(420);
    emptyText_->setMinimumHeight(40);
    ev->addWidget(emptyText_, 0, Qt::AlignHCenter);
    ev->addStretch();
    lv->addWidget(emptyBox_, 1);
    lv->addWidget(divider(left));
    lv->addWidget(muted("Higher priority starts first; within a priority, the order above. "
                        "Use ▲ ▼ to move a download.", left));
    cols->addWidget(left, 1);

    // --- right: limits + schedule ---
    auto* right = new QVBoxLayout();
    right->setSpacing(14);
    QVBoxLayout* limv = nullptr;
    QFrame* lim = card(this, &limv);
    lim->setFixedWidth(372);
    limv->addWidget(cardTitle("sliders", "Limits", lim));
    simultaneous_ = spin(1, 8, "", lim);
    limv->addWidget(row("Downloads at the same time", simultaneous_, lim));
    connections_ = spin(1, kMaxParts, "", lim);
    limv->addWidget(row("Connections per download", connections_, lim));
    speedLimit_ = spin(0, 1000000, " KB/s", lim);
    speedLimit_->setSpecialValueText("Unlimited");
    speedLimit_->setSingleStep(100);
    limv->addWidget(row("Speed limit (all downloads)", speedLimit_, lim));
    limv->addWidget(muted("Changes apply at once. Connections count for downloads that start next.", lim));
    right->addWidget(lim);
    for (QSpinBox* s : {simultaneous_, connections_, speedLimit_})
        connect(s, &QSpinBox::valueChanged, this, [this]() { emit settingsEdited(edited()); });

    QVBoxLayout* schv = nullptr;
    QFrame* sch = card(this, &schv);
    sch->setFixedWidth(372);
    schv->addWidget(cardTitle("clock", "Schedule", sch));
    auto timeRow = [sch](const QString& label, ToggleSwitch*& toggle, QTimeEdit*& time, int hour) {
        auto* w = new QWidget(sch);
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(9);
        auto* l = new QLabel(label, w);
        l->setObjectName("rowLabel");
        h->addWidget(l, 1);
        toggle = new ToggleSwitch(w);
        h->addWidget(toggle);
        time = new QTimeEdit(QTime(hour, 0), w);
        time->setDisplayFormat("HH:mm");
        time->setButtonSymbols(QAbstractSpinBox::NoButtons);  // type the time, or use the arrow keys / wheel
        time->setAlignment(Qt::AlignCenter);
        time->setFixedWidth(77);
        h->addWidget(time);
        return w;
    };
    schv->addWidget(timeRow("Start the queue daily at", schedOn_, schedStart_, 2));
    schv->addWidget(timeRow("Pause it again at", schedStopOn_, schedStop_, 8));
    auto* dayRow = new QHBoxLayout();
    dayRow->setSpacing(4);
    const char* dayNames[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    for (int d = 0; d < 7; ++d) {
        auto* b = new QPushButton(dayNames[d], sch);
        b->setObjectName("tab");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedWidth(44);
        b->setStyleSheet("padding: 7px 0;");  // three letters fit in 44 px
        days_.push_back(b);
        dayRow->addWidget(b);
    }
    dayRow->addStretch();
    schv->addLayout(dayRow);
    auto* saveSch = button("Save schedule", "check", Btn::Normal, sch);
    schv->addWidget(saveSch, 0, Qt::AlignLeft);
    connect(saveSch, &QPushButton::clicked, this, [this, saveSch]() {
        AppSettings s = edited();
        if (s.schedule.daysMask == 0) s.schedule.daysMask = 0x7f;  // no day picked: every day
        emit settingsEdited(s);
        flashConfirm(saveSch, "Saved ✓");
    });
    schedText_ = muted("", sch);
    schedText_->setWordWrap(true);
    schv->addWidget(schedText_);
    schv->addWidget(muted("At the start time the paused and waiting downloads start; at the pause time "
                          "they are paused again. The app must be running (it can sit in the tray).", sch));
    right->addWidget(sch);
    right->addStretch();
    cols->addLayout(right);
    v->addLayout(cols, 1);
    loadControls();
}

AppSettings QueuePage::edited() const {
    AppSettings s = st_->settings;
    s.maxSimultaneous = simultaneous_->value();
    s.connections = connections_->value();
    s.speedLimitKBps = speedLimit_->value();
    s.schedule.enabled = schedOn_->isChecked();
    s.schedule.startMinute = schedStart_->time().hour() * 60 + schedStart_->time().minute();
    s.schedule.stopEnabled = schedStopOn_->isChecked();
    s.schedule.stopMinute = schedStop_->time().hour() * 60 + schedStop_->time().minute();
    int mask = 0;
    for (int d = 0; d < 7; ++d)
        if (days_[d]->isChecked()) mask |= 1 << d;
    s.schedule.daysMask = mask;
    return s;
}

void QueuePage::loadControls() {
    const AppSettings& s = st_->settings;
    auto setSpin = [](QSpinBox* b, int value) {
        if (b->hasFocus() || b->value() == value) return;
        b->blockSignals(true);
        b->setValue(value);
        b->blockSignals(false);
    };
    setSpin(simultaneous_, s.maxSimultaneous);
    setSpin(connections_, s.connections);
    setSpin(speedLimit_, s.speedLimitKBps);
    schedOn_->setChecked(s.schedule.enabled);
    schedStopOn_->setChecked(s.schedule.stopEnabled);
    schedStart_->setTime(QTime(s.schedule.startMinute / 60, s.schedule.startMinute % 60));
    schedStop_->setTime(QTime(s.schedule.stopMinute / 60, s.schedule.stopMinute % 60));
    for (int d = 0; d < 7; ++d) days_[d]->setChecked((s.schedule.daysMask >> d) & 1);
}

void QueuePage::rebuild() {
    clearLayout(list_);
    int shown = 0;
    for (const DownloadTask& t : st_->queue->ordered()) {
        bool ok = false;
        switch (tab_) {
            case 0: ok = t.status == DownloadStatus::Queued; break;
            case 1: ok = t.status == DownloadStatus::Downloading; break;
            case 2: ok = t.status == DownloadStatus::Paused; break;
            case 3: ok = t.status == DownloadStatus::Completed; break;
            case 4: ok = t.status == DownloadStatus::Failed; break;
        }
        if (!ok) continue;
        list_->addWidget(historyRow(t, list_->parentWidget(), tab_ == 0 || tab_ == 2));
        ++shown;
    }
    list_->addStretch();
    listScroll_->setVisible(shown > 0);
    emptyBox_->setVisible(shown == 0);
    static const char* titles[] = {"Nothing is waiting", "Nothing is downloading", "Nothing is paused",
                                   "Nothing has finished yet", "No failed downloads"};
    static const char* texts[] = {
        "Downloads wait here when more are added than may run at the same time.",
        "Press “Start queue” or resume a download to start one.",
        "Paused downloads keep their parts on disk and can be resumed.",
        "Finished downloads show up here.",
        "Downloads that stop with an error show up here, ready to retry."};
    emptyTitle_->setText(titles[tab_]);
    emptyText_->setText(texts[tab_]);
    loadControls();
    tick();
}

void QueuePage::tick() {
    int waiting = 0, paused = 0;
    uint64_t have = 0, total = 0;
    for (const DownloadTask& t : st_->queue->tasks()) {
        if (t.status == DownloadStatus::Queued) ++waiting;
        if (t.status == DownloadStatus::Paused) ++paused;
        if (t.status == DownloadStatus::Downloading && t.totalBytes) {
            have += t.bytes;
            total += t.totalBytes;
        }
    }
    const int running = static_cast<int>(st_->running.size());
    const bool on = running > 0 || waiting > 0;
    setPill(summaryTag_, on ? "QUEUE RUNNING" : "QUEUE STOPPED", on ? Tone::Accent : Tone::Neutral);
    if (startStop_->text() != (on ? "Pause queue" : "Start queue")) {
        startStop_->setText(on ? "Pause queue" : "Start queue");
        startStop_->setIcon(QIcon(iconPixmap(on ? "pause" : "play", QColor("#ffffff"), 15)));
    }
    summary_->setText(QString("%1 downloading   ·   %2 waiting   ·   %3 paused   ·   %4 at a time%5")
                          .arg(running).arg(waiting).arg(paused).arg(st_->settings.maxSimultaneous)
                          .arg(st_->settings.speedLimitKBps > 0
                                   ? "   ·   limit " + speedText(st_->settings.speedLimitKBps * 1024.0)
                                   : QString()));
    const int pct = total ? static_cast<int>(have * 100 / total) : -1;
    summaryPct_->setText(pct >= 0 ? QString("%1%").arg(pct) : QString());
    summaryBar_->setVisible(running > 0);
    if (running > 0) summaryBar_->setValue(pct >= 0 ? pct / 100.0 : -1.0);
    schedText_->setText(st_->scheduleText.isEmpty() ? QString("The schedule is off.") : st_->scheduleText);
}

// ---------------------------------------------------------------------------
// SettingsPage
// ---------------------------------------------------------------------------

SettingsPage::SettingsPage(const QString& defaultFolder, QWidget* parent)
    : QWidget(parent), defaultFolder_(defaultFolder) {
    setObjectName("page");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);

    auto* hv = new QVBoxLayout();
    hv->setSpacing(4);
    hv->addWidget(titleLabel("Settings", this));
    auto* sub = new QLabel("Manage download behavior, performance, and integrations.", this);
    sub->setObjectName("sub");
    hv->addWidget(sub);
    v->addLayout(hv);

    auto* tabs = new QHBoxLayout();
    tabs->setSpacing(9);
    auto* group = new QButtonGroup(this);
    auto* stack = new QStackedWidget(this);
    const char* names[] = {"Downloads && connections", "Behavior && appearance", "Browser && video"};
    for (int i = 0; i < 3; ++i) {
        auto* b = new QPushButton(names[i], this);
        b->setObjectName("tab");
        b->setCheckable(true);
        b->setChecked(i == 0);
        b->setCursor(Qt::PointingHandCursor);
        group->addButton(b, i);
        tabs->addWidget(b);
    }
    tabs->addStretch();
    v->addLayout(tabs);
    connect(group, &QButtonGroup::idClicked, stack, &QStackedWidget::setCurrentIndex);
    v->addWidget(divider(this));

    auto field = [](QWidget* w, int width) { w->setFixedWidth(width); return w; };
    auto column = [](QWidget* parent) {
        auto* w = new QWidget(parent);
        auto* l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(14);
        return std::make_pair(w, l);
    };
    auto tabPage = [stack]() {
        auto* t = new QWidget(stack);
        auto* h = new QHBoxLayout(t);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(14);
        return std::make_pair(t, h);
    };

    // ===== Tab 1: Downloads & connections =====
    auto [t1, t1h] = tabPage();
    auto [l1, l1v] = column(t1);
    auto [r1, r1v] = column(t1);
    r1->setFixedWidth(480);

    QVBoxLayout* dv = nullptr;
    QFrame* dc = card(l1, &dv);
    dv->addWidget(cardTitle("download", "Downloads", dc));
    auto* folderBox = new QWidget(dc);
    auto* fb = new QHBoxLayout(folderBox);
    fb->setContentsMargins(0, 0, 0, 0);
    fb->setSpacing(8);
    folder_ = new QLineEdit(folderBox);
    folder_->setFixedWidth(230);
    fb->addWidget(folder_);
    auto* browse = button("Browse…", "folder", Btn::Normal, folderBox);
    fb->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this]() {
        QString d = QFileDialog::getExistingDirectory(this, "Choose download folder", folder_->text());
        if (!d.isEmpty()) folder_->setText(QDir::toNativeSeparators(d));
    });
    dv->addWidget(row("Default download folder", folderBox, dc));
    addMode_ = new QComboBox(dc);
    addMode_->addItems({"Start now", "Add to queue (paused)"});
    dv->addWidget(row("When adding a download", field(addMode_, 188), dc));
    computeSha_ = new ToggleSwitch(dc);
    dv->addWidget(row("Compute the SHA-256 of every finished file", computeSha_, dc));
    l1v->addWidget(dc);

    QVBoxLayout* cv = nullptr;
    QFrame* cc = card(l1, &cv);
    cv->addWidget(cardTitle("pulse", "Connections & bandwidth", cc));
    cv->addWidget(muted("More connections only help when the server allows byte ranges and is not the bottleneck.", cc));
    cv->addWidget(divider(cc));
    simultaneous_ = spin(1, 8, "", cc);
    cv->addWidget(row("Maximum downloads at the same time", simultaneous_, cc));
    connections_ = spin(1, kMaxParts, "", cc);
    cv->addWidget(row("Maximum connections per download", connections_, cc));
    speedLimit_ = spin(0, 1000000, " KB/s", cc);
    speedLimit_->setSpecialValueText("Unlimited");
    speedLimit_->setSingleStep(100);
    cv->addWidget(row("Speed limit for all downloads", speedLimit_, cc));
    l1v->addWidget(cc);
    l1v->addStretch();

    QVBoxLayout* rv = nullptr;
    QFrame* rc = card(r1, &rv);
    rv->addWidget(cardTitle("retry", "Automatic retry", rc));
    rv->addWidget(muted("Only temporary problems are retried (timeouts, dropped connections, busy "
                        "servers), never things like 404 or a full disk. A part that fails is retried "
                        "on its own first; the whole download is retried after that.", rc));
    autoRetry_ = new ToggleSwitch(rc);
    rv->addWidget(row("Retry failed downloads automatically", autoRetry_, rc));
    attempts_ = spin(1, 20, "", rc);
    rv->addWidget(row("Maximum attempts", attempts_, rc));
    delay_ = spin(1, 600, " s", rc);
    rv->addWidget(row("First retry delay (doubles each time)", delay_, rc));
    r1v->addWidget(rc);
    r1v->addStretch();
    t1h->addWidget(l1, 1);
    t1h->addWidget(r1);
    stack->addWidget(t1);

    // ===== Tab 2: Behavior & appearance =====
    auto [t2, t2h] = tabPage();
    auto [l2, l2v] = column(t2);
    auto [r2, r2v] = column(t2);
    r2->setFixedWidth(480);

    QVBoxLayout* bv = nullptr;
    QFrame* bc = card(l2, &bv);
    bv->addWidget(cardTitle("sliders", "Behavior & appearance", bc));
    theme_ = new QComboBox(bc);
    theme_->addItems({"Light (warm paper)", "Dark"});
    bv->addWidget(row("Theme", field(theme_, 170), bc));
    bv->addWidget(divider(bc));
    askRemove_ = new ToggleSwitch(bc);
    bv->addWidget(row("Ask before removing a download", askRemove_, bc));
    startOnOpen_ = new ToggleSwitch(bc);
    bv->addWidget(row("Resume paused downloads when the app opens", startOnOpen_, bc));
    resumeInterrupted_ = new ToggleSwitch(bc);
    bv->addWidget(row("Continue downloads cut off by a crash or power loss", resumeInterrupted_, bc));
    l2v->addWidget(bc);
    l2v->addStretch();

    QVBoxLayout* tv = nullptr;
    QFrame* tc = card(r2, &tv);
    tv->addWidget(cardTitle("box", "Running in the background", tc));
    tv->addWidget(muted("With the tray icon the app keeps downloading after you close the window. "
                        "It uses almost no CPU while hidden.", tc));
    closeToTray_ = new ToggleSwitch(tc);
    tv->addWidget(row("Closing the window keeps it running in the tray", closeToTray_, tc));
    notifications_ = new ToggleSwitch(tc);
    tv->addWidget(row("Notify me when a download finishes or fails", notifications_, tc));
    login_ = new ToggleSwitch(tc);
    tv->addWidget(row("Start in the tray when I sign in", login_, tc));
    r2v->addWidget(tc);
    r2v->addStretch();
    t2h->addWidget(l2, 1);
    t2h->addWidget(r2);
    stack->addWidget(t2);

    // ===== Tab 3: Browser & video =====
    auto [t3, t3h] = tabPage();
    auto [l3, l3v] = column(t3);
    auto [r3, r3v] = column(t3);
    r3->setFixedWidth(480);

    QVBoxLayout* brv = nullptr;
    QFrame* brc = card(l3, &brv);
    brv->addWidget(cardTitle("link", "Browser", brc));
    brv->addWidget(muted("The extension (Chrome, Edge, Brave, Firefox) hands downloads to this app, "
                         "with the page's cookies so links that need a login work, and finds videos on pages.", brc));
    browser_ = new ToggleSwitch(brc);
    brv->addWidget(row("Allow the browser extension", browser_, brc));
    confirmBrowser_ = new ToggleSwitch(brc);
    brv->addWidget(row("Show the download dialog for browser downloads", confirmBrowser_, brc));
    browserStatus_ = muted("", brc);
    browserStatus_->setWordWrap(true);
    brv->addWidget(browserStatus_);
    auto* brButtons = new QHBoxLayout();
    auto* reg = button("Register again", "retry", Btn::Normal, brc);
    auto* extF = button("Show extension folder", "folder", Btn::Normal, brc);
    brButtons->addWidget(reg);
    brButtons->addWidget(extF);
    brButtons->addStretch();
    brv->addLayout(brButtons);
    brv->addWidget(muted("To install: open chrome://extensions (or edge://extensions), turn on "
                         "Developer mode, click “Load unpacked” and pick the extension folder. "
                         "Firefox: about:debugging → This Firefox → Load Temporary Add-on → manifest.json.", brc));
    connect(reg, &QPushButton::clicked, this, &SettingsPage::registerBrowsersReq);
    connect(extF, &QPushButton::clicked, this, &SettingsPage::openExtensionFolderReq);
    l3v->addWidget(brc);
    l3v->addStretch();

    QVBoxLayout* vv = nullptr;
    QFrame* vc = card(r3, &vv);
    ffmpegPill_ = pill("", Tone::Neutral, vc);
    vv->addWidget(cardTitle("film", "Video", vc, ffmpegPill_));
    vv->addWidget(muted("Videos from HLS (.m3u8) and DASH (.mpd) links are downloaded piece by piece. "
                        "FFmpeg joins the picture and the sound into one .mp4 file; without it you get two files.", vc));
    auto* ffBox = new QWidget(vc);
    auto* ffh = new QHBoxLayout(ffBox);
    ffh->setContentsMargins(0, 0, 0, 0);
    ffh->setSpacing(8);
    ffmpeg_ = new QLineEdit(ffBox);
    ffmpeg_->setPlaceholderText("Found automatically");
    ffmpeg_->setFixedWidth(230);
    ffh->addWidget(ffmpeg_);
    auto* ffBrowse = button("Browse…", "folder", Btn::Normal, ffBox);
    ffh->addWidget(ffBrowse);
    connect(ffBrowse, &QPushButton::clicked, this, [this]() {
        QString f = QFileDialog::getOpenFileName(this, "Find ffmpeg", QString());
        if (!f.isEmpty()) ffmpeg_->setText(QDir::toNativeSeparators(f));
    });
    vv->addWidget(row("FFmpeg", ffBox, vc));
    merge_ = new ToggleSwitch(vc);
    vv->addWidget(row("Join video and sound into one file", merge_, vc));
    r3v->addWidget(vc);
    r3v->addStretch();
    t3h->addWidget(l3, 1);
    t3h->addWidget(r3);
    stack->addWidget(t3);

    v->addWidget(stack, 1);

    auto* actions = new QHBoxLayout();
    actions->setSpacing(9);
    actions->addStretch();
    auto* restore = button("Restore defaults", "", Btn::Normal, this);
    auto* save = button("Save", "check", Btn::Primary, this);
    actions->addWidget(restore);
    actions->addWidget(save);
    v->addLayout(actions);
    connect(restore, &QPushButton::clicked, this, [this, restore]() {
        AppSettings d = AppSettings::defaults(defaultFolder_);
        d.schedule = loaded_.schedule;  // the schedule lives on the Queue page
        load(d);
        flashConfirm(restore, "Restored (press Save)");
    });
    connect(save, &QPushButton::clicked, this, [this, save]() {
        emit saved(collect());
        flashConfirm(save, "Saved ✓");
    });
}

void SettingsPage::load(const AppSettings& s) {
    loaded_ = s;
    folder_->setText(QDir::toNativeSeparators(s.folder));
    addMode_->setCurrentIndex(s.addMode == 1 ? 1 : 0);
    connections_->setValue(s.connections);
    simultaneous_->setValue(s.maxSimultaneous);
    speedLimit_->setValue(s.speedLimitKBps);
    autoRetry_->setChecked(s.autoRetry);
    attempts_->setValue(s.retryAttempts);
    delay_->setValue(s.retryDelaySeconds);
    computeSha_->setChecked(s.computeSha256);
    theme_->setCurrentIndex(s.theme == 1 ? 1 : 0);
    askRemove_->setChecked(s.askBeforeRemove);
    startOnOpen_->setChecked(s.startQueueOnOpen);
    resumeInterrupted_->setChecked(s.resumeInterrupted);
    closeToTray_->setChecked(s.closeToTray);
    notifications_->setChecked(s.notifications);
    login_->setChecked(s.launchAtLogin);
    browser_->setChecked(s.browserIntegration);
    confirmBrowser_->setChecked(s.confirmBrowserDownloads);
    ffmpeg_->setText(QDir::toNativeSeparators(s.ffmpegPath));
    merge_->setChecked(s.mergeStreams);
}

void SettingsPage::showStatus(const UiState& st) {
    if (!st.ffmpeg.isEmpty()) {
        setPill(ffmpegPill_, "FFMPEG FOUND", Tone::Green);
        ffmpegPill_->setToolTip(QDir::toNativeSeparators(st.ffmpeg));
        ffmpeg_->setPlaceholderText(QDir::toNativeSeparators(st.ffmpeg));
    } else {
        setPill(ffmpegPill_, "FFMPEG NOT FOUND", Tone::Ochre);
        ffmpeg_->setPlaceholderText("Not found: install ffmpeg or pick it here");
    }
    if (!st.settings.browserIntegration) browserStatus_->setText("The extension is turned off.");
    else if (st.browsers.isEmpty()) browserStatus_->setText("No supported browser was found for this user yet.");
    else browserStatus_->setText("Ready for: " + st.browsers.join(", ") + ".\nExtension folder: " +
                                 QDir::toNativeSeparators(st.extensionFolder));
}

AppSettings SettingsPage::collect() const {
    AppSettings s = loaded_;  // keeps what this page does not show (the schedule)
    s.folder = QDir::fromNativeSeparators(folder_->text().trimmed());
    if (s.folder.isEmpty()) s.folder = defaultFolder_;
    s.addMode = addMode_->currentIndex();
    s.connections = connections_->value();
    s.maxSimultaneous = simultaneous_->value();
    s.speedLimitKBps = speedLimit_->value();
    s.autoRetry = autoRetry_->isChecked();
    s.retryAttempts = attempts_->value();
    s.retryDelaySeconds = delay_->value();
    s.computeSha256 = computeSha_->isChecked();
    s.theme = theme_->currentIndex();
    s.askBeforeRemove = askRemove_->isChecked();
    s.startQueueOnOpen = startOnOpen_->isChecked();
    s.resumeInterrupted = resumeInterrupted_->isChecked();
    s.closeToTray = closeToTray_->isChecked();
    s.notifications = notifications_->isChecked();
    s.launchAtLogin = login_->isChecked();
    s.browserIntegration = browser_->isChecked();
    s.confirmBrowserDownloads = confirmBrowser_->isChecked();
    s.ffmpegPath = QDir::fromNativeSeparators(ffmpeg_->text().trimmed());
    s.mergeStreams = merge_->isChecked();
    return s;
}
