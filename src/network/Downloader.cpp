// Downloader.cpp  -  Part A: Networking (owner: Saad)

#include "network/Downloader.h"

#include <curl/curl.h>
#include <cstdio>    // std::remove
#include <fstream>

// Everything the write callback needs, passed to libcurl as one pointer.
struct WriteTarget {
    std::ofstream* file;
    unsigned long bytesWritten;
};

// libcurl calls this every time a chunk of data arrives.
// It must return the number of bytes it handled; returning anything
// else tells libcurl to stop the transfer with an error.
static size_t writeChunk(char* data, size_t size, size_t count, void* userData) {
    WriteTarget* target = static_cast<WriteTarget*>(userData);
    size_t total = size * count;

    target->file->write(data, static_cast<std::streamsize>(total));
    if (!*target->file) {
        return 0;  // disk error: make libcurl stop
    }
    target->bytesWritten += static_cast<unsigned long>(total);
    return total;
}

bool initNetwork() {
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void cleanupNetwork() {
    curl_global_cleanup();
}

DownloadResult fetch(const std::string& url, const std::string& outputPath) {
    DownloadResult result;
    result.url = url;
    result.savedPath = outputPath;

    // Binary mode so images, zips, etc. are saved byte for byte on Windows.
    std::ofstream file(outputPath, std::ios::binary);
    if (!file) {
        result.error = "cannot create file " + outputPath;
        return result;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        result.error = "curl_easy_init failed";
        file.close();
        std::remove(outputPath.c_str());
        return result;
    }

    WriteTarget target{&file, 0};
    char errorBuffer[CURL_ERROR_SIZE] = "";

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeChunk);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &target);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);   // follow redirects
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);  // seconds
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PersonalDownloadManager/1.0");

    CURLcode code = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &result.httpStatus);
    curl_easy_cleanup(curl);

    file.close();
    result.bytes = target.bytesWritten;

    if (code != CURLE_OK) {
        result.error = errorBuffer[0] != '\0' ? errorBuffer : curl_easy_strerror(code);
    } else if (result.httpStatus >= 400) {
        result.error = "server returned HTTP " + std::to_string(result.httpStatus);
    } else {
        result.ok = true;
    }

    if (!result.ok) {
        std::remove(outputPath.c_str());  // don't leave half or error pages behind
        result.bytes = 0;
    }
    return result;
}
