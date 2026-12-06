#include "core/asset_pack.h"

#include "core/log.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>

namespace kitsu {
namespace {

constexpr char kPackMagic[8] = {'K','I','T','S','U','P','K','1'};
constexpr char kFooterMagic[8] = {'K','I','T','S','U','E','N','D'};
constexpr size_t kFooterSize = sizeof(uint64_t) + sizeof(kFooterMagic);

AssetPack g_embedded;

uint32_t read_u32(const uint8_t* p) {
    uint32_t v; std::memcpy(&v, p, sizeof(v)); return v;
}
uint64_t read_u64(const uint8_t* p) {
    uint64_t v; std::memcpy(&v, p, sizeof(v)); return v;
}
void write_u32(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t b[4]; std::memcpy(b, &v, 4); out.insert(out.end(), b, b + 4);
}
void write_u64(std::vector<uint8_t>& out, uint64_t v) {
    uint8_t b[8]; std::memcpy(b, &v, 8); out.insert(out.end(), b, b + 8);
}

bool build_pack_bytes(std::vector<uint8_t>& out, const std::vector<PackFile>& files) {
    // Header: magic[8], u32 version, u32 count
    out.clear();
    out.insert(out.end(), kPackMagic, kPackMagic + 8);
    write_u32(out, 1);
    write_u32(out, (uint32_t)files.size());

    // Entry table: u32 nameLen, name, u64 offset, u64 size
    const size_t tableStart = out.size();
    size_t dataStart = tableStart;
    for (const auto& f : files) {
        dataStart += 4 + f.name.size() + 8 + 8;
    }

    std::vector<uint8_t> data;
    for (const auto& f : files) {
        write_u32(out, (uint32_t)f.name.size());
        out.insert(out.end(), (const uint8_t*)f.name.data(), (const uint8_t*)f.name.data() + f.name.size());
        write_u64(out, (uint64_t)data.size());
        write_u64(out, (uint64_t)f.bytes.size());
        data.insert(data.end(), f.bytes.begin(), f.bytes.end());
    }
    out.insert(out.end(), data.begin(), data.end());
    return true;
}

} // namespace

bool asset_pack_parse(AssetPack& out, const uint8_t* data, size_t size) {
    out.files.clear();
    out.loaded = false;
    if (size < 16 || std::memcmp(data, kPackMagic, 8) != 0) return false;
    const uint32_t version = read_u32(data + 8);
    if (version != 1) return false;
    const uint32_t count = read_u32(data + 12);

    size_t off = 16;
    struct Entry { std::string name; uint64_t dataOff; uint64_t sz; };
    std::vector<Entry> entries;
    entries.reserve(count);

    for (uint32_t i = 0; i < count; ++i) {
        if (off + 4 > size) return false;
        const uint32_t nameLen = read_u32(data + off); off += 4;
        if (off + nameLen + 16 > size) return false;
        std::string name((const char*)data + off, nameLen); off += nameLen;
        const uint64_t dOff = read_u64(data + off); off += 8;
        const uint64_t dSize = read_u64(data + off); off += 8;
        entries.push_back({name, dOff, dSize});
    }
    const size_t dataStart = off;
    if (dataStart > size) return false;

    for (const auto& e : entries) {
        if (e.dataOff > size - dataStart) return false;
        if (e.sz > size - dataStart - e.dataOff) return false;
        const uint8_t* src = data + dataStart + e.dataOff;
        std::string key = asset_pack_normalize_key(e.name);
        out.files[key] = std::vector<uint8_t>(src, src + e.sz);
    }
    out.loaded = !out.files.empty();
    return out.loaded;
}

bool asset_pack_load_embedded(AssetPack& out) {
    // Read own executable and look for footer.
    std::ifstream f("/proc/self/exe", std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff fileSize = f.tellg();
    if (fileSize < (std::streamoff)kFooterSize) return false;
    f.seekg(fileSize - (std::streamoff)kFooterSize);
    uint8_t footer[kFooterSize];
    if (!f.read((char*)footer, kFooterSize)) return false;
    if (std::memcmp(footer + 8, kFooterMagic, 8) != 0) return false;
    const uint64_t packSize = read_u64(footer);
    if (packSize == 0 || (std::streamoff)packSize > fileSize - (std::streamoff)kFooterSize) return false;
    const std::streamoff packStart = fileSize - (std::streamoff)kFooterSize - (std::streamoff)packSize;
    std::vector<uint8_t> pack((size_t)packSize);
    f.seekg(packStart);
    if (!f.read((char*)pack.data(), (std::streamsize)pack.size())) return false;
    return asset_pack_parse(out, pack.data(), pack.size());
}

bool asset_pack_load_file(const std::filesystem::path& path, AssetPack& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const auto size = f.tellg();
    if (size <= 0) return false;
    f.seekg(0);
    std::vector<uint8_t> data((size_t)size);
    if (!f.read((char*)data.data(), (std::streamsize)data.size())) return false;
    return asset_pack_parse(out, data.data(), data.size());
}

std::string asset_pack_normalize_key(std::string key) {
    for (char& c : key) if (c == '\\') c = '/';
    while (key.rfind("./", 0) == 0) key.erase(0, 2);
    while (!key.empty() && key.front() == '/') key.erase(key.begin());

    const std::string assetsPrefix = "assets/";
    auto pos = key.find(assetsPrefix);
    if (pos != std::string::npos) key = key.substr(pos);

    if (!key.empty() && key.rfind(assetsPrefix, 0) != 0) key = assetsPrefix + key;
    return key;
}

bool asset_pack_has(const AssetPack& pack, const std::string& key) {
    return pack.files.find(asset_pack_normalize_key(key)) != pack.files.end();
}

bool asset_pack_read_text(const AssetPack& pack, const std::string& key, std::string& out) {
    auto it = pack.files.find(asset_pack_normalize_key(key));
    if (it == pack.files.end()) return false;
    out.assign((const char*)it->second.data(), it->second.size());
    return true;
}

bool asset_pack_read_bytes(const AssetPack& pack, const std::string& key, std::vector<uint8_t>& out) {
    auto it = pack.files.find(asset_pack_normalize_key(key));
    if (it == pack.files.end()) return false;
    out = it->second;
    return true;
}

std::vector<std::string> asset_pack_keys(const AssetPack& pack) {
    std::vector<std::string> keys;
    keys.reserve(pack.files.size());
    for (const auto& [k, _] : pack.files) keys.push_back(k);
    std::sort(keys.begin(), keys.end());
    return keys;
}

const AssetPack* assets_embedded() { return g_embedded.loaded ? &g_embedded : nullptr; }
void assets_set_embedded(AssetPack pack) { g_embedded = std::move(pack); }

bool game_pack_build_bytes(std::vector<uint8_t>& out, const std::vector<PackFile>& files) {
    return build_pack_bytes(out, files);
}

bool game_pack_write(const std::filesystem::path& outPath, const std::vector<PackFile>& files) {
    std::vector<uint8_t> bytes;
    if (!build_pack_bytes(bytes, files)) return false;
    std::ofstream f(outPath, std::ios::binary);
    if (!f) return false;
    f.write((const char*)bytes.data(), (std::streamsize)bytes.size());
    return (bool)f;
}

bool game_pack_embed_into_executable(const std::filesystem::path& exePath,
                                     const std::vector<PackFile>& files,
                                     std::string& outError) {
    std::vector<uint8_t> pack;
    if (!build_pack_bytes(pack, files)) { outError = "No se pudo construir el pack"; return false; }

    std::fstream f(exePath, std::ios::binary | std::ios::in | std::ios::out);
    if (!f) { outError = "No se pudo abrir el ejecutable para embeber"; return false; }

    // Strip a previous appended pack if present.
    f.seekg(0, std::ios::end);
    const std::streamoff fileSize = f.tellg();
    std::streamoff writePos = fileSize;
    if (fileSize >= (std::streamoff)kFooterSize) {
        f.seekg(fileSize - (std::streamoff)kFooterSize);
        uint8_t footer[kFooterSize];
        if (f.read((char*)footer, kFooterSize) && std::memcmp(footer + 8, kFooterMagic, 8) == 0) {
            const uint64_t oldSize = read_u64(footer);
            if ((std::streamoff)oldSize <= fileSize - (std::streamoff)kFooterSize) {
                writePos = fileSize - (std::streamoff)kFooterSize - (std::streamoff)oldSize;
                f.seekp(writePos);
            }
        }
    }

    f.seekp(writePos);
    f.write((const char*)pack.data(), (std::streamsize)pack.size());
    uint8_t footer[kFooterSize];
    const uint64_t ps = (uint64_t)pack.size();
    std::memcpy(footer, &ps, 8);
    std::memcpy(footer + 8, kFooterMagic, 8);
    f.write((const char*)footer, kFooterSize);
    if (!f) { outError = "Error escribiendo pack en el ejecutable"; return false; }
    return true;
}

} // namespace kitsu
