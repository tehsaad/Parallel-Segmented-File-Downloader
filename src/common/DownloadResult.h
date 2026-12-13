// DownloadResult.h
// The shared contract between the Networking part and the File Handling part.
//
// RULE: do not change this file on the Networking or File-Handling branch.
// If it has to change, agree on it together and change it on every branch.

#ifndef DOWNLOAD_RESULT_H
#define DOWNLOAD_RESULT_H

#include <cstdint>
#include <string>

struct DownloadResult {
    std::string url;            // the URL that was requested
    long httpStatus = 0;        // e.g. 200, 404; 0 if the server never answered
    std::uint64_t bytes = 0;    // total bytes now on disk (resumed + newly written)
    std::string savedPath;      // where the file was written
    bool ok = false;            // true only if the whole download succeeded
    std::string error;          // short reason when ok is false, empty otherwise

    // --- Resume support (added jointly; see the RULE above) -------------------
    std::uint64_t resumedFrom = 0;  // bytes already on disk when this attempt began
    std::uint64_t totalBytes = 0;   // full size of the file if the server reported
                                    // it (Content-Length + any resume offset);
                                    // 0 when the size is unknown
};

#endif
