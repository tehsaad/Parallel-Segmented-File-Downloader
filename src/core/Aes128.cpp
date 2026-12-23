// Aes128.cpp  -  core: AES-128 (FIPS-197), CBC mode

#include "core/Aes128.h"

#include <cctype>
#include <cstring>

using namespace std;

namespace {

const uint8_t SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16};

// The inverse S-box, built once. A function-local static is created safely
// even when several download threads ask for it at the same moment.
const array<uint8_t, 256>& invSbox() {
    static const array<uint8_t, 256> table = [] {
        array<uint8_t, 256> t{};
        for (int i = 0; i < 256; ++i) t[SBOX[i]] = static_cast<uint8_t>(i);
        return t;
    }();
    return table;
}

inline uint8_t xtime(uint8_t x) { return static_cast<uint8_t>((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

uint8_t mul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = xtime(a);
        b >>= 1;
    }
    return r;
}

void expandKey(const uint8_t* key, uint8_t* rk) {
    memcpy(rk, key, 16);
    uint8_t rcon = 1;
    for (int i = 16; i < 176; i += 4) {
        uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
        if (i % 16 == 0) {
            uint8_t first = t[0];
            t[0] = static_cast<uint8_t>(SBOX[t[1]] ^ rcon);
            t[1] = SBOX[t[2]];
            t[2] = SBOX[t[3]];
            t[3] = SBOX[first];
            rcon = xtime(rcon);
        }
        for (int j = 0; j < 4; ++j) rk[i + j] = static_cast<uint8_t>(rk[i - 16 + j] ^ t[j]);
    }
}

void encryptBlock(const uint8_t* rk, uint8_t* s) {
    for (int i = 0; i < 16; ++i) s[i] ^= rk[i];
    for (int round = 1; round <= 10; ++round) {
        for (int i = 0; i < 16; ++i) s[i] = SBOX[s[i]];
        uint8_t t[16];
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) t[c * 4 + r] = s[((c + r) % 4) * 4 + r];
        memcpy(s, t, 16);
        if (round != 10) {
            for (int c = 0; c < 4; ++c) {
                uint8_t* col = s + c * 4;
                uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = static_cast<uint8_t>(mul(a0, 2) ^ mul(a1, 3) ^ a2 ^ a3);
                col[1] = static_cast<uint8_t>(a0 ^ mul(a1, 2) ^ mul(a2, 3) ^ a3);
                col[2] = static_cast<uint8_t>(a0 ^ a1 ^ mul(a2, 2) ^ mul(a3, 3));
                col[3] = static_cast<uint8_t>(mul(a0, 3) ^ a1 ^ a2 ^ mul(a3, 2));
            }
        }
        for (int i = 0; i < 16; ++i) s[i] ^= rk[round * 16 + i];
    }
}

}  // namespace

Aes128Decryptor::Aes128Decryptor(const array<uint8_t, 16>& key) {
    expandKey(key.data(), roundKeys_);
}

void Aes128Decryptor::decryptBlock(uint8_t* s) const {
    const array<uint8_t, 256>& INV_SBOX = invSbox();
    for (int i = 0; i < 16; ++i) s[i] ^= roundKeys_[160 + i];
    for (int round = 9; round >= 0; --round) {
        // Inverse ShiftRows
        uint8_t t[16];
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) t[((c + r) % 4) * 4 + r] = s[c * 4 + r];
        // Inverse SubBytes
        for (int i = 0; i < 16; ++i) s[i] = INV_SBOX[t[i]];
        for (int i = 0; i < 16; ++i) s[i] ^= roundKeys_[round * 16 + i];
        if (round != 0) {
            for (int c = 0; c < 4; ++c) {
                uint8_t* col = s + c * 4;
                uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = static_cast<uint8_t>(mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9));
                col[1] = static_cast<uint8_t>(mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13));
                col[2] = static_cast<uint8_t>(mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11));
                col[3] = static_cast<uint8_t>(mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14));
            }
        }
    }
}

bool aes128CbcDecrypt(const array<uint8_t, 16>& key, const array<uint8_t, 16>& iv, string& data) {
    if (data.empty() || data.size() % 16 != 0) return false;
    Aes128Decryptor aes(key);
    uint8_t prev[16];
    memcpy(prev, iv.data(), 16);
    for (size_t off = 0; off < data.size(); off += 16) {
        uint8_t* blk = reinterpret_cast<uint8_t*>(&data[off]);
        uint8_t cipher[16];
        memcpy(cipher, blk, 16);
        aes.decryptBlock(blk);
        for (int i = 0; i < 16; ++i) blk[i] ^= prev[i];
        memcpy(prev, cipher, 16);
    }
    const uint8_t pad = static_cast<uint8_t>(data.back());
    if (pad == 0 || pad > 16 || pad > data.size()) return false;
    for (size_t i = data.size() - pad; i < data.size(); ++i)
        if (static_cast<uint8_t>(data[i]) != pad) return false;
    data.resize(data.size() - pad);
    return true;
}

string aes128CbcEncryptForTest(const array<uint8_t, 16>& key, const array<uint8_t, 16>& iv,
                               const string& plain) {
    uint8_t rk[176];
    expandKey(key.data(), rk);
    string data = plain;
    const size_t pad = 16 - data.size() % 16;
    data.append(pad, static_cast<char>(pad));
    uint8_t prev[16];
    memcpy(prev, iv.data(), 16);
    for (size_t off = 0; off < data.size(); off += 16) {
        uint8_t* blk = reinterpret_cast<uint8_t*>(&data[off]);
        for (int i = 0; i < 16; ++i) blk[i] ^= prev[i];
        encryptBlock(rk, blk);
        memcpy(prev, blk, 16);
    }
    return data;
}

bool parseHex16(const string& text, array<uint8_t, 16>& out) {
    string s = text;
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
    if (s.size() > 32 || s.empty()) return false;
    s = string(32 - s.size(), '0') + s;  // IVs may drop leading zeros
    for (int i = 0; i < 16; ++i) {
        int v = 0;
        for (int j = 0; j < 2; ++j) {
            char c = static_cast<char>(tolower(static_cast<unsigned char>(s[2 * i + j])));
            int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + d;
        }
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}
