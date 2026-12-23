// LinkInspector.cpp

#include "network/LinkInspector.h"

#include "core/Url.h"

using namespace std;

bool looksLikeStream(const LinkInfo& info) {
    const string& ct = info.contentType;
    if (ct.find("mpegurl") != string::npos || ct.find("dash+xml") != string::npos) return true;
    // Many servers send playlists as text/plain or application/octet-stream:
    // look at the first bytes instead.
    const string& h = info.head;
    size_t i = 0;
    if (h.size() >= 3 && static_cast<unsigned char>(h[0]) == 0xEF) i = 3;  // UTF-8 mark
    while (i < h.size() && isspace(static_cast<unsigned char>(h[i]))) ++i;
    if (h.compare(i, 7, "#EXTM3U") == 0) return true;
    if (h.find("<MPD") != string::npos && h.find("urn:mpeg:dash") != string::npos) return true;
    return false;
}

LinkReport inspectLink(const string& url, const NetOptions& net) {
    LinkReport r;
    if (!isHttpUrl(url)) {
        r.error = "only http:// and https:// links can be downloaded";
        return r;
    }
    r.info = probeLink(url, net);
    if (!r.info.ok) {
        r.error = r.info.error.empty() ? "the server did not answer" : r.info.error;
        return r;
    }
    if (looksLikeStream(r.info)) {
        string error;
        const string at = r.info.effectiveUrl.empty() ? url : r.info.effectiveUrl;
        if (!loadStreamManifest(at, net, r.manifest, error)) {
            r.error = error;
            return r;
        }
        r.kind = r.manifest.kind;
        r.ok = true;
        return r;
    }
    r.webPage = isWebPage(r.info.contentType);
    r.ok = true;
    return r;
}
