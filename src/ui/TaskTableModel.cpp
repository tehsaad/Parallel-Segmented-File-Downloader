// TaskTableModel.cpp  -  ui: shows the download queue in a QTableView (shared work)

#include "ui/TaskTableModel.h"

#include <QString>
#include <cmath>

using namespace std;

namespace {
QString humanBytes(uint64_t n) {
    double v = static_cast<double>(n);
    if (v < 1024.0)               return QString::number(v, 'f', 0) + " B";
    if (v < 1024.0 * 1024)        return QString::number(v / 1024.0, 'f', 1) + " KB";
    if (v < 1024.0 * 1024 * 1024) return QString::number(v / (1024.0 * 1024), 'f', 1) + " MB";
    return QString::number(v / (1024.0 * 1024 * 1024), 'f', 2) + " GB";
}

QString sizeText(const DownloadTask& t) {
    QString now = humanBytes(t.bytes);
    QString total = t.totalBytes ? humanBytes(t.totalBytes) : QStringLiteral("?");
    return now + " / " + total;
}

QString speedText(const DownloadTask& t) {
    if (t.status != DownloadStatus::Downloading || t.speedBytesPerSec <= 0.0)
        return QString("—");
    double v = t.speedBytesPerSec;
    if (v < 1024.0)        return QString::number(v, 'f', 0) + " B/s";
    if (v < 1024.0 * 1024) return QString::number(v / 1024.0, 'f', 1) + " KB/s";
    return QString::number(v / (1024.0 * 1024), 'f', 1) + " MB/s";
}

// The grey sub-line under each file name — tells the story in a human sentence.
QString metaText(const DownloadTask& t) {
    const QString dot = QStringLiteral("  ·  ");
    switch (t.status) {
        case DownloadStatus::Completed:
            return (t.totalBytes ? humanBytes(t.totalBytes) : humanBytes(t.bytes)) + dot + "complete";
        case DownloadStatus::Downloading: {
            QString s = humanBytes(t.bytes) + " of " +
                        (t.totalBytes ? humanBytes(t.totalBytes) : QStringLiteral("?"));
            if (t.speedBytesPerSec > 0.0) s += dot + speedText(t);
            return s + dot + "parallel";
        }
        case DownloadStatus::Paused:
            return humanBytes(t.bytes) + " of " +
                   (t.totalBytes ? humanBytes(t.totalBytes) : QStringLiteral("?")) + dot + "paused";
        case DownloadStatus::Queued:
            return "queued — waiting for a free slot";
        case DownloadStatus::Failed:
            return t.error.empty() ? QStringLiteral("failed — click Resume to retry")
                                   : QString::fromStdString(t.error) + dot + "click Resume to retry";
    }
    return QString();
}

QString statusText(DownloadStatus s) {
    switch (s) {
        case DownloadStatus::Queued:      return "Queued";
        case DownloadStatus::Downloading: return "Downloading";
        case DownloadStatus::Paused:      return "Paused";
        case DownloadStatus::Completed:   return "Completed";
        case DownloadStatus::Failed:      return "Failed";
    }
    return "?";
}
}  // namespace

int TaskTableModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(queue_.size());
}

int TaskTableModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return ColumnCount;
}

QVariant TaskTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(queue_.size()))
        return QVariant();
    const DownloadTask& t = queue_.at(static_cast<size_t>(index.row()));

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
            case ColFile:   return QString::fromStdString(t.fileName);
            case ColStatus: return statusText(t.status);
            case ColProgress: {
                int p = t.percent();
                return p < 0 ? QString("—") : QString::number(p) + "%";
            }
            case ColSpeed: return speedText(t);
            case ColSize:  return sizeText(t);
            case ColUrl:   return QString::fromStdString(t.url);
        }
    } else if (role == MetaRole && index.column() == ColFile) {
        return metaText(t);
    } else if (role == PercentRole && index.column() == ColProgress) {
        return t.percent();
    } else if (role == AnimPercentRole && index.column() == ColProgress) {
        return t.animPercent < 0 ? double(t.percent() < 0 ? 0 : t.percent()) : t.animPercent;
    } else if (role == StatusIntRole && index.column() == ColStatus) {
        return static_cast<int>(t.status);
    } else if (role == Qt::ToolTipRole) {
        if (!t.error.empty()) return QString::fromStdString(t.error);
        return QString::fromStdString(t.url);
    }
    return QVariant();
}

void TaskTableModel::tickAnimations() {
    bool hasActive = false;
    for (int row = 0; row < static_cast<int>(queue_.size()); ++row) {
        DownloadTask& t = queue_.at(static_cast<size_t>(row));
        double target = t.percent() < 0 ? 0.0 : static_cast<double>(t.percent());
        if (t.animPercent < 0) t.animPercent = target;  // first sight: snap
        if (fabs(t.animPercent - target) > 0.3) {
            t.animPercent += (target - t.animPercent) * 0.16;  // ease in
            emit dataChanged(index(row, ColProgress), index(row, ColProgress));
        } else if (t.animPercent != target) {
            t.animPercent = target;
            emit dataChanged(index(row, ColProgress), index(row, ColProgress));
        }
        if (t.status == DownloadStatus::Downloading) hasActive = true;
    }
    if (hasActive) {
        pulsePhase_ += 0.021;  // ~1.6 s per breath at 30 fps
        if (pulsePhase_ > 1.0) pulsePhase_ -= 1.0;
        for (int row = 0; row < static_cast<int>(queue_.size()); ++row)
            if (queue_.at(static_cast<size_t>(row)).status == DownloadStatus::Downloading)
                emit dataChanged(index(row, ColStatus), index(row, ColStatus));
    }
}

QVariant TaskTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal) return QVariant();
    switch (section) {
        case ColFile:     return "File";
        case ColStatus:   return "Status";
        case ColProgress: return "Progress";
        case ColSpeed:    return "Speed";
        case ColSize:     return "Size";
        case ColUrl:      return "URL";
    }
    return QVariant();
}

void TaskTableModel::setTasks(const vector<DownloadTask>& tasks) {
    beginResetModel();
    queue_ = DownloadQueue();
    for (const DownloadTask& t : tasks) queue_.add(t);
    endResetModel();
}

void TaskTableModel::addTask(const DownloadTask& task) {
    const int row = static_cast<int>(queue_.size());
    beginInsertRows(QModelIndex(), row, row);
    queue_.add(task);
    endInsertRows();
}

void TaskTableModel::emitRowChanged(int row) {
    if (row < 0) return;
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
}

void TaskTableModel::updateProgress(long long id, uint64_t bytes, uint64_t total) {
    int row = queue_.indexOfId(id);
    if (row < 0) return;
    DownloadTask& t = queue_.at(static_cast<size_t>(row));
    t.bytes = bytes;
    if (total > 0) t.totalBytes = total;
    emitRowChanged(row);
}

void TaskTableModel::setSpeed(long long id, double bytesPerSec) {
    int row = queue_.indexOfId(id);
    if (row < 0) return;
    queue_.at(static_cast<size_t>(row)).speedBytesPerSec = bytesPerSec;
    emitRowChanged(row);
}

void TaskTableModel::setStatus(long long id, DownloadStatus status, const QString& error) {
    int row = queue_.indexOfId(id);
    if (row < 0) return;
    DownloadTask& t = queue_.at(static_cast<size_t>(row));
    t.status = status;
    t.error = error.toStdString();
    if (status != DownloadStatus::Downloading) t.speedBytesPerSec = 0.0;  // stop showing speed
    emitRowChanged(row);
}

void TaskTableModel::removeId(long long id) {
    int row = queue_.indexOfId(id);
    if (row < 0) return;
    beginRemoveRows(QModelIndex(), row, row);
    queue_.removeAt(static_cast<size_t>(row));
    endRemoveRows();
}

const DownloadTask* TaskTableModel::taskAt(int row) const {
    if (row < 0 || row >= static_cast<int>(queue_.size())) return nullptr;
    return &queue_.at(static_cast<size_t>(row));
}

void TaskTableModel::setTimes(long long id, const std::string& created, const std::string& updated) {
    int row = queue_.indexOfId(id);
    if (row < 0) return;
    DownloadTask& t = queue_.at(static_cast<std::size_t>(row));
    t.createdAt = created;
    t.updatedAt = updated;
}
