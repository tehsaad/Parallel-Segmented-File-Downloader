// MultipartDownloader.h  -  Part A extension: parallel segmented download
// Splits one file into N byte ranges, downloads them at the same time on N
// threads, and joins the segment files into the final file. Falls back to a
// single resumable stream when the server does not support Range requests.

#ifndef MULTIPART_DOWNLOADER_H
#define MULTIPART_DOWNLOADER_H

#include <string>

#include "common/DownloadResult.h"
#include "network/Downloader.h"  // ProgressFn

// Downloads `url` into `outputPath` using up to `parts` parallel range requests.
//
//   * Each segment is written to "<outputPath>.<i>" so an interrupted download
//     can be resumed segment by segment. When every segment is complete they are
//     concatenated, in order, into `outputPath`.
//   * If the server does not support Range (or the size is unknown), this falls
//     back to a single resumable stream - the file is still downloaded correctly.
//   * `progress(bytesNow, totalBytes)` is called from the calling thread; return
//     false to abort (used for Pause/Cancel). On abort the segment files are kept.
//   * If `partsUsed` is not null it receives how many segments were actually
//     used: `parts` for a true split, or 1 for the single-stream fallback.
DownloadResult fetchParallel(const std::string& url, const std::string& outputPath,
                             int parts = 4, ProgressFn progress = nullptr,
                             int* partsUsed = nullptr);

// Deletes the segment files "<outputPath>.0".."<outputPath>.(parts-1)" and the
// "<outputPath>.meta" sidecar. Called when a download is cancelled.
void removeSegmentFiles(const std::string& outputPath, int parts);

#endif
