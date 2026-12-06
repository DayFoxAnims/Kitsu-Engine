#pragma once

#include "core/types.h"

#include <filesystem>
#include <string>
#include <unordered_map>

namespace kitsu {

struct IconCache {
    std::unordered_map<std::string, unsigned int> textures; // key -> GL texture
    void* rasterizer = nullptr; // NSVGrasterizer*
    int iconSize = 64;
    bool initialized = false;
};

bool icon_cache_init(IconCache& cache, const std::filesystem::path& iconsDir, int size = 64);
void icon_cache_shutdown(IconCache& cache);
unsigned int icon_cache_get(const IconCache& cache, const std::string& key);
unsigned int icon_cache_get_file_icon(const IconCache& cache, const std::filesystem::path& path, bool isDirectory);

// Helper: load and rasterize an SVG file into a GL texture. Dark icons are
// inverted (black->white) for the dark UI; light icons keep their color.
// Alpha is preserved in both cases.
unsigned int icon_cache_load_svg(IconCache& cache, const std::filesystem::path& svgPath, int size);

} // namespace kitsu
