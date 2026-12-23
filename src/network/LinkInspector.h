// LinkInspector.h  -  network: "what is behind this link?"
// One small request tells a plain file (name, size, can it resume?) from a web
// page or a video playlist (HLS .m3u8 / DASH .mpd). For a playlist the
// qualities are read too. Used by the Add dialog and by the browser helper.

#ifndef LINK_INSPECTOR_H
#define LINK_INSPECTOR_H

#include <string>

#include "network/Downloader.h"
#include "network/StreamDownloader.h"

struct LinkReport {
    bool ok = false;
    std::string error;
    std::string kind = "file";   // "file", "hls" or "dash"
    bool webPage = false;        // an HTML page, not a file
    LinkInfo info;               // what the server said
    StreamManifest manifest;     // for hls / dash: the qualities, best first
};

LinkReport inspectLink(const std::string& url, const NetOptions& net = NetOptions());

// True when the content type or the first bytes say "this is a playlist".
bool looksLikeStream(const LinkInfo& info);

#endif
