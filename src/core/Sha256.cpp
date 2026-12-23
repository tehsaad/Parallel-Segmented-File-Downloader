// Sha256.cpp  -  core: SHA-256 (FIPS 180-4)

#include "core/Sha256.h"

#include <cctype>
#include <cstring>
#include <fstream>
#include <vector>

using namespace std;

namespace {

const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

}  // namespace

void Sha256::reset() {
    const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                              0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(state_, init, sizeof(state_));
    used_ = 0;
    totalBits_ = 0;
}

void Sha256::block(const uint8_t* p) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) |
               (uint32_t(p[4 * i + 2]) << 8) | uint32_t(p[4 * i + 3]);
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
}

void Sha256::update(const void* data, size_t length) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    totalBits_ += static_cast<uint64_t>(length) * 8;
    while (length > 0) {
        size_t take = min(length, sizeof(buffer_) - used_);
        memcpy(buffer_ + used_, p, take);
        used_ += take;
        p += take;
        length -= take;
        if (used_ == sizeof(buffer_)) {
            block(buffer_);
            used_ = 0;
        }
    }
}

string Sha256::hexDigest() {
    const uint64_t bits = totalBits_;
    // Padding: one 1 bit, zeros, then the length as a 64-bit big-endian number.
    const uint8_t one = 0x80, zero = 0;
    update(&one, 1);
    while (used_ != 56) update(&zero, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
    update(len, 8);

    static const char* hex = "0123456789abcdef";
    string out;
    out.reserve(64);
    for (uint32_t word : state_)
        for (int shift = 28; shift >= 0; shift -= 4) out += hex[(word >> shift) & 0xf];
    reset();
    return out;
}

string sha256Hex(const string& data) {
    Sha256 h;
    h.update(data.data(), data.size());
    return h.hexDigest();
}

string sha256File(const string& path, const atomic<bool>* cancel,
                  const function<void(uint64_t, uint64_t)>& progress) {
    ifstream in(path, ios::binary | ios::ate);
    if (!in) return "";
    const uint64_t total = static_cast<uint64_t>(in.tellg());
    in.seekg(0);
    Sha256 h;
    vector<char> buf(1 << 20);
    uint64_t done = 0;
    while (in) {
        if (cancel && cancel->load()) return "";
        in.read(buf.data(), static_cast<streamsize>(buf.size()));
        streamsize got = in.gcount();
        if (got <= 0) break;
        h.update(buf.data(), static_cast<size_t>(got));
        done += static_cast<uint64_t>(got);
        if (progress) progress(done, total);
    }
    if (in.bad() || done != total) return "";
    return h.hexDigest();
}

string normalizeSha256(const string& text) {
    size_t a = text.find_first_not_of(" \t\r\n");
    size_t b = text.find_last_not_of(" \t\r\n");
    if (a == string::npos) return "";
    string s = text.substr(a, b - a + 1);
    if (s.size() != 64) return "";
    for (char& c : s) {
        if (!isxdigit(static_cast<unsigned char>(c))) return "";
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool isSha256Hex(const string& text) { return !normalizeSha256(text).empty(); }
