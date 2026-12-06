#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kitsu {

// Simple symmetric encryption for export packs.
// Not intended for high-security secrets; protects assets from casual extraction.
// Uses ChaCha20 with a key derived from the provided password string.
void crypto_encrypt(std::vector<uint8_t>& data, const std::string& key);
void crypto_decrypt(std::vector<uint8_t>& data, const std::string& key);
bool crypto_is_encrypted(const uint8_t* data, size_t size);
std::string crypto_key_fingerprint(const std::string& key);

} // namespace kitsu
