#include "editor/icon_cache.h"

#include "core/log.h"
#include "gfx/gl.h"

#include <nanosvg.h>
#include <nanosvgrast.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace kitsu {
namespace {

void invert_rgb(unsigned char* img, int w, int h) {
    const int n = w * h * 4;
    for (int i = 0; i < n; i += 4) {
        img[i + 0] = (unsigned char)(255 - img[i + 0]);
        img[i + 1] = (unsigned char)(255 - img[i + 1]);
        img[i + 2] = (unsigned char)(255 - img[i + 2]);
        // alpha preserved
    }
}

// Some icons are authored black (to be inverted for the dark UI) while newer
// ones are authored white. Only invert the ones that are mostly dark so white
// icons (sun/lamp/omni_light) keep their color instead of turning black.
bool should_invert_dark_icon(const unsigned char* img, int w, int h) {
    double sum = 0.0;
    size_t count = 0;
    const int n = w * h * 4;
    for (int i = 0; i < n; i += 4) {
        if (img[i + 3] < 8) continue; // ignore transparent pixels
        sum += (double)img[i + 0] + (double)img[i + 1] + (double)img[i + 2];
        count += 3;
    }
    if (count == 0) return false;
    return (sum / (double)count) < 128.0;
}

unsigned int upload_rgba(const unsigned char* img, int w, int h) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glBindTexture(GL_TEXTURE_2D, 0);
    return (unsigned int)tex;
}

} // namespace

unsigned int icon_cache_load_svg(IconCache& cache, const std::filesystem::path& svgPath, int size) {
    if (cache.rasterizer == nullptr || size <= 0) return 0;

    NSVGimage* image = nsvgParseFromFile(svgPath.string().c_str(), "px", 96.0f);
    if (image == nullptr) {
        log::warn("No se pudo cargar SVG: %s", svgPath.string().c_str());
        return 0;
    }

    const float scale = std::min((float)size / image->width, (float)size / image->height);
    const int w = size;
    const int h = size;
    const float imgW = image->width * scale;
    const float imgH = image->height * scale;
    const float tx = ((float)w - imgW) * 0.5f;
    const float ty = ((float)h - imgH) * 0.5f;

    std::vector<unsigned char> pixels((size_t)w * (size_t)h * 4, 0);
    nsvgRasterize((NSVGrasterizer*)cache.rasterizer, image, tx, ty, scale,
                  pixels.data(), w, h, w * 4);
    nsvgDelete(image);

    if (should_invert_dark_icon(pixels.data(), w, h)) {
        invert_rgb(pixels.data(), w, h);
    }
    return upload_rgba(pixels.data(), w, h);
}

bool icon_cache_init(IconCache& cache, const std::filesystem::path& iconsDir, int size) {
    icon_cache_shutdown(cache);
    cache.rasterizer = nsvgCreateRasterizer();
    cache.iconSize = size;
    cache.initialized = cache.rasterizer != nullptr;
    if (!cache.initialized) return false;

    if (!std::filesystem::exists(iconsDir)) {
        log::warn("Directorio de iconos no existe: %s", iconsDir.string().c_str());
        return true;
    }

    for (const auto& entry : std::filesystem::directory_iterator(iconsDir)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != ".svg") continue;
        const std::string key = entry.path().stem().string();
        unsigned int tex = icon_cache_load_svg(cache, entry.path(), size);
        if (tex != 0) {
            cache.textures[key] = tex;
        }
    }

    log::info("IconCache: %zu iconos cargados desde %s",
              cache.textures.size(), iconsDir.string().c_str());
    return true;
}

void icon_cache_shutdown(IconCache& cache) {
    for (auto& [k, tex] : cache.textures) {
        if (tex != 0) {
            GLuint t = (GLuint)tex;
            glDeleteTextures(1, &t);
        }
    }
    cache.textures.clear();
    if (cache.rasterizer != nullptr) {
        nsvgDeleteRasterizer((NSVGrasterizer*)cache.rasterizer);
        cache.rasterizer = nullptr;
    }
    cache.initialized = false;
}

unsigned int icon_cache_get(const IconCache& cache, const std::string& key) {
    auto it = cache.textures.find(key);
    return it == cache.textures.end() ? 0 : it->second;
}

unsigned int icon_cache_get_file_icon(const IconCache& cache,
                                      const std::filesystem::path& path,
                                      bool isDirectory) {
    if (isDirectory) {
        unsigned int tex = icon_cache_get(cache, "folder");
        return tex;
    }

    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });

    if (ext == ".c" || ext == ".h") {
        if (unsigned int t = icon_cache_get(cache, "lang_c")) return t;
    } else if (ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".hpp" || ext == ".hxx") {
        if (unsigned int t = icon_cache_get(cache, "lang_cpp")) return t;
    } else if (ext == ".json" || ext == ".kproj" || ext == ".kscene" ||
               ext == ".ktheme") {
        if (unsigned int t = icon_cache_get(cache, "lang_json")) return t;
    } else if (ext == ".lua") {
        if (unsigned int t = icon_cache_get(cache, "lang_lua")) return t;
    }

    unsigned int tex = icon_cache_get(cache, "file");
    return tex;
}

} // namespace kitsu
