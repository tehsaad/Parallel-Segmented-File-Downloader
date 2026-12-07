// TaskTableModel.h  -  ui: shows the download queue in a QTableView (shared work)

#ifndef TASK_TABLE_MODEL_H
#define TASK_TABLE_MODEL_H

#include <vector>

#include <QAbstractTableModel>

#include "core/DownloadQueue.h"
#include "core/DownloadTask.h"

class TaskTableModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { ColFile = 0, ColStatus, ColProgress, ColSpeed, ColSize, ColUrl, ColumnCount };

    explicit TaskTableModel(QObject* parent = nullptr) : QAbstractTableModel(parent) {}

    // QAbstractTableModel interface.
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    // Queue management (all emit the right model signals).
    void setTasks(const std::vector<DownloadTask>& tasks);
    void addTask(const DownloadTask& task);
    void updateProgress(long long id, unsigned long bytes, unsigned long total);
    void setSpeed(long long id, double bytesPerSec);
    void setStatus(long long id, DownloadStatus status, const QString& error = QString());
    void removeId(long long id);

    const DownloadQueue& queue() const { return queue_; }
    int rowOfId(long long id) const { return queue_.indexOfId(id); }
    const DownloadTask* taskAt(int row) const;

private:
    void emitRowChanged(int row);
    DownloadQueue queue_;
};

#endif
