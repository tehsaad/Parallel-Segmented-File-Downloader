// Downloader.h  -  Part A: Networking (owner: Saad)
// Downloads one URL into one file using libcurl.
// This part knows nothing about urls.txt or log.txt.

#ifndef DOWNLOADER_H
#define DOWNLOADER_H

#include <string>
#include "common/DownloadResult.h"

// Call once at the start of main(), before any fetch().
bool initNetwork();

// Call once at the end of main().
void cleanupNetwork();

// Downloads `url` and saves it to `outputPath`.
// On failure the partial file is deleted and result.error says why.
DownloadResult fetch(const std::string& url, const std::string& outputPath);

#endif
