// DownloadQueue.h  -  core: the ordered list of download tasks (shared work)
// No Qt, no libcurl. The GUI's table model holds one of these and the worker
// thread asks it for the next task to run.

#ifndef DOWNLOAD_QUEUE_H
#define DOWNLOAD_QUEUE_H

#include <cstddef>
#include <vector>

#include "core/DownloadTask.h"

class DownloadQueue {
public:
    std::size_t size() const { return tasks_.size(); }
    bool empty() const { return tasks_.empty(); }

    void add(const DownloadTask& task) { tasks_.push_back(task); }

    DownloadTask& at(std::size_t i) { return tasks_.at(i); }
    const DownloadTask& at(std::size_t i) const { return tasks_.at(i); }
    const std::vector<DownloadTask>& tasks() const { return tasks_; }

    // Index of the task with this id, or -1 if there is none.
    int indexOfId(long long id) const {
        for (std::size_t i = 0; i < tasks_.size(); ++i)
            if (tasks_[i].id == id) return static_cast<int>(i);
        return -1;
    }

    // Index of the first task waiting to run (Queued), or -1 if none is waiting.
    int nextQueuedIndex() const {
        for (std::size_t i = 0; i < tasks_.size(); ++i)
            if (tasks_[i].status == DownloadStatus::Queued) return static_cast<int>(i);
        return -1;
    }

    void removeAt(std::size_t i) {
        if (i < tasks_.size()) tasks_.erase(tasks_.begin() + static_cast<long>(i));
    }

private:
    std::vector<DownloadTask> tasks_;
};

#endif
