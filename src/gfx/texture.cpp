#include "gfx/texture.h"

#include "core/asset_pack.h"
#include "core/log.h"
#include "platform/paths.h"

#include <stb_image.h>

#include <cstdint>
#include <vector>

namespace kitsu {
namespace {

std::string normalize_tex_path(std::string p) {
    for (char& c : p) if (c == '\\') c = '/';
    while (p.rfind("./", 0) == 0) p = p.substr(2);
    return p;
}

TextureSettings settings_from_ref(const TextureRef& ref) {
    TextureSettings s;
    s.filter = ref.filter;
    s.wrap = ref.wrap;
    s.compression = ref.compression;
    return s;
}

} // namespace

size_t TextureCache::CacheKeyHash::operator()(const CacheKey& k) const {
    size_t h = std::hash<std::string>{}(k.path);
    auto mix = [&](size_t v) {
        h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    };
    mix((size_t)k.settings.filter);
    mix((size_t)k.settings.wrap);
    mix((size_t)k.settings.compression);
    return h;
}

bool TextureCache::init() {
    if (ready_) return true;
    stbi_set_flip_vertically_on_load(1);
    white_ = create_solid(255, 255, 255, 255);
    black_ = create_solid(0, 0, 0, 255);
    flatNormal_ = create_solid(128, 128, 255, 255);
    ready_ = white_ != 0;
    return ready_;
}

void TextureCache::shutdown() {
    for (auto& [k, t] : cache_) {
        if (t.handle) glDeleteTextures(1, &t.handle);
    }
    cache_.clear();
    if (white_) { glDeleteTextures(1, &white_); white_ = 0; }
    if (black_) { glDeleteTextures(1, &black_); black_ = 0; }
    if (flatNormal_) { glDeleteTextures(1, &flatNormal_); flatNormal_ = 0; }
    ready_ = false;
}

GLuint TextureCache::white() { if (!ready_) init(); return white_; }
GLuint TextureCache::black() { if (!ready_) init(); return black_; }
GLuint TextureCache::flatNormal() { if (!ready_) init(); return flatNormal_; }

GLuint TextureCache::create_solid(u8 r, u8 g, u8 b, u8 a) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (!tex) return 0;
    const u8 px[4] = {r, g, b, a};
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

void TextureCache::apply_settings(GLuint handle, const TextureSettings& settings) {
    if (!handle) return;
    glBindTexture(GL_TEXTURE_2D, handle);

    GLint minFilter = GL_LINEAR_MIPMAP_LINEAR;
    GLint magFilter = GL_LINEAR;
    switch (settings.filter) {
        case TextureFilter::Point:
            minFilter = GL_NEAREST_MIPMAP_NEAREST;
            magFilter = GL_NEAREST;
            break;
        case TextureFilter::Bilinear:
            minFilter = GL_LINEAR_MIPMAP_NEAREST;
            magFilter = GL_LINEAR;
            break;
        case TextureFilter::Trilinear:
        default:
            minFilter = GL_LINEAR_MIPMAP_LINEAR;
            magFilter = GL_LINEAR;
            break;
    }

    GLint wrap = GL_REPEAT;
    switch (settings.wrap) {
        case TextureWrap::Clamp: wrap = GL_CLAMP_TO_EDGE; break;
        case TextureWrap::Mirror: wrap = GL_MIRRORED_REPEAT; break;
        case TextureWrap::Repeat:
        default: wrap = GL_REPEAT; break;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
}

TextureCache::CacheKey TextureCache::make_key(const std::string& path, const TextureSettings& settings) const {
    CacheKey k;
    k.path = normalize_tex_path(path);
    k.settings = settings;
    return k;
}

GLuint TextureCache::load_texture(const std::string& path, bool /*srgb*/, const TextureSettings& settings) {
    int w = 0, h = 0, ch = 0;
    stbi_uc* pixels = nullptr;
    std::filesystem::file_time_type mtime{};

    // Try embedded pack first.
    if (const AssetPack* pack = assets_embedded()) {
        const std::string key = asset_pack_normalize_key(path);
        if (asset_pack_has(*pack, key)) {
            std::vector<u8> bytes;
            if (asset_pack_read_bytes(*pack, key, bytes) && !bytes.empty()) {
                pixels = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &ch, 4);
            }
        }
    }

    if (!pixels) {
        std::error_code ec;
        const std::string fsPath = resolve_asset_path(path);
        if (std::filesystem::exists(fsPath, ec)) {
            mtime = std::filesystem::last_write_time(fsPath, ec);
            pixels = stbi_load(fsPath.c_str(), &w, &h, &ch, 4);
        }
    }

    if (!pixels) {
        log::warn("TextureCache: no se pudo cargar '%s'", path.c_str());
        return 0;
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    apply_settings(tex, settings);
    glBindTexture(GL_TEXTURE_2D, 0);
    stbi_image_free(pixels);

    Texture2D t;
    t.handle = tex; t.width = w; t.height = h; t.channels = 4; t.path = path; t.mtime = mtime; t.settings = settings;
    cache_[make_key(path, settings)] = t;
    return tex;
}

GLuint TextureCache::get(const std::string& path) {
    TextureRef ref;
    ref.path = path;
    return get(ref);
}

GLuint TextureCache::get(const TextureRef& ref) {
    if (!ready_) init();
    if (ref.path.empty()) return white_;
    const TextureSettings settings = settings_from_ref(ref);
    const CacheKey key = make_key(ref.path, settings);
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        // A cached entry with handle 0 is a failed load. Never return the
        // OpenGL name 0 (sampling it yields black); fall back to white.
        return it->second.handle != 0 ? it->second.handle : white_;
    }
    GLuint tex = load_texture(ref.path, true, settings);
    if (!tex) {
        Texture2D missing;
        missing.path = ref.path;
        missing.settings = settings;
        cache_[key] = missing; // negative cache; retried in reload_if_changed
        return white_;
    }
    return tex;
}

bool TextureCache::info(const TextureRef& ref, Texture2D& out) {
    get(ref); // ensure the texture is loaded/attempted
    const TextureSettings settings = settings_from_ref(ref);
    const CacheKey key = make_key(ref.path, settings);
    auto it = cache_.find(key);
    if (it == cache_.end() || it->second.handle == 0) return false;
    out = it->second;
    return true;
}

u32 TextureCache::reload_if_changed() {    if (!ready_) return 0;
    u32 count = 0;
    for (auto& [k, t] : cache_) {
        if (t.path.empty()) continue;
        std::error_code ec;
        const std::string fsPath = resolve_asset_path(t.path);
        if (!std::filesystem::exists(fsPath, ec)) continue;
        auto mt = std::filesystem::last_write_time(fsPath, ec);
        if (ec) continue;
        // Skip valid entries whose file did not change; retry failed ones.
        if (t.handle != 0 && mt == t.mtime) continue;

        int w = 0, h = 0, ch = 0;
        stbi_uc* pixels = stbi_load(fsPath.c_str(), &w, &h, &ch, 4);
        if (!pixels) continue;

        const bool created = t.handle == 0;
        if (created) glGenTextures(1, &t.handle);
        glBindTexture(GL_TEXTURE_2D, t.handle);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        apply_settings(t.handle, t.settings);
        glBindTexture(GL_TEXTURE_2D, 0);
        stbi_image_free(pixels);
        t.mtime = mt; t.width = w; t.height = h; t.channels = 4; count++;
    }
    return count;
}

} // namespace kitsu
