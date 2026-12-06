#include "core/project_settings.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace kitsu {
namespace {
using json = nlohmann::json;

template <typename E>
E clamp_enum(int v, E maxVal) {
    if (v < 0) v = 0;
    if (v > (int)maxVal) v = (int)maxVal;
    return (E)v;
}

json binding_to_json(const InputBinding& b) {
    return json{{"type", (int)b.type}, {"code", b.code}, {"scale", b.scale}, {"invert", b.invert}};
}
InputBinding binding_from_json(const json& j) {
    InputBinding b;
    b.type = clamp_enum(j.value("type", 0), InputBindingType::GamepadAxis);
    b.code = j.value("code", std::string());
    b.scale = j.value("scale", 1.0f);
    b.invert = j.value("invert", false);
    return b;
}

json action_to_json(const InputAction& a) {
    json j{{"name", a.name}, {"label", a.label}, {"bindings", json::array()}};
    for (auto& b : a.bindings) j["bindings"].push_back(binding_to_json(b));
    return j;
}
InputAction action_from_json(const json& j) {
    InputAction a;
    a.name = j.value("name", std::string());
    a.label = j.value("label", a.name);
    if (j.contains("bindings") && j["bindings"].is_array()) {
        for (auto& b : j["bindings"]) a.bindings.push_back(binding_from_json(b));
    }
    return a;
}

json axis_to_json(const InputAxis& a) {
    return json{{"name", a.name}, {"label", a.label}, {"negativeAction", a.negativeAction},
                {"positiveAction", a.positiveAction}, {"gamepadAxis", a.gamepadAxis},
                {"deadzone", a.deadzone}, {"sensitivity", a.sensitivity},
                {"invert", a.invert}, {"snap", a.snap}};
}
InputAxis axis_from_json(const json& j) {
    InputAxis a;
    a.name = j.value("name", std::string());
    a.label = j.value("label", a.name);
    a.negativeAction = j.value("negativeAction", std::string());
    a.positiveAction = j.value("positiveAction", std::string());
    a.gamepadAxis = j.value("gamepadAxis", std::string());
    a.deadzone = j.value("deadzone", 0.15f);
    a.sensitivity = j.value("sensitivity", 1.0f);
    a.invert = j.value("invert", false);
    a.snap = j.value("snap", true);
    return a;
}

// (default input mappings intentionally removed; new projects start empty)

} // namespace

ProjectSettings project_settings_defaults(const std::string& projectName, const std::string& defaultScene) {
    ProjectSettings s;
    s.general.productName = projectName.empty() ? "KitsuGame" : projectName;
    s.general.startScene = defaultScene.empty() ? "assets/scenes/main.kscene" : defaultScene;
    s.general.fallbackScene = s.general.startScene;
    // New projects start with no input mappings by default.
    project_settings_sanitize(s);
    return s;
}

void project_settings_sanitize(ProjectSettings& s) {
    if (s.general.productName.empty()) s.general.productName = "KitsuGame";
    if (s.general.version.empty()) s.general.version = "0.1.0";
    if (s.general.startScene.empty()) s.general.startScene = "assets/scenes/main.kscene";
    if (s.general.fallbackScene.empty()) s.general.fallbackScene = s.general.startScene;

    s.window.width = std::clamp(s.window.width, 320, 7680);
    s.window.height = std::clamp(s.window.height, 240, 4320);
    s.window.minWidth = std::clamp(s.window.minWidth, 320, s.window.width);
    s.window.minHeight = std::clamp(s.window.minHeight, 240, s.window.height);
    s.window.mode = clamp_enum((int)s.window.mode, WindowMode::ExclusiveFullscreen);

    s.quality.preset = clamp_enum((int)s.quality.preset, QualityPreset::Custom);
    s.quality.vsync = clamp_enum((int)s.quality.vsync, VSyncMode::Adaptive);
    s.quality.fpsLimitMode = clamp_enum((int)s.quality.fpsLimitMode, FpsLimitMode::Custom);
    s.quality.fpsLimitCustom = std::clamp(s.quality.fpsLimitCustom, 15, 500);
    s.quality.backgroundFps = std::clamp(s.quality.backgroundFps, 1, 60);
    s.quality.msaa = (s.quality.msaa == MsaaMode::Off || s.quality.msaa == MsaaMode::X2 ||
                      s.quality.msaa == MsaaMode::X4 || s.quality.msaa == MsaaMode::X8)
                         ? s.quality.msaa : MsaaMode::X4;
    s.quality.renderScale = std::clamp(s.quality.renderScale, 0.5f, 2.0f);
    s.quality.shadowDistance = std::clamp(s.quality.shadowDistance, 1.0f, 10000.0f);
    s.quality.textureQuality = std::clamp(s.quality.textureQuality, 0, 3);
    s.quality.anisotropicFiltering = std::clamp(s.quality.anisotropicFiltering, 0, 16);

    for (f32& c : s.rendering.clearColor) c = std::clamp(c, 0.0f, 1.0f);
    s.rendering.cameraFovFallback = std::clamp(s.rendering.cameraFovFallback, 20.0f, 120.0f);
    s.rendering.cameraNearFallback = std::clamp(s.rendering.cameraNearFallback, 0.001f, 10.0f);
    s.rendering.cameraFarFallback = std::clamp(s.rendering.cameraFarFallback, s.rendering.cameraNearFallback + 1.0f, 100000.0f);
    s.rendering.aspectMode = clamp_enum((int)s.rendering.aspectMode, AspectMode::Keep21x9);

    for (f32* v : {&s.audio.masterVolume, &s.audio.musicVolume, &s.audio.sfxVolume, &s.audio.uiVolume})
        *v = std::clamp(*v, 0.0f, 1.0f);

    s.input.mouseSensitivity = std::clamp(s.input.mouseSensitivity, 0.01f, 10.0f);
    s.input.gamepadDeadzone = std::clamp(s.input.gamepadDeadzone, 0.0f, 0.95f);
    for (auto& a : s.input.actions) {
        for (auto& b : a.bindings) {
            b.type = clamp_enum((int)b.type, InputBindingType::GamepadAxis);
            b.scale = std::clamp(b.scale, -1.0f, 1.0f);
        }
    }
    for (auto& ax : s.input.axes) {
        ax.deadzone = std::clamp(ax.deadzone, 0.0f, 0.95f);
        ax.sensitivity = std::clamp(ax.sensitivity, 0.01f, 10.0f);
    }

    s.physics.fixedTimestep = std::clamp(s.physics.fixedTimestep, 1.0f / 240.0f, 1.0f / 10.0f);
    s.physics.maxDeltaTime = std::clamp(s.physics.maxDeltaTime, 1.0f / 240.0f, 1.0f);
    s.physics.solverIterations = std::clamp(s.physics.solverIterations, 1, 64);

    s.debug.logLevel = clamp_enum((int)s.debug.logLevel, LogLevelSetting::Debug);
    s.assets.exportDataMode = clamp_enum((int)s.assets.exportDataMode, ExportDataMode::LooseAssets);
}

std::filesystem::path project_settings_path(const std::filesystem::path& projectRoot) {
    return projectRoot / "project_settings.json";
}

bool project_settings_from_json(const std::string& text, ProjectSettings& out,
                                std::string& outError) {
    out = project_settings_defaults();
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        outError = "project_settings.json inválido";
        return false;
    }

    out.settingsVersion = j.value("settingsVersion", 1u);
    out.input.actions.clear();
    out.input.axes.clear();

    if (auto g = j.value("general", json::object()); g.is_object()) {
        out.general.productName = g.value("productName", out.general.productName);
        out.general.version = g.value("version", out.general.version);
        out.general.company = g.value("company", out.general.company);
        out.general.startScene = g.value("startScene", out.general.startScene);
        out.general.fallbackScene = g.value("fallbackScene", out.general.fallbackScene);
        out.general.safeModeOnSceneError = g.value("safeModeOnSceneError", out.general.safeModeOnSceneError);
    }
    if (auto w = j.value("window", json::object()); w.is_object()) {
        out.window.mode = clamp_enum(w.value("mode", (int)out.window.mode), WindowMode::ExclusiveFullscreen);
        out.window.width = w.value("width", out.window.width);
        out.window.height = w.value("height", out.window.height);
        out.window.resizable = w.value("resizable", out.window.resizable);
        out.window.maximized = w.value("maximized", out.window.maximized);
        out.window.startCentered = w.value("startCentered", out.window.startCentered);
        out.window.alwaysOnTop = w.value("alwaysOnTop", out.window.alwaysOnTop);
        out.window.showCursor = w.value("showCursor", out.window.showCursor);
        out.window.captureCursorOnStart = w.value("captureCursorOnStart", out.window.captureCursorOnStart);
        out.window.minWidth = w.value("minWidth", out.window.minWidth);
        out.window.minHeight = w.value("minHeight", out.window.minHeight);
    }
    if (auto q = j.value("quality", json::object()); q.is_object()) {
        out.quality.preset = clamp_enum(q.value("preset", (int)out.quality.preset), QualityPreset::Custom);
        out.quality.vsync = clamp_enum(q.value("vsync", (int)out.quality.vsync), VSyncMode::Adaptive);
        out.quality.fpsLimitMode = clamp_enum(q.value("fpsLimitMode", (int)out.quality.fpsLimitMode), FpsLimitMode::Custom);
        out.quality.fpsLimitCustom = q.value("fpsLimitCustom", out.quality.fpsLimitCustom);
        out.quality.backgroundFps = q.value("backgroundFps", out.quality.backgroundFps);
        out.quality.msaa = clamp_enum(q.value("msaa", (int)out.quality.msaa), MsaaMode::X8);
        out.quality.renderScale = q.value("renderScale", out.quality.renderScale);
        out.quality.shadows = q.value("shadows", out.quality.shadows);
        out.quality.shadowDistance = q.value("shadowDistance", out.quality.shadowDistance);
        out.quality.textureQuality = q.value("textureQuality", out.quality.textureQuality);
        out.quality.anisotropicFiltering = q.value("anisotropicFiltering", out.quality.anisotropicFiltering);
    }
    if (auto r = j.value("rendering", json::object()); r.is_object()) {
        if (r.contains("clearColor") && r["clearColor"].is_array() && r["clearColor"].size() == 4)
            for (int i = 0; i < 4; ++i) out.rendering.clearColor[i] = r["clearColor"][i].get<f32>();
        out.rendering.cameraFovFallback = r.value("cameraFovFallback", out.rendering.cameraFovFallback);
        out.rendering.cameraNearFallback = r.value("cameraNearFallback", out.rendering.cameraNearFallback);
        out.rendering.cameraFarFallback = r.value("cameraFarFallback", out.rendering.cameraFarFallback);
        out.rendering.aspectMode = clamp_enum(r.value("aspectMode", (int)out.rendering.aspectMode), AspectMode::Keep21x9);
        out.rendering.hdr = r.value("hdr", out.rendering.hdr);
        out.rendering.postProcessing = r.value("postProcessing", out.rendering.postProcessing);
    }
    if (auto a = j.value("audio", json::object()); a.is_object()) {
        out.audio.enabled = a.value("enabled", out.audio.enabled);
        out.audio.masterVolume = a.value("masterVolume", out.audio.masterVolume);
        out.audio.musicVolume = a.value("musicVolume", out.audio.musicVolume);
        out.audio.sfxVolume = a.value("sfxVolume", out.audio.sfxVolume);
        out.audio.uiVolume = a.value("uiVolume", out.audio.uiVolume);
        out.audio.muteInBackground = a.value("muteInBackground", out.audio.muteInBackground);
    }
    if (auto in = j.value("input", json::object()); in.is_object()) {
        out.input.mouseSensitivity = in.value("mouseSensitivity", out.input.mouseSensitivity);
        out.input.invertY = in.value("invertY", out.input.invertY);
        out.input.gamepadDeadzone = in.value("gamepadDeadzone", out.input.gamepadDeadzone);
        out.input.enableKeyboard = in.value("enableKeyboard", out.input.enableKeyboard);
        out.input.enableMouse = in.value("enableMouse", out.input.enableMouse);
        out.input.enableGamepad = in.value("enableGamepad", out.input.enableGamepad);
        if (in.contains("actions") && in["actions"].is_array()) {
            out.input.actions.clear();
            for (auto& aj : in["actions"]) out.input.actions.push_back(action_from_json(aj));
        }
        if (in.contains("axes") && in["axes"].is_array()) {
            out.input.axes.clear();
            for (auto& ax : in["axes"]) out.input.axes.push_back(axis_from_json(ax));
        }
    }
    if (auto p = j.value("physics", json::object()); p.is_object()) {
        out.physics.fixedTimestep = p.value("fixedTimestep", out.physics.fixedTimestep);
        out.physics.gravityY = p.value("gravityY", out.physics.gravityY);
        out.physics.maxDeltaTime = p.value("maxDeltaTime", out.physics.maxDeltaTime);
        out.physics.solverIterations = p.value("solverIterations", out.physics.solverIterations);
    }
    if (auto r = j.value("runtime", json::object()); r.is_object()) {
        out.runtime.pauseOnFocusLoss = r.value("pauseOnFocusLoss", out.runtime.pauseOnFocusLoss);
        out.runtime.allowPause = r.value("allowPause", out.runtime.allowPause);
        out.runtime.showFpsOverlay = r.value("showFpsOverlay", out.runtime.showFpsOverlay);
        out.runtime.singleInstance = r.value("singleInstance", out.runtime.singleInstance);
        out.runtime.confirmOnQuit = r.value("confirmOnQuit", out.runtime.confirmOnQuit);
    }
    if (auto d = j.value("debug", json::object()); d.is_object()) {
        out.debug.logLevel = clamp_enum(d.value("logLevel", (int)out.debug.logLevel), LogLevelSetting::Debug);
        out.debug.logToFile = d.value("logToFile", out.debug.logToFile);
        out.debug.logFile = d.value("logFile", out.debug.logFile);
        out.debug.verboseConsole = d.value("verboseConsole", out.debug.verboseConsole);
        out.debug.showStats = d.value("showStats", out.debug.showStats);
    }
    if (auto a = j.value("assets", json::object()); a.is_object()) {
        out.assets.exportDataMode = clamp_enum(a.value("exportDataMode", (int)out.assets.exportDataMode), ExportDataMode::LooseAssets);
        out.assets.encryptPack = a.value("encryptPack", out.assets.encryptPack);
        out.assets.encryptionKey = a.value("encryptionKey", out.assets.encryptionKey);
        out.assets.includeEngineShaders = a.value("includeEngineShaders", out.assets.includeEngineShaders);
        out.assets.validateOnLoad = a.value("validateOnLoad", out.assets.validateOnLoad);
        if (a.contains("excludePatterns") && a["excludePatterns"].is_array()) {
            out.assets.excludePatterns.clear();
            for (auto& p : a["excludePatterns"]) if (p.is_string()) out.assets.excludePatterns.push_back(p.get<std::string>());
        }
    }

    project_settings_sanitize(out);
    return true;
}

bool project_settings_load(const std::filesystem::path& projectRoot, ProjectSettings& out,
                           std::string& outError) {
    const auto path = project_settings_path(projectRoot);
    std::ifstream f(path);
    if (!f) {
        out = project_settings_defaults();
        return true; // defaults are fine
    }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return project_settings_from_json(text, out, outError);
}

nlohmann::json project_settings_to_json(const ProjectSettings& s) {
    json j;
    j["settingsVersion"] = s.settingsVersion;
    j["general"] = {{"productName", s.general.productName}, {"version", s.general.version},
                    {"company", s.general.company}, {"startScene", s.general.startScene},
                    {"fallbackScene", s.general.fallbackScene},
                    {"safeModeOnSceneError", s.general.safeModeOnSceneError}};
    j["window"] = {{"mode", (int)s.window.mode}, {"width", s.window.width}, {"height", s.window.height},
                   {"resizable", s.window.resizable}, {"maximized", s.window.maximized},
                   {"startCentered", s.window.startCentered}, {"alwaysOnTop", s.window.alwaysOnTop},
                   {"showCursor", s.window.showCursor}, {"captureCursorOnStart", s.window.captureCursorOnStart},
                   {"minWidth", s.window.minWidth}, {"minHeight", s.window.minHeight}};
    j["quality"] = {{"preset", (int)s.quality.preset}, {"vsync", (int)s.quality.vsync},
                    {"fpsLimitMode", (int)s.quality.fpsLimitMode}, {"fpsLimitCustom", s.quality.fpsLimitCustom},
                    {"backgroundFps", s.quality.backgroundFps}, {"msaa", (int)s.quality.msaa},
                    {"renderScale", s.quality.renderScale}, {"shadows", s.quality.shadows},
                    {"shadowDistance", s.quality.shadowDistance}, {"textureQuality", s.quality.textureQuality},
                    {"anisotropicFiltering", s.quality.anisotropicFiltering}};
    j["rendering"] = {{"clearColor", json::array({s.rendering.clearColor[0], s.rendering.clearColor[1], s.rendering.clearColor[2], s.rendering.clearColor[3]})},
                      {"cameraFovFallback", s.rendering.cameraFovFallback},
                      {"cameraNearFallback", s.rendering.cameraNearFallback},
                      {"cameraFarFallback", s.rendering.cameraFarFallback},
                      {"aspectMode", (int)s.rendering.aspectMode},
                      {"hdr", s.rendering.hdr}, {"postProcessing", s.rendering.postProcessing}};
    j["audio"] = {{"enabled", s.audio.enabled}, {"masterVolume", s.audio.masterVolume},
                  {"musicVolume", s.audio.musicVolume}, {"sfxVolume", s.audio.sfxVolume},
                  {"uiVolume", s.audio.uiVolume}, {"muteInBackground", s.audio.muteInBackground}};
    j["input"] = {{"mouseSensitivity", s.input.mouseSensitivity}, {"invertY", s.input.invertY},
                  {"gamepadDeadzone", s.input.gamepadDeadzone}, {"enableKeyboard", s.input.enableKeyboard},
                  {"enableMouse", s.input.enableMouse}, {"enableGamepad", s.input.enableGamepad},
                  {"actions", json::array()}, {"axes", json::array()}};
    for (auto& a : s.input.actions) j["input"]["actions"].push_back(action_to_json(a));
    for (auto& a : s.input.axes) j["input"]["axes"].push_back(axis_to_json(a));
    j["physics"] = {{"fixedTimestep", s.physics.fixedTimestep}, {"gravityY", s.physics.gravityY},
                    {"maxDeltaTime", s.physics.maxDeltaTime}, {"solverIterations", s.physics.solverIterations}};
    j["runtime"] = {{"pauseOnFocusLoss", s.runtime.pauseOnFocusLoss}, {"allowPause", s.runtime.allowPause},
                    {"showFpsOverlay", s.runtime.showFpsOverlay}, {"singleInstance", s.runtime.singleInstance},
                    {"confirmOnQuit", s.runtime.confirmOnQuit}};
    j["debug"] = {{"logLevel", (int)s.debug.logLevel}, {"logToFile", s.debug.logToFile},
                  {"logFile", s.debug.logFile}, {"verboseConsole", s.debug.verboseConsole},
                  {"showStats", s.debug.showStats}};
    j["assets"] = {{"exportDataMode", (int)s.assets.exportDataMode},
                   {"encryptPack", s.assets.encryptPack},
                   {"encryptionKey", s.assets.encryptionKey},
                   {"includeEngineShaders", s.assets.includeEngineShaders},
                   {"validateOnLoad", s.assets.validateOnLoad},
                   {"excludePatterns", s.assets.excludePatterns}};
    return j;
}

bool project_settings_save(const std::filesystem::path& projectRoot, const ProjectSettings& s,
                           std::string& outError) {
    std::error_code ec;
    std::filesystem::create_directories(projectRoot, ec);
    if (ec) { outError = ec.message(); return false; }
    std::ofstream f(project_settings_path(projectRoot));
    if (!f) { outError = "No se pudo escribir project_settings.json"; return false; }
    f << project_settings_to_json(s).dump(2);
    return true;
}

const char* window_mode_name(WindowMode m) {
    switch (m) {
    case WindowMode::Windowed: return "Ventana";
    case WindowMode::BorderlessFullscreen: return "Pantalla completa sin bordes";
    case WindowMode::ExclusiveFullscreen: return "Pantalla completa exclusiva";
    }
    return "Ventana";
}
const char* vsync_mode_name(VSyncMode m) {
    switch (m) { case VSyncMode::Off: return "Off"; case VSyncMode::On: return "On"; case VSyncMode::Adaptive: return "Adaptativo"; }
    return "On";
}
const char* quality_preset_name(QualityPreset p) {
    switch (p) { case QualityPreset::Low: return "Baja"; case QualityPreset::Medium: return "Media"; case QualityPreset::High: return "Alta"; case QualityPreset::Ultra: return "Ultra"; case QualityPreset::Custom: return "Personalizada"; }
    return "Alta";
}
const char* msaa_mode_name(MsaaMode m) {
    switch (m) { case MsaaMode::Off: return "Off"; case MsaaMode::X2: return "2x"; case MsaaMode::X4: return "4x"; case MsaaMode::X8: return "8x"; }
    return "4x";
}
const char* export_data_mode_name(ExportDataMode m) {
    switch (m) { case ExportDataMode::EmbeddedPack: return "Empaquetado en ejecutable"; case ExportDataMode::SidecarPack: return "Ejecutable + .kpack"; case ExportDataMode::LooseAssets: return "Carpeta assets (dev)"; }
    return "Empaquetado";
}

} // namespace kitsu
