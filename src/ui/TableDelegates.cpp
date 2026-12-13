// TableDelegates.cpp  -  ui: editorial cell painting (see TableDelegates.h)

#include "ui/TableDelegates.h"

#include <QFont>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <algorithm>
#include <cmath>

#include "files/Database.h"  // DownloadStatus
#include "ui/TaskTableModel.h"
#include "ui/Theme.h"

using namespace std;

namespace {
// Resize a font by points or pixels (whichever it uses) and set weight.
QFont sized(QFont f, double delta, bool bold) {
    if (f.pixelSize() > 0) f.setPixelSize(max(1, f.pixelSize() + int(delta)));
    else if (f.pointSizeF() > 0) f.setPointSizeF(f.pointSizeF() + delta);
    f.setBold(bold);
    return f;
}

// Is the row under the mouse pointer?
bool hovered(const QStyleOptionViewItem& o, const QModelIndex& i) {
    if (const auto* v = qobject_cast<const DownloadTableView*>(o.widget))
        return v->hoveredRow() == i.row();
    return false;
}

// Shared: selection / hover wash + a hairline along the bottom of the row.
void rowChrome(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) {
    if (o.state & QStyle::State_Selected)
        p->fillRect(o.rect, theme::selection());
    else if (hovered(o, i))
        p->fillRect(o.rect, QColor("#efe7d8"));  // gentle hover lift
    p->setPen(QPen(theme::line(), 1));
    p->drawLine(o.rect.left(), o.rect.bottom(), o.rect.right(), o.rect.bottom());
}
}  // namespace

// ---- File name + meta -------------------------------------------------------

void NameDelegate::paint(QPainter* p, const QStyleOptionViewItem& o,
                         const QModelIndex& i) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    rowChrome(p, o, i);

    // A terracotta accent at the left edge when the row is hovered.
    if (hovered(o, i) && !(o.state & QStyle::State_Selected)) {
        p->setPen(Qt::NoPen);
        p->setBrush(theme::terra());
        p->drawRect(QRect(o.rect.left(), o.rect.top() + 10, 3, o.rect.height() - 20));
    }

    const QString name = i.data(Qt::DisplayRole).toString();
    const QString meta = i.data(TaskTableModel::MetaRole).toString();
    const QRect r = o.rect.adjusted(16, 0, -12, 0);
    const int cy = r.center().y();

    p->setFont(sized(o.font, 0.5, true));
    p->setPen(theme::ink());
    p->drawText(QRect(r.left(), r.top(), r.width(), cy - r.top()),
                Qt::AlignLeft | Qt::AlignBottom, name);

    p->setFont(sized(o.font, -1.0, false));
    p->setPen(theme::muted());
    p->drawText(QRect(r.left(), cy + 2, r.width(), r.bottom() - cy),
                Qt::AlignLeft | Qt::AlignTop, meta);

    p->restore();
}

// ---- Progress bar -----------------------------------------------------------

void ProgressBarDelegate::paint(QPainter* p, const QStyleOptionViewItem& o,
                                const QModelIndex& i) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    rowChrome(p, o, i);

    const int pct = i.data(TaskTableModel::PercentRole).toInt();
    const double anim = i.data(TaskTableModel::AnimPercentRole).toDouble();
    const auto status = static_cast<DownloadStatus>(
        i.sibling(i.row(), TaskTableModel::ColStatus).data(TaskTableModel::StatusIntRole).toInt());
    const QColor col = theme::statusColor(status);

    QRect r = o.rect.adjusted(4, 0, -24, 0);
    const int barY = r.center().y() + 7;
    const int barH = 6;

    // Percent label, just above the bar.
    p->setFont(sized(o.font, -1.0, true));
    const bool unknown = (pct < 0);
    p->setPen(unknown ? theme::muted() : col);
    // Count up smoothly with the bar (round the eased value, not the target).
    const QString label = unknown ? QStringLiteral("—")
                                   : QString::number(static_cast<int>(lround(anim))) + "%";
    p->drawText(QRect(r.left(), r.top() + 4, r.width(), barY - r.top() - 6),
                Qt::AlignLeft | Qt::AlignBottom, label);

    // Groove.
    QRect groove(r.left(), barY, r.width(), barH);
    p->setPen(Qt::NoPen);
    p->setBrush(theme::track());
    p->drawRoundedRect(groove, barH / 2.0, barH / 2.0);

    // Fill (eased width).
    if (!unknown && anim > 0.0) {
        int w = static_cast<int>(lround(r.width() * (anim / 100.0)));
        if (w < barH) w = barH;
        p->setBrush(col);
        p->drawRoundedRect(QRect(r.left(), barY, w, barH), barH / 2.0, barH / 2.0);
    }

    p->restore();
}

// ---- Status word ------------------------------------------------------------

void StatusWordDelegate::paint(QPainter* p, const QStyleOptionViewItem& o,
                               const QModelIndex& i) const {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    rowChrome(p, o, i);

    const auto status = static_cast<DownloadStatus>(i.data(TaskTableModel::StatusIntRole).toInt());
    const QColor col = theme::statusColor(status);
    const QString label = i.data(Qt::DisplayRole).toString();

    p->setFont(sized(o.font, 0.0, true));
    const QRect r = o.rect.adjusted(0, 0, -20, 0);

    // Pulsing dot before the word while actively downloading.
    int textRight = r.right();
    if (status == DownloadStatus::Downloading) {
        double phase = 0.0;
        if (const auto* m = qobject_cast<const TaskTableModel*>(i.model()))
            phase = m->pulsePhase();
        const double a = 0.35 + 0.65 * (0.5 - 0.5 * cos(phase * 2.0 * M_PI));  // breathe
        const int textW = p->fontMetrics().horizontalAdvance(label);
        const int dotX = r.right() - textW - 14;
        QColor dot = col;
        dot.setAlphaF(a);
        p->setPen(Qt::NoPen);
        p->setBrush(dot);
        p->drawEllipse(QPoint(dotX, r.center().y()), 4, 4);
        textRight = r.right();
    }

    p->setPen(col);
    p->drawText(QRect(r.left(), r.top(), textRight - r.left(), r.height()),
                Qt::AlignRight | Qt::AlignVCenter, label);

    p->restore();
}

// ---- Empty-state view -------------------------------------------------------

DownloadTableView::DownloadTableView(QWidget* parent) : QTableView(parent) {
    setViewportMargins(32, 8, 32, 0);  // breathing room on the sides
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
}

void DownloadTableView::mouseMoveEvent(QMouseEvent* event) {
    const int row = rowAt(event->pos().y());
    if (row != hoveredRow_) { hoveredRow_ = row; viewport()->update(); }
    QTableView::mouseMoveEvent(event);
}

void DownloadTableView::leaveEvent(QEvent* event) {
    if (hoveredRow_ != -1) { hoveredRow_ = -1; viewport()->update(); }
    QTableView::leaveEvent(event);
}

void DownloadTableView::paintEvent(QPaintEvent* event) {
    QTableView::paintEvent(event);
    if (!model() || model()->rowCount() > 0) return;

    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRect r = viewport()->rect();

    QFont big = theme::serif(26, true);
    p.setFont(big);
    p.setPen(theme::ink());
    p.drawText(r.adjusted(0, -18, 0, -18), Qt::AlignCenter, QStringLiteral("Nothing downloading yet"));

    p.setFont(sized(font(), 0.5, false));
    p.setPen(theme::muted());
    p.drawText(r.adjusted(0, 20, 0, 20), Qt::AlignCenter,
               QStringLiteral("Press  +  Add URL  to begin."));
}
