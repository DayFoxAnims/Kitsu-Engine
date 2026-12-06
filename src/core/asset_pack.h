#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {

struct AssetPack {
    bool loaded = false;
    std::unordered_map<std::string, std::vector<uint8_t>> files;
};

// Loads a pack appended to the current executable (footer magic KITSUEND).
bool asset_pack_load_embedded(AssetPack& out);
// Loads a standalone .kpack file.
bool asset_pack_load_file(const std::filesystem::path& path, AssetPack& out);
// Loads a pack from a memory buffer.
bool asset_pack_parse(AssetPack& out, const uint8_t* data, size_t size);

std::string asset_pack_normalize_key(std::string key);
bool asset_pack_has(const AssetPack& pack, const std::string& key);
bool asset_pack_read_text(const AssetPack& pack, const std::string& key, std::string& out);
bool asset_pack_read_bytes(const AssetPack& pack, const std::string& key, std::vector<uint8_t>& out);
std::vector<std::string> asset_pack_keys(const AssetPack& pack);

// Global pack used by the asset readers (shaders/scenes) once loaded.
const AssetPack* assets_embedded();
void assets_set_embedded(AssetPack pack);

// --- Pack writer (used by the exporter) -------------------------------------
struct PackFile {
    std::string name;
    std::vector<uint8_t> bytes;
};

bool game_pack_build_bytes(std::vector<uint8_t>& out, const std::vector<PackFile>& files);
bool game_pack_write(const std::filesystem::path& outPath, const std::vector<PackFile>& files);
bool game_pack_embed_into_executable(const std::filesystem::path& exePath,
                                     const std::vector<PackFile>& files,
                                     std::string& outError);

} // namespace kitsu
