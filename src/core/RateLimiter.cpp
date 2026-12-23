// RateLimiter.cpp  -  core: shared token bucket

#include "core/RateLimiter.h"

#include <algorithm>

using namespace std;
using namespace std::chrono;

void RateLimiter::setLimit(uint64_t bytesPerSecond) {
    lock_guard<mutex> lock(mutex_);
    if (bytesPerSecond == limit_) return;
    limit_ = bytesPerSecond;
    tokens_ = 0.0;      // start fresh so a new limit takes effect at once
    started_ = false;
}

uint64_t RateLimiter::limit() const {
    lock_guard<mutex> lock(mutex_);
    return limit_;
}

milliseconds RateLimiter::take(uint64_t bytes) { return takeAt(bytes, Clock::now()); }

milliseconds RateLimiter::takeAt(uint64_t bytes, Clock::time_point now) {
    lock_guard<mutex> lock(mutex_);
    if (limit_ == 0) return milliseconds(0);
    const double rate = static_cast<double>(limit_);
    // The bucket holds at most a quarter second of data (at least 16 KB), so a
    // pause cannot be "saved up" into a burst far above the limit.
    const double capacity = max(rate / 4.0, 16384.0);
    if (!started_) {
        started_ = true;
        last_ = now;
        tokens_ = capacity;
    }
    const double elapsed = duration<double>(now - last_).count();
    if (elapsed > 0) {
        tokens_ = min(capacity, tokens_ + elapsed * rate);
        last_ = now;
    }
    tokens_ -= static_cast<double>(bytes);
    if (tokens_ >= 0) return milliseconds(0);
    // Wait until the debt is paid back at `rate` bytes per second.
    return milliseconds(static_cast<long long>((-tokens_ / rate) * 1000.0 + 0.5));
}

RateLimiter& globalRateLimiter() {
    static RateLimiter limiter;
    return limiter;
}
