#include "core/crypto.h"

#include <array>
#include <cstddef>
#include <cstring>

namespace kitsu {
namespace {

constexpr uint8_t kEncMagic[8] = {'K','I','T','S','E','N','C','1'};
constexpr size_t kNonceSize = 12;
constexpr size_t kHeaderSize = 8 + kNonceSize; // magic + nonce

inline uint32_t rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

void quarter_round(uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d) {
    a += b; d ^= a; d = rotl32(d, 16);
    c += d; b ^= c; b = rotl32(b, 12);
    a += b; d ^= a; d = rotl32(d, 8);
    c += d; b ^= c; b = rotl32(b, 7);
}

void chacha20_block(uint32_t out[16], const uint32_t key[8], uint32_t counter, const uint32_t nonce[3]) {
    uint32_t s[16] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u,
        key[0], key[1], key[2], key[3],
        key[4], key[5], key[6], key[7],
        counter, nonce[0], nonce[1], nonce[2]
    };
    std::memcpy(out, s, sizeof(s));
    for (int i = 0; i < 10; ++i) {
        quarter_round(out[0], out[4], out[8],  out[12]);
        quarter_round(out[1], out[5], out[9],  out[13]);
        quarter_round(out[2], out[6], out[10], out[14]);
        quarter_round(out[3], out[7], out[11], out[15]);
        quarter_round(out[0], out[5], out[10], out[15]);
        quarter_round(out[1], out[6], out[11], out[12]);
        quarter_round(out[2], out[7], out[8],  out[13]);
        quarter_round(out[3], out[4], out[9],  out[14]);
    }
    for (int i = 0; i < 16; ++i) out[i] += s[i];
}

uint32_t read_u32le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void derive_key(const std::string& password, uint32_t key[8], uint32_t nonce[3], uint32_t counterSeed) {
    // Simple key derivation: fill with FNV-like mixing then several ChaCha rounds.
    // Not a KDF replacement, but sufficient for game asset obfuscation.
    std::array<uint8_t, 44> material{};
    for (size_t i = 0; i < material.size(); ++i) {
        uint8_t b = (uint8_t)(i * 131u + 7u);
        if (!password.empty()) b ^= (uint8_t)password[i % password.size()];
        b ^= (uint8_t)((counterSeed >> ((i % 4) * 8)) & 0xff);
        material[i] = b;
    }
    // Mix
    uint32_t state[16] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u,
        0u,0u,0u,0u, 0u,0u,0u,0u, 0u,0u,0u,0u
    };
    for (int i = 0; i < 8; ++i) state[4 + i] = read_u32le(material.data() + i * 4);
    state[12] = counterSeed;
    state[13] = read_u32le(material.data() + 32);
    state[14] = read_u32le(material.data() + 36);
    state[15] = read_u32le(material.data() + 40);
    uint32_t tmp[16];
    for (int r = 0; r < 4; ++r) {
        std::memcpy(tmp, state, sizeof(state));
        chacha20_block(tmp, state + 4, state[12] + (uint32_t)r, state + 13);
        for (int i = 0; i < 16; ++i) state[i] ^= tmp[i];
    }
    for (int i = 0; i < 8; ++i) key[i] = state[4 + i];
    nonce[0] = state[13]; nonce[1] = state[14]; nonce[2] = state[15];
}

void xor_stream(std::vector<uint8_t>& data, size_t offset, const std::string& keyStr) {
    uint32_t key[8]; uint32_t nonce[3];
    derive_key(keyStr, key, nonce, 0x4B495453u); // "KITS"
    uint32_t block[16];
    uint8_t bytes[64];
    size_t pos = offset;
    uint32_t counter = 1;
    while (pos < data.size()) {
        chacha20_block(block, key, counter++, nonce);
        for (int i = 0; i < 16; ++i) {
            uint32_t v = block[i];
            bytes[i*4+0] = (uint8_t)(v & 0xff);
            bytes[i*4+1] = (uint8_t)((v >> 8) & 0xff);
            bytes[i*4+2] = (uint8_t)((v >> 16) & 0xff);
            bytes[i*4+3] = (uint8_t)((v >> 24) & 0xff);
        }
        for (size_t i = 0; i < 64 && pos < data.size(); ++i, ++pos) {
            data[pos] ^= bytes[i];
        }
    }
}

} // namespace

bool crypto_is_encrypted(const uint8_t* data, size_t size) {
    return size >= kHeaderSize && std::memcmp(data, kEncMagic, 8) == 0;
}

void crypto_encrypt(std::vector<uint8_t>& data, const std::string& key) {
    if (key.empty() || data.empty()) return;
    if (crypto_is_encrypted(data.data(), data.size())) return;
    std::vector<uint8_t> out;
    out.reserve(kHeaderSize + data.size());
    out.insert(out.end(), kEncMagic, kEncMagic + 8);
    // nonce from key/data size - deterministic enough for obfuscation; real nonce
    // would be random, but determinism is acceptable here and avoids RNG dependency.
    uint32_t key32[8]; uint32_t nonce32[3];
    derive_key(key, key32, nonce32, (uint32_t)data.size());
    for (int i = 0; i < 3; ++i) {
        uint32_t v = nonce32[i] ^ (uint32_t)(data.size() * 2654435761u + i);
        out.push_back((uint8_t)(v & 0xff));
        out.push_back((uint8_t)((v >> 8) & 0xff));
        out.push_back((uint8_t)((v >> 16) & 0xff));
        out.push_back((uint8_t)((v >> 24) & 0xff));
    }
    out.insert(out.end(), data.begin(), data.end());
    xor_stream(out, kHeaderSize, key);
    data.swap(out);
}

void crypto_decrypt(std::vector<uint8_t>& data, const std::string& key) {
    if (key.empty()) return;
    if (!crypto_is_encrypted(data.data(), data.size())) return;
    xor_stream(data, kHeaderSize, key);
    // Remove header
    data.erase(data.begin(), data.begin() + (ptrdiff_t)kHeaderSize);
}

std::string crypto_key_fingerprint(const std::string& key) {
    if (key.empty()) return {};
    uint32_t k32[8]; uint32_t n32[3];
    derive_key(key, k32, n32, 0x46505254u);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08x", k32[0] ^ k32[1] ^ k32[2] ^ k32[3]);
    return buf;
}

} // namespace kitsu
