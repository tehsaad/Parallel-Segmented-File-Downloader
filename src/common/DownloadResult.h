// DownloadResult.h
// The shared contract between the Networking part and the File Handling part.
//
// RULE: change this file only on main, together, and keep every field's meaning.

#ifndef DOWNLOAD_RESULT_H
#define DOWNLOAD_RESULT_H

#include <cstdint>
#include <string>

struct DownloadResult {
    std::string url;            // the URL that was requested
    long httpStatus = 0;        // e.g. 200, 404; 0 if the server never answered
    uint64_t bytes = 0;         // total bytes now on disk (resumed + newly written)
    std::string savedPath;      // where the file was written
    bool ok = false;            // true only if the whole download succeeded
    std::string error;          // short reason when ok is false, empty otherwise

    // --- Resume support -------------------------------------------------------
    uint64_t resumedFrom = 0;   // bytes already on disk when this attempt began
    uint64_t totalBytes = 0;    // full size of the file if the server reported it,
                                // 0 when the size is unknown

    // --- Retry support --------------------------------------------------------
    int errorKind = 0;          // an ErrorKind (core/RetryPolicy.h): 0 none,
                                // 1 transient, 2 permanent, 3 aborted by the user
    int retryAfterSeconds = -1; // the server's Retry-After, -1 if it sent none
};

#endif
