// Dash.h  -  media: MPEG-DASH manifests (.mpd), ISO/IEC 23009-1.
// Supports SegmentTemplate (with $Number$ or a SegmentTimeline / $Time$),
// SegmentList and single-file representations (SegmentBase / BaseURL), several
// Periods joined in order. Live manifests and DRM (ContentProtection) are refused.

#ifndef MEDIA_DASH_H
#define MEDIA_DASH_H

#include <string>
#include <vector>

#include "media/Stream.h"

struct DashRepresentation {
    std::string id;
    bool isVideo = false, isAudio = false;  // both false = muxed / unknown
    int width = 0, height = 0;
    uint64_t bandwidth = 0;
    std::string codecs;
    std::string mime;
    StreamTrack track;  // pieces of every Period, joined
};

struct DashManifest {
    double duration = 0.0;
    std::vector<DashRepresentation> representations;
};

bool isDashManifest(const std::string& body);
bool parseDashManifest(const std::string& body, const std::string& baseUrl, DashManifest& out,
                       std::string& error);

// "PT1H2M3.5S" -> 3723.5; negative if invalid.
double parseIsoDuration(const std::string& text);

// Expands $RepresentationID$, $Number%05d$, $Time$, $Bandwidth$ and $$.
std::string expandDashTemplate(const std::string& tmpl, const std::string& repId, uint64_t number,
                               uint64_t time, uint64_t bandwidth);

#endif
