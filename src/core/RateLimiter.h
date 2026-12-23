// RateLimiter.h  -  core: one speed limit shared by every download.
// A "token bucket": tokens (bytes) refill at the limit's rate. Every connection
// of every download takes tokens for the bytes it received and sleeps when the
// bucket is empty. Because there is ONE bucket, the cap is the true total,
// however many downloads and connections are running. Thread safe.

#ifndef RATE_LIMITER_H
#define RATE_LIMITER_H

#include <chrono>
#include <cstdint>
#include <mutex>

class RateLimiter {
public:
    using Clock = std::chrono::steady_clock;

    // 0 = unlimited. Can be changed at any time from any thread.
    void setLimit(uint64_t bytesPerSecond);
    uint64_t limit() const;

    // Takes `bytes` and returns how long the caller should wait before reading
    // more. 0 when there is no limit or the bucket had enough.
    std::chrono::milliseconds take(uint64_t bytes);

    // Same, with an explicit time (used by the tests).
    std::chrono::milliseconds takeAt(uint64_t bytes, Clock::time_point now);

private:
    mutable std::mutex mutex_;
    uint64_t limit_ = 0;
    double tokens_ = 0.0;   // may go negative: that is the debt still to wait for
    Clock::time_point last_{};
    bool started_ = false;
};

// The one limiter the whole app shares.
RateLimiter& globalRateLimiter();

#endif
