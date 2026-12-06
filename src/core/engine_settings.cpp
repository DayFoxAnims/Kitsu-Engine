#include "core/engine_settings.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace kitsu {
namespace {
using json = nlohmann::json;

std::filesystem::path config_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
        return std::filesystem::path(xdg) / "kitsu";
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::filesystem::path(home) / ".config" / "kitsu";
    return std::filesystem::current_path();
}
} // namespace

EngineSettings engine_settings_defaults() { return {}; }

void engine_settings_sanitize(EngineSettings& s) {
    s.appearance.uiScale = std::clamp(s.appearance.uiScale, 0.75f, 2.0f);
    s.appearance.fontSize = std::clamp(s.appearance.fontSize, 10.0f, 28.0f);
    s.appearance.consoleFontSize = std::clamp(s.appearance.consoleFontSize, 10.0f, 28.0f);
    s.editor.autoSaveIntervalSeconds = std::clamp(s.editor.autoSaveIntervalSeconds, 30, 3600);
    s.editor.assetIconSize = std::clamp(s.editor.assetIconSize, 32.0f, 160.0f);
    s.diagnostics.logLevel = std::clamp(s.diagnostics.logLevel, 0, 3);
    if (s.build.defaultExportDir.empty()) s.build.defaultExportDir = "build/export";
}

std::filesystem::path engine_settings_path() { return config_dir() / "engine_settings.json"; }

bool engine_settings_load(EngineSettings& out, std::string& outError) {
    out = engine_settings_defaults();
    const auto path = engine_settings_path();
    std::ifstream f(path);
    if (!f) return true;
    json j = json::parse(f, nullptr, false);
    if (j.is_discarded()) { outError = "engine_settings.json inválido"; return false; }

    out.version = j.value("version", 1u);
    if (auto a = j.value("appearance", json::object()); a.is_object()) {
        out.appearance.theme = (EngineTheme)std::clamp(a.value("theme", (int)out.appearance.theme), 0, 2);
        out.appearance.uiScale = a.value("uiScale", out.appearance.uiScale);
        out.appearance.fontSize = a.value("fontSize", out.appearance.fontSize);
        out.appearance.consoleFontSize = a.value("consoleFontSize", out.appearance.consoleFontSize);
    }
    if (auto e = j.value("editor", json::object()); e.is_object()) {
        out.editor.loadLastProjectOnStartup = e.value("loadLastProjectOnStartup", out.editor.loadLastProjectOnStartup);
        out.editor.autoSaveScene = e.value("autoSaveScene", out.editor.autoSaveScene);
        out.editor.autoSaveIntervalSeconds = e.value("autoSaveIntervalSeconds", out.editor.autoSaveIntervalSeconds);
        out.editor.showGrid = e.value("showGrid", out.editor.showGrid);
        out.editor.showStats = e.value("showStats", out.editor.showStats);
        out.editor.consoleAutoScroll = e.value("consoleAutoScroll", out.editor.consoleAutoScroll);
        out.editor.assetBrowserGridDefault = e.value("assetBrowserGridDefault", out.editor.assetBrowserGridDefault);
        out.editor.assetIconSize = e.value("assetIconSize", out.editor.assetIconSize);
    }
    if (auto t = j.value("externalTools", json::object()); t.is_object()) {
        out.externalTools.codeEditorCommand = t.value("codeEditorCommand", out.externalTools.codeEditorCommand);
        out.externalTools.luaEditorCommand = t.value("luaEditorCommand", out.externalTools.luaEditorCommand);
        out.externalTools.imageEditorCommand = t.value("imageEditorCommand", out.externalTools.imageEditorCommand);
        out.externalTools.diffToolCommand = t.value("diffToolCommand", out.externalTools.diffToolCommand);
        out.externalTools.terminalCommand = t.value("terminalCommand", out.externalTools.terminalCommand);
    }
    if (auto sc = j.value("scripting", json::object()); sc.is_object()) {
        out.scripting.enableLua = sc.value("enableLua", out.scripting.enableLua);
        out.scripting.enableCpp = sc.value("enableCpp", out.scripting.enableCpp);
        out.scripting.hotReloadEnabled = sc.value("hotReloadEnabled", out.scripting.hotReloadEnabled);
        out.scripting.autoReloadOnSave = sc.value("autoReloadOnSave", out.scripting.autoReloadOnSave);
        out.scripting.sandboxLua = sc.value("sandboxLua", out.scripting.sandboxLua);
    }
    if (auto b = j.value("build", json::object()); b.is_object()) {
        out.build.defaultExportDir = b.value("defaultExportDir", out.build.defaultExportDir);
        out.build.preferNinja = b.value("preferNinja", out.build.preferNinja);
        out.build.useCcache = b.value("useCcache", out.build.useCcache);
        out.build.stripOnExport = b.value("stripOnExport", out.build.stripOnExport);
    }
    if (auto d = j.value("diagnostics", json::object()); d.is_object()) {
        out.diagnostics.logLevel = d.value("logLevel", out.diagnostics.logLevel);
        out.diagnostics.logToFile = d.value("logToFile", out.diagnostics.logToFile);
        out.diagnostics.logFile = d.value("logFile", out.diagnostics.logFile);
    }

    engine_settings_sanitize(out);
    return true;
}

bool engine_settings_save(const EngineSettings& s, std::string& outError) {
    const auto path = engine_settings_path();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) { outError = ec.message(); return false; }

    json j;
    j["version"] = s.version;
    j["appearance"] = {{"theme",(int)s.appearance.theme},{"uiScale",s.appearance.uiScale},{"fontSize",s.appearance.fontSize},{"consoleFontSize",s.appearance.consoleFontSize}};
    j["editor"] = {{"loadLastProjectOnStartup",s.editor.loadLastProjectOnStartup},{"autoSaveScene",s.editor.autoSaveScene},{"autoSaveIntervalSeconds",s.editor.autoSaveIntervalSeconds},{"showGrid",s.editor.showGrid},{"showStats",s.editor.showStats},{"consoleAutoScroll",s.editor.consoleAutoScroll},{"assetBrowserGridDefault",s.editor.assetBrowserGridDefault},{"assetIconSize",s.editor.assetIconSize}};
    j["externalTools"] = {{"codeEditorCommand",s.externalTools.codeEditorCommand},{"luaEditorCommand",s.externalTools.luaEditorCommand},{"imageEditorCommand",s.externalTools.imageEditorCommand},{"diffToolCommand",s.externalTools.diffToolCommand},{"terminalCommand",s.externalTools.terminalCommand}};
    j["scripting"] = {{"enableLua",s.scripting.enableLua},{"enableCpp",s.scripting.enableCpp},{"hotReloadEnabled",s.scripting.hotReloadEnabled},{"autoReloadOnSave",s.scripting.autoReloadOnSave},{"sandboxLua",s.scripting.sandboxLua}};
    j["build"] = {{"defaultExportDir",s.build.defaultExportDir},{"preferNinja",s.build.preferNinja},{"useCcache",s.build.useCcache},{"stripOnExport",s.build.stripOnExport}};
    j["diagnostics"] = {{"logLevel",s.diagnostics.logLevel},{"logToFile",s.diagnostics.logToFile},{"logFile",s.diagnostics.logFile}};

    std::ofstream f(path);
    if (!f) { outError = "No se pudo escribir engine_settings.json"; return false; }
    f << j.dump(2);
    return true;
}

} // namespace kitsu
