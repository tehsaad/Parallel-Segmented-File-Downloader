// Database.cpp  -  Part B: persistent download records (owner: Umais)

#include "files/Database.h"

#include <sqlite3.h>

#include <ctime>

using namespace std;

namespace {

string nowText() {
    time_t now = time(nullptr);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", localtime(&now));
    return buffer;
}

// Reads a text column safely (NULL becomes an empty string).
string textColumn(sqlite3_stmt* stmt, int col) {
    const unsigned char* text = sqlite3_column_text(stmt, col);
    return text ? reinterpret_cast<const char*>(text) : "";
}

// Binds the 1.1 columns, in the order the SQL lists them, from `first` on.
void bindExtra(sqlite3_stmt* stmt, int first, const DownloadRecord& rec) {
    sqlite3_bind_int(stmt, first, rec.priority);
    sqlite3_bind_int64(stmt, first + 1, rec.position);
    sqlite3_bind_text(stmt, first + 2, rec.expectedSha256.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, first + 3, rec.sha256.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, first + 4, rec.referer.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, first + 5, rec.userAgent.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, first + 6, rec.kind.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, first + 7, rec.quality.c_str(), -1, SQLITE_TRANSIENT);
}

}  // namespace

string statusToText(DownloadStatus status) {
    switch (status) {
        case DownloadStatus::Queued:      return "queued";
        case DownloadStatus::Downloading: return "downloading";
        case DownloadStatus::Paused:      return "paused";
        case DownloadStatus::Completed:   return "completed";
        case DownloadStatus::Failed:      return "failed";
    }
    return "queued";
}

DownloadStatus statusFromText(const string& text) {
    if (text == "downloading") return DownloadStatus::Downloading;
    if (text == "paused")      return DownloadStatus::Paused;
    if (text == "completed")   return DownloadStatus::Completed;
    if (text == "failed")      return DownloadStatus::Failed;
    return DownloadStatus::Queued;
}

Database::~Database() {
    close();
}

bool Database::exec(const string& sql) {
    char* err = nullptr;
    sqlite3* db = static_cast<sqlite3*>(db_);
    if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err) != SQLITE_OK) {
        lastError_ = err ? err : "unknown SQLite error";
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool Database::open(const string& path) {
    close();
    sqlite3* db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
        lastError_ = db ? sqlite3_errmsg(db) : "cannot open database";
        if (db) sqlite3_close(db);
        return false;
    }
    db_ = db;

    const char* schema =
        "CREATE TABLE IF NOT EXISTS downloads ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  url         TEXT    NOT NULL,"
        "  file_name   TEXT    NOT NULL,"
        "  save_path   TEXT    NOT NULL,"
        "  bytes       INTEGER NOT NULL DEFAULT 0,"
        "  total_bytes INTEGER NOT NULL DEFAULT 0,"
        "  status      TEXT    NOT NULL,"
        "  error       TEXT    NOT NULL DEFAULT '',"
        "  created_at  TEXT    NOT NULL,"
        "  updated_at  TEXT    NOT NULL"
        ");";
    // Several threads of this app never share the handle, but a second copy
    // of the app could open the same file: wait for its lock instead of failing.
    sqlite3_busy_timeout(db, 3000);
    if (!exec(schema) || !migrate()) {
        close();
        return false;
    }
    return true;
}

// The columns added after version 1.0, with their default values.
static const char* const kNewColumns[][2] = {
    {"priority", "INTEGER NOT NULL DEFAULT 1"},
    {"position", "INTEGER NOT NULL DEFAULT 0"},
    {"expected_sha256", "TEXT NOT NULL DEFAULT ''"},
    {"sha256", "TEXT NOT NULL DEFAULT ''"},
    {"referer", "TEXT NOT NULL DEFAULT ''"},
    {"user_agent", "TEXT NOT NULL DEFAULT ''"},
    {"kind", "TEXT NOT NULL DEFAULT 'file'"},
    {"quality", "TEXT NOT NULL DEFAULT ''"},
};

bool Database::migrate() {
    sqlite3* db = static_cast<sqlite3*>(db_);
    vector<string> have;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "PRAGMA table_info(downloads);", -1, &stmt, nullptr) != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db);
        return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) have.push_back(textColumn(stmt, 1));
    sqlite3_finalize(stmt);
    for (const auto& col : kNewColumns) {
        bool found = false;
        for (const string& h : have) found = found || h == col[0];
        if (!found && !exec(string("ALTER TABLE downloads ADD COLUMN ") + col[0] + " " + col[1] + ";"))
            return false;
    }
    return true;
}

void Database::close() {
    if (db_) {
        sqlite3_close(static_cast<sqlite3*>(db_));
        db_ = nullptr;
    }
}

bool Database::save(DownloadRecord& rec) {
    if (!db_) {
        lastError_ = "database is not open";
        return false;
    }
    sqlite3* db = static_cast<sqlite3*>(db_);
    const string when = nowText();
    rec.updatedAt = when;

    sqlite3_stmt* stmt = nullptr;

    if (rec.id == 0) {
        // New row.
        rec.createdAt = when;
        const char* sql =
            "INSERT INTO downloads"
            " (url, file_name, save_path, bytes, total_bytes, status, error, created_at, updated_at,"
            "  priority, position, expected_sha256, sha256, referer, user_agent, kind, quality)"
            " VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            lastError_ = sqlite3_errmsg(db);
            return false;
        }
        sqlite3_bind_text(stmt, 1, rec.url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, rec.fileName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, rec.savePath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(rec.bytes));
        sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(rec.totalBytes));
        sqlite3_bind_text(stmt, 6, statusToText(rec.status).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, rec.error.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, rec.createdAt.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, rec.updatedAt.c_str(), -1, SQLITE_TRANSIENT);
        bindExtra(stmt, 10, rec);
    } else {
        // Update the existing row in place; never creates a duplicate.
        const char* sql =
            "UPDATE downloads SET"
            "  url=?, file_name=?, save_path=?, bytes=?, total_bytes=?,"
            "  status=?, error=?, updated_at=?,"
            "  priority=?, position=?, expected_sha256=?, sha256=?, referer=?, user_agent=?,"
            "  kind=?, quality=?"
            " WHERE id=?;";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            lastError_ = sqlite3_errmsg(db);
            return false;
        }
        sqlite3_bind_text(stmt, 1, rec.url.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, rec.fileName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, rec.savePath.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(rec.bytes));
        sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(rec.totalBytes));
        sqlite3_bind_text(stmt, 6, statusToText(rec.status).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, rec.error.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, rec.updatedAt.c_str(), -1, SQLITE_TRANSIENT);
        bindExtra(stmt, 9, rec);
        sqlite3_bind_int64(stmt, 17, rec.id);
    }

    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(db);
        return false;
    }
    if (rec.id == 0) rec.id = sqlite3_last_insert_rowid(db);
    return true;
}

vector<DownloadRecord> Database::loadAll() {
    vector<DownloadRecord> records;
    if (!db_) {
        lastError_ = "database is not open";
        return records;
    }
    sqlite3* db = static_cast<sqlite3*>(db_);

    const char* sql =
        "SELECT id, url, file_name, save_path, bytes, total_bytes,"
        "       status, error, created_at, updated_at,"
        "       priority, position, expected_sha256, sha256, referer, user_agent, kind, quality"
        " FROM downloads ORDER BY id DESC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db);
        return records;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        DownloadRecord r;
        r.id         = sqlite3_column_int64(stmt, 0);
        r.url        = textColumn(stmt, 1);
        r.fileName   = textColumn(stmt, 2);
        r.savePath   = textColumn(stmt, 3);
        r.bytes      = static_cast<uint64_t>(sqlite3_column_int64(stmt, 4));
        r.totalBytes = static_cast<uint64_t>(sqlite3_column_int64(stmt, 5));
        r.status     = statusFromText(textColumn(stmt, 6));
        r.error      = textColumn(stmt, 7);
        r.createdAt  = textColumn(stmt, 8);
        r.updatedAt  = textColumn(stmt, 9);
        r.priority   = sqlite3_column_int(stmt, 10);
        r.position   = sqlite3_column_int64(stmt, 11);
        r.expectedSha256 = textColumn(stmt, 12);
        r.sha256     = textColumn(stmt, 13);
        r.referer    = textColumn(stmt, 14);
        r.userAgent  = textColumn(stmt, 15);
        r.kind       = textColumn(stmt, 16);
        r.quality    = textColumn(stmt, 17);
        if (r.kind.empty()) r.kind = "file";

        // A download cannot still be running after a restart.
        if (r.status == DownloadStatus::Downloading) {
            r.status = DownloadStatus::Paused;
            r.interrupted = true;
        }

        records.push_back(move(r));
    }
    sqlite3_finalize(stmt);
    return records;
}

bool Database::remove(long long id) {
    if (!db_) {
        lastError_ = "database is not open";
        return false;
    }
    sqlite3* db = static_cast<sqlite3*>(db_);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "DELETE FROM downloads WHERE id=?;", -1, &stmt, nullptr)
        != SQLITE_OK) {
        lastError_ = sqlite3_errmsg(db);
        return false;
    }
    sqlite3_bind_int64(stmt, 1, id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        lastError_ = sqlite3_errmsg(db);
        return false;
    }
    return true;
}
