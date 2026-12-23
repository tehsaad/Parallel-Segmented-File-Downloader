// SegmentPlan.h  -  core: how a file is split into byte ranges, and the
// journal that remembers each range's progress so a download can resume.
// No Qt, no libcurl, so it can be unit tested.
//
// A segment owns the bytes [start, end) of the file. `done` bytes of it, counted
// from `start`, are already on disk. While downloading, a segment that still has
// a lot left can be split in two so an idle connection can help ("dynamic
// segmentation"): the old segment's end moves down and a new one takes the rest.

#ifndef SEGMENT_PLAN_H
#define SEGMENT_PLAN_H

#include <cstdint>
#include <string>
#include <vector>

constexpr int kMaxConnections = 16;              // most connections per download
constexpr uint64_t kMinSegmentBytes = 1 << 20;   // never split below 1 MiB

struct Segment {
    uint64_t start = 0;
    uint64_t end = 0;   // exclusive
    uint64_t done = 0;  // bytes already written, from start
    uint64_t length() const { return end > start ? end - start : 0; }
    uint64_t remaining() const { return length() > done ? length() - done : 0; }
    bool finished() const { return done >= length(); }
};

// How many segments to start with: at most `maxConnections` (1..16), and none
// smaller than `minBytes`. Always at least 1.
int segmentCountFor(uint64_t total, int maxConnections, uint64_t minBytes = kMinSegmentBytes);

// Splits [0,total) into `count` nearly equal segments.
std::vector<Segment> planSegments(uint64_t total, int count);

// True if the segments are sorted, do not overlap, cover [0,total) exactly and
// no `done` is past its segment's length.
bool segmentsCoverExactly(const std::vector<Segment>& segments, uint64_t total);

uint64_t segmentsDone(const std::vector<Segment>& segments);

// Dynamic segmentation: the segment with the most bytes left (measured from
// `busyUpTo[i]`, the furthest byte a connection may already be writing) is cut
// in half if both halves would be at least `minBytes`. Returns the index of the
// segment to cut and the new boundary in `at`, or -1 if nothing is worth it.
int chooseSplit(const std::vector<Segment>& segments, const std::vector<uint64_t>& busyUpTo,
                uint64_t minBytes, uint64_t& at);

// What is saved next to a partial download (<file>.meta).
struct Journal {
    uint64_t total = 0;
    std::string validator;   // ETag or Last-Modified when the download began
    std::vector<Segment> segments;
};

std::string formatJournal(const Journal& j);
// False if the text is not a valid journal (then the download starts over).
bool parseJournal(const std::string& text, Journal& j);

// Reads <path> (a .meta file). Also understands the old format "total parts",
// returning version 1 in `oldParts` (> 0) so the caller can convert it.
bool readJournalFile(const std::string& path, Journal& j, int* oldParts = nullptr);
// Writes atomically: a temporary file, then a rename over the old journal.
bool writeJournalFile(const std::string& path, const Journal& j);

#endif
