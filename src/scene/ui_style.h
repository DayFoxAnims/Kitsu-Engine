#pragma once

#include "core/math.h"
#include "gfx/material.h"

#include <string>

namespace kitsu {

// How a UI sprite is mapped onto its rect.
//   Simple: stretch the whole texture.
//   Sliced: 9-slice using the border values (corners keep their size).
//   Tiled:  repeat the texture across the rect.
//   Filled: clip the texture by fillAmount (bars, radial gauges).
enum class UIDrawType : u8 {
    Simple = 0,
    Sliced = 1,
    Tiled = 2,
    Filled = 3,
};

enum class UIFillDirection : u8 {
    Horizontal = 0,        // left -> right
    Vertical = 1,          // bottom -> top
    Radial90 = 2,
    Radial180 = 3,
    Radial360 = 4,
};

// Texture + tint + mapping rules. An empty texturePath renders `tint` as a
// solid rounded rect (the dark-fox fallback), so every widget works with
// either a color or a sprite without extra components.
struct UISprite {
    std::string texturePath;          // project-relative path or GUID
    Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    Vec4 uvRect{0.0f, 0.0f, 1.0f, 1.0f}; // x, y, width, height in 0..1
    TextureFilter filter = TextureFilter::Bilinear;
    TextureWrap wrap = TextureWrap::Clamp;
    UIDrawType drawType = UIDrawType::Simple;
    f32 borderLeft = 0.0f;   // 9-slice borders, in source pixels
    f32 borderRight = 0.0f;
    f32 borderTop = 0.0f;
    f32 borderBottom = 0.0f;
    bool fillCenter = true;  // Sliced only
    f32 fillAmount = 1.0f;   // Filled only, 0..1
    UIFillDirection fillDirection = UIFillDirection::Horizontal;
    bool preserveAspect = false;

    bool has_texture() const { return !texturePath.empty(); }
};

enum class UITextAlign : u8 { Left = 0, Center = 1, Right = 2 };
enum class UIVerticalAlign : u8 { Top = 0, Middle = 1, Bottom = 2 };

// Text style. The font is resolved as: fontPath -> Canvas theme font ->
// built-in default (Roboto Medium shipped with the engine).
struct UITextStyle {
    std::string text = "Label";
    std::string fontPath;
    f32 fontSize = 16.0f;
    Vec4 color{0.91f, 0.91f, 0.93f, 1.0f};
    UITextAlign align = UITextAlign::Left;
    UIVerticalAlign verticalAlign = UIVerticalAlign::Middle;
    bool wordWrap = true;
    f32 lineSpacing = 1.0f;
    bool bestFit = false;
    f32 minFontSize = 8.0f;
    f32 maxFontSize = 64.0f;
};

} // namespace kitsu
