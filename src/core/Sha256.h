// Sha256.h  -  core: SHA-256 checksum (FIPS 180-4), written from the standard.
// No Qt, no libraries. Used to check a finished download against the checksum
// a website publishes, so a broken or tampered file is noticed.

#ifndef SHA256_H
#define SHA256_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

class Sha256 {
public:
    Sha256() { reset(); }
    void reset();
    void update(const void* data, std::size_t length);
    // Finishes the hash and returns it as 64 lower-case hex characters.
    // The object is reset afterwards, so it can be used again.
    std::string hexDigest();

private:
    void block(const uint8_t* chunk);  // processes one 64-byte block
    uint32_t state_[8];
    uint8_t buffer_[64];
    std::size_t used_ = 0;     // bytes waiting in buffer_
    uint64_t totalBits_ = 0;   // message length so far
};

// SHA-256 of a whole string (used by the tests).
std::string sha256Hex(const std::string& data);

// SHA-256 of a file, read 1 MiB at a time. Returns "" if the file cannot be read
// or `cancel` becomes true. `progress(done, total)` may be null.
std::string sha256File(const std::string& path, const std::atomic<bool>* cancel = nullptr,
                       const std::function<void(uint64_t, uint64_t)>& progress = nullptr);

// True for exactly 64 hex digits (spaces around it are allowed).
bool isSha256Hex(const std::string& text);

// Lower-case, trimmed copy; "" if it is not a valid SHA-256.
std::string normalizeSha256(const std::string& text);

#endif
