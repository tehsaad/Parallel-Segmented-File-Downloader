// Hls.h  -  media: HLS playlists (.m3u8), RFC 8216.
//   master playlist: lists the qualities (EXT-X-STREAM-INF) and separate audio
//   media playlist : lists the pieces (EXTINF) of one quality

#ifndef MEDIA_HLS_H
#define MEDIA_HLS_H

#include <string>
#include <vector>

#include "media/Stream.h"

struct HlsVariant {
    std::string url;
    uint64_t bandwidth = 0;
    int width = 0, height = 0;
    std::string codecs;
    std::string audioGroup;   // EXT-X-MEDIA group that holds its audio
};

struct HlsAudio {
    std::string groupId, name, language, url;  // url empty = audio is inside the video
    bool isDefault = false;
};

struct HlsMaster {
    std::vector<HlsVariant> variants;  // best first
    std::vector<HlsAudio> audio;
    bool drm = false;                  // EXT-X-SESSION-KEY with DRM
};

struct HlsMedia {
    StreamTrack track;     // pieces + keys
    bool live = false;     // no EXT-X-ENDLIST
    bool drm = false;      // SAMPLE-AES or a key format other than "identity"
    double duration = 0.0;
};

bool isHlsPlaylist(const std::string& body);
bool isHlsMaster(const std::string& body);
bool parseHlsMaster(const std::string& body, const std::string& baseUrl, HlsMaster& out, std::string& error);
bool parseHlsMedia(const std::string& body, const std::string& baseUrl, HlsMedia& out, std::string& error);

#endif
