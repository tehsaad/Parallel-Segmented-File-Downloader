// Widgets.h  -  ui: small building blocks shared by every page (shared work)
// Buttons, pills, cards, a toggle switch and an animated progress line, all in
// the app's light "warm paper" look, plus icons and number formatting.

#ifndef UI_WIDGETS_H
#define UI_WIDGETS_H

#include <cstdint>

#include <QAbstractButton>
#include <QColor>
#include <QFrame>
#include <QIcon>
#include <QVector>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QString>
#include <QWidget>

class QVariantAnimation;
class QHBoxLayout;
class QVBoxLayout;

namespace ui {

// --- Icons -------------------------------------------------------------------
// Icons are stored as alpha masks (":/icons/<name>.png") and tinted here, so one
// file serves every colour. Returns a null pixmap if the icon is missing.
QPixmap iconPixmap(const QString& name, const QColor& color, int size);
QLabel* iconLabel(const QString& name, const QColor& color, int size, QWidget* parent = nullptr);

// --- Buttons -----------------------------------------------------------------
enum class Btn { Normal, Primary, Danger, Ghost };
QPushButton* button(const QString& text, const QString& icon, Btn kind = Btn::Normal,
                    QWidget* parent = nullptr);
// Shows `confirmText` on the button for a moment, then the old text again
// (the "confirmed" state of the Save buttons in the design).
void flashConfirm(QPushButton* b, const QString& confirmText);
// Disables a control that this version does not support yet, with a tooltip.
void notYet(QWidget* w);

// --- Pills (small rounded status labels) -------------------------------------
enum class Tone { Accent, Green, Red, Ochre, Neutral };
QLabel* pill(const QString& text, Tone tone, QWidget* parent = nullptr);
void setPill(QLabel* label, const QString& text, Tone tone);

// --- Cards -------------------------------------------------------------------
// A rounded panel with a vertical layout (padding 15, spacing 10).
QFrame* card(QWidget* parent, QVBoxLayout** layoutOut);
// A card title: icon + 15px semibold text (+ optional pill on the right).
QWidget* cardTitle(const QString& icon, const QString& text, QWidget* parent,
                   QLabel* tag = nullptr);
// A settings row: label on the left, control on the right.
QWidget* row(const QString& label, QWidget* control, QWidget* parent);
QFrame* divider(QWidget* parent);
QLabel* muted(const QString& text, QWidget* parent, int px = 12);

// --- Toggle switch (34 x 19, animated knob) ----------------------------------
class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(double knob READ knob WRITE setKnob)
public:
    explicit ToggleSwitch(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(34, 19); }
    double knob() const { return knob_; }
    void setKnob(double k) { knob_ = k; update(); }

protected:
    void paintEvent(QPaintEvent*) override;
    void checkStateSet() override;
    void nextCheckState() override;

private:
    void animateTo(bool on);
    double knob_ = 0.0;  // 0 = off (left), 1 = on (right)
    QVariantAnimation* anim_ = nullptr;
};

// --- Progress line (thin rounded bar that eases to its value) ----------------
class ProgressLine : public QWidget {
    Q_OBJECT
public:
    explicit ProgressLine(int height, QWidget* parent = nullptr);
    // value 0..1; a negative value means "size unknown" and shows a moving stripe.
    void setValue(double v);
    void setColor(const QColor& c) { solid_ = c; useGradient_ = false; update(); }
    void setGradient() { useGradient_ = true; update(); }
    QSize sizeHint() const override { return QSize(120, h_); }

protected:
    void paintEvent(QPaintEvent*) override;
    void timerEvent(QTimerEvent*) override;

private:
    int h_;
    double target_ = 0.0;
    double shown_ = 0.0;
    double phase_ = 0.0;
    bool useGradient_ = true;
    QColor solid_;
    int timer_ = 0;
};

// --- Clickable frame (a row or card that opens something when clicked) ------
class ClickFrame : public QFrame {
    Q_OBJECT
public:
    using QFrame::QFrame;
signals:
    void clicked();
protected:
    void mouseReleaseEvent(QMouseEvent* e) override;
};

// --- Speed graph (total speed over the last two minutes) ---------------------
class SpeedGraph : public QWidget {
    Q_OBJECT
public:
    explicit SpeedGraph(QWidget* parent = nullptr);
    // Newest sample last, bytes per second. Repaints only when visible.
    void setSamples(const QVector<double>& samples);
    QSize sizeHint() const override { return QSize(320, 74); }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QVector<double> samples_;
};

// The app's icon (the logo), drawn at any size. Used for the window and tray.
QIcon appIcon();

// --- Formatting --------------------------------------------------------------
QString bytesText(uint64_t bytes);           // "14.6 GB"
QString speedText(double bytesPerSec);       // "1.29 MB/s"
QString etaText(uint64_t left, double bps);  // "1h 19m left", "" if unknown

// File categories used by the sidebar and the toolbar filter.
enum class Category { Any = 0, Video, Software, Archive, Document, Other };
Category categoryOf(const QString& fileName);
QString categoryIcon(Category c);  // film, box, archive, file

}  // namespace ui

#endif
