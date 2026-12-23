// Background.cpp

#include "ui/Background.h"

#include <atomic>
#include <chrono>
#include <thread>

namespace bg {

static std::atomic<int> g_running{0};

void run(std::function<void()> job) {
    g_running.fetch_add(1);
    std::thread([job = std::move(job)]() {
        job();
        g_running.fetch_sub(1);
    }).detach();
}

bool waitIdle(int ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (g_running.load() > 0) {
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
}

}  // namespace bg
