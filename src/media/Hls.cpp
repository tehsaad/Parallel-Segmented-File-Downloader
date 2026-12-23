// Hls.cpp  -  media: HLS playlist parser

#include "media/Hls.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <map>
#include <sstream>

#include "core/Aes128.h"
#include "core/Url.h"

using namespace std;

const char* const kDrmMessage =
    "This video is protected by DRM, so it can't be downloaded.";
const char* const kLiveMessage =
    "This is a live stream. Only videos with a fixed length can be downloaded.";

double parseDecimal(const string& text) {
    size_t a = text.find_first_not_of(" \t");
    if (a == string::npos) return 0.0;
    double v = 0.0;
    const char* first = text.data() + a;
    auto res = from_chars(first, text.data() + text.size(), v);
    return res.ec == errc() ? v : 0.0;
}

double StreamTrack::duration() const {
    double d = 0;
    for (const Piece& p : pieces) d += p.duration;
    return d;
}

string qualityLabel(int width, int height, uint64_t bandwidth, bool audioOnly) {
    ostringstream s;
    if (audioOnly) {
        s << (bandwidth / 1000) << " kbps audio";
        return s.str();
    }
    if (height > 0) s << height << "p";
    else if (width > 0) s << width << "w";
    else s << "Video";
    if (bandwidth > 0) {
        s.setf(ios::fixed);
        s.precision(1);
        s << " · " << static_cast<double>(bandwidth) / 1e6 << " Mbps";
    }
    return s.str();
}

namespace {

// Splits `A=1,B="x,y",C=z` into a map. Keys are upper case as in the spec.
map<string, string> attributes(const string& list) {
    map<string, string> out;
    size_t i = 0;
    while (i < list.size()) {
        while (i < list.size() && (list[i] == ' ' || list[i] == ',')) ++i;
        size_t eq = list.find('=', i);
        if (eq == string::npos) break;
        string key = list.substr(i, eq - i);
        while (!key.empty() && key.back() == ' ') key.pop_back();
        i = eq + 1;
        string value;
        if (i < list.size() && list[i] == '"') {
            size_t close = list.find('"', i + 1);
            if (close == string::npos) close = list.size();
            value = list.substr(i + 1, close - i - 1);
            i = close + 1;
        } else {
            size_t comma = list.find(',', i);
            if (comma == string::npos) comma = list.size();
            value = list.substr(i, comma - i);
            i = comma;
        }
        out[key] = value;
    }
    return out;
}

vector<string> lines(const string& body) {
    vector<string> out;
    istringstream in(body);
    string line;
    while (getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t a = line.find_first_not_of(" \t");
        if (a == string::npos) continue;
        out.push_back(line.substr(a));
    }
    return out;
}

bool startsWith(const string& s, const char* p) { return s.rfind(p, 0) == 0; }

// "n@o" or "n" (BYTERANGE)
bool byteRange(const string& v, int64_t& length, int64_t& offset) {
    size_t at = v.find('@');
    char* end = nullptr;
    length = strtoll(v.c_str(), &end, 10);
    if (length <= 0) return false;
    offset = at == string::npos ? -1 : strtoll(v.c_str() + at + 1, nullptr, 10);
    return true;
}

bool isDrmKey(const map<string, string>& a) {
    auto m = a.find("METHOD");
    const string method = m == a.end() ? "NONE" : m->second;
    if (method == "NONE") return false;
    auto f = a.find("KEYFORMAT");
    const bool identity = f == a.end() || f->second == "identity";
    return method != "AES-128" || !identity;
}

}  // namespace

bool isHlsPlaylist(const string& body) {
    size_t a = body.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
    return a != string::npos && body.compare(a, 7, "#EXTM3U") == 0;
}

bool isHlsMaster(const string& body) {
    return isHlsPlaylist(body) && body.find("#EXT-X-STREAM-INF") != string::npos;
}

bool parseHlsMaster(const string& body, const string& base, HlsMaster& out, string& error) {
    out = HlsMaster{};
    if (!isHlsPlaylist(body)) { error = "not an HLS playlist"; return false; }
    const vector<string> ls = lines(body);
    for (size_t i = 0; i < ls.size(); ++i) {
        const string& l = ls[i];
        if (startsWith(l, "#EXT-X-SESSION-KEY:")) {
            if (isDrmKey(attributes(l.substr(19)))) out.drm = true;
        } else if (startsWith(l, "#EXT-X-MEDIA:")) {
            auto a = attributes(l.substr(13));
            if (a["TYPE"] != "AUDIO") continue;
            HlsAudio au;
            au.groupId = a["GROUP-ID"];
            au.name = a["NAME"];
            au.language = a["LANGUAGE"];
            au.isDefault = a["DEFAULT"] == "YES";
            if (!a["URI"].empty()) au.url = resolveUrl(base, a["URI"]);
            out.audio.push_back(au);
        } else if (startsWith(l, "#EXT-X-STREAM-INF:")) {
            auto a = attributes(l.substr(18));
            // The URI is the next line that is not a tag.
            size_t j = i + 1;
            while (j < ls.size() && ls[j][0] == '#') ++j;
            if (j >= ls.size()) break;
            HlsVariant v;
            v.url = resolveUrl(base, ls[j]);
            v.bandwidth = strtoull(a["BANDWIDTH"].c_str(), nullptr, 10);
            v.codecs = a["CODECS"];
            v.audioGroup = a["AUDIO"];
            const string res = a["RESOLUTION"];
            size_t x = res.find('x');
            if (x != string::npos) {
                v.width = atoi(res.substr(0, x).c_str());
                v.height = atoi(res.substr(x + 1).c_str());
            }
            out.variants.push_back(v);
            i = j;
        }
    }
    if (out.variants.empty()) { error = "the playlist lists no qualities"; return false; }
    stable_sort(out.variants.begin(), out.variants.end(), [](const HlsVariant& a, const HlsVariant& b) {
        if (a.height != b.height) return a.height > b.height;
        return a.bandwidth > b.bandwidth;
    });
    return true;
}

bool parseHlsMedia(const string& body, const string& base, HlsMedia& out, string& error) {
    out = HlsMedia{};
    if (!isHlsPlaylist(body)) { error = "not an HLS playlist"; return false; }
    if (isHlsMaster(body)) { error = "this is a master playlist"; return false; }
    const vector<string> ls = lines(body);
    StreamTrack& track = out.track;
    uint64_t sequence = 0;
    double pendingDuration = 0;
    bool havePendingInf = false;
    int64_t rangeLen = -1, rangeOff = -1;
    map<string, int64_t> nextOffset;     // for BYTERANGE without "@offset"
    int currentKey = -1;
    string currentMapKey;
    bool endList = false;
    bool sawFmp4 = false;

    for (const string& l : ls) {
        if (startsWith(l, "#EXT-X-MEDIA-SEQUENCE:")) {
            sequence = strtoull(l.c_str() + 22, nullptr, 10);
        } else if (startsWith(l, "#EXTINF:")) {
            pendingDuration = parseDecimal(l.substr(8));
            havePendingInf = true;
        } else if (startsWith(l, "#EXT-X-BYTERANGE:")) {
            if (!byteRange(l.substr(17), rangeLen, rangeOff)) { error = "bad EXT-X-BYTERANGE"; return false; }
        } else if (startsWith(l, "#EXT-X-ENDLIST")) {
            endList = true;
        } else if (startsWith(l, "#EXT-X-KEY:")) {
            auto a = attributes(l.substr(11));
            if (isDrmKey(a)) { out.drm = true; continue; }
            if (a["METHOD"] == "NONE" || a["METHOD"].empty()) { currentKey = -1; continue; }
            PieceKey k;
            if (a["URI"].empty()) { error = "an AES-128 key has no URI"; return false; }
            k.uri = resolveUrl(base, a["URI"]);
            if (!a["IV"].empty()) {
                if (!parseHex16(a["IV"], k.iv)) { error = "bad IV in EXT-X-KEY"; return false; }
                k.hasIv = true;
            }
            track.keys.push_back(k);
            currentKey = static_cast<int>(track.keys.size()) - 1;
        } else if (startsWith(l, "#EXT-X-MAP:")) {
            auto a = attributes(l.substr(11));
            if (a["URI"].empty()) { error = "EXT-X-MAP has no URI"; return false; }
            Piece init;
            init.url = resolveUrl(base, a["URI"]);
            init.isInit = true;
            if (!a["BYTERANGE"].empty()) {
                int64_t len = -1, off = -1;
                if (!byteRange(a["BYTERANGE"], len, off)) { error = "bad EXT-X-MAP BYTERANGE"; return false; }
                init.rangeLength = len;
                init.rangeStart = off < 0 ? 0 : off;
            }
            init.keyIndex = currentKey;
            const string key = init.url + "#" + to_string(init.rangeStart);
            if (key != currentMapKey) {           // only when the header changes
                track.pieces.push_back(init);
                currentMapKey = key;
            }
            sawFmp4 = true;
        } else if (l[0] == '#') {
            continue;  // other tags do not change what we fetch
        } else {
            Piece p;
            p.url = resolveUrl(base, l);
            p.duration = havePendingInf ? pendingDuration : 0.0;
            p.keyIndex = currentKey;
            p.sequence = sequence++;
            if (rangeLen > 0) {
                int64_t off = rangeOff >= 0 ? rangeOff : nextOffset[p.url];
                p.rangeStart = off;
                p.rangeLength = rangeLen;
                nextOffset[p.url] = off + rangeLen;
            }
            track.pieces.push_back(p);
            out.duration += p.duration;
            havePendingInf = false;
            rangeLen = rangeOff = -1;
        }
    }
    out.live = !endList;
    if (out.drm) { error = kDrmMessage; return false; }
    if (out.live) { error = kLiveMessage; return false; }
    bool anyMedia = any_of(track.pieces.begin(), track.pieces.end(), [](const Piece& p) { return !p.isInit; });
    if (!anyMedia) { error = "the playlist lists no pieces"; return false; }
    if (track.pieces.size() > 200000) { error = "the playlist is too long"; return false; }
    if (sawFmp4) {
        track.extension = "mp4";
    } else {
        // Audio-only playlists of .aac / .mp3 pieces join into one audio file.
        string first;
        for (const Piece& p : track.pieces) if (!p.isInit) { first = p.url; break; }
        string path = first.substr(0, first.find_first_of("?#"));
        string ext = path.size() > 4 ? path.substr(path.rfind('.') + 1) : "";
        for (char& c : ext) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        track.extension = (ext == "aac" || ext == "mp3" || ext == "ac3") ? ext : "ts";
    }
    return true;
}
