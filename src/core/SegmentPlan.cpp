// SegmentPlan.cpp  -  core: segment planning and the resume journal

#include "core/SegmentPlan.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace std;
namespace fs = std::filesystem;

int segmentCountFor(uint64_t total, int maxConnections, uint64_t minBytes) {
    if (total == 0) return 1;
    uint64_t count = static_cast<uint64_t>(clamp(maxConnections, 1, kMaxConnections));
    if (minBytes > 0) count = min<uint64_t>(count, max<uint64_t>(1, total / minBytes));
    count = min<uint64_t>(count, total);
    return static_cast<int>(max<uint64_t>(count, 1));
}

vector<Segment> planSegments(uint64_t total, int count) {
    vector<Segment> out;
    if (total == 0 || count <= 0) return out;
    const uint64_t n = min<uint64_t>(static_cast<uint64_t>(count), total);
    const uint64_t size = total / n;
    for (uint64_t i = 0; i < n; ++i) {
        Segment s;
        s.start = i * size;
        s.end = (i == n - 1) ? total : (i + 1) * size;
        out.push_back(s);
    }
    return out;
}

bool segmentsCoverExactly(const vector<Segment>& segments, uint64_t total) {
    if (segments.empty() || total == 0) return false;
    uint64_t expect = 0;
    for (const Segment& s : segments) {
        if (s.start != expect || s.end <= s.start || s.done > s.length()) return false;
        expect = s.end;
    }
    return expect == total;
}

uint64_t segmentsDone(const vector<Segment>& segments) {
    uint64_t sum = 0;
    for (const Segment& s : segments) sum += min(s.done, s.length());
    return sum;
}

int chooseSplit(const vector<Segment>& segments, const vector<uint64_t>& busyUpTo,
                uint64_t minBytes, uint64_t& at) {
    int best = -1;
    uint64_t bestLeft = 0;
    for (size_t i = 0; i < segments.size(); ++i) {
        const Segment& s = segments[i];
        uint64_t from = s.start + s.done;
        if (i < busyUpTo.size()) from = max(from, busyUpTo[i]);
        if (from >= s.end) continue;
        const uint64_t left = s.end - from;
        if (left > bestLeft) {
            bestLeft = left;
            best = static_cast<int>(i);
        }
    }
    const uint64_t need = max<uint64_t>(minBytes, 1) * 2;
    if (best < 0 || bestLeft < need) return -1;
    const Segment& s = segments[static_cast<size_t>(best)];
    uint64_t from = s.start + s.done;
    if (static_cast<size_t>(best) < busyUpTo.size()) from = max(from, busyUpTo[static_cast<size_t>(best)]);
    at = from + bestLeft / 2;
    return best;
}

string formatJournal(const Journal& j) {
    ostringstream out;
    out << "PSFD-JOURNAL 2\n";
    out << "total " << j.total << "\n";
    // The validator is written on its own line; newlines in it are not allowed.
    string v = j.validator;
    v.erase(remove(v.begin(), v.end(), '\n'), v.end());
    v.erase(remove(v.begin(), v.end(), '\r'), v.end());
    out << "validator " << v << "\n";
    out << "segments " << j.segments.size() << "\n";
    for (const Segment& s : j.segments) out << s.start << ' ' << s.end << ' ' << s.done << "\n";
    return out.str();
}

bool parseJournal(const string& text, Journal& j) {
    istringstream in(text);
    string line, word;
    if (!getline(in, line) || line != "PSFD-JOURNAL 2") return false;
    Journal r;
    if (!(in >> word >> r.total) || word != "total") return false;
    getline(in, line);  // rest of the total line
    if (!getline(in, line) || line.rfind("validator", 0) != 0) return false;
    r.validator = line.size() > 10 ? line.substr(10) : "";
    size_t count = 0;
    if (!(in >> word >> count) || word != "segments" || count == 0 || count > 4096) return false;
    for (size_t i = 0; i < count; ++i) {
        Segment s;
        if (!(in >> s.start >> s.end >> s.done)) return false;
        r.segments.push_back(s);
    }
    if (!segmentsCoverExactly(r.segments, r.total)) return false;
    j = r;
    return true;
}

bool readJournalFile(const string& path, Journal& j, int* oldParts) {
    if (oldParts) *oldParts = 0;
    ifstream in(path, ios::binary);
    if (!in) return false;
    string text((istreambuf_iterator<char>(in)), {});
    if (parseJournal(text, j)) return true;
    // Version 1 (before dynamic segments): just "total parts".
    istringstream old(text);
    uint64_t total = 0;
    int parts = 0;
    if (old >> total >> parts && total > 0 && parts > 0 && parts <= kMaxConnections) {
        j = Journal{};
        j.total = total;
        if (oldParts) *oldParts = parts;
    }
    return false;
}

bool writeJournalFile(const string& path, const Journal& j) {
    const string tmp = path + ".tmp";
    {
        ofstream out(tmp, ios::binary | ios::trunc);
        if (!out) return false;
        out << formatJournal(j);
        out.flush();
        if (!out) return false;
    }
    error_code ec;
    fs::rename(tmp, path, ec);  // replaces the old journal in one step
    if (ec) {
        remove(tmp.c_str());
        return false;
    }
    return true;
}
