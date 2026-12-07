// TableDelegates.h  -  ui: editorial cell painting for the download list.
// Two-line file rows, thin terracotta progress bars, and warm status words.

#ifndef TABLE_DELEGATES_H
#define TABLE_DELEGATES_H

#include <QStyledItemDelegate>
#include <QTableView>

// File column: file name (bold ink) over a grey meta sub-line.
class NameDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override;
};

// Progress column: a percent label above a thin rounded bar (eased width).
class ProgressBarDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override;
};

// Status column: the status word in its colour, right-aligned, with a pulsing
// dot while the row is actively downloading.
class StatusWordDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override;
};

// A table view that shows a friendly placeholder when it has no rows.
class DownloadTableView : public QTableView {
    Q_OBJECT
public:
    explicit DownloadTableView(QWidget* parent = nullptr);
    int hoveredRow() const { return hoveredRow_; }
protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
private:
    int hoveredRow_ = -1;
};

#endif
