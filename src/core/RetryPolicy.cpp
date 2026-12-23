// RetryPolicy.cpp  -  core: retry decisions

#include "core/RetryPolicy.h"

#include <algorithm>

using namespace std;

ErrorKind classifyHttpStatus(long status) {
    if (status >= 200 && status < 300) return ErrorKind::None;
    if (status == 0) return ErrorKind::Transient;  // no answer at all
    if (status == 408 || status == 425 || status == 429) return ErrorKind::Transient;
    if (status >= 500 && status != 501 && status != 505) return ErrorKind::Transient;
    return ErrorKind::Permanent;
}

string describeHttpStatus(long status) {
    switch (status) {
        case 400: return "HTTP 400: the server rejected the request";
        case 401: return "HTTP 401: this file needs a login";
        case 403: return "HTTP 403: the server refused access (it may need a login, or only allow browsers)";
        case 404: return "HTTP 404: the file is not at this address";
        case 410: return "HTTP 410: the file has been removed";
        case 416: return "HTTP 416: the requested part of the file does not exist";
        case 429: return "HTTP 429: the server says too many requests, wait a little";
        case 500: return "HTTP 500: the server had an internal error";
        case 502: return "HTTP 502: bad gateway";
        case 503: return "HTTP 503: the server is busy";
        case 504: return "HTTP 504: the server timed out";
        default: break;
    }
    return "the server answered HTTP " + to_string(status);
}

bool RetryPolicy::shouldRetry(ErrorKind kind, int attempt) const {
    return enabled && kind == ErrorKind::Transient && attempt >= 0 && attempt < maxRetries;
}

int RetryPolicy::delaySeconds(int attempt, int retryAfterSeconds, double jitter01) const {
    const int safeAttempt = clamp(attempt, 0, 20);
    const int base = max(1, baseDelaySeconds);
    const int cap = max(base, maxDelaySeconds);
    long long delay = static_cast<long long>(base) << safeAttempt;
    delay = min<long long>(delay, cap);
    jitter01 = clamp(jitter01, 0.0, 0.999);
    delay += static_cast<long long>(static_cast<double>(delay) * 0.25 * jitter01);
    delay = min<long long>(delay, cap);
    if (retryAfterSeconds > delay) delay = min(retryAfterSeconds, cap);
    return static_cast<int>(max<long long>(delay, 1));
}
