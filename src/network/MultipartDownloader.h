// MultipartDownloader.h  -  Part A extension: parallel segmented download
//
// Splits one file into byte ranges and downloads them at the same time, each
// connection writing straight into its place in ONE file (no joining step at the
// end). Falls back to a single resumable stream when the server cannot send
// byte ranges.
//
//   * Resume: "<outputPath>.meta" (the journal) remembers every range and how
//     much of it is on disk. It is saved twice a second and replaced in one step,
//     so a crash or power cut loses at most a moment of work.
//   * Dynamic segmentation: when a connection finishes its range early it takes
//     half of the biggest range still left, so all connections stay busy until
//     the end (no slow last segment).
//   * Retries: a range that fails with a temporary error (dropped connection,
//     timeout, 5xx, 429) is retried by itself with backoff and the server's
//     Retry-After; the other connections carry on.
//   * Same file: the server's ETag / Last-Modified is saved in the journal and
//     compared on resume. If the file changed on the server, the old bytes are
//     thrown away and the download starts over instead of mixing two versions.
//   * Disk space is checked before starting.

#ifndef MULTIPART_DOWNLOADER_H
#define MULTIPART_DOWNLOADER_H

#include <string>
#include <vector>

#include "common/DownloadResult.h"
#include "core/SegmentPlan.h"
#include "network/Downloader.h"  // ProgressFn, NetOptions

// The most segments a download can be split into.
const int kMaxParts = kMaxConnections;

struct ParallelOptions {
    int connections = 8;                  // 1..16
    uint64_t minPartSize = kMinSegmentBytes;
    bool dynamicSplit = true;
    NetOptions net;
};

// Downloads `url` into `outputPath` with up to options.connections connections.
// `progress(bytesNow, totalBytes)` is called from the calling thread about 6
// times a second; return false to abort (Pause/Cancel). On abort the file and
// journal are kept for resume. `partsUsed` (may be null) gets the number of
// ranges the file was split into, or 1 for the single-stream fallback.
DownloadResult fetchParallel(const std::string& url, const std::string& outputPath,
                             const ParallelOptions& options, ProgressFn progress = nullptr,
                             int* partsUsed = nullptr);

// The older call, kept for the console program and the tests.
DownloadResult fetchParallel(const std::string& url, const std::string& outputPath,
                             int parts = 4, ProgressFn progress = nullptr,
                             int* partsUsed = nullptr, uint64_t minPartSize = 0);

// How a partial parallel download looks on disk (for the Details page):
// its ranges and their progress. Empty when there is no journal.
std::vector<Segment> readSegmentsOnDisk(const std::string& outputPath, uint64_t* total = nullptr);

// Bytes of a partial download on disk: the journal's count, or the file size of
// a single-stream download.
uint64_t partialBytesOnDisk(const std::string& outputPath);

// Deletes the journal and any segment files from older versions
// ("<outputPath>.0" ...). Called when a download is cancelled or restarted.
void removeSegmentFiles(const std::string& outputPath, int parts = kMaxParts);

#endif
