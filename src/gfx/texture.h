#pragma once

#include "core/types.h"
#include "gfx/gl.h"
#include "gfx/material.h"

#include <filesystem>
#include <string>
#include <unordered_map>

namespace kitsu {

struct TextureSettings {
    TextureFilter filter = TextureFilter::Trilinear;
    TextureWrap wrap = TextureWrap::Repeat;
    TextureCompression compression = TextureCompression::Default;

    bool operator==(const TextureSettings&) const = default;
};

struct Texture2D {
    GLuint handle = 0;
    int width = 0;
    int height = 0;
    int channels = 0;
    std::string path;
    std::filesystem::file_time_type mtime{};
    TextureSettings settings{};
};

class TextureCache {
public:
    bool init();
    void shutdown();

    // Returns a texture handle (0 on failure). Caches by normalized path.
    GLuint get(const std::string& path);
    GLuint get(const TextureRef& ref);
    // Metadata (size, path) of a texture, loading it when needed.
    bool info(const TextureRef& ref, Texture2D& out);
    GLuint white();
    GLuint black();
    GLuint flatNormal();

    // Reload textures whose mtime changed. Returns number reloaded.
    u32 reload_if_changed();

private:
    struct CacheKey {
        std::string path;
        TextureSettings settings{};
        bool operator==(const CacheKey&) const = default;
    };
    struct CacheKeyHash {
        size_t operator()(const CacheKey& k) const;
    };

    GLuint load_texture(const std::string& path, bool srgb, const TextureSettings& settings);
    void apply_settings(GLuint handle, const TextureSettings& settings);
    CacheKey make_key(const std::string& path, const TextureSettings& settings) const;
    GLuint create_solid(u8 r, u8 g, u8 b, u8 a);

    std::unordered_map<CacheKey, Texture2D, CacheKeyHash> cache_;
    GLuint white_ = 0;
    GLuint black_ = 0;
    GLuint flatNormal_ = 0;
    bool ready_ = false;
};

} // namespace kitsu
