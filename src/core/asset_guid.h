#pragma once

#include <filesystem>
#include <string>

namespace kitsu {

// GUID-backed asset references. Assets keep a sibling "<file>.meta" file with
// a stable UUID. Scenes/materials store "guid:<uuid>" instead of a path, and
// resolve it back to the current path when loading. Plain paths remain valid
// for old projects and as a fallback when a .meta file is missing.
bool asset_reference_is_guid(const std::string& reference);
std::string asset_reference_from_guid(const std::string& guid);
std::string asset_guid_from_reference(const std::string& reference);

// Converts a path reference to "guid:<uuid>" when the file exists. Creates the
// .meta file on demand. Returns the input unchanged when it cannot resolve.
std::string asset_reference_to_guid(const std::string& reference);

// Converts a "guid:<uuid>" reference back to a project-relative path. Returns
// the input unchanged when it is not a GUID or the GUID is unknown.
std::string asset_reference_to_path(const std::string& reference);

std::filesystem::path asset_guid_meta_path(const std::filesystem::path& assetPath);
bool asset_guid_is_meta_file(const std::filesystem::path& path);

// Ensures `assetPath` has a .meta file and returns its GUID (empty on error).
std::string asset_guid_ensure_meta(const std::filesystem::path& assetPath,
                                   bool createIfMissing = true);
std::string asset_guid_for_path(const std::filesystem::path& assetPath,
                                bool createIfMissing = true);

// Editor lifecycle hooks. Keep the .meta next to the asset through rename,
// copy and delete, and refresh the in-memory index.
void asset_guid_on_file_moved(const std::filesystem::path& oldPath,
                              const std::filesystem::path& newPath);
void asset_guid_on_file_copied(const std::filesystem::path& source,
                               const std::filesystem::path& destination);
void asset_guid_on_file_deleted(const std::filesystem::path& path);
void asset_guid_mark_dirty();

// Rebuilds the GUID index from disk and/or the embedded pack.
void asset_guid_rebuild();
// Generates .meta files for assets that do not have one yet. Editor only.
void asset_guid_generate_missing(const std::filesystem::path& projectRoot);

} // namespace kitsu
