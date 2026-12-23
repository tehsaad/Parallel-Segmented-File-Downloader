// DownloadQueue.h  -  core: the ordered list of download tasks (shared work)
// No Qt, no libcurl. The GUI's table model holds one of these and the worker
// thread asks it for the next task to run.

#ifndef DOWNLOAD_QUEUE_H
#define DOWNLOAD_QUEUE_H

#include <algorithm>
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

    // Index of the task that should run next, or -1 if none is waiting: the
    // Queued task with the highest priority, then the smallest queue position,
    // then the one first in the list. A task waiting for an automatic retry
    // (retryAtMs in the future) is skipped until its time comes.
    int nextQueuedIndex(long long nowMs = 0) const {
        int best = -1;
        for (std::size_t i = 0; i < tasks_.size(); ++i) {
            const DownloadTask& t = tasks_[i];
            if (t.status != DownloadStatus::Queued) continue;
            if (t.retryAtMs > 0 && t.retryAtMs > nowMs) continue;
            if (best < 0) { best = static_cast<int>(i); continue; }
            const DownloadTask& b = tasks_[static_cast<std::size_t>(best)];
            if (t.priority > b.priority || (t.priority == b.priority && t.position < b.position))
                best = static_cast<int>(i);
        }
        return best;
    }

    // How many tasks are downloading now.
    int runningCount() const {
        int n = 0;
        for (const DownloadTask& t : tasks_) n += t.status == DownloadStatus::Downloading ? 1 : 0;
        return n;
    }

    // The next free queue position (after every task).
    long long nextPosition() const {
        long long p = 0;
        for (const DownloadTask& t : tasks_) p = t.position >= p ? t.position + 1 : p;
        return p;
    }

    // Gives every task its own position, keeping the current order (position,
    // then the older task first).
    void normalizePositions() {
        std::vector<std::size_t> order(tasks_.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [this](std::size_t a, std::size_t b) {
            const DownloadTask& x = tasks_[a];
            const DownloadTask& y = tasks_[b];
            return x.position != y.position ? x.position < y.position : x.id < y.id;
        });
        for (std::size_t k = 0; k < order.size(); ++k) tasks_[order[k]].position = static_cast<long long>(k);
    }

    // Moves task `id` one place earlier (direction -1) or later (+1) among the
    // tasks that are not finished, by swapping positions with its neighbour.
    // Returns the neighbour's id, or 0 if it is already at that end.
    long long move(long long id, int direction) {
        normalizePositions();
        const int self = indexOfId(id);
        if (self < 0 || direction == 0) return 0;
        DownloadTask& me = tasks_[static_cast<std::size_t>(self)];
        if (!me.isUnfinished()) return 0;
        int other = -1;
        for (std::size_t i = 0; i < tasks_.size(); ++i) {
            const DownloadTask& t = tasks_[i];
            if (static_cast<int>(i) == self || !t.isUnfinished()) continue;
            const bool onThatSide = direction < 0 ? t.position < me.position : t.position > me.position;
            if (!onThatSide) continue;
            if (other < 0) { other = static_cast<int>(i); continue; }
            const long long op = tasks_[static_cast<std::size_t>(other)].position;
            if (direction < 0 ? t.position > op : t.position < op) other = static_cast<int>(i);
        }
        if (other < 0) return 0;
        std::swap(me.position, tasks_[static_cast<std::size_t>(other)].position);
        return tasks_[static_cast<std::size_t>(other)].id;
    }

    // The tasks in the order the queue would start them: higher priority
    // first, then by position (finished tasks keep their place in that order).
    std::vector<DownloadTask> ordered() const {
        std::vector<DownloadTask> out = tasks_;
        std::stable_sort(out.begin(), out.end(), [](const DownloadTask& a, const DownloadTask& b) {
            if (a.priority != b.priority) return a.priority > b.priority;
            if (a.position != b.position) return a.position < b.position;
            return a.id < b.id;
        });
        return out;
    }

    DownloadTask* findId(long long id) {
        const int i = indexOfId(id);
        return i < 0 ? nullptr : &tasks_[static_cast<std::size_t>(i)];
    }

    void removeAt(std::size_t i) {
        if (i < tasks_.size()) tasks_.erase(tasks_.begin() + static_cast<long>(i));
    }

private:
    std::vector<DownloadTask> tasks_;
};

#endif
