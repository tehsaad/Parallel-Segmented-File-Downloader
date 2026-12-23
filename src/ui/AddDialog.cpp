// AddDialog.cpp

#include "ui/AddDialog.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "core/Sha256.h"
#include "core/Url.h"
#include "files/FileManager.h"
#include "ui/Background.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

using namespace ui;

static QString qs(const std::string& s) { return QString::fromStdString(s); }

QString extensionForType(const QString& contentType) {
    static const QHash<QString, QString> map = {
        {"application/pdf", ".pdf"},          {"application/zip", ".zip"},
        {"application/x-zip-compressed", ".zip"}, {"application/x-7z-compressed", ".7z"},
        {"application/x-rar-compressed", ".rar"}, {"application/vnd.rar", ".rar"},
        {"application/gzip", ".gz"},          {"application/x-gzip", ".gz"},
        {"application/x-tar", ".tar"},        {"application/x-xz", ".xz"},
        {"application/x-bzip2", ".bz2"},      {"application/x-iso9660-image", ".iso"},
        {"application/x-msdownload", ".exe"}, {"application/x-msi", ".msi"},
        {"application/vnd.debian.binary-package", ".deb"},
        {"application/x-apple-diskimage", ".dmg"}, {"application/vnd.android.package-archive", ".apk"},
        {"application/json", ".json"},        {"application/xml", ".xml"},
        {"application/msword", ".doc"},
        {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", ".docx"},
        {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", ".xlsx"},
        {"application/vnd.openxmlformats-officedocument.presentationml.presentation", ".pptx"},
        {"video/mp4", ".mp4"},   {"video/webm", ".webm"}, {"video/x-matroska", ".mkv"},
        {"video/quicktime", ".mov"}, {"video/x-msvideo", ".avi"}, {"video/mp2t", ".ts"},
        {"audio/mpeg", ".mp3"},  {"audio/mp4", ".m4a"},   {"audio/ogg", ".ogg"},
        {"audio/wav", ".wav"},   {"audio/x-wav", ".wav"}, {"audio/flac", ".flac"},
        {"image/jpeg", ".jpg"},  {"image/png", ".png"},   {"image/gif", ".gif"},
        {"image/webp", ".webp"}, {"image/svg+xml", ".svg"}, {"image/avif", ".avif"},
        {"text/plain", ".txt"},  {"text/csv", ".csv"},    {"text/html", ".html"},
    };
    return map.value(contentType.toLower());
}

AddDialog::AddDialog(const AppSettings& settings, QWidget* parent) : QDialog(parent) {
    setWindowTitle("New download");
    setWindowIcon(appIcon());
    setMinimumWidth(600);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(12);

    auto* form = new QFormLayout();
    form->setSpacing(10);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    url_ = new QLineEdit(this);
    url_->setPlaceholderText("https://example.com/file.zip  or a video's .m3u8 / .mpd link");
    form->addRow("Link:", url_);
    info_ = new QLabel(this);
    info_->setObjectName("meta");
    info_->setWordWrap(true);
    info_->setMinimumHeight(18);
    form->addRow("", info_);
    name_ = new QLineEdit(this);
    form->addRow("Save as:", name_);
    qualityLabel_ = new QLabel("Quality:", this);
    quality_ = new QComboBox(this);
    form->addRow(qualityLabel_, quality_);
    qualityLabel_->hide();
    quality_->hide();

    auto* folderBox = new QWidget(this);
    auto* fh = new QHBoxLayout(folderBox);
    fh->setContentsMargins(0, 0, 0, 0);
    fh->setSpacing(8);
    folder_ = new QLineEdit(QDir::toNativeSeparators(settings.folder), folderBox);
    fh->addWidget(folder_, 1);
    auto* browse = button("Change…", "folder", Btn::Normal, folderBox);
    fh->addWidget(browse);
    form->addRow("Folder:", folderBox);
    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString d = QFileDialog::getExistingDirectory(this, "Save the download in", folder_->text());
        if (!d.isEmpty()) folder_->setText(QDir::toNativeSeparators(d));
    });
    sha_ = new QLineEdit(this);
    sha_->setPlaceholderText("Optional: the SHA-256 the website lists, to check the file");
    form->addRow("SHA-256:", sha_);
    v->addLayout(form);
    v->addWidget(muted(QString("Up to %1 connections").arg(settings.connections) +
                           (settings.speedLimitKBps > 0
                                ? QString("  ·  speed limit %1").arg(speedText(settings.speedLimitKBps * 1024.0))
                                : QString()),
                       this));

    error_ = new QLabel(this);
    error_->setStyleSheet(QString("color: %1; font-weight: 600;").arg(theme::red().name()));
    error_->setWordWrap(true);
    error_->hide();
    v->addWidget(error_);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch();
    auto* cancel = button("Cancel", "", Btn::Normal, this);
    later_ = button("Download later", "queue", Btn::Normal, this);
    now_ = button("Download now", "download", Btn::Primary, this);
    buttons->addWidget(cancel);
    buttons->addWidget(later_);
    buttons->addWidget(now_);
    v->addLayout(buttons);
    startNow_ = settings.addMode != 1;
    (startNow_ ? now_ : later_)->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(now_, &QPushButton::clicked, this, [this]() { tryAccept(true); });
    connect(later_, &QPushButton::clicked, this, [this]() { tryAccept(false); });

    debounce_.setSingleShot(true);
    debounce_.setInterval(450);
    connect(&debounce_, &QTimer::timeout, this, &AddDialog::startProbe);
    connect(url_, &QLineEdit::textChanged, this, [this]() {
        error_->hide();
        report_.reset();
        quality_->hide();
        qualityLabel_->hide();
        updateNameHint();
        const QString u = url_->text().trimmed();
        if (isHttpUrl(u.toStdString())) {
            info_->setText("Checking the link…");
            debounce_.start();
        } else {
            debounce_.stop();
            info_->setText(u.isEmpty() ? QString() : QString("Enter a link that starts with http:// or https://"));
        }
    });
    updateNameHint();
}

void AddDialog::prefill(const AddRequest& r) {
    referer_ = r.referer;
    cookies_ = r.cookies;
    userAgent_ = r.userAgent;
    fromBrowser_ = r.fromBrowser;
    if (!r.folder.isEmpty()) folder_->setText(QDir::toNativeSeparators(r.folder));
    if (!r.expectedSha256.isEmpty()) sha_->setText(r.expectedSha256);
    url_->setText(r.url);  // starts the check
    if (!r.fileName.isEmpty()) name_->setText(r.fileName);
    if (r.fromBrowser) setWindowTitle("Download from the browser");
    if (!r.url.isEmpty()) {
        debounce_.stop();
        startProbe();
        name_->setFocus();
    }
}

void AddDialog::updateNameHint() {
    const std::string u = url_->text().trimmed().toStdString();
    QString hint = "Leave empty to use the name from the link";
    if (report_ && report_->ok) {
        if (report_->kind != "file") {
            std::string base = urlFileName(u);
            const auto dot = base.rfind('.');
            if (dot != std::string::npos) base.erase(dot);
            hint = qs(safeFileName(base.empty() ? "video" : base, "video")) + ".mp4";
        } else if (!report_->info.fileName.empty()) {
            hint = qs(safeFileName(report_->info.fileName, "download"));
        } else if (!u.empty()) {
            hint = qs(makeFileName(u, 1));
            if (QFileInfo(hint).suffix().isEmpty()) hint += extensionForType(qs(report_->info.contentType));
        }
    } else if (isHttpUrl(u)) {
        hint = qs(makeFileName(u, 1));
    }
    name_->setPlaceholderText(hint);
}

void AddDialog::startProbe() {
    const QString url = url_->text().trimmed();
    if (!isHttpUrl(url.toStdString())) return;
    const int generation = ++generation_;
    NetOptions net;
    net.referer = referer_.toStdString();
    net.cookies = cookies_.toStdString();
    net.userAgent = userAgent_.toStdString();
    net.retry.maxRetries = 1;
    net.connectTimeoutSeconds = 10;
    const std::string u = url.toStdString();
    QPointer<AddDialog> self(this);
    bg::run([self, generation, u, net]() {
        auto report = std::make_shared<LinkReport>(inspectLink(u, net));
        QMetaObject::invokeMethod(qApp, [self, generation, report]() {
            if (self) self->onProbe(generation, report);
        }, Qt::QueuedConnection);
    });
}

void AddDialog::onProbe(int generation, const std::shared_ptr<LinkReport>& report) {
    if (generation != generation_) return;  // the link changed meanwhile
    report_ = report;
    reportUrl_ = url_->text().trimmed();
    const LinkReport& r = *report;
    if (!r.ok) {
        info_->setText("✗ " + qs(r.error) + "   (you can still add it and retry later)");
        info_->setStyleSheet(QString("color: %1;").arg(theme::red().name()));
        updateNameHint();
        return;
    }
    info_->setStyleSheet(QString());
    if (r.kind != "file") {
        quality_->clear();
        for (const StreamChoice& c : r.manifest.choices)
            quality_->addItem(qs(c.quality.label) +
                                  (c.quality.estimatedBytes ? "   (~" + bytesText(c.quality.estimatedBytes) + ")" : QString()),
                              qs(c.quality.id));
        quality_->setVisible(quality_->count() > 0);
        qualityLabel_->setVisible(quality_->count() > 0);
        const int secs = static_cast<int>(r.manifest.duration);
        info_->setText(QString("%1 video  ·  %2 qualit%3%4")
                           .arg(r.kind == "hls" ? "HLS" : "DASH")
                           .arg(r.manifest.choices.size())
                           .arg(r.manifest.choices.size() == 1 ? "y" : "ies")
                           .arg(secs > 0 ? QString("  ·  %1:%2 long").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'))
                                         : QString()));
    } else if (r.webPage) {
        info_->setText("⚠ This link is a web page, not a file. You would get the page's HTML only. "
                       "For a picture or a file on the page, copy that item's own link.");
        info_->setStyleSheet(QString("color: %1;").arg(theme::ochre().name()));
    } else {
        QStringList bits;
        if (!r.info.contentType.empty()) bits << qs(r.info.contentType);
        bits << (r.info.totalBytes ? bytesText(r.info.totalBytes) : QString("size unknown"));
        bits << (r.info.rangeOk ? QString("can resume and split") : QString("one connection, cannot resume"));
        info_->setText("✓ " + bits.join("  ·  "));
    }
    updateNameHint();
}

void AddDialog::tryAccept(bool startNow) {
    const QString url = url_->text().trimmed();
    if (!isHttpUrl(url.toStdString())) {
        error_->setText("Enter a link that starts with http:// or https://");
        error_->show();
        url_->setFocus();
        return;
    }
    const QString sha = sha_->text().trimmed();
    if (!sha.isEmpty() && !isSha256Hex(normalizeSha256(sha.toStdString()))) {
        error_->setText("The SHA-256 must be 64 letters and digits (0-9, a-f).");
        error_->show();
        sha_->setFocus();
        return;
    }
    const QString folder = QDir::fromNativeSeparators(folder_->text().trimmed());
    if (folder.isEmpty()) {
        error_->setText("Choose a folder to save the download in.");
        error_->show();
        return;
    }
    startNow_ = startNow;
    accept();
}

AddRequest AddDialog::request() const {
    AddRequest r;
    r.url = url_->text().trimmed();
    r.fileName = name_->text().trimmed();
    r.folder = QDir::fromNativeSeparators(folder_->text().trimmed());
    r.expectedSha256 = qs(normalizeSha256(sha_->text().trimmed().toStdString()));
    r.referer = referer_;
    r.cookies = cookies_;
    r.userAgent = userAgent_;
    r.startNow = startNow_;
    r.fromBrowser = fromBrowser_;
    if (report_ && reportUrl_ == r.url) {
        r.report = report_;
        if (report_->ok) r.kind = qs(report_->kind);
        if (report_->ok && report_->webPage) r.pageConfirmed = true;  // the warning was on screen
    }
    if (quality_->isVisible() && quality_->currentIndex() >= 0) r.quality = quality_->currentData().toString();
    return r;
}

// ---------------------------------------------------------------------------
// LinkListDialog
// ---------------------------------------------------------------------------

LinkListDialog::LinkListDialog(const QList<Link>& links, QWidget* parent) : QDialog(parent) {
    setWindowTitle("Download links from the page");
    setWindowIcon(appIcon());
    resize(720, 520);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);
    auto* top = new QHBoxLayout();
    filter_ = new QLineEdit(this);
    filter_->setPlaceholderText("Filter: words or extensions, e.g.  pdf zip  or  report");
    filter_->setClearButtonEnabled(true);
    top->addWidget(filter_, 1);
    auto* all = button("All", "check", Btn::Normal, this);
    auto* none = button("None", "x", Btn::Normal, this);
    top->addWidget(all);
    top->addWidget(none);
    v->addLayout(top);
    list_ = new QListWidget(this);
    for (const Link& l : links) {
        auto* it = new QListWidgetItem(l.name.isEmpty() ? l.url : l.name + "   —   " + l.url, list_);
        it->setData(Qt::UserRole, l.url);
        it->setToolTip(l.url);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
    }
    v->addWidget(list_, 1);
    count_ = muted("", this);
    v->addWidget(count_);
    auto* buttons = new QHBoxLayout();
    buttons->addStretch();
    auto* cancel = button("Cancel", "", Btn::Normal, this);
    auto* later = button("Download later", "queue", Btn::Normal, this);
    auto* now = button("Download now", "download", Btn::Primary, this);
    buttons->addWidget(cancel);
    buttons->addWidget(later);
    buttons->addWidget(now);
    v->addLayout(buttons);
    auto setAll = [this](bool on) {
        for (int i = 0; i < list_->count(); ++i)
            if (!list_->item(i)->isHidden()) list_->item(i)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    };
    connect(all, &QPushButton::clicked, this, [setAll]() { setAll(true); });
    connect(none, &QPushButton::clicked, this, [setAll]() { setAll(false); });
    connect(filter_, &QLineEdit::textChanged, this, &LinkListDialog::applyFilter);
    connect(list_, &QListWidget::itemChanged, this, [this]() { applyFilter(); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(later, &QPushButton::clicked, this, [this]() { startNow_ = false; accept(); });
    connect(now, &QPushButton::clicked, this, [this]() { startNow_ = true; accept(); });
    applyFilter();
}

void LinkListDialog::applyFilter() {
    const QStringList words = filter_->text().trimmed().split(' ', Qt::SkipEmptyParts);
    int shown = 0, ticked = 0;
    for (int i = 0; i < list_->count(); ++i) {
        QListWidgetItem* it = list_->item(i);
        bool match = words.isEmpty();
        for (const QString& w : words) {
            const QString url = it->data(Qt::UserRole).toString();
            const QString path = QUrl(url).path();
            if (path.endsWith("." + w, Qt::CaseInsensitive) || it->text().contains(w, Qt::CaseInsensitive)) {
                match = true;
                break;
            }
        }
        it->setHidden(!match);
        if (match) ++shown;
        if (match && it->checkState() == Qt::Checked) ++ticked;
    }
    count_->setText(QString("%1 of %2 links shown  ·  %3 ticked").arg(shown).arg(list_->count()).arg(ticked));
}

QStringList LinkListDialog::chosen() const {
    QStringList out;
    for (int i = 0; i < list_->count(); ++i) {
        const QListWidgetItem* it = list_->item(i);
        if (!it->isHidden() && it->checkState() == Qt::Checked) out << it->data(Qt::UserRole).toString();
    }
    return out;
}
