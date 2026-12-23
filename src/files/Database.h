// Database.h  -  Part B: persistent download records (owner: Umais)
// A thin wrapper over the SQLite C library. It stores one row per download so
// the list can be rebuilt after the program is closed and reopened.
// This part knows nothing about libcurl.

#ifndef DATABASE_H
#define DATABASE_H

#include <cstdint>
#include <string>
#include <vector>

// The five task states from the proposal.
enum class DownloadStatus {
    Queued,
    Downloading,
    Paused,
    Completed,
    Failed
};

std::string statusToText(DownloadStatus status);
DownloadStatus statusFromText(const std::string& text);

// One saved download. `id` is 0 until the row has been written for the first
// time, after which it holds the SQLite row id.
struct DownloadRecord {
    long long id = 0;
    std::string url;
    std::string fileName;          // final file name, e.g. "report.pdf"
    std::string savePath;          // full path the file is (being) written to
    uint64_t bytes = 0;       // bytes downloaded so far
    uint64_t totalBytes = 0;  // full size if known, else 0
    DownloadStatus status = DownloadStatus::Queued;
    std::string error;             // short reason when the status is Failed
    std::string createdAt;         // filled by the database on first save
    std::string updatedAt;         // filled by the database on every save

    // --- Added in version 1.1 (older databases get these columns on open) ---
    int priority = 1;              // 0 low, 1 normal, 2 high
    long long position = 0;        // order in the queue, smaller runs first
    std::string expectedSha256;    // checksum to verify against, "" = none
    std::string sha256;            // checksum of the finished file, "" = not computed
    std::string referer;           // page the link came from (sent as Referer)
    std::string userAgent;         // browser user agent, "" = the app's own
    std::string kind = "file";     // "file", or "hls" / "dash" for a streamed video
    std::string quality;           // the chosen stream quality ("" = best)

    // Not stored: true when the row was Downloading when the app last closed
    // (it crashed or was killed), so it can be resumed automatically.
    bool interrupted = false;
};

// Opens (and creates if needed) a SQLite database file. All methods are no-ops
// that report an error once the database is closed.
class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Opens `path`, creating the file and the schema if they do not exist.
    bool open(const std::string& path);
    void close();
    bool isOpen() const { return db_ != nullptr; }

    // Writes `rec`: inserts a new row when rec.id == 0 (and fills rec.id), or
    // updates the existing row otherwise. Updating never creates a second row,
    // so a task always has exactly one record. Returns false on error.
    bool save(DownloadRecord& rec);

    // Loads every record, newest first. Any row still marked Downloading from a
    // previous run (the program was closed mid-download) is returned as Paused,
    // because nothing is actually downloading yet.
    std::vector<DownloadRecord> loadAll();

    // Deletes the row with this id. Returns false on error.
    bool remove(long long id);

    const std::string& lastError() const { return lastError_; }

private:
    bool exec(const std::string& sql);
    bool migrate();  // adds the 1.1 columns to an older database

    void* db_ = nullptr;   // sqlite3* (kept as void* so the header needs no sqlite3.h)
    std::string lastError_;
};

#endif
