// Stream.h  -  media: what an HLS or DASH video is made of.
// A stream is not one file: the player downloads many small pieces listed in a
// playlist (HLS .m3u8) or manifest (DASH .mpd). These types describe the pieces
// so the downloader can fetch them and join them into one file.

#ifndef MEDIA_STREAM_H
#define MEDIA_STREAM_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// How one piece is protected. Only plain AES-128 (the HLS "clear key") is
// supported; DRM is refused.
struct PieceKey {
    std::string uri;                    // where the 16-byte key is served
    std::array<uint8_t, 16> iv{};
    bool hasIv = false;                 // false: IV = the piece's sequence number
};

// One piece to fetch, in playback order.
struct Piece {
    std::string url;
    int64_t rangeStart = -1;   // byte range inside `url`, -1 = whole resource
    int64_t rangeLength = -1;
    double duration = 0.0;     // seconds (0 for initialisation data)
    bool isInit = false;       // container header (fMP4 / WebM init)
    int keyIndex = -1;         // index into StreamTrack::keys, -1 = not encrypted
    uint64_t sequence = 0;     // HLS media sequence number (for the default IV)
};

struct StreamTrack {
    enum Role { Muxed, Video, Audio } role = Muxed;
    std::string extension = "ts";       // "ts", "mp4", "m4a", "webm"
    std::vector<Piece> pieces;
    std::vector<PieceKey> keys;
    uint64_t bandwidth = 0;             // bits per second, as advertised
    double duration() const;
};

// One quality the user can pick.
struct StreamQuality {
    std::string id;           // stable id, e.g. "v3" or a DASH representation id
    std::string label;        // "1080p · 4.6 Mbps"
    int width = 0, height = 0;
    uint64_t bandwidth = 0;   // total bits per second
    bool audioOnly = false;
    uint64_t estimatedBytes = 0;
};

// The result of looking at a stream URL.
struct StreamInfo {
    bool ok = false;
    std::string error;
    std::string kind;          // "hls" or "dash"
    double duration = 0.0;     // seconds
    std::vector<StreamQuality> qualities;  // best first
};

// Reads a decimal number such as "9.009" the same way in every language setting
// (strtod would read "9,009" in German). Returns 0 if there is no number.
double parseDecimal(const std::string& text);

// Error texts shown to the user.
extern const char* const kDrmMessage;
extern const char* const kLiveMessage;

// "1080p", "720p", or "128 kbps audio" plus the bitrate.
std::string qualityLabel(int width, int height, uint64_t bandwidth, bool audioOnly);

#endif
