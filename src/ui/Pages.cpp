// Pages.cpp  -  ui: Downloads, Details, Queue and Settings screens (shared work)

#include "ui/Pages.h"

#include <filesystem>
#include <fstream>

#include <QButtonGroup>
#include <QComboBox>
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
#include "ui/Theme.h"

namespace fs = std::filesystem;
using namespace ui;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

SegmentInfo readSegments(const std::string& savePath) {
    SegmentInfo info;
    const std::string part = partPath(savePath);
    std::ifstream meta(part + ".meta");
    uint64_t total = 0;
    int parts = 0;
    if (!(meta >> total) || total == 0) return info;
    if (!(meta >> parts) || parts < 1) parts = 1;
    info.total = total;
    const uint64_t chunk = total / static_cast<uint64_t>(parts);
    for (int i = 0; i < parts; ++i) {
        uint64_t start = static_cast<uint64_t>(i) * chunk;
        info.length.push_back(i == parts - 1 ? total - start : chunk);
        std::error_code ec;
        auto n = fs::file_size(part + "." + std::to_string(i), ec);
        info.have.push_back(ec ? 0 : static_cast<uint64_t>(n));
    }
    return info;
}

static QString qs(const std::string& s) { return QString::fromStdString(s); }

static QLabel* titleLabel(const QString& text, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setStyleSheet(QString("font-family: '%1'; font-size: 28px; font-weight: 700;")
                         .arg(theme::serifFamily()));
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
            text = "QUEUED";
            tone = Tone::Neutral;
            break;
        case DownloadStatus::Downloading:
            text = pct >= 0 ? QString("DOWNLOADING · %1%").arg(pct) : QString("DOWNLOADING");
            tone = Tone::Accent;
            break;
    }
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

QWidget* PageBase::historyRow(const DownloadTask& t, QWidget* parent) {
    auto* f = new ClickFrame(parent);
    f->setObjectName("histRow");
    f->setCursor(Qt::PointingHandCursor);
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(11, 7, 11, 7);
    h->setSpacing(10);

    QString pillText;
    Tone tone;
    statePill(t, pillText, tone);
    QColor fg = theme::terra(), bg = theme::terraWash();
    if (tone == Tone::Green) { fg = theme::green(); bg = theme::greenWash(); }
    if (tone == Tone::Red)   { fg = theme::red();   bg = theme::redWash(); }
    if (tone == Tone::Ochre) { fg = theme::ochre(); bg = theme::ochreWash(); }
    if (tone == Tone::Neutral) { fg = theme::body(); bg = theme::neutralWash(); }

    const QString name = qs(t.fileName);
    auto* chip = new QLabel(f);
    chip->setObjectName("typeChip");
    chip->setFixedSize(34, 34);
    chip->setAlignment(Qt::AlignCenter);
    chip->setStyleSheet(QString("background: %1; border-radius: 8px;").arg(bg.name()));
    chip->setPixmap(iconPixmap(categoryIcon(categoryOf(name)), fg, 17));
    h->addWidget(chip);

    auto* info = new QVBoxLayout();
    info->setSpacing(4);
    info->addWidget(nameLabel(name, "fileName", f));
    if (t.status != DownloadStatus::Completed && t.bytes > 0 && t.totalBytes > 0) {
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
        pr->addStretch();
        info->addLayout(pr);
    } else if (t.status == DownloadStatus::Failed && !t.error.empty()) {
        auto* e = new QLabel(qs(t.error), f);
        e->setObjectName("meta");
        info->addWidget(e);
    }
    h->addLayout(info, 1);
    h->addWidget(pill(pillText, tone, f));

    const long long id = t.id;
    QPushButton* act = nullptr;
    switch (t.status) {
        case DownloadStatus::Completed:
            act = button("Open folder", "folder", Btn::Normal, f);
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

DownloadsPage::DownloadsPage(const UiState* st, QWidget* parent) : PageBase(st, parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);
    v->addWidget(heading("Downloads", "Track active transfers and manage your downloaded files."));

    // --- active download card ---
    activeCard_ = new ClickFrame(this);
    activeCard_->setObjectName("activeCard");
    activeCard_->setCursor(Qt::PointingHandCursor);
    auto* av = new QVBoxLayout(activeCard_);
    av->setContentsMargins(14, 14, 14, 14);
    av->setSpacing(10);
    auto* ar = new QHBoxLayout();
    ar->setSpacing(12);
    activeIcon_ = new QLabel(activeCard_);
    activeIcon_->setFixedSize(42, 42);
    activeIcon_->setAlignment(Qt::AlignCenter);
    activeIcon_->setStyleSheet(QString("background: %1; border-radius: 9px;").arg(theme::terraWash().name()));
    ar->addWidget(activeIcon_);
    auto* ai = new QVBoxLayout();
    ai->setSpacing(6);
    activeName_ = nameLabel("", "activeName", activeCard_);
    ai->addWidget(activeName_);
    auto* am = new QHBoxLayout();
    am->setSpacing(9);
    activePill_ = pill("DOWNLOADING", Tone::Accent, activeCard_);
    am->addWidget(activePill_);
    activeMeta_ = new QLabel(activeCard_);
    activeMeta_->setObjectName("meta");
    activeMeta_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    am->addWidget(activeMeta_, 1);
    ai->addLayout(am);
    ar->addLayout(ai, 1);
    auto* pauseB = button("", "pause", Btn::Normal, activeCard_);
    pauseB->setToolTip("Pause");
    if (pauseB->icon().isNull()) pauseB->setText("Pause");
    auto* folderB = button("Open folder", "folder", Btn::Normal, activeCard_);
    auto* copyB = button("Copy link", "link", Btn::Normal, activeCard_);
    auto* cancelB = button("Cancel", "x", Btn::Normal, activeCard_);
    for (QPushButton* b : {pauseB, folderB, copyB, cancelB}) ar->addWidget(b);
    av->addLayout(ar);
    activeBar_ = new ProgressLine(6, activeCard_);
    av->addWidget(activeBar_);
    v->addWidget(activeCard_);
    connect(pauseB, &QPushButton::clicked, this, [this]() { emit pauseReq(st_->runningId); });
    connect(folderB, &QPushButton::clicked, this, [this]() { emit openFolderReq(st_->runningId); });
    connect(copyB, &QPushButton::clicked, this, [this, copyB]() {
        emit copyUrlReq(st_->runningId);
        flashConfirm(copyB, "Copied");
    });
    connect(cancelB, &QPushButton::clicked, this, [this]() { emit cancelReq(st_->runningId); });
    connect(activeCard_, &ClickFrame::clicked, this, [this]() { emit detailsReq(st_->runningId); });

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

    // --- recent activity ---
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
    cv->addWidget(activity_);
    v->addWidget(act);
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

void DownloadsPage::rebuild() {
    clearLayout(rows_);
    int shown = 0, finished = 0;
    uint64_t finishedBytes = 0;
    for (const DownloadTask& t : st_->queue->tasks()) {
        if (t.status == DownloadStatus::Completed) {
            ++finished;
            finishedBytes += t.totalBytes ? t.totalBytes : t.bytes;
        }
        if (t.id == st_->runningId || !matches(t)) continue;
        rows_->addWidget(historyRow(t, rows_->parentWidget()));
        ++shown;
    }
    if (shown == 0) {
        auto* e = muted(st_->queue->empty()
                            ? "No downloads yet. Click “New download” and paste a link."
                            : "Nothing matches this filter.",
                        rows_->parentWidget(), 13);
        e->setAlignment(Qt::AlignCenter);
        e->setMinimumHeight(120);
        rows_->addWidget(e);
    }
    rows_->addStretch();
    historyCount_->setText(QString("%1 finished  ·  %2 total").arg(finished).arg(bytesText(finishedBytes)));
    tick();
}

void DownloadsPage::tick() {
    const DownloadTask* t = task(st_->runningId);
    activeCard_->setVisible(t != nullptr);
    if (t) {
        const QString name = qs(t->fileName);
        activeName_->setText(name);
        activeName_->setToolTip(name);
        activeIcon_->setPixmap(iconPixmap(categoryIcon(categoryOf(name)), theme::terra(), 22));
        const int pct = t->percent();
        setPill(activePill_, pct >= 0 ? QString("DOWNLOADING · %1%").arg(pct) : "DOWNLOADING",
                Tone::Accent);
        SegmentInfo seg = readSegments(t->savePath);
        const int conns = seg.have.empty() ? 1 : static_cast<int>(seg.have.size());
        QStringList bits;
        bits << (t->totalBytes ? bytesText(t->bytes) + " of " + bytesText(t->totalBytes)
                               : bytesText(t->bytes));
        bits << speedText(st_->speed);
        QString eta = t->totalBytes > t->bytes ? etaText(t->totalBytes - t->bytes, st_->speed) : QString();
        if (!eta.isEmpty()) bits << eta;
        bits << QString("%1 connection%2").arg(conns).arg(conns == 1 ? "" : "s");
        activeMeta_->setText(bits.join("  ·  "));
        activeBar_->setValue(t->totalBytes ? static_cast<double>(t->bytes) / t->totalBytes : -1.0);
    }
    activity_->setText(st_->activity.isEmpty() ? QString("Nothing yet.")
                                               : st_->activity.mid(0, 3).join("\n"));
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
    rate_->setStyleSheet("font-family: monospace; font-size: 12px;");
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
    folder_ = button("Open folder", "folder", Btn::Normal, pc);
    copy_ = button("Copy URL", "link", Btn::Normal, pc);
    remove_ = button("Remove", "trash", Btn::Danger, pc);
    for (QPushButton* b : {pause_, resume_, retry_, cancel_}) btns->addWidget(b);
    btns->addStretch();
    for (QPushButton* b : {folder_, copy_, remove_}) btns->addWidget(b);
    pv->addLayout(btns);
    v->addWidget(pc);
    connect(pause_, &QPushButton::clicked, this, [this]() { emit pauseReq(id_); });
    connect(resume_, &QPushButton::clicked, this, [this]() { emit resumeReq(id_); });
    connect(retry_, &QPushButton::clicked, this, [this]() { emit retryReq(id_); });
    connect(cancel_, &QPushButton::clicked, this, [this]() { emit cancelReq(id_); });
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
    iv->addWidget(cell("Integrity", false));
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
    sv->addWidget(segNote_);
    v->addWidget(sc);
    v->addStretch();

    outer->addWidget(scrollWrap(body_, this), 1);
    showTask(0);
}

void DetailsPage::showTask(long long id) {
    id_ = id;
    segCount_ = -1;
    rebuild();
}

void DetailsPage::rebuild() {
    const DownloadTask* t = task(id_);
    if (!t) {  // fall back to the running download, then the newest one
        t = task(st_->runningId);
        if (!t && !st_->queue->empty()) t = &st_->queue->at(0);
        if (t) { id_ = t->id; segCount_ = -1; }
    }
    empty_->setVisible(t == nullptr);
    body_->parentWidget()->parentWidget()->setVisible(t != nullptr);  // the scroll area
    if (t) fill(*t);
}

void DetailsPage::tick() {
    if (!isVisible()) return;
    if (const DownloadTask* t = task(id_)) fill(*t);
}

void DetailsPage::fill(const DownloadTask& t) {
    const bool running = t.id == st_->runningId;
    const QString name = qs(t.fileName);
    if (title_) { title_->setText(name); title_->setToolTip(name); }
    QString pt; Tone tone;
    statePill(t, pt, tone);
    setPill(stateTag_, pt.section(" · ", 0, 0), tone);

    const int pct = t.percent();
    percent_->setText(pct >= 0 ? QString("%1%").arg(pct) : QString("—"));
    sizeLine_->setText(t.totalBytes ? bytesText(t.bytes) + " of " + bytesText(t.totalBytes)
                                    : bytesText(t.bytes) + " (size unknown)");
    const double spd = running ? st_->speed : 0.0;
    const QString eta = (running && t.totalBytes > t.bytes) ? etaText(t.totalBytes - t.bytes, spd) : QString();
    rate_->setText(running ? speedText(spd) + (eta.isEmpty() ? "" : "   ·   " + eta) : QString());
    if (t.status == DownloadStatus::Completed) bar_->setColor(theme::green());
    else bar_->setGradient();
    bar_->setValue(t.totalBytes ? static_cast<double>(t.bytes) / t.totalBytes
                                : (running ? -1.0 : 0.0));

    const auto s = t.status;
    pause_->setEnabled(s == DownloadStatus::Downloading || s == DownloadStatus::Queued);
    resume_->setEnabled(s == DownloadStatus::Paused);
    retry_->setEnabled(s == DownloadStatus::Failed);
    cancel_->setEnabled(s != DownloadStatus::Completed);
    remove_->setEnabled(!running);

    banner_->setVisible(s == DownloadStatus::Failed);
    bannerText_->setText(t.error.empty() ? QString("The download stopped.") : qs(t.error) +
                         ". Press Retry to continue from where it stopped.");

    info_["Source URL"]->setText(qs(t.url));
    info_["Saved to"]->setText(QDir::toNativeSeparators(qs(t.savePath)));
    info_["Saved to"]->setToolTip(info_["Saved to"]->text());
    info_["Source URL"]->setToolTip(qs(t.url));
    info_["Downloaded"]->setText(bytesText(t.bytes));
    info_["Total size"]->setText(t.totalBytes ? bytesText(t.totalBytes) : QString("Unknown"));
    info_["Current speed"]->setText(running ? speedText(spd) : QString("—"));
    info_["Time left"]->setText(eta.isEmpty() ? QString("—") : eta.section(" left", 0, 0));
    info_["Started"]->setText(t.createdAt.empty() ? QString("—") : qs(t.createdAt));
    info_["Completed"]->setText(s == DownloadStatus::Completed && !t.updatedAt.empty()
                                    ? qs(t.updatedAt) : QString("—"));
    info_["Automatic retries"]->setText("Off (not available yet)");
    info_["Integrity"]->setText("Not verified (checksum check is not available yet)");

    SegmentInfo seg = readSegments(t.savePath);
    const int n = static_cast<int>(seg.have.size());
    info_["Connections / format"]->setText(
        n > 1 ? QString("%1 (segmented)").arg(n)
              : (s == DownloadStatus::Completed ? QString("Joined into one file")
                                                : QString("1 (single stream)")));
    setPill(segTag_, QString("%1 CONNECTION%2").arg(n ? n : 1).arg(n > 1 ? "S" : ""), Tone::Neutral);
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
        segLabels_[i]->setText(QString("#%1  %2 / %3").arg(i + 1)
                                   .arg(bytesText(seg.have[i]), bytesText(seg.length[i])));
        segBars_[i]->setValue(seg.length[i] ? static_cast<double>(seg.have[i]) / seg.length[i] : 0.0);
    }
    if (n > 0) segNote_->setText("Each part is downloaded on its own connection and thread, then the parts are joined in order.");
    else if (s == DownloadStatus::Completed) segNote_->setText("All parts were joined into the final file.");
    else segNote_->setText("Parts appear here once the download starts and the server allows byte ranges.");
}

// ---------------------------------------------------------------------------
// QueuePage
// ---------------------------------------------------------------------------

QueuePage::QueuePage(const UiState* st, QWidget* parent) : PageBase(st, parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(24, 20, 24, 16);
    v->setSpacing(14);
    auto* start = button("Start queue", "play", Btn::Primary, this);
    connect(start, &QPushButton::clicked, this, &QueuePage::startQueueReq);
    v->addWidget(heading("Queue", "Control what starts next and when it runs.", start));

    // --- summary banner ---
    auto* sb = new QFrame(this);
    sb->setObjectName("queueBanner");
    auto* sh = new QHBoxLayout(sb);
    sh->setContentsMargins(14, 11, 14, 11);
    sh->setSpacing(10);
    summaryTag_ = pill("QUEUE STOPPED", Tone::Accent, sb);
    summaryTag_->setStyleSheet(summaryTag_->styleSheet() + "QLabel { background: #fbf1ea; }");
    sh->addWidget(summaryTag_);
    summary_ = new QLabel(sb);
    sh->addWidget(summary_, 1);
    summaryPct_ = new QLabel(sb);
    summaryPct_->setStyleSheet(QString("font-family: monospace; font-size: 12px; color: %1;").arg(theme::terra().name()));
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
    body->setStyleSheet("QWidget#scrollBody { background: #fbf7ef; }");
    list_ = new QVBoxLayout(body);
    list_->setContentsMargins(0, 0, 4, 0);
    list_->setSpacing(7);
    auto* sa = scrollWrap(body, left);
    sa->setStyleSheet("QScrollArea { background: #fbf7ef; }");
    lv->addWidget(sa, 1);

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
    auto* foot = new QHBoxLayout();
    foot->setSpacing(9);
    foot->addWidget(muted("Priority", left));
    auto* prio = new QComboBox(left);
    prio->addItem("Normal");
    prio->setFixedWidth(100);
    notYet(prio);
    foot->addWidget(prio);
    foot->addStretch();
    auto* up = button("Move up", "up", Btn::Normal, left);
    auto* down = button("Move down", "down", Btn::Normal, left);
    notYet(up);
    notYet(down);
    foot->addWidget(up);
    foot->addWidget(down);
    lv->addLayout(foot);
    cols->addWidget(left, 1);

    // --- right: limits + schedule ---
    auto* right = new QVBoxLayout();
    right->setSpacing(14);
    QVBoxLayout* limv = nullptr;
    QFrame* lim = card(this, &limv);
    lim->setFixedWidth(342);
    limv->addWidget(cardTitle("sliders", "Limits", lim));
    auto* sim = new QLineEdit("1", lim);
    sim->setFixedWidth(62);
    notYet(sim);
    limv->addWidget(row("Simultaneous downloads", sim, lim));
    connField_ = new QLabel(lim);
    connField_->setFixedWidth(62);
    connField_->setStyleSheet("background: #fdfbf7; border: 1px solid #dcd1bf; border-radius: 7px; padding: 6px 10px; font-size: 12px;");
    connField_->setToolTip("Change it in Settings");
    limv->addWidget(row("Connections per download", connField_, lim));
    limv->addWidget(muted("One download runs at a time in this version. Connections apply to the next downloads that start (change them in Settings).", lim));
    right->addWidget(lim);

    QVBoxLayout* schv = nullptr;
    QFrame* sch = card(this, &schv);
    sch->setFixedWidth(342);
    schv->addWidget(cardTitle("clock", "Schedule", sch, pill("NOT AVAILABLE YET", Tone::Neutral, sch)));
    for (const char* label : {"Start daily at", "Stop daily at"}) {
        auto* w = new QWidget(sch);
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(9);
        auto* l = new QLabel(label, w);
        l->setObjectName("rowLabel");
        h->addWidget(l, 1);
        auto* tg = new ToggleSwitch(w);
        notYet(tg);
        h->addWidget(tg);
        auto* te = new QTimeEdit(QTime(QString(label).startsWith("Start") ? 2 : 8, 0), w);
        te->setDisplayFormat("HH:mm");
        te->setFixedWidth(77);
        te->setButtonSymbols(QAbstractSpinBox::NoButtons);
        notYet(te);
        h->addWidget(te);
        schv->addWidget(w);
    }
    auto* saveSch = button("Save schedule", "check", Btn::Normal, sch);
    notYet(saveSch);
    schv->addWidget(saveSch, 0, Qt::AlignLeft);
    schv->addWidget(muted("A daily start and stop time for the queue. Planned for Haul, the full version of this app.", sch));
    right->addWidget(sch);
    right->addStretch();
    cols->addLayout(right);
    v->addLayout(cols, 1);
}

void QueuePage::rebuild() {
    clearLayout(list_);
    int shown = 0;
    for (const DownloadTask& t : st_->queue->tasks()) {
        bool ok = false;
        switch (tab_) {
            case 0: ok = t.status == DownloadStatus::Queued; break;
            case 1: ok = t.status == DownloadStatus::Downloading; break;
            case 2: ok = t.status == DownloadStatus::Paused; break;
            case 3: ok = t.status == DownloadStatus::Completed; break;
            case 4: ok = t.status == DownloadStatus::Failed; break;
        }
        if (!ok) continue;
        list_->addWidget(historyRow(t, list_->parentWidget()));
        ++shown;
    }
    list_->addStretch();
    list_->parentWidget()->parentWidget()->parentWidget()->setVisible(shown > 0);  // scroll area
    emptyBox_->setVisible(shown == 0);
    static const char* titles[] = {"Nothing is waiting", "Nothing is downloading", "Nothing is paused",
                                   "Nothing has finished yet", "No failed downloads"};
    static const char* texts[] = {
        "Downloads added with “Add to queue” wait here until you start the queue.",
        "Press “Start queue” or resume a download to start one.",
        "Paused downloads keep their parts on disk and can be resumed.",
        "Finished downloads show up here.",
        "Downloads that stop with an error show up here, ready to retry."};
    emptyTitle_->setText(titles[tab_]);
    emptyText_->setText(texts[tab_]);
    tick();
}

void QueuePage::tick() {
    int waiting = 0, paused = 0;
    for (const DownloadTask& t : st_->queue->tasks()) {
        if (t.status == DownloadStatus::Queued) ++waiting;
        if (t.status == DownloadStatus::Paused) ++paused;
    }
    const bool running = st_->runningId != 0;
    setPill(summaryTag_, running ? "QUEUE RUNNING" : "QUEUE STOPPED", Tone::Accent);
    summary_->setText(QString("%1 downloading   ·   %2 waiting   ·   %3 paused   ·   1 at a time")
                          .arg(running ? 1 : 0).arg(waiting).arg(paused));
    const DownloadTask* t = task(st_->runningId);
    const int pct = t ? t->percent() : -1;
    summaryPct_->setText(pct >= 0 ? QString("%1%").arg(pct) : QString());
    summaryBar_->setVisible(t != nullptr);
    if (t) summaryBar_->setValue(pct >= 0 ? pct / 100.0 : -1.0);
    connField_->setText(QString::number(st_->settings.connections));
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
    const char* names[] = {"Downloads && connections", "Behavior && integrations"};
    for (int i = 0; i < 2; ++i) {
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

    // ===== Tab 1: Downloads & connections =====
    auto* t1 = new QWidget(stack);
    auto* t1h = new QHBoxLayout(t1);
    t1h->setContentsMargins(0, 0, 0, 0);
    t1h->setSpacing(14);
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
        if (!d.isEmpty()) folder_->setText(d);
    });
    dv->addWidget(row("Default download folder", folderBox, dc));
    addMode_ = new QComboBox(dc);
    addMode_->addItems({"Start now", "Add to queue (paused)"});
    dv->addWidget(row("When adding a download", field(addMode_, 188), dc));
    l1v->addWidget(dc);

    QVBoxLayout* cv = nullptr;
    QFrame* cc = card(l1, &cv);
    cv->addWidget(cardTitle("pulse", "Connections & bandwidth", cc));
    cv->addWidget(muted("More connections only help when the server allows byte ranges and is not the bottleneck.", cc));
    cv->addWidget(divider(cc));
    auto* sim = new QSpinBox(cc);
    sim->setRange(1, 1);
    notYet(sim);
    cv->addWidget(row("Maximum simultaneous downloads", field(sim, 140), cc));
    connections_ = new QSpinBox(cc);
    connections_->setRange(1, kMaxParts);
    cv->addWidget(row("Maximum connections per download", field(connections_, 140), cc));
    auto* bw = new QLineEdit("0 KB/s", cc);
    notYet(bw);
    cv->addWidget(row("Bandwidth limit for all downloads (0 = unlimited)", field(bw, 140), cc));
    l1v->addWidget(cc);
    l1v->addStretch();

    QVBoxLayout* rv = nullptr;
    QFrame* rc = card(r1, &rv);
    rv->addWidget(cardTitle("retry", "Automatic retry", rc, pill("NOT AVAILABLE YET", Tone::Neutral, rc)));
    rv->addWidget(muted("Only temporary problems would be retried, never things like 404 or a full disk. For now, press Retry on a failed download.", rc));
    auto* rt = new ToggleSwitch(rc);
    notYet(rt);
    rv->addWidget(row("Retry failed downloads automatically", rt, rc));
    auto* att = new QLineEdit("3", rc);
    notYet(att);
    rv->addWidget(row("Maximum attempts", field(att, 140), rc));
    auto* del = new QLineEdit("5 s", rc);
    notYet(del);
    rv->addWidget(row("First retry delay (doubles each time)", field(del, 140), rc));
    r1v->addWidget(rc);
    r1v->addStretch();
    t1h->addWidget(l1, 1);
    t1h->addWidget(r1);
    stack->addWidget(t1);

    // ===== Tab 2: Behavior & integrations =====
    auto* t2 = new QWidget(stack);
    auto* t2h = new QHBoxLayout(t2);
    t2h->setContentsMargins(0, 0, 0, 0);
    t2h->setSpacing(14);
    auto [l2, l2v] = column(t2);
    auto [r2, r2v] = column(t2);
    r2->setFixedWidth(480);

    QVBoxLayout* bv = nullptr;
    QFrame* bc = card(l2, &bv);
    bv->addWidget(cardTitle("sliders", "Behaviour & appearance", bc));
    auto* theme = new QComboBox(bc);
    theme->addItem("Light");
    notYet(theme);
    bv->addWidget(row("Theme", field(theme, 140), bc));
    bv->addWidget(divider(bc));
    askRemove_ = new ToggleSwitch(bc);
    bv->addWidget(row("Ask before removing a download", askRemove_, bc));
    startOnOpen_ = new ToggleSwitch(bc);
    bv->addWidget(row("Resume paused downloads when the app opens", startOnOpen_, bc));
    auto* login = new ToggleSwitch(bc);
    notYet(login);
    bv->addWidget(row("Launch the app when I sign in", login, bc));
    l2v->addWidget(bc);
    l2v->addStretch();

    QVBoxLayout* brv = nullptr;
    QFrame* brc = card(r2, &brv);
    brv->addWidget(cardTitle("link", "Browser", brc, pill("NOT AVAILABLE YET", Tone::Neutral, brc)));
    brv->addWidget(muted("A browser extension that sends links here. Planned for Haul.", brc));
    auto* ext = new ToggleSwitch(brc);
    notYet(ext);
    brv->addWidget(row("Allow the browser extension", ext, brc));
    auto* extF = button("Show extension folder", "folder", Btn::Normal, brc);
    notYet(extF);
    brv->addWidget(extF, 0, Qt::AlignLeft);
    r2v->addWidget(brc);

    QVBoxLayout* vv = nullptr;
    QFrame* vc = card(r2, &vv);
    vv->addWidget(cardTitle("film", "Video", vc));
    auto* vrow = new QWidget(vc);
    auto* vh = new QHBoxLayout(vrow);
    vh->setContentsMargins(0, 0, 0, 0);
    auto* vt = new QLabel("FFmpeg: not used by this version", vrow);
    vt->setObjectName("mono");
    vt->setStyleSheet("font-family: monospace; font-size: 12px;");
    vh->addWidget(vt, 1);
    vh->addWidget(pill("NOT INSTALLED", Tone::Neutral, vrow));
    vv->addWidget(vrow);
    r2v->addWidget(vc);
    r2v->addStretch();
    t2h->addWidget(l2, 1);
    t2h->addWidget(r2);
    stack->addWidget(t2);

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
        load(AppSettings::defaults(defaultFolder_));
        flashConfirm(restore, "Restored (press Save)");
    });
    connect(save, &QPushButton::clicked, this, [this, save]() {
        emit saved(collect());
        flashConfirm(save, "Saved ✓");
    });
}

void SettingsPage::load(const AppSettings& s) {
    folder_->setText(QDir::toNativeSeparators(s.folder));
    addMode_->setCurrentIndex(s.addMode == 1 ? 1 : 0);
    connections_->setValue(s.connections);
    askRemove_->setChecked(s.askBeforeRemove);
    startOnOpen_->setChecked(s.startQueueOnOpen);
}

AppSettings SettingsPage::collect() const {
    AppSettings s;
    s.folder = QDir::fromNativeSeparators(folder_->text().trimmed());
    if (s.folder.isEmpty()) s.folder = defaultFolder_;
    s.addMode = addMode_->currentIndex();
    s.connections = connections_->value();
    s.askBeforeRemove = askRemove_->isChecked();
    s.startQueueOnOpen = startOnOpen_->isChecked();
    return s;
}
