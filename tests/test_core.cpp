// test_core.cpp  -  tests the GUI's non-Qt core: DownloadTask, DownloadQueue,
// and the file-name logic (FileNamer). No Qt, no libcurl, no database needed.

#include <iostream>
#include <string>

#include "core/DownloadQueue.h"
#include "core/DownloadTask.h"
#include "files/FileManager.h"

using namespace std;

static int failures = 0;
static void check(bool ok, const string& what) {
    cout << (ok ? "[PASS] " : "[FAIL] ") << what << '\n';
    if (!ok) ++failures;
}

int main() {
    // --- FileNamer (makeFileName) ------------------------------------------
    check(makeFileName("https://site.com/files/report.pdf", 1) == "report.pdf",
          "FileNamer: name from path");
    check(makeFileName("https://site.com/a/b.zip?token=1#top", 1) == "b.zip",
          "FileNamer: query and fragment removed");
    check(makeFileName("https://site.com/", 7) == "download_7.html",
          "FileNamer: no name uses the number");
    check(makeFileName("https://x.com/a:b*c.txt", 1) == "a_b_c.txt",
          "FileNamer: illegal characters replaced");

    // --- DownloadTask ------------------------------------------------------
    {
        DownloadTask t;
        t.totalBytes = 0;
        check(t.percent() == -1, "DownloadTask: unknown size -> percent -1");
        t.totalBytes = 200;
        t.bytes = 50;
        check(t.percent() == 25, "DownloadTask: 50/200 -> 25%");
        t.bytes = 200;
        check(t.percent() == 100, "DownloadTask: full -> 100%");
        t.bytes = 999;
        check(t.percent() == 100, "DownloadTask: over-full is clamped to 100%");

        t.status = DownloadStatus::Paused;
        check(t.isUnfinished(), "DownloadTask: paused is unfinished");
        t.status = DownloadStatus::Completed;
        check(!t.isUnfinished(), "DownloadTask: completed is finished");

        DownloadRecord r;
        r.id = 5;
        r.url = "https://a/b.bin";
        r.fileName = "b.bin";
        r.bytes = 10;
        r.status = DownloadStatus::Failed;
        DownloadTask back = DownloadTask::fromRecord(r);
        check(back.id == 5 && back.url == "https://a/b.bin" &&
              back.status == DownloadStatus::Failed,
              "DownloadTask: fromRecord copies fields");
        DownloadRecord round = back.toRecord();
        check(round.id == 5 && round.fileName == "b.bin",
              "DownloadTask: toRecord round-trips");
    }

    // --- DownloadQueue -----------------------------------------------------
    {
        DownloadQueue q;
        check(q.empty(), "DownloadQueue: starts empty");

        DownloadTask a; a.id = 1; a.status = DownloadStatus::Completed;
        DownloadTask b; b.id = 2; b.status = DownloadStatus::Queued;
        DownloadTask c; c.id = 3; c.status = DownloadStatus::Queued;
        q.add(a); q.add(b); q.add(c);

        check(q.size() == 3, "DownloadQueue: holds three tasks");
        check(q.indexOfId(3) == 2, "DownloadQueue: indexOfId finds a task");
        check(q.indexOfId(99) == -1, "DownloadQueue: indexOfId missing is -1");
        check(q.nextQueuedIndex() == 1, "DownloadQueue: next queued skips completed");

        q.at(1).status = DownloadStatus::Completed;
        check(q.nextQueuedIndex() == 2, "DownloadQueue: next queued advances");

        q.removeAt(0);
        check(q.size() == 2 && q.indexOfId(1) == -1, "DownloadQueue: removeAt drops a task");
    }

    cout << '\n' << (failures == 0 ? "All core checks passed\n" : "Some core checks failed\n");
    return failures == 0 ? 0 : 1;
}
