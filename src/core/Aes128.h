// Aes128.h  -  core: AES-128 decryption (FIPS-197) in CBC mode.
// HLS streams marked "METHOD=AES-128" are plain video encrypted with a key the
// player downloads from the server. This is not DRM, so we can decrypt it the
// same way the browser does. DRM (SAMPLE-AES, Widevine, FairPlay) is refused.

#ifndef AES128_H
#define AES128_H

#include <array>
#include <cstdint>
#include <string>

class Aes128Decryptor {
public:
    explicit Aes128Decryptor(const std::array<uint8_t, 16>& key);
    // Decrypts one 16-byte block in place.
    void decryptBlock(uint8_t* block) const;

private:
    uint8_t roundKeys_[176];
};

// Decrypts `data` (CBC, then removes PKCS#7 padding). Returns false if the
// length is not a multiple of 16 or the padding is wrong (wrong key or IV).
bool aes128CbcDecrypt(const std::array<uint8_t, 16>& key, const std::array<uint8_t, 16>& iv,
                      std::string& data);

// Encrypts (used only by the tests to build encrypted samples).
std::string aes128CbcEncryptForTest(const std::array<uint8_t, 16>& key,
                                    const std::array<uint8_t, 16>& iv, const std::string& plain);

// "0x000102..." or "000102..." (32 hex digits) -> 16 bytes. False if invalid.
bool parseHex16(const std::string& text, std::array<uint8_t, 16>& out);

#endif
