#pragma once

#include "core/math.h"
#include "core/types.h"
#include "gfx/gl.h"
#include "scene/ui_layout.h"
#include "scene/ui_style.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {

struct UIFontGlyph {
    f32 x0 = 0.0f; // quad edges relative to the pen, y down from baseline
    f32 y0 = 0.0f;
    f32 x1 = 0.0f;
    f32 y1 = 0.0f;
    f32 u0 = 0.0f;
    f32 v0 = 0.0f;
    f32 u1 = 0.0f;
    f32 v1 = 0.0f;
    f32 advance = 0.0f;
};

// Glyph atlas for one font file at one pixel size (ASCII + Latin-1).
struct UIFontAtlas {
    GLuint texture = 0;
    int width = 0;
    int height = 0;
    f32 pixelHeight = 0.0f;
    f32 ascent = 0.0f;
    f32 descent = 0.0f;
    f32 lineGap = 0.0f;
    std::unordered_map<u32, UIFontGlyph> glyphs;
    u32 fallback = '?';
};

struct UITextQuad {
    Vec2 min;
    Vec2 max;
    Vec2 uvMin;
    Vec2 uvMax;
};

// Owns the GPU atlases for every font/size used by the UI.
class UIFontCache {
public:
    void init();
    void shutdown();

    // Empty `fontPath` uses the built-in default font.
    const UIFontAtlas* get(const std::string& fontPath, f32 pixelSize);

    const std::string& default_font() const { return defaultFont_; }
    void set_default_font(const std::string& path) { defaultFont_ = path; }

private:
    struct Key {
        std::string path;
        int size = 0;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        size_t operator()(const Key& key) const;
    };

    UIFontAtlas* build(const std::string& path, int size);
    const std::vector<u8>* font_file(const std::string& path);

    std::unordered_map<Key, UIFontAtlas, KeyHash> cache_;
    std::unordered_map<std::string, std::vector<u8>> fileCache_;
    std::string defaultFont_;
    bool ready_ = false;
};

// Width of a single line of text in UI pixels.
f32 ui_text_width(const UIFontAtlas& font, const std::string& text);

// Lays out UTF-8 text inside `box` (UI space, y up) and emits one quad per
// visible glyph. Handles newlines, word wrap, alignment and vertical align.
void ui_text_layout(const UIFontAtlas& font,
                    const std::string& text,
                    const UIRect& box,
                    UITextAlign align,
                    UIVerticalAlign verticalAlign,
                    bool wordWrap,
                    f32 lineSpacing,
                    std::vector<UITextQuad>& out);

} // namespace kitsu
