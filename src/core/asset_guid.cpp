#include "core/asset_guid.h"

#include "core/asset_pack.h"
#include "core/log.h"
#include "core/uuid.h"
#include "platform/paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace kitsu {
namespace {

using json = nlohmann::json;

constexpr const char* kGuidPrefix = "guid:";

std::unordered_map<std::string, std::string> g_guidToPath;
std::unordered_map<std::string, std::string> g_pathToGuid;
std::string g_loadedRoot;
const AssetPack* g_loadedPack = nullptr;
bool g_dirty = true;

std::string normalized(std::string value) {
    for (char& c : value) {
        if (c == '\\') c = '/';
    }
    return value;
}

std::string lower_extension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    return ext;
}

bool has_parent_component(const std::filesystem::path& path) {
    for (const std::filesystem::path& part : path) {
        if (part == "..") return true;
    }
    return false;
}

std::string relative_key(const std::filesystem::path& root,
                         const std::filesystem::path& absolute) {
    if (root.empty()) return absolute.generic_string();
    const std::filesystem::path rel = absolute.lexically_relative(root);
    if (rel.empty() || rel.is_absolute() || has_parent_component(rel)) {
        return absolute.generic_string();
    }
    return rel.generic_string();
}

std::string asset_from_meta_key(std::string key) {
    key = normalized(std::move(key));
    if (key.size() >= 5 && key.compare(key.size() - 5, 5, ".meta") == 0) {
        key.resize(key.size() - 5);
    }
    return key;
}

bool parse_guid_text(const std::string& text, std::string& outGuid) {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    if (!j.contains("guid") || !j["guid"].is_string()) return false;
    const UUID id = uuid_from_string(j["guid"].get<std::string>());
    if (!id.valid()) return false;
    outGuid = uuid_to_string(id);
    return true;
}

bool read_meta_guid(const std::filesystem::path& metaPath, std::string& outGuid) {
    std::ifstream file(metaPath, std::ios::binary);
    if (!file.is_open()) return false;
    const std::string text((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    return parse_guid_text(text, outGuid);
}

bool write_meta_guid(const std::filesystem::path& metaPath,
                     const std::string& guid) {
    std::error_code ec;
    std::filesystem::create_directories(metaPath.parent_path(), ec);
    std::ofstream file(metaPath, std::ios::binary);
    if (!file.is_open()) {
        log::warn("Asset GUID: no se pudo escribir %s", metaPath.string().c_str());
        return false;
    }
    json j;
    j["version"] = 1;
    j["guid"] = guid;
    file << j.dump(2);
    return true;
}

void register_guid(const std::string& guid, const std::string& pathKey) {
    if (guid.empty() || pathKey.empty()) return;
    g_guidToPath[guid] = pathKey;
    g_pathToGuid[pathKey] = guid;
}

void clear_index() {
    g_guidToPath.clear();
    g_pathToGuid.clear();
}

std::filesystem::path absolute_for_asset(const std::filesystem::path& assetPath) {
    if (assetPath.empty()) return {};
    if (assetPath.is_absolute()) return assetPath.lexically_normal();
    const std::string root = project_root_dir();
    if (!root.empty()) {
        return (std::filesystem::path(root) / assetPath).lexically_normal();
    }
    std::error_code ec;
    return std::filesystem::absolute(assetPath, ec).lexically_normal();
}

std::filesystem::path find_existing_file(const std::string& reference) {
    if (reference.empty()) return {};
    const std::string text = normalized(reference);
    const std::filesystem::path given(text);
    std::error_code ec;

    if (given.is_absolute()) {
        const std::filesystem::path abs = given.lexically_normal();
        return std::filesystem::is_regular_file(abs, ec) ? abs : std::filesystem::path{};
    }

    const std::string root = project_root_dir();
    if (!root.empty()) {
        const std::filesystem::path base(root);
        const std::filesystem::path candidates[] = {
            base / given,
            base.parent_path() / given,
            base / "assets" / given,
            base / "assets" / "scripts" / given,
        };
        for (const std::filesystem::path& candidate : candidates) {
            const std::filesystem::path abs = candidate.lexically_normal();
            if (std::filesystem::is_regular_file(abs, ec)) return abs;
        }
    }

    const std::filesystem::path cwdCandidate = given.lexically_normal();
    if (std::filesystem::is_regular_file(cwdCandidate, ec)) return cwdCandidate;
    return {};
}

bool ensure_meta_for_absolute(const std::filesystem::path& assetAbs,
                              bool createIfMissing,
                              std::string& outGuid) {
    if (assetAbs.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(assetAbs, ec)) return false;

    const std::filesystem::path meta = asset_guid_meta_path(assetAbs);
    if (read_meta_guid(meta, outGuid)) {
        register_guid(outGuid, relative_key(project_root_dir(), assetAbs));
        return true;
    }

    if (!createIfMissing) return false;

    outGuid = uuid_to_string(uuid_generate());
    if (!write_meta_guid(meta, outGuid)) return false;
    register_guid(outGuid, relative_key(project_root_dir(), assetAbs));
    return true;
}

void reassign_meta_for_absolute(const std::filesystem::path& assetAbs) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(assetAbs, ec)) return;
    const std::string guid = uuid_to_string(uuid_generate());
    if (write_meta_guid(asset_guid_meta_path(assetAbs), guid)) {
        register_guid(guid, relative_key(project_root_dir(), assetAbs));
    }
}

void reassign_meta_tree(const std::filesystem::path& destination) {
    std::error_code ec;
    if (!std::filesystem::is_directory(destination, ec)) {
        reassign_meta_for_absolute(destination);
        return;
    }

    for (auto it = std::filesystem::recursive_directory_iterator(destination, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        if (!asset_guid_is_meta_file(it->path())) continue;
        const std::string assetText = asset_from_meta_key(it->path().generic_string());
        reassign_meta_for_absolute(std::filesystem::path(assetText));
    }
}

bool skip_guid_scan_directory(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    if (name.empty()) return false;
    if (name[0] == '.') return true;
    return name == "build" || name == "Build" || name == "dist" || name == "Dist" ||
           name == "bin" || name == "obj" || name == "node_modules" ||
           name == "third_party" || name == "ThirdParty" || name == "__pycache__";
}

void rebuild_from_disk(const std::filesystem::path& root) {
    if (root.empty()) return;
    std::error_code ec;

    // Materials created by older versions of the editor could live outside
    // `assets/` (for example `<project>/materials`). Scan the whole project so
    // their .meta files still resolve, while pruning heavy build folders.
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec)) {
            if (skip_guid_scan_directory(it->path())) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        if (!asset_guid_is_meta_file(it->path())) continue;

        std::string guid;
        if (!read_meta_guid(it->path(), guid)) continue;

        const std::filesystem::path assetPath(
            asset_from_meta_key(it->path().generic_string()));
        if (!std::filesystem::is_regular_file(assetPath, ec)) continue;
        register_guid(guid, relative_key(root, assetPath));
    }
}

void rebuild_from_pack(const AssetPack* pack) {
    if (pack == nullptr) return;
    for (const std::string& key : asset_pack_keys(*pack)) {
        if (key.size() < 5 || key.compare(key.size() - 5, 5, ".meta") != 0) {
            continue;
        }
        std::string text;
        if (!asset_pack_read_text(*pack, key, text)) continue;
        std::string guid;
        if (!parse_guid_text(text, guid)) continue;
        register_guid(guid, asset_from_meta_key(key));
    }
}

void ensure_index() {
    const std::string root = project_root_dir();
    const AssetPack* pack = assets_embedded();
    if (!g_dirty && root == g_loadedRoot && pack == g_loadedPack) return;

    clear_index();
    g_loadedRoot = root;
    g_loadedPack = pack;
    g_dirty = false;
    rebuild_from_disk(root);
    rebuild_from_pack(pack);
}

} // namespace

bool asset_reference_is_guid(const std::string& reference) {
    return normalized(reference).rfind(kGuidPrefix, 0) == 0;
}

std::string asset_reference_from_guid(const std::string& guid) {
    if (guid.empty()) return {};
    if (asset_reference_is_guid(guid)) return guid;
    return std::string(kGuidPrefix) + guid;
}

std::string asset_guid_from_reference(const std::string& reference) {
    if (!asset_reference_is_guid(reference)) return {};
    const std::string text = normalized(reference);
    return text.substr(std::char_traits<char>::length(kGuidPrefix));
}

std::string asset_reference_to_guid(const std::string& reference) {
    if (reference.empty()) return reference;
    if (asset_reference_is_guid(reference)) return reference;

    const std::filesystem::path assetAbs = find_existing_file(reference);
    if (assetAbs.empty()) return reference;

    ensure_index();
    const std::string key = relative_key(project_root_dir(), assetAbs);
    if (const auto it = g_pathToGuid.find(key); it != g_pathToGuid.end()) {
        return asset_reference_from_guid(it->second);
    }

    std::string guid;
    if (!ensure_meta_for_absolute(assetAbs, true, guid)) return reference;
    return asset_reference_from_guid(guid);
}

std::string asset_reference_to_path(const std::string& reference) {
    if (!asset_reference_is_guid(reference)) return reference;
    const std::string guid = asset_guid_from_reference(reference);
    if (guid.empty()) return reference;

    ensure_index();
    const auto it = g_guidToPath.find(guid);
    if (it != g_guidToPath.end()) return it->second;
    return reference;
}

std::filesystem::path asset_guid_meta_path(const std::filesystem::path& assetPath) {
    std::filesystem::path meta = assetPath;
    meta += ".meta";
    return meta;
}

bool asset_guid_is_meta_file(const std::filesystem::path& path) {
    return lower_extension(path) == ".meta";
}

std::string asset_guid_ensure_meta(const std::filesystem::path& assetPath,
                                   bool createIfMissing) {
    std::string guid;
    const std::filesystem::path abs = absolute_for_asset(assetPath);
    if (!ensure_meta_for_absolute(abs, createIfMissing, guid)) return {};
    return guid;
}

std::string asset_guid_for_path(const std::filesystem::path& assetPath,
                                bool createIfMissing) {
    return asset_guid_ensure_meta(assetPath, createIfMissing);
}

void asset_guid_on_file_moved(const std::filesystem::path& oldPath,
                              const std::filesystem::path& newPath) {
    if (oldPath.empty() || newPath.empty()) return;
    std::error_code ec;

    // This hook runs after the asset itself has moved, so only the sidecar is
    // still at the old location. Directories carry their nested .meta files.
    const std::filesystem::path oldMeta = asset_guid_meta_path(oldPath);
    if (std::filesystem::exists(oldMeta, ec)) {
        const std::filesystem::path newMeta = asset_guid_meta_path(newPath);
        std::error_code renameEc;
        std::filesystem::rename(oldMeta, newMeta, renameEc);
        if (renameEc) {
            std::error_code copyEc;
            std::filesystem::copy_file(oldMeta, newMeta,
                std::filesystem::copy_options::overwrite_existing, copyEc);
            if (!copyEc) {
                std::error_code removeEc;
                std::filesystem::remove(oldMeta, removeEc);
            }
        }
    }
    asset_guid_mark_dirty();
}

void asset_guid_on_file_copied(const std::filesystem::path& source,
                               const std::filesystem::path& destination) {
    (void)source;
    if (destination.empty()) return;
    reassign_meta_tree(destination);
    asset_guid_mark_dirty();
}

void asset_guid_on_file_deleted(const std::filesystem::path& path) {
    if (path.empty()) return;
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec)) {
        const std::filesystem::path meta = asset_guid_meta_path(path);
        std::filesystem::remove(meta, ec);
    }
    asset_guid_mark_dirty();
}

void asset_guid_mark_dirty() {
    g_dirty = true;
}

void asset_guid_rebuild() {
    clear_index();
    g_loadedRoot = project_root_dir();
    g_loadedPack = assets_embedded();
    g_dirty = false;
    rebuild_from_disk(g_loadedRoot);
    rebuild_from_pack(g_loadedPack);
}

void asset_guid_generate_missing(const std::filesystem::path& projectRoot) {
    if (projectRoot.empty()) return;
    std::error_code ec;
    const std::filesystem::path assets = projectRoot / "assets";
    if (!std::filesystem::is_directory(assets, ec)) return;

    const std::string previousRoot = project_root_dir();
    if (previousRoot.empty()) set_project_root_dir(projectRoot.string());

    for (auto it = std::filesystem::recursive_directory_iterator(assets, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::filesystem::path path = it->path();
        if (asset_guid_is_meta_file(path)) continue;
        const std::string filename = path.filename().string();
        if (filename.empty() || filename[0] == '.' ||
            filename.rfind("__", 0) == 0) {
            continue;
        }
        std::string guid;
        ensure_meta_for_absolute(path, true, guid);
    }

    asset_guid_mark_dirty();
    asset_guid_rebuild();
}

} // namespace kitsu
