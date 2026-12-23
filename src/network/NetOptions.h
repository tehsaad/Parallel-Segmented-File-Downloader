// NetOptions.h  -  network: settings every request of one download shares.

#ifndef NET_OPTIONS_H
#define NET_OPTIONS_H

#include <atomic>
#include <cstdint>
#include <string>

#include "core/RateLimiter.h"
#include "core/RetryPolicy.h"

struct NetOptions {
    std::string referer;       // the page the link was on (sent as Referer)
    std::string userAgent;     // the browser's user agent; empty = our own
    // Cookies for this download in Netscape format (one cookie per line). They
    // go to libcurl's cookie engine, which only sends each cookie to the domain
    // it belongs to, even after a redirect. Kept in memory only, never saved.
    std::string cookies;
    RateLimiter* limiter = nullptr;  // shared speed limit, null = unlimited
    RetryPolicy retry;               // retries for each connection
    int connectTimeoutSeconds = 15;
    int stallSeconds = 60;           // give up a connection after this long without data
    const std::atomic<bool>* abort = nullptr;  // set true to stop retry waits early
};

#endif
