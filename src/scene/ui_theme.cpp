#include "scene/ui_theme.h"

#include "core/asset_pack.h"
#include "core/log.h"
#include "platform/paths.h"
#include "scene/components.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>

namespace kitsu {
namespace {

using json = nlohmann::json;

u32 g_themeRevision = 1;

json vec4_to_json(const Vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }

Vec4 vec4_from_json(const json& j, const Vec4& def = Vec4(1.0f)) {
    if (!j.is_array() || j.size() < 4) return def;
    return Vec4(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(),
                j[3].get<f32>());
}

json sprite_to_json(const UISprite& s) {
    return {
        {"texture", s.texturePath},
        {"tint", vec4_to_json(s.tint)},
        {"uvRect", vec4_to_json(s.uvRect)},
        {"filter", (int)s.filter},
        {"wrap", (int)s.wrap},
        {"drawType", (int)s.drawType},
        {"border", json::array({s.borderLeft, s.borderRight, s.borderTop,
                               s.borderBottom})},
        {"fillCenter", s.fillCenter},
        {"fillAmount", s.fillAmount},
        {"fillDirection", (int)s.fillDirection},
        {"preserveAspect", s.preserveAspect},
    };
}

UISprite sprite_from_json(const json& j, UISprite def = UISprite{}) {
    if (!j.is_object()) return def;
    def.texturePath = j.value("texture", def.texturePath);
    def.tint = vec4_from_json(j.value("tint", json()), def.tint);
    def.uvRect = vec4_from_json(j.value("uvRect", json()), def.uvRect);
    def.filter = (TextureFilter)j.value("filter", (int)def.filter);
    def.wrap = (TextureWrap)j.value("wrap", (int)def.wrap);
    def.drawType = (UIDrawType)j.value("drawType", (int)def.drawType);
    if (j.contains("border") && j["border"].is_array() && j["border"].size() >= 4) {
        def.borderLeft = j["border"][0].get<f32>();
        def.borderRight = j["border"][1].get<f32>();
        def.borderTop = j["border"][2].get<f32>();
        def.borderBottom = j["border"][3].get<f32>();
    }
    def.fillCenter = j.value("fillCenter", def.fillCenter);
    def.fillAmount = j.value("fillAmount", def.fillAmount);
    def.fillDirection = (UIFillDirection)j.value("fillDirection",
                                                (int)def.fillDirection);
    def.preserveAspect = j.value("preserveAspect", def.preserveAspect);
    return def;
}

} // namespace

u32 ui_theme_revision() { return g_themeRevision; }
void ui_theme_invalidate_cache() { ++g_themeRevision; }

const UITheme& theme_for_canvas(const CanvasComponent& canvas) {
    struct CachedTheme {
        UITheme theme;
        u32 revision = 0;
    };
    static std::unordered_map<std::string, CachedTheme> cache;
    if (canvas.themePath.empty()) return ui_theme_default();
    const u32 revision = ui_theme_revision();
    auto it = cache.find(canvas.themePath);
    if (it == cache.end() || it->second.revision != revision) {
        UITheme theme = ui_theme_dark_fox();
        ui_theme_load(canvas.themePath, theme);
        it = cache.insert_or_assign(
            canvas.themePath, CachedTheme{std::move(theme), revision}).first;
    }
    return it->second.theme;
}

std::string ui_theme_font_path(const CanvasComponent* canvas,
                               const std::string& overridePath) {
    if (!overridePath.empty()) return overridePath;
    if (canvas != nullptr) {
        const std::string& themeFont = theme_for_canvas(*canvas).fontPath;
        if (!themeFont.empty()) return themeFont;
    }
    return {};
}

UITheme ui_theme_dark_fox() { return UITheme{}; }

const UITheme& ui_theme_default() {
    static const UITheme theme = ui_theme_dark_fox();
    return theme;
}

bool ui_theme_load(const std::string& path, UITheme& out) {
    if (path.empty()) return false;
    std::string text;
    if (const AssetPack* pack = assets_embedded()) {
        asset_pack_read_text(*pack, asset_pack_normalize_key(path), text);
    }
    if (text.empty()) {
        std::ifstream file(resolve_asset_path(path));
        if (!file.is_open()) {
            log::warn("No se pudo abrir el tema UI: %s", path.c_str());
            return false;
        }
        text.assign(std::istreambuf_iterator<char>(file),
                    std::istreambuf_iterator<char>());
    }
    // The engine is built with -fno-exceptions, so parse without throwing.
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        log::warn("Tema UI invalido: %s", path.c_str());
        return false;
    }

    out.name = j.value("name", out.name);
    out.background = vec4_from_json(j.value("background", json()), out.background);
    out.surface = vec4_from_json(j.value("surface", json()), out.surface);
    out.surfaceRaised = vec4_from_json(j.value("surfaceRaised", json()), out.surfaceRaised);
    out.border = vec4_from_json(j.value("border", json()), out.border);
    out.text = vec4_from_json(j.value("text", json()), out.text);
    out.textMuted = vec4_from_json(j.value("textMuted", json()), out.textMuted);
    out.accent = vec4_from_json(j.value("accent", json()), out.accent);
    out.accentHover = vec4_from_json(j.value("accentHover", json()), out.accentHover);
    out.accentPressed = vec4_from_json(j.value("accentPressed", json()), out.accentPressed);
    out.danger = vec4_from_json(j.value("danger", json()), out.danger);
    out.success = vec4_from_json(j.value("success", json()), out.success);

    out.panel = sprite_from_json(j.value("panel", json()), out.panel);
    out.button = sprite_from_json(j.value("button", json()), out.button);
    out.buttonHover = sprite_from_json(j.value("buttonHover", json()), out.buttonHover);
    out.buttonPressed = sprite_from_json(j.value("buttonPressed", json()), out.buttonPressed);
    out.input = sprite_from_json(j.value("input", json()), out.input);
    out.popup = sprite_from_json(j.value("popup", json()), out.popup);

    out.cornerRadius = j.value("cornerRadius", out.cornerRadius);
    out.buttonRadius = j.value("buttonRadius", out.buttonRadius);
    out.borderWidth = j.value("borderWidth", out.borderWidth);
    out.controlHeight = j.value("controlHeight", out.controlHeight);
    out.fontSize = j.value("fontSize", out.fontSize);
    out.spacing = j.value("spacing", out.spacing);
    out.padding = j.value("padding", out.padding);
    out.fontPath = j.value("font", out.fontPath);
    return true;
}

bool ui_theme_save(const std::string& path, const UITheme& theme) {
    if (path.empty()) return false;
    json j;
    j["version"] = 1;
    j["name"] = theme.name;
    j["background"] = vec4_to_json(theme.background);
    j["surface"] = vec4_to_json(theme.surface);
    j["surfaceRaised"] = vec4_to_json(theme.surfaceRaised);
    j["border"] = vec4_to_json(theme.border);
    j["text"] = vec4_to_json(theme.text);
    j["textMuted"] = vec4_to_json(theme.textMuted);
    j["accent"] = vec4_to_json(theme.accent);
    j["accentHover"] = vec4_to_json(theme.accentHover);
    j["accentPressed"] = vec4_to_json(theme.accentPressed);
    j["danger"] = vec4_to_json(theme.danger);
    j["success"] = vec4_to_json(theme.success);
    j["panel"] = sprite_to_json(theme.panel);
    j["button"] = sprite_to_json(theme.button);
    j["buttonHover"] = sprite_to_json(theme.buttonHover);
    j["buttonPressed"] = sprite_to_json(theme.buttonPressed);
    j["input"] = sprite_to_json(theme.input);
    j["popup"] = sprite_to_json(theme.popup);
    j["cornerRadius"] = theme.cornerRadius;
    j["buttonRadius"] = theme.buttonRadius;
    j["borderWidth"] = theme.borderWidth;
    j["controlHeight"] = theme.controlHeight;
    j["fontSize"] = theme.fontSize;
    j["spacing"] = theme.spacing;
    j["padding"] = theme.padding;
    j["font"] = theme.fontPath;

    std::error_code ec;
    const std::filesystem::path parent =
        std::filesystem::path(path).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, ec);
    std::ofstream file(path);
    if (!file.is_open()) {
        log::warn("No se pudo guardar el tema UI: %s", path.c_str());
        return false;
    }
    file << j.dump(2) << '\n';
    ui_theme_invalidate_cache();
    return true;
}

} // namespace kitsu
