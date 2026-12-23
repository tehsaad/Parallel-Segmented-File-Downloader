// Url.h  -  core: small URL helpers (no libraries).

#ifndef CORE_URL_H
#define CORE_URL_H

#include <string>

// Resolves a link found in a playlist against the playlist's own address, as a
// browser does (RFC 3986): "seg1.ts", "/v/seg1.ts", "//cdn/x.ts", "?q", "../a.ts".
std::string resolveUrl(const std::string& base, const std::string& ref);

// Lower-case scheme ("https"), or "" if the text has none.
std::string urlScheme(const std::string& url);

// True for http:// and https:// addresses with a host.
bool isHttpUrl(const std::string& url);

// "example.com" from "https://user@example.com:8080/x" (lower case, no port).
std::string urlHost(const std::string& url);

// "%20" -> " ". Returns the text unchanged if it does not decode to valid UTF-8.
std::string percentDecode(const std::string& text);

// The file name in a Content-Disposition header, e.g.
//   attachment; filename*=UTF-8''r%C3%A9sum%C3%A9.pdf  ->  "résumé.pdf"
//   attachment; filename="report 2024.pdf"            ->  "report 2024.pdf"
// "" when there is none. The result still needs safeFileName() (FileManager).
std::string contentDispositionName(const std::string& header);

// The decoded last part of a URL's path ("my notes.txt"), "" if there is none.
std::string urlFileName(const std::string& url);

#endif
