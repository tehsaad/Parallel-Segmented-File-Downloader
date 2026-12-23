// Widgets.cpp  -  ui: shared building blocks (shared work)

#include "ui/Widgets.h"

#include <algorithm>
#include <cmath>

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include "ui/Theme.h"

namespace ui {

// --- Icons -------------------------------------------------------------------

QPixmap iconPixmap(const QString& name, const QColor& color, int size) {
    static QHash<QString, QImage> masks;
    auto it = masks.find(name);
    if (it == masks.end()) it = masks.insert(name, QImage(":/icons/" + name + ".png"));
    if (it->isNull()) return QPixmap();

    const qreal dpr = 2.0;  // draw at 2x so icons stay sharp on HiDPI screens
    // Keep only the icon's shape (its alpha) and paint it in the wanted colour.
    QImage mask = it->convertToFormat(QImage::Format_ARGB32)
                      .scaled(int(size * dpr), int(size * dpr), Qt::KeepAspectRatio,
                              Qt::SmoothTransformation);
    QImage img(mask.size(), QImage::Format_ARGB32);
    const QRgb base = color.rgb() & 0x00ffffff;
    for (int y = 0; y < mask.height(); ++y) {
        const QRgb* src = reinterpret_cast<const QRgb*>(mask.constScanLine(y));
        QRgb* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < mask.width(); ++x) {
            const int a = qAlpha(src[x]) * color.alpha() / 255;
            dst[x] = base | (static_cast<QRgb>(a) << 24);
        }
    }
    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QLabel* iconLabel(const QString& name, const QColor& color, int size, QWidget* parent) {
    auto* l = new QLabel(parent);
    l->setFixedSize(size, size);
    l->setPixmap(iconPixmap(name, color, size));
    l->setStyleSheet("background: transparent;");
    return l;
}

// --- Buttons -----------------------------------------------------------------

QPushButton* button(const QString& text, const QString& icon, Btn kind, QWidget* parent) {
    auto* b = new QPushButton(text, parent);
    b->setCursor(Qt::PointingHandCursor);
    QColor c = theme::ink();
    switch (kind) {
        case Btn::Primary: b->setObjectName("primary"); c = QColor("#ffffff"); break;
        case Btn::Danger:  b->setObjectName("danger");  c = theme::red(); break;
        case Btn::Ghost:   b->setObjectName("ghost");   break;
        case Btn::Normal:  break;
    }
    if (!icon.isEmpty()) {
        QPixmap pm = iconPixmap(icon, c, 15);
        if (!pm.isNull()) {
            QIcon ic(pm);
            ic.addPixmap(iconPixmap(icon, theme::muted(), 15), QIcon::Disabled);
            b->setIcon(ic);
            b->setIconSize(QSize(15, 15));
        }
    }
    return b;
}

void flashConfirm(QPushButton* b, const QString& confirmText) {
    if (b->property("flashing").toBool()) return;
    const QString old = b->text();
    b->setProperty("flashing", true);
    b->setText(confirmText);
    QTimer::singleShot(1300, b, [b, old]() {
        b->setText(old);
        b->setProperty("flashing", false);
    });
}

void notYet(QWidget* w) {
    w->setEnabled(false);
    w->setToolTip("Not available in this version yet");
}

// --- Pills -------------------------------------------------------------------

void setPill(QLabel* l, const QString& text, Tone tone) {
    QColor fg, bg;
    switch (tone) {
        case Tone::Accent:  fg = theme::terra(); bg = theme::terraWash(); break;
        case Tone::Green:   fg = theme::green(); bg = theme::greenWash(); break;
        case Tone::Red:     fg = theme::red();   bg = theme::redWash();   break;
        case Tone::Ochre:   fg = theme::ochre(); bg = theme::ochreWash(); break;
        case Tone::Neutral: fg = theme::body();  bg = theme::neutralWash(); break;
    }
    l->setText(text);
    l->setStyleSheet(QString("QLabel { color: %1; background: %2; border-radius: 10px;"
                             " padding: 3px 8px; font-size: 10px; font-weight: 600; }")
                         .arg(fg.name(), bg.name()));
}

QLabel* pill(const QString& text, Tone tone, QWidget* parent) {
    auto* l = new QLabel(parent);
    l->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setPill(l, text, tone);
    return l;
}

// --- Cards -------------------------------------------------------------------

QFrame* card(QWidget* parent, QVBoxLayout** layoutOut) {
    auto* f = new QFrame(parent);
    f->setObjectName("card");
    auto* v = new QVBoxLayout(f);
    v->setContentsMargins(15, 15, 15, 15);
    v->setSpacing(10);
    if (layoutOut) *layoutOut = v;
    return f;
}

QWidget* cardTitle(const QString& icon, const QString& text, QWidget* parent, QLabel* tag) {
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(9);
    h->addWidget(iconLabel(icon, theme::terra(), 17, w));
    auto* t = new QLabel(text, w);
    t->setObjectName("cardTitle");
    h->addWidget(t);
    h->addStretch();
    if (tag) h->addWidget(tag);
    return w;
}

QWidget* row(const QString& label, QWidget* control, QWidget* parent) {
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(9);
    auto* l = new QLabel(label, w);
    l->setObjectName("rowLabel");
    l->setWordWrap(true);
    h->addWidget(l, 1);
    h->addWidget(control);
    return w;
}

QFrame* divider(QWidget* parent) {
    auto* d = new QFrame(parent);
    d->setFixedHeight(1);
    d->setStyleSheet(QString("background: %1;").arg(theme::line().name()));
    return d;
}

QLabel* muted(const QString& text, QWidget* parent, int px) {
    auto* l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
                         .arg(theme::body().name())
                         .arg(px));
    return l;
}

// --- Toggle switch -----------------------------------------------------------

ToggleSwitch::ToggleSwitch(QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(34, 19);
    anim_ = new QVariantAnimation(this);
    anim_->setDuration(160);
    anim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& v) { setKnob(v.toDouble()); });
}

void ToggleSwitch::animateTo(bool on) {
    anim_->stop();
    anim_->setStartValue(knob_);
    anim_->setEndValue(on ? 1.0 : 0.0);
    anim_->start();
}

void ToggleSwitch::checkStateSet() {  // setChecked() from code: jump, no animation
    anim_->stop();
    knob_ = isChecked() ? 1.0 : 0.0;
    update();
}

void ToggleSwitch::nextCheckState() {  // a click: animate
    QAbstractButton::nextCheckState();
    animateTo(isChecked());
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.45);
    QRectF r(0.5, 0.5, width() - 1, height() - 1);
    QColor off = theme::c("#d9cfbf"), on = theme::terra();
    QColor track;
    track.setRgbF(off.redF() + (on.redF() - off.redF()) * knob_,
                  off.greenF() + (on.greenF() - off.greenF()) * knob_,
                  off.blueF() + (on.blueF() - off.blueF()) * knob_);
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
    const double d = height() - 6;
    const double x = 3 + (width() - 6 - d) * knob_;
    p.setBrush(QColor("#ffffff"));
    p.drawEllipse(QRectF(x, 3, d, d));
}

// --- Progress line -----------------------------------------------------------

ProgressLine::ProgressLine(int height, QWidget* parent) : QWidget(parent), h_(height) {
    setFixedHeight(height);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ProgressLine::setValue(double v) {
    if (v > 1.0) v = 1.0;
    target_ = v;
    if (v >= 0 && shown_ < 0) shown_ = 0;
    if (!timer_) timer_ = startTimer(16);
}

void ProgressLine::timerEvent(QTimerEvent*) {
    if (target_ < 0) {  // unknown size: keep the stripe moving
        phase_ += 0.012;
        if (phase_ > 1.0) phase_ -= 1.0;
        shown_ = -1;
    } else {
        shown_ += (target_ - shown_) * 0.18;  // ease toward the real value
        if (std::fabs(target_ - shown_) < 0.0005) {
            shown_ = target_;
            killTimer(timer_);
            timer_ = 0;
        }
    }
    update();
}

void ProgressLine::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const double r = h_ / 2.0;
    QRectF full(0, 0, width(), h_);
    p.setBrush(theme::track());
    p.drawRoundedRect(full, r, r);

    QRectF fill;
    if (shown_ < 0) {
        const double w = width() * 0.25;
        fill = QRectF(-w + (width() + w) * phase_, 0, w, h_);
    } else {
        fill = QRectF(0, 0, width() * shown_, h_);
        if (fill.width() > 0 && fill.width() < h_) fill.setWidth(h_);
    }
    if (fill.width() <= 0) return;
    if (useGradient_) {
        QLinearGradient g(fill.topLeft(), fill.topRight());
        g.setColorAt(0, theme::terra());
        g.setColorAt(1, theme::c("#d98a62"));
        p.setBrush(g);
    } else {
        p.setBrush(solid_);
    }
    QPainterPath clip;
    clip.addRoundedRect(full, r, r);
    p.setClipPath(clip);
    p.drawRoundedRect(fill, r, r);
}

// --- Speed graph -------------------------------------------------------------

SpeedGraph::SpeedGraph(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(64);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void SpeedGraph::setSamples(const QVector<double>& samples) {
    samples_ = samples;
    if (isVisible()) update();
}

void SpeedGraph::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(1, 14, width() - 2, height() - 16);
    double top = 0;
    for (double v : samples_) top = std::max(top, v);
    // A round number for the top line: 1, 2 or 5 times a power of ten.
    double scale = 100 * 1000;  // 100 KB/s, then 200 KB/s, 500 KB/s, 1 MB/s ...
    const double steps[] = {2, 2.5, 2};
    for (int k = 0; scale < top; ++k) scale *= steps[k % 3];
    p.setPen(QPen(theme::line(), 1, Qt::DashLine));
    p.drawLine(QPointF(area.left(), area.top()), QPointF(area.right(), area.top()));
    p.setPen(theme::muted());
    QFont f = font();
    f.setPixelSize(10);
    p.setFont(f);
    p.drawText(QRectF(area.left(), 0, area.width(), 13), Qt::AlignRight | Qt::AlignVCenter, speedText(scale));
    p.setPen(QPen(theme::line(), 1));
    p.drawLine(QPointF(area.left(), area.bottom()), QPointF(area.right(), area.bottom()));
    if (samples_.size() < 2) return;

    const int n = static_cast<int>(samples_.size());
    const double dx = area.width() / 119.0;  // two minutes of one-second samples
    QPainterPath line;
    for (int i = 0; i < n; ++i) {
        const double x = area.right() - (n - 1 - i) * dx;
        const double y = area.bottom() - area.height() * std::min(1.0, samples_[i] / scale);
        if (i == 0) line.moveTo(x, y); else line.lineTo(x, y);
    }
    QPainterPath fill = line;
    fill.lineTo(area.right(), area.bottom());
    fill.lineTo(area.right() - (n - 1) * dx, area.bottom());
    fill.closeSubpath();
    QLinearGradient g(area.topLeft(), area.bottomLeft());
    QColor a = theme::terra();
    a.setAlpha(80);
    QColor b = theme::terra();
    b.setAlpha(8);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(fill);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme::terra(), 1.6));
    p.drawPath(line);
}

// --- App icon ----------------------------------------------------------------

QIcon appIcon() {
    static QIcon icon;
    if (icon.isNull()) {
        QPixmap base(":/app/icon.png");
        if (!base.isNull()) {
            for (int s : {16, 22, 24, 32, 48, 64, 128, 256})
                icon.addPixmap(base.scaled(s, s, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }
    return icon;
}

// --- Clickable frame ---------------------------------------------------------

void ClickFrame::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && rect().contains(e->pos())) emit clicked();
    QFrame::mouseReleaseEvent(e);
}

// --- Formatting --------------------------------------------------------------

QString bytesText(uint64_t b) {
    const double kb = 1024.0, mb = kb * 1024, gb = mb * 1024;
    double v = static_cast<double>(b);
    if (v >= gb) return QString::number(v / gb, 'f', v >= 100 * gb ? 0 : (v >= 10 * gb ? 1 : 2)) + " GB";
    if (v >= mb) return QString::number(v / mb, 'f', v >= 100 * mb ? 1 : 2) + " MB";
    if (v >= kb) return QString::number(v / kb, 'f', 1) + " KB";
    return QString::number(b) + " B";
}

QString speedText(double bps) {
    if (bps <= 0) return "0 KB/s";
    if (bps >= 1024.0 * 1024) return QString::number(bps / (1024.0 * 1024), 'f', 2) + " MB/s";
    return QString::number(bps / 1024.0, 'f', 0) + " KB/s";
}

QString etaText(uint64_t left, double bps) {
    if (bps <= 1 || left == 0) return QString();
    long long s = static_cast<long long>(left / bps);
    if (s >= 3600) return QString("%1h %2m left").arg(s / 3600).arg((s % 3600) / 60);
    if (s >= 60) return QString("%1m %2s left").arg(s / 60).arg(s % 60);
    return QString("%1s left").arg(s);
}

Category categoryOf(const QString& fileName) {
    const QString ext = QFileInfo(fileName).suffix().toLower();
    static const QStringList video = {"mp4", "mkv", "avi", "mov", "webm", "m4v", "flv", "wmv", "mpg", "mpeg"};
    static const QStringList soft = {"deb", "rpm", "exe", "msi", "appimage", "dmg", "apk", "pkg", "snap", "flatpak"};
    static const QStringList arch = {"zip", "rar", "7z", "tar", "gz", "bz2", "xz", "tgz", "iso", "zst"};
    static const QStringList docs = {"pdf", "doc", "docx", "txt", "ppt", "pptx", "xls", "xlsx", "odt", "md", "epub", "csv", "rtf"};
    if (video.contains(ext)) return Category::Video;
    if (soft.contains(ext)) return Category::Software;
    if (arch.contains(ext)) return Category::Archive;
    if (docs.contains(ext)) return Category::Document;
    return Category::Other;
}

QString categoryIcon(Category c) {
    switch (c) {
        case Category::Video:    return "film";
        case Category::Software: return "box";
        case Category::Archive:  return "archive";
        default:                 return "file";
    }
}

}  // namespace ui
