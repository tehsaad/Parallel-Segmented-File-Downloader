// Dash.cpp  -  media: DASH manifest parser

#include "media/Dash.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>

#include "core/Url.h"
#include "media/MiniXml.h"

using namespace std;

bool isDashManifest(const string& body) {
    size_t a = body.find("<MPD");
    if (a == string::npos) a = body.find(":MPD");
    return a != string::npos && a < 2048;
}

double parseIsoDuration(const string& text) {
    // P[nY][nM][nD][T[nH][nM][nS]]  (years/months are approximated)
    if (text.empty() || text[0] != 'P') return -1;
    double total = 0;
    bool inTime = false;
    size_t i = 1;
    bool any = false;
    while (i < text.size()) {
        if (text[i] == 'T') { inTime = true; ++i; continue; }
        size_t j = i;
        while (j < text.size() && (isdigit(static_cast<unsigned char>(text[j])) || text[j] == '.')) ++j;
        if (j == i || j >= text.size()) return -1;
        double v = parseDecimal(text.substr(i, j - i));
        char unit = text[j];
        i = j + 1;
        any = true;
        if (!inTime) {
            if (unit == 'Y') total += v * 365 * 86400;
            else if (unit == 'M') total += v * 30 * 86400;
            else if (unit == 'W') total += v * 7 * 86400;
            else if (unit == 'D') total += v * 86400;
            else return -1;
        } else {
            if (unit == 'H') total += v * 3600;
            else if (unit == 'M') total += v * 60;
            else if (unit == 'S') total += v;
            else return -1;
        }
    }
    return any ? total : -1;
}

string expandDashTemplate(const string& t, const string& repId, uint64_t number, uint64_t time,
                          uint64_t bandwidth) {
    string out;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] != '$') { out += t[i]; continue; }
        size_t close = t.find('$', i + 1);
        if (close == string::npos) { out += t.substr(i); break; }
        string tok = t.substr(i + 1, close - i - 1);
        i = close;
        if (tok.empty()) { out += '$'; continue; }       // "$$"
        string name = tok, fmt;
        size_t pct = tok.find('%');
        if (pct != string::npos) { name = tok.substr(0, pct); fmt = tok.substr(pct); }
        uint64_t value = 0;
        if (name == "RepresentationID") { out += repId; continue; }
        if (name == "Number") value = number;
        else if (name == "Time") value = time;
        else if (name == "Bandwidth") value = bandwidth;
        else { out += "$" + tok + "$"; continue; }
        int width = 0;
        if (fmt.size() >= 3 && fmt[1] == '0') width = atoi(fmt.c_str() + 2);
        string digits = to_string(value);
        if (static_cast<int>(digits.size()) < width) digits = string(static_cast<size_t>(width) - digits.size(), '0') + digits;
        out += digits;
    }
    return out;
}

namespace {

// Segment information can be given on the Period, the AdaptationSet or the
// Representation; the closest one wins, attribute by attribute.
struct TemplateInfo {
    map<string, string> attrs;
    const XmlNode* timeline = nullptr;
    void merge(const XmlNode* n) {
        if (!n) return;
        for (const auto& [k, v] : n->attrs) attrs[k] = v;
        if (const XmlNode* tl = n->child("SegmentTimeline")) timeline = tl;
    }
    string get(const string& k, const string& d = "") const {
        auto it = attrs.find(k);
        return it == attrs.end() ? d : it->second;
    }
};

string baseOf(const string& parent, const XmlNode* node) {
    if (!node) return parent;
    if (const XmlNode* b = node->child("BaseURL"))
        if (!b->text.empty()) return resolveUrl(parent, b->text);
    return parent;
}

bool hasProtection(const XmlNode* n) { return n && n->child("ContentProtection") != nullptr; }

// "100-499" -> start 100, length 400
bool parseRange(const string& r, int64_t& start, int64_t& length) {
    size_t dash = r.find('-');
    if (dash == string::npos) return false;
    start = strtoll(r.c_str(), nullptr, 10);
    int64_t end = strtoll(r.c_str() + dash + 1, nullptr, 10);
    if (start < 0 || end < start) return false;
    length = end - start + 1;
    return true;
}

bool buildPieces(const XmlNode* period, const XmlNode* set, const XmlNode* rep, const string& base,
                 double periodDuration, const string& repId, uint64_t bandwidth, StreamTrack& track,
                 string& error) {
    // SegmentTemplate (Period < AdaptationSet < Representation)
    TemplateInfo tpl;
    bool haveTemplate = false;
    for (const XmlNode* n : {period, set, rep}) {
        if (const XmlNode* t = n ? n->child("SegmentTemplate") : nullptr) {
            tpl.merge(t);
            haveTemplate = true;
        }
    }
    if (haveTemplate) {
        const string media = tpl.get("media");
        if (media.empty()) { error = "SegmentTemplate has no media address"; return false; }
        const uint64_t timescale = max<uint64_t>(1, strtoull(tpl.get("timescale", "1").c_str(), nullptr, 10));
        const uint64_t startNumber = strtoull(tpl.get("startNumber", "1").c_str(), nullptr, 10);
        const string init = tpl.get("initialization");
        if (!init.empty()) {
            Piece p;
            p.url = resolveUrl(base, expandDashTemplate(init, repId, 0, 0, bandwidth));
            p.isInit = true;
            track.pieces.push_back(p);
        }
        if (tpl.timeline) {
            uint64_t number = startNumber;
            uint64_t time = 0;
            bool first = true;
            const double periodEnd = periodDuration > 0 ? periodDuration * static_cast<double>(timescale) : -1;
            for (const XmlNode* s : tpl.timeline->all("S")) {
                if (s->has("t")) time = strtoull(s->attr("t").c_str(), nullptr, 10);
                else if (first) time = strtoull(tpl.get("presentationTimeOffset", "0").c_str(), nullptr, 10);
                first = false;
                const uint64_t d = strtoull(s->attr("d").c_str(), nullptr, 10);
                if (d == 0) { error = "SegmentTimeline entry without a duration"; return false; }
                long long r = strtoll(s->attr("r", "0").c_str(), nullptr, 10);
                if (r < 0) {
                    // Repeat until the end of the period.
                    if (periodEnd < 0) { error = "open-ended SegmentTimeline without a period length"; return false; }
                    r = static_cast<long long>(ceil((periodEnd - static_cast<double>(time)) / static_cast<double>(d))) - 1;
                    if (r < 0) r = 0;
                }
                for (long long k = 0; k <= r; ++k) {
                    Piece p;
                    p.url = resolveUrl(base, expandDashTemplate(media, repId, number, time, bandwidth));
                    p.duration = static_cast<double>(d) / static_cast<double>(timescale);
                    track.pieces.push_back(p);
                    ++number;
                    time += d;
                    if (track.pieces.size() > 200000) { error = "the manifest is too long"; return false; }
                }
            }
        } else {
            const uint64_t d = strtoull(tpl.get("duration", "0").c_str(), nullptr, 10);
            if (d == 0) { error = "SegmentTemplate has neither a duration nor a timeline"; return false; }
            if (periodDuration <= 0) { error = "the manifest does not say how long the video is"; return false; }
            const double pieceSeconds = static_cast<double>(d) / static_cast<double>(timescale);
            const uint64_t count = static_cast<uint64_t>(ceil(periodDuration / pieceSeconds - 1e-9));
            if (count > 200000) { error = "the manifest is too long"; return false; }
            for (uint64_t k = 0; k < count; ++k) {
                Piece p;
                p.url = resolveUrl(base, expandDashTemplate(media, repId, startNumber + k, k * d, bandwidth));
                p.duration = min(pieceSeconds, periodDuration - static_cast<double>(k) * pieceSeconds);
                track.pieces.push_back(p);
            }
        }
        return true;
    }

    // SegmentList
    const XmlNode* list = rep ? rep->child("SegmentList") : nullptr;
    if (!list && set) list = set->child("SegmentList");
    if (list) {
        const uint64_t timescale = max<uint64_t>(1, strtoull(list->attr("timescale", "1").c_str(), nullptr, 10));
        const double pieceSeconds = static_cast<double>(strtoull(list->attr("duration", "0").c_str(), nullptr, 10)) /
                                    static_cast<double>(timescale);
        if (const XmlNode* init = list->child("Initialization")) {
            Piece p;
            p.url = resolveUrl(base, init->attr("sourceURL"));
            p.isInit = true;
            if (init->has("range") && !parseRange(init->attr("range"), p.rangeStart, p.rangeLength)) {
                error = "bad Initialization range";
                return false;
            }
            track.pieces.push_back(p);
        }
        for (const XmlNode* u : list->all("SegmentURL")) {
            Piece p;
            p.url = resolveUrl(base, u->attr("media"));
            p.duration = pieceSeconds;
            if (u->has("mediaRange") && !parseRange(u->attr("mediaRange"), p.rangeStart, p.rangeLength)) {
                error = "bad mediaRange";
                return false;
            }
            track.pieces.push_back(p);
        }
        if (track.pieces.empty()) { error = "SegmentList is empty"; return false; }
        return true;
    }

    // One whole file (SegmentBase or a plain BaseURL).
    Piece p;
    p.url = base;
    p.duration = periodDuration > 0 ? periodDuration : 0;
    track.pieces.push_back(p);
    return true;
}

string extensionFor(const string& mime, bool audio) {
    if (mime.find("webm") != string::npos) return audio ? "weba" : "webm";
    if (audio) return "m4a";
    return "mp4";
}

}  // namespace

bool parseDashManifest(const string& body, const string& baseUrl, DashManifest& out, string& error) {
    out = DashManifest{};
    string xmlError;
    auto root = parseXml(body, &xmlError);
    if (!root || root->name != "MPD") {
        error = root ? "not a DASH manifest" : "the manifest is not valid XML (" + xmlError + ")";
        return false;
    }
    if (root->attr("type") == "dynamic") { error = kLiveMessage; return false; }
    const double total = parseIsoDuration(root->attr("mediaPresentationDuration"));
    const string mpdBase = baseOf(baseUrl, root.get());

    vector<const XmlNode*> periods = root->all("Period");
    if (periods.empty()) { error = "the manifest has no Period"; return false; }

    // Period lengths: duration attribute, or the next start minus this start.
    vector<double> starts, lengths;
    double cursor = 0;
    for (const XmlNode* p : periods) {
        double st = p->has("start") ? parseIsoDuration(p->attr("start")) : cursor;
        if (st < 0) st = cursor;
        starts.push_back(st);
        double d = parseIsoDuration(p->attr("duration"));
        lengths.push_back(d);
        cursor = st + max(0.0, d);
    }
    for (size_t i = 0; i < periods.size(); ++i) {
        if (lengths[i] >= 0) continue;
        if (i + 1 < periods.size()) lengths[i] = starts[i + 1] - starts[i];
        else if (total > 0) lengths[i] = total - starts[i];
    }

    bool sawProtected = false;
    // Representations of the FIRST period define the qualities; the same
    // representation (same id, else the closest bandwidth of the same kind) is
    // taken from every following period and appended.
    for (size_t pi = 0; pi < periods.size(); ++pi) {
        const XmlNode* period = periods[pi];
        const string periodBase = baseOf(mpdBase, period);
        vector<DashRepresentation> found;
        for (const XmlNode* set : period->all("AdaptationSet")) {
            const string setMime = set->attr("mimeType");
            const string setType = set->attr("contentType");
            if (setType == "text" || setMime.rfind("text/", 0) == 0 || setMime.find("ttml") != string::npos ||
                setMime.find("vtt") != string::npos || setType == "image" || setMime.rfind("image/", 0) == 0)
                continue;  // subtitles and thumbnails
            const string setBase = baseOf(periodBase, set);
            for (const XmlNode* rep : set->all("Representation")) {
                if (hasProtection(set) || hasProtection(rep)) { sawProtected = true; continue; }
                DashRepresentation r;
                r.id = rep->attr("id");
                r.mime = rep->attr("mimeType", setMime);
                r.codecs = rep->attr("codecs", set->attr("codecs"));
                r.bandwidth = strtoull(rep->attr("bandwidth").c_str(), nullptr, 10);
                r.width = atoi(rep->attr("width", set->attr("width", "0")).c_str());
                r.height = atoi(rep->attr("height", set->attr("height", "0")).c_str());
                const string type = setType.empty() ? r.mime.substr(0, r.mime.find('/')) : setType;
                r.isVideo = type == "video" || r.width > 0;
                r.isAudio = type == "audio" && !r.isVideo;
                const string repBase = baseOf(setBase, rep);
                r.track.extension = extensionFor(r.mime, r.isAudio);
                r.track.role = r.isVideo ? StreamTrack::Video : r.isAudio ? StreamTrack::Audio : StreamTrack::Muxed;
                r.track.bandwidth = r.bandwidth;
                if (!buildPieces(period, set, rep, repBase, lengths[pi], r.id, r.bandwidth, r.track, error))
                    return false;
                found.push_back(move(r));
            }
        }
        if (pi == 0) {
            out.representations = move(found);
            continue;
        }
        for (DashRepresentation& want : out.representations) {
            const DashRepresentation* match = nullptr;
            for (const DashRepresentation& f : found)
                if (f.id == want.id && f.isVideo == want.isVideo && f.isAudio == want.isAudio) match = &f;
            if (!match) {
                uint64_t bestDiff = UINT64_MAX;
                for (const DashRepresentation& f : found) {
                    if (f.isVideo != want.isVideo || f.isAudio != want.isAudio) continue;
                    uint64_t diff = f.bandwidth > want.bandwidth ? f.bandwidth - want.bandwidth : want.bandwidth - f.bandwidth;
                    if (diff < bestDiff) { bestDiff = diff; match = &f; }
                }
            }
            if (!match) continue;  // e.g. an advert period without audio
            for (const Piece& p : match->track.pieces) want.track.pieces.push_back(p);
        }
    }
    if (out.representations.empty()) {
        error = sawProtected ? kDrmMessage : "the manifest has no audio or video";
        return false;
    }
    double d = total > 0 ? total : 0;
    if (d <= 0) for (double l : lengths) d += max(0.0, l);
    out.duration = d;
    return true;
}
