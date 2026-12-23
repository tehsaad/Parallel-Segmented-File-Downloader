// TaskTableModel.h  -  ui: shows the download queue in a QTableView (shared work)

#ifndef TASK_TABLE_MODEL_H
#define TASK_TABLE_MODEL_H

#include <cstdint>
#include <vector>

#include <QAbstractTableModel>

#include "core/DownloadQueue.h"
#include "core/DownloadTask.h"

class TaskTableModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { ColFile = 0, ColProgress, ColStatus, ColSpeed, ColSize, ColUrl, ColumnCount };
    // Custom roles the editorial delegates read.
    enum Roles {
        MetaRole = Qt::UserRole,  // ColFile: the grey sub-line (size · speed · state)
        PercentRole,              // ColProgress: real percent (-1..100) for the label
        AnimPercentRole,          // ColProgress: eased percent (double) for the bar width
        StatusIntRole,            // ColStatus: the DownloadStatus as int
    };

    explicit TaskTableModel(QObject* parent = nullptr) : QAbstractTableModel(parent) {}

    // Liveliness: ease each bar toward its real percent and advance the pulse
    // used by the active download's dot. Call from a timer. Emits dataChanged.
    void tickAnimations();
    double pulsePhase() const { return pulsePhase_; }

    // QAbstractTableModel interface.
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    // Queue management (all emit the right model signals).
    void setTasks(const std::vector<DownloadTask>& tasks);
    void addTask(const DownloadTask& task);
    void updateProgress(long long id, uint64_t bytes, uint64_t total);
    void setSpeed(long long id, double bytesPerSec);
    void setStatus(long long id, DownloadStatus status, const QString& error = QString());
    void removeId(long long id);
    // Copies the created/updated times the database filled in.
    void setTimes(long long id, const std::string& created, const std::string& updated);

    const DownloadQueue& queue() const { return queue_; }
    DownloadQueue& queueRef() { return queue_; }  // for changes the table does not show
    int rowOfId(long long id) const { return queue_.indexOfId(id); }
    const DownloadTask* taskAt(int row) const;

private:
    void emitRowChanged(int row);
    DownloadQueue queue_;
    double pulsePhase_ = 0.0;  // 0..1, drives the pulsing active-download dot
};

#endif
