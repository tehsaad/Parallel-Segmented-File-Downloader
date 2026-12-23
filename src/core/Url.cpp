// Url.cpp  -  core: URL resolution

#include "core/Url.h"

#include <cctype>
#include <vector>

using namespace std;

string urlScheme(const string& url) {
    size_t colon = url.find(':');
    if (colon == string::npos || colon == 0) return "";
    for (size_t i = 0; i < colon; ++i) {
        char c = url[i];
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.')) return "";
    }
    if (!isalpha(static_cast<unsigned char>(url[0]))) return "";
    string s = url.substr(0, colon);
    for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

string urlHost(const string& url) {
    size_t p = url.find("://");
    if (p == string::npos) return "";
    p += 3;
    size_t end = url.find_first_of("/?#", p);
    string auth = url.substr(p, end == string::npos ? string::npos : end - p);
    size_t at = auth.rfind('@');
    if (at != string::npos) auth = auth.substr(at + 1);
    if (!auth.empty() && auth[0] == '[') {               // IPv6 literal
        size_t close = auth.find(']');
        auth = close == string::npos ? auth : auth.substr(0, close + 1);
    } else {
        size_t colon = auth.find(':');
        if (colon != string::npos) auth = auth.substr(0, colon);
    }
    for (char& c : auth) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return auth;
}

bool isHttpUrl(const string& url) {
    const string s = urlScheme(url);
    if (s != "http" && s != "https") return false;
    if (url.size() < s.size() + 3 || url.compare(s.size(), 3, "://") != 0) return false;
    return !urlHost(url).empty();
}

// Removes "." and ".." segments from a path.
static string removeDots(const string& path) {
    vector<string> out;
    size_t i = 0;
    const bool absolute = !path.empty() && path[0] == '/';
    string seg;
    vector<string> parts;
    for (i = absolute ? 1 : 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            parts.push_back(seg);
            seg.clear();
        } else {
            seg += path[i];
        }
    }
    for (size_t k = 0; k < parts.size(); ++k) {
        const string& p = parts[k];
        const bool last = k + 1 == parts.size();
        if (p == ".") {
            if (last) out.push_back("");
        } else if (p == "..") {
            if (!out.empty()) out.pop_back();
            if (last) out.push_back("");
        } else {
            out.push_back(p);
        }
    }
    string r = absolute ? "/" : "";
    for (size_t k = 0; k < out.size(); ++k) {
        if (k) r += '/';
        r += out[k];
    }
    return r;
}

string resolveUrl(const string& base, const string& ref) {
    if (ref.empty()) return base;
    if (!urlScheme(ref).empty()) return ref;                      // already absolute
    const string scheme = urlScheme(base);
    if (scheme.empty()) return ref;
    if (ref.rfind("//", 0) == 0) return scheme + ":" + ref;       // same scheme, new host

    // Split base into origin ("https://host:port") and path/query.
    size_t start = base.find("://");
    start = (start == string::npos) ? 0 : start + 3;
    size_t pathStart = base.find_first_of("/?#", start);
    const string origin = base.substr(0, pathStart == string::npos ? base.size() : pathStart);
    string rest = pathStart == string::npos ? "" : base.substr(pathStart);
    size_t frag = rest.find('#');
    if (frag != string::npos) rest = rest.substr(0, frag);
    size_t q = rest.find('?');
    string basePath = q == string::npos ? rest : rest.substr(0, q);
    if (basePath.empty()) basePath = "/";

    if (ref[0] == '#') return origin + rest + ref;
    if (ref[0] == '?') return origin + basePath + ref;

    string refPath = ref, refTail;
    size_t cut = ref.find_first_of("?#");
    if (cut != string::npos) {
        refPath = ref.substr(0, cut);
        refTail = ref.substr(cut);
    }
    string merged;
    if (!refPath.empty() && refPath[0] == '/') {
        merged = refPath;
    } else {
        size_t slash = basePath.rfind('/');
        merged = basePath.substr(0, slash + 1) + refPath;
    }
    return origin + removeDots(merged) + refTail;
}

static string trim(const string& text) {
    const string blanks = " \t\r\n";
    size_t start = text.find_first_not_of(blanks);
    if (start == string::npos) return "";
    size_t end = text.find_last_not_of(blanks);
    return text.substr(start, end - start + 1);
}

string percentDecode(const string& text) {
    string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && isxdigit(static_cast<unsigned char>(text[i + 1])) &&
            isxdigit(static_cast<unsigned char>(text[i + 2]))) {
            out += static_cast<char>(stoi(text.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += text[i];
        }
    }
    // Only accept the result if it is valid UTF-8 (otherwise keep the original).
    size_t i = 0;
    while (i < out.size()) {
        const unsigned char c = static_cast<unsigned char>(out[i]);
        size_t extra;
        if (c < 0x80) extra = 0;
        else if ((c >> 5) == 6) extra = 1;
        else if ((c >> 4) == 14) extra = 2;
        else if ((c >> 3) == 30) extra = 3;
        else return text;                       // not a valid first byte
        if (i + extra >= out.size() && extra > 0) return text;  // cut short
        for (size_t k = 1; k <= extra; ++k)
            if ((static_cast<unsigned char>(out[i + k]) >> 6) != 2) return text;
        i += extra + 1;
    }
    return out;
}

string contentDispositionName(const string& header) {
    auto lower = [](string t) {
        for (char& c : t) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        return t;
    };
    const string low = lower(header);
    string name;
    // RFC 5987: filename*=charset'lang'percent-encoded  (preferred)
    size_t star = low.find("filename*");
    if (star != string::npos) {
        size_t eq = header.find('=', star);
        if (eq != string::npos) {
            size_t end = header.find(';', eq);
            string v = trim(header.substr(eq + 1, end == string::npos ? string::npos : end - eq - 1));
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            size_t q1 = v.find('\'');
            size_t q2 = q1 == string::npos ? string::npos : v.find('\'', q1 + 1);
            if (q2 != string::npos) {
                string charset = lower(v.substr(0, q1));
                string encoded = v.substr(q2 + 1);
                if (charset == "utf-8" || charset == "us-ascii" || charset.empty())
                    name = percentDecode(encoded);
            }
        }
    }
    if (name.empty()) {
        size_t pos = 0;
        while ((pos = low.find("filename", pos)) != string::npos) {
            size_t p = pos + 8;
            while (p < header.size() && header[p] == ' ') ++p;
            if (p < header.size() && header[p] == '=') {
                ++p;
                while (p < header.size() && header[p] == ' ') ++p;
                if (p < header.size() && header[p] == '"') {
                    for (++p; p < header.size() && header[p] != '"'; ++p) {
                        if (header[p] == '\\' && p + 1 < header.size()) ++p;
                        name += header[p];
                    }
                } else {
                    size_t end = header.find(';', p);
                    name = trim(header.substr(p, end == string::npos ? string::npos : end - p));
                }
                break;
            }
            pos = p;
        }
    }
    // Never trust a path from the server: keep only the last part.
    size_t slash = name.find_last_of("/\\");
    if (slash != string::npos) name = name.substr(slash + 1);
    return trim(name);
}

string urlFileName(const string& url) {
    string s = url;
    size_t cut = s.find_first_of("?#");
    if (cut != string::npos) s = s.substr(0, cut);
    size_t scheme = s.find("://");
    if (scheme != string::npos) s = s.substr(scheme + 3);
    size_t slash = s.find_last_of('/');
    if (slash == string::npos) return "";
    return percentDecode(s.substr(slash + 1));
}
