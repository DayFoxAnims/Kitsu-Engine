#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace kitsu {

class Scene;

// Rewrites a single asset reference (path string) from oldPath to newPath,
// keeping its original style (absolute, project-relative, assets/... or bare
// script name). Returns nullopt when the reference is unrelated.
std::optional<std::string> remap_asset_reference(
    const std::string& reference,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath);

// Maps an absolute/relative path that lives under oldPath to the same location
// under newPath. Returns the input unchanged otherwise.
std::filesystem::path remap_asset_path(
    const std::filesystem::path& path,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath);

// Rewrites asset references inside a JSON document (scene/material) from
// oldPath to newPath. Paths may be absolute, project-relative or script-style
// ("assets/...", "foo.lua").
bool remap_json_text(std::string& jsonText,
                     const std::filesystem::path& projectRoot,
                     const std::filesystem::path& oldPath,
                     const std::filesystem::path& newPath);

// Rewrites references in every .kscene/.kmat under <root>/assets, plus
// project_settings.json and any .kproj at the project root.
void remap_asset_files(const std::filesystem::path& projectRoot,
                       const std::filesystem::path& oldPath,
                       const std::filesystem::path& newPath);

// Rewrites references in the live scene (materials + scripts).
bool remap_scene_asset_references(Scene& scene,
                                  const std::filesystem::path& projectRoot,
                                  const std::filesystem::path& oldPath,
                                  const std::filesystem::path& newPath);

} // namespace kitsu
