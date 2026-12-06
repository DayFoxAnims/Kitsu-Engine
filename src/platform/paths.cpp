#include "platform/paths.h"

#include "core/asset_guid.h"

#include <SDL.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace kitsu {
namespace {

std::string g_projectRoot;

} // namespace

std::string assets_dir() {
    std::string base;
    char* basePath = SDL_GetBasePath();
    if (basePath != nullptr) {
        base = basePath;
        SDL_free(basePath);
    }

    const std::string candidates[] = {
        base + "assets/",
        std::string(KITSU_SOURCE_DIR) + "/assets/",
    };

    for (const std::string& candidate : candidates) {
        const std::string probe = candidate + "shaders/grid.vert";
        std::FILE* file = std::fopen(probe.c_str(), "rb");
        if (file != nullptr) {
            std::fclose(file);
            return candidate;
        }
    }

    return candidates[0];
}

void set_project_root_dir(const std::string& path) {
    g_projectRoot = path;
    while (!g_projectRoot.empty() &&
           (g_projectRoot.back() == '/' || g_projectRoot.back() == '\\')) {
        g_projectRoot.pop_back();
    }
}

const std::string& project_root_dir() {
    return g_projectRoot;
}

std::string resolve_asset_path(const std::string& path) {
    if (path.empty()) return path;

    // GUID references are resolved through their .meta file first.
    if (asset_reference_is_guid(path)) {
        const std::string resolved = asset_reference_to_path(path);
        if (resolved == path) return path;
        return resolve_asset_path(resolved);
    }

    std::error_code ec;
    const std::filesystem::path given(path);
    if (std::filesystem::exists(given, ec)) return path;
    if (given.is_absolute()) return path;

    const std::string root = project_root_dir();
    if (!root.empty()) {
        const std::filesystem::path base(root);
        // Project-relative path (e.g. "assets/textures/foo.png").
        std::filesystem::path candidate = base / given;
        if (std::filesystem::exists(candidate, ec)) return candidate.string();
        // Legacy paths saved with the project folder as first component
        // (e.g. "Test/assets/textures/foo.png").
        candidate = base.parent_path() / given;
        if (std::filesystem::exists(candidate, ec)) return candidate.string();
    }

    // Fall back to the engine assets directory for paths like "textures/foo.png".
    static const std::string engineAssetsPath = assets_dir();
    std::filesystem::path candidate = std::filesystem::path(engineAssetsPath) / given;
    if (std::filesystem::exists(candidate, ec)) return candidate.string();

    return path;
}

} // namespace kitsu
