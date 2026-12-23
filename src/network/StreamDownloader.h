// StreamDownloader.h  -  network: downloads HLS (.m3u8) and DASH (.mpd) videos.
//
// A streamed video is hundreds of small pieces. They are fetched by several
// connections at once and written in order into one file per track
// (video, audio). Clear-key AES-128 HLS is decrypted on the way. DRM-protected
// and live streams are refused with a plain message.
//
// Resume: "<out>.smeta" remembers how many pieces are already in the file.

#ifndef STREAM_DOWNLOADER_H
#define STREAM_DOWNLOADER_H

#include <string>
#include <vector>

#include "common/DownloadResult.h"
#include "media/Stream.h"
#include "network/Downloader.h"  // NetOptions, ProgressFn

// One quality the user can choose, and how to get it.
struct StreamChoice {
    StreamQuality quality;
    std::string videoPlaylist;         // HLS: media playlist of the video (or muxed) track
    std::string audioPlaylist;         // HLS: separate audio playlist, "" if none
    std::vector<StreamTrack> tracks;   // DASH: ready; HLS: filled by resolveStreamChoice()
};

struct StreamManifest {
    std::string kind;                  // "hls" or "dash"
    double duration = 0.0;
    std::vector<StreamChoice> choices; // best first
};

// Fetches and reads a playlist / manifest.
bool loadStreamManifest(const std::string& url, const NetOptions& net, StreamManifest& out,
                        std::string& error);

// Same, from text already downloaded (`url` is used for relative links).
bool parseStreamManifest(const std::string& body, const std::string& url, const NetOptions& net,
                         StreamManifest& out, std::string& error);

// The qualities, for the Add dialog and the browser extension.
StreamInfo describeManifest(const StreamManifest& manifest);

// The choice with this id ("" or not found = the best one), or null if none.
const StreamChoice* findChoice(const StreamManifest& manifest, const std::string& id);

// Loads the HLS media playlists of a choice (DASH choices are already complete).
bool resolveStreamChoice(StreamChoice& choice, const NetOptions& net, std::string& error);

// Downloads the tracks, track i into outPaths[i]. `progress(done, estimatedTotal)`
// is called from the calling thread; return false to stop (files are kept for
// resume). `connections` pieces are fetched at the same time.
DownloadResult fetchStreamTracks(const std::vector<StreamTrack>& tracks,
                                 const std::vector<std::string>& outPaths, int connections,
                                 const NetOptions& net, ProgressFn progress = nullptr);

// Deletes the resume notes of a stream download.
void removeStreamJournal(const std::string& outPath);

#endif
