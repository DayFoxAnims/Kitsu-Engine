#include "gfx/ui_font.h"

#include "core/asset_pack.h"
#include "core/log.h"
#include "platform/paths.h"

// The engine ships stb_truetype inside third_party/imgui. Compile a private
// copy here (STBTT_STATIC) so it never clashes with ImGui's own symbols.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imgui/imstb_truetype.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kitsu {
namespace {

constexpr int kFirstChar = 32;
constexpr int kCharCount = 224; // ASCII + Latin-1 (Spanish accents included)
constexpr int kAtlasSize = 1024;

u32 utf8_decode(const char*& cursor, const char* end) {
    if (cursor >= end) return 0;
    const unsigned char lead = (unsigned char)*cursor++;
    if (lead < 0x80) return lead;
    int extra = 0;
    u32 code = 0;
    if ((lead & 0xE0) == 0xC0) { extra = 1; code = lead & 0x1F; }
    else if ((lead & 0xF0) == 0xE0) { extra = 2; code = lead & 0x0F; }
    else if ((lead & 0xF8) == 0xF0) { extra = 3; code = lead & 0x07; }
    else return '?';
    for (int i = 0; i < extra && cursor < end; ++i) {
        const unsigned char next = (unsigned char)*cursor;
        if ((next & 0xC0) != 0x80) break;
        code = (code << 6) | (next & 0x3F);
        ++cursor;
    }
    return code;
}

const UIFontGlyph* find_glyph(const UIFontAtlas& font, u32 code) {
    auto it = font.glyphs.find(code);
    if (it != font.glyphs.end()) return &it->second;
    it = font.glyphs.find(font.fallback);
    return it != font.glyphs.end() ? &it->second : nullptr;
}

f32 measure_line(const UIFontAtlas& font, const std::string& line) {
    const char* cursor = line.data();
    const char* end = cursor + line.size();
    f32 width = 0.0f;
    while (cursor < end) {
        const u32 code = utf8_decode(cursor, end);
        if (code == 0) break;
        if (const UIFontGlyph* glyph = find_glyph(font, code)) {
            width += glyph->advance;
        } else {
            width += font.pixelHeight * 0.5f;
        }
    }
    return width;
}

// Splits on '\n' and greedily wraps each paragraph to `maxWidth`.
std::vector<std::string> wrap_text(const UIFontAtlas& font,
                                  const std::string& text,
                                  f32 maxWidth,
                                  bool wordWrap) {
    std::vector<std::string> lines;
    std::string paragraph;
    const auto flush_paragraph = [&]() {
        if (!wordWrap || maxWidth <= 0.0f ||
            measure_line(font, paragraph) <= maxWidth) {
            lines.push_back(paragraph);
            paragraph.clear();
            return;
        }
        std::string current;
        std::string word;
        const auto flush_word = [&]() {
            if (word.empty()) return;
            const std::string candidate =
                current.empty() ? word : current + word;
            if (!current.empty() && measure_line(font, candidate) > maxWidth) {
                lines.push_back(current);
                current = word;
            } else if (current.empty() &&
                       measure_line(font, word) > maxWidth) {
                // A single word wider than the box: break by characters.
                std::string chunk;
                const char* cursor = word.data();
                const char* end = cursor + word.size();
                while (cursor < end) {
                    const char* start = cursor;
                    const u32 code = utf8_decode(cursor, end);
                    if (code == 0) break;
                    const std::string piece(start, cursor);
                    if (!chunk.empty() &&
                        measure_line(font, chunk + piece) > maxWidth) {
                        lines.push_back(chunk);
                        chunk.clear();
                    }
                    chunk += piece;
                }
                current = chunk;
            } else {
                current = candidate;
            }
            word.clear();
        };
        for (char c : paragraph) {
            if (c == ' ') {
                flush_word();
                current += ' ';
            } else {
                word += c;
            }
        }
        flush_word();
        if (!current.empty()) lines.push_back(current);
        paragraph.clear();
    };

    for (char c : text) {
        if (c == '\n') {
            flush_paragraph();
        } else {
            paragraph += c;
        }
    }
    flush_paragraph();
    if (lines.empty()) lines.push_back(std::string());
    return lines;
}

} // namespace

size_t UIFontCache::KeyHash::operator()(const Key& key) const {
    size_t h = std::hash<std::string>{}(key.path);
    h ^= (size_t)key.size + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
}

void UIFontCache::init() {
    if (ready_) return;
    defaultFont_ = assets_dir() + "fonts/Roboto-Medium.ttf";
    ready_ = true;
}

void UIFontCache::shutdown() {
    for (auto& [key, atlas] : cache_) {
        (void)key;
        if (atlas.texture != 0) glDeleteTextures(1, &atlas.texture);
    }
    cache_.clear();
    fileCache_.clear();
    ready_ = false;
}

const std::vector<u8>* UIFontCache::font_file(const std::string& path) {
    auto it = fileCache_.find(path);
    if (it != fileCache_.end()) return &it->second;

    std::vector<u8> bytes;
    // Exported games may embed assets in a pack instead of loose files.
    if (const AssetPack* pack = assets_embedded()) {
        const std::string key = asset_pack_normalize_key(path);
        if (asset_pack_read_bytes(*pack, key, bytes) && !bytes.empty()) {
            return &(fileCache_[path] = std::move(bytes));
        }
        bytes.clear();
    }

    const std::string resolved = resolve_asset_path(path);
    FILE* file = std::fopen(resolved.c_str(), "rb");
    if (file == nullptr) {
        log::warn("No se pudo abrir la fuente: %s", path.c_str());
        return nullptr;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size > 0) {
        bytes.resize((size_t)size);
        if (std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
            bytes.clear();
        }
    }
    std::fclose(file);
    if (bytes.empty()) return nullptr;
    return &(fileCache_[path] = std::move(bytes));
}

const UIFontAtlas* UIFontCache::get(const std::string& fontPath,
                                   f32 pixelSize) {
    if (!ready_) init();
    std::string path = fontPath.empty() ? defaultFont_ : fontPath;
    if (path.empty()) return nullptr;
    const int size = std::clamp((int)std::lround(pixelSize), 6, 200);
    const Key key{path, size};
    auto it = cache_.find(key);
    if (it != cache_.end()) return &it->second;
    UIFontAtlas* atlas = build(path, size);
    return atlas;
}

UIFontAtlas* UIFontCache::build(const std::string& path, int size) {
    const std::vector<u8>* bytes = font_file(path);
    if (bytes == nullptr) return nullptr;

    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, bytes->data(),
                       stbtt_GetFontOffsetForIndex(bytes->data(), 0))) {
        log::warn("Fuente invalida: %s", path.c_str());
        return nullptr;
    }

    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    const f32 scale = stbtt_ScaleForPixelHeight(&info, (f32)size);

    std::vector<u8> bitmap((size_t)kAtlasSize * kAtlasSize, 0);
    std::array<stbtt_packedchar, kCharCount> packed{};
    stbtt_pack_context context;
    if (!stbtt_PackBegin(&context, bitmap.data(), kAtlasSize, kAtlasSize, 0,
                        1, nullptr)) {
        return nullptr;
    }
    if (size <= 32) stbtt_PackSetOversampling(&context, 2, 2);
    const int baked = stbtt_PackFontRange(&context, bytes->data(), 0,
                                         (f32)size, kFirstChar, kCharCount,
                                         packed.data());
    stbtt_PackEnd(&context);
    if (baked == 0) {
        log::warn("No se pudo empaquetar la fuente %s a %d px", path.c_str(),
                  size);
        return nullptr;
    }

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kAtlasSize, kAtlasSize, 0, GL_RED,
                 GL_UNSIGNED_BYTE, bitmap.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    UIFontAtlas atlas;
    atlas.texture = texture;
    atlas.width = kAtlasSize;
    atlas.height = kAtlasSize;
    atlas.pixelHeight = (f32)size;
    atlas.ascent = (f32)ascent * scale;
    atlas.descent = (f32)descent * scale;
    atlas.lineGap = (f32)lineGap * scale;

    for (int i = 0; i < kCharCount; ++i) {
        const u32 code = (u32)(kFirstChar + i);
        const stbtt_packedchar& bakedChar = packed[(size_t)i];
        if (bakedChar.x1 <= bakedChar.x0 || bakedChar.y1 <= bakedChar.y0) {
            // Whitespace and unmapped glyphs still advance the pen.
            UIFontGlyph glyph;
            glyph.advance = bakedChar.xadvance;
            atlas.glyphs[code] = glyph;
            continue;
        }
        stbtt_aligned_quad quad;
        f32 xpos = 0.0f, ypos = 0.0f;
        stbtt_GetPackedQuad(packed.data(), kAtlasSize, kAtlasSize, i, &xpos,
                           &ypos, &quad, 0);
        UIFontGlyph glyph;
        glyph.x0 = quad.x0;
        glyph.y0 = quad.y0;
        glyph.x1 = quad.x1;
        glyph.y1 = quad.y1;
        glyph.u0 = quad.s0;
        glyph.v0 = quad.t0;
        glyph.u1 = quad.s1;
        glyph.v1 = quad.t1;
        glyph.advance = bakedChar.xadvance;
        atlas.glyphs[code] = glyph;
    }

    const Key key{path, size};
    return &(cache_[key] = std::move(atlas));
}

f32 ui_text_width(const UIFontAtlas& font, const std::string& text) {
    f32 width = 0.0f;
    for (const std::string& line : wrap_text(font, text, 0.0f, false)) {
        width = std::max(width, measure_line(font, line));
    }
    return width;
}

void ui_text_layout(const UIFontAtlas& font,
                    const std::string& text,
                    const UIRect& box,
                    UITextAlign align,
                    UIVerticalAlign verticalAlign,
                    bool wordWrap,
                    f32 lineSpacing,
                    std::vector<UITextQuad>& out) {
    const std::vector<std::string> lines =
        wrap_text(font, text, box.size().x, wordWrap);
    const f32 lineHeight =
        (font.ascent - font.descent + font.lineGap) *
        std::max(lineSpacing, 0.01f);
    const f32 totalHeight = lineHeight * (f32)lines.size();

    f32 baseline = 0.0f;
    switch (verticalAlign) {
    case UIVerticalAlign::Top:
        baseline = box.max.y - font.ascent;
        break;
    case UIVerticalAlign::Middle:
        baseline = box.center().y + totalHeight * 0.5f - font.ascent;
        break;
    case UIVerticalAlign::Bottom:
        baseline = box.min.y + totalHeight - font.ascent;
        break;
    }

    for (const std::string& line : lines) {
        const f32 lineWidth = measure_line(font, line);
        f32 x = box.min.x;
        if (align == UITextAlign::Center) x += (box.size().x - lineWidth) * 0.5f;
        else if (align == UITextAlign::Right) x += box.size().x - lineWidth;

        const char* cursor = line.data();
        const char* end = cursor + line.size();
        while (cursor < end) {
            const u32 code = utf8_decode(cursor, end);
            if (code == 0) break;
            const UIFontGlyph* glyph = find_glyph(font, code);
            if (glyph == nullptr) {
                x += font.pixelHeight * 0.5f;
                continue;
            }
            if (glyph->x1 > glyph->x0 && glyph->y1 > glyph->y0) {
                UITextQuad quad;
                // stb positions grow downward from the baseline; UI space is
                // y-up, so the vertical extents are mirrored. The glyph atlas
                // is stored top-down, so V is flipped as well.
                quad.min = Vec2(x + glyph->x0, baseline - glyph->y1);
                quad.max = Vec2(x + glyph->x1, baseline - glyph->y0);
                quad.uvMin = Vec2(glyph->u0, glyph->v1);
                quad.uvMax = Vec2(glyph->u1, glyph->v0);
                out.push_back(quad);
            }
            x += glyph->advance;
        }
        baseline -= lineHeight;
    }
}

} // namespace kitsu
