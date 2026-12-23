// RetryPolicy.h  -  core: which errors are worth retrying, and how long to wait.
// No Qt, no libcurl: the network code maps its errors onto ErrorKind.

#ifndef RETRY_POLICY_H
#define RETRY_POLICY_H

#include <string>

enum class ErrorKind {
    None = 0,
    Transient = 1,  // try again later: timeout, dropped connection, 5xx, 429
    Permanent = 2,  // retrying will not help: 404, 403, bad URL, disk full
    Aborted = 3     // stopped by the user (pause or cancel)
};

// Classifies the HTTP status of a final (not redirect) response.
ErrorKind classifyHttpStatus(long status);

// A short, plain explanation of an HTTP error, e.g. "HTTP 404: the file is not
// at this address".
std::string describeHttpStatus(long status);

// Bounded exponential backoff. It never retries forever.
struct RetryPolicy {
    bool enabled = true;
    int maxRetries = 5;          // retries after the first failure
    int baseDelaySeconds = 3;    // first wait; doubles each time
    int maxDelaySeconds = 300;   // longest single wait

    // `attempt` = retries already made (0 after the first failure).
    bool shouldRetry(ErrorKind kind, int attempt) const;

    // Wait before retry number `attempt` (0-based): base * 2^attempt, capped at
    // maxDelaySeconds. If the server sent Retry-After and asked for longer, its
    // value is used instead (also capped). `jitter01` in [0,1) spreads retries
    // out by up to +25% so many connections do not all hit the server at once.
    int delaySeconds(int attempt, int retryAfterSeconds = -1, double jitter01 = 0.0) const;
};

#endif
