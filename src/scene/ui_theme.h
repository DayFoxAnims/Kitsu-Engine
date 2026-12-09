#pragma once

#include "scene/ui_style.h"

#include <string>

namespace kitsu {

struct CanvasComponent;

// Visual tokens shared by every UI widget of a Canvas. A Canvas may point to
// a .ktheme asset; when it does not, the built-in Dark Fox theme is used.
struct UITheme {
    std::string name = "Dark Fox";

    // Palette
    Vec4 background{0.071f, 0.078f, 0.094f, 1.0f};    // #121418
    Vec4 surface{0.102f, 0.114f, 0.133f, 1.0f};       // #1A1D22
    Vec4 surfaceRaised{0.137f, 0.153f, 0.184f, 1.0f}; // #23272F
    Vec4 border{0.200f, 0.224f, 0.271f, 1.0f};        // #333945
    Vec4 text{0.910f, 0.918f, 0.933f, 1.0f};          // #E8EAEE
    Vec4 textMuted{0.596f, 0.627f, 0.675f, 1.0f};     // #98A0AC
    Vec4 accent{0.910f, 0.530f, 0.231f, 1.0f};        // #E8873B
    Vec4 accentHover{0.957f, 0.620f, 0.310f, 1.0f};   // #F49E4F
    Vec4 accentPressed{0.773f, 0.416f, 0.153f, 1.0f}; // #C56A27
    Vec4 danger{0.878f, 0.322f, 0.322f, 1.0f};
    Vec4 success{0.310f, 0.690f, 0.478f, 1.0f};

    // Optional sprites for the standard widget skins. Empty = solid color
    // with rounded corners using the palette above.
    UISprite panel;
    UISprite button;
    UISprite buttonHover;
    UISprite buttonPressed;
    UISprite input;
    UISprite popup;

    // Metrics
    f32 cornerRadius = 8.0f;
    f32 buttonRadius = 6.0f;
    f32 borderWidth = 1.0f;
    f32 controlHeight = 34.0f;
    f32 fontSize = 16.0f;
    f32 spacing = 8.0f;
    f32 padding = 10.0f;

    // Empty = built-in Roboto Medium.
    std::string fontPath;
};

UITheme ui_theme_dark_fox();
const UITheme& ui_theme_default();

// .ktheme assets are JSON documents. Missing fields keep their defaults.
bool ui_theme_load(const std::string& path, UITheme& out);
bool ui_theme_save(const std::string& path, const UITheme& theme);

// Bumped whenever a theme is saved so renderers can drop cached copies.
u32 ui_theme_revision();
void ui_theme_invalidate_cache();

// Theme assigned to a Canvas. Empty path -> built-in Dark Fox. Themes are
// cached by path and reloaded when a .ktheme is saved from the editor.
const UITheme& theme_for_canvas(const CanvasComponent& canvas);

// Font actually used by text widgets: the widget override, then the Canvas
// theme, then the built-in default (empty string).
std::string ui_theme_font_path(const CanvasComponent* canvas,
                               const std::string& overridePath);

} // namespace kitsu
