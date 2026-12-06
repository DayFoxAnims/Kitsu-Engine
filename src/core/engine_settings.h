#pragma once

#include "core/types.h"

#include <filesystem>
#include <string>

namespace kitsu {

enum class EngineTheme : u8 { Dark = 0, Light, Classic };

struct EngineAppearanceSettings {
    EngineTheme theme = EngineTheme::Dark;
    f32 uiScale = 1.0f;
    f32 fontSize = 16.0f;
    f32 consoleFontSize = 14.0f;
};

struct EngineEditorSettings {
    bool loadLastProjectOnStartup = true;
    bool autoSaveScene = false;
    int autoSaveIntervalSeconds = 300;
    bool showGrid = true;
    bool showStats = false;
    bool consoleAutoScroll = true;
    bool assetBrowserGridDefault = true;
    f32 assetIconSize = 64.0f;
};

struct EngineExternalToolsSettings {
    std::string codeEditorCommand = "code \"{file}\""; // supports {file},{line},{project}
    std::string luaEditorCommand = "code \"{file}\"";
    std::string imageEditorCommand;
    std::string diffToolCommand;
    std::string terminalCommand;
};

struct EngineScriptingSettings {
    bool enableLua = true;
    bool enableCpp = true;
    bool hotReloadEnabled = true;
    bool autoReloadOnSave = true;
    bool sandboxLua = true;
};

struct EngineBuildSettings {
    std::string defaultExportDir = "build/export";
    bool preferNinja = true;
    bool useCcache = true;
    bool stripOnExport = true;
};

struct EngineDiagnosticsSettings {
    int logLevel = 2; // 0 err,1 warn,2 info,3 debug
    bool logToFile = false;
    std::string logFile = "kitsu_editor.log";
};

struct EngineSettings {
    u32 version = 1;
    EngineAppearanceSettings appearance;
    EngineEditorSettings editor;
    EngineExternalToolsSettings externalTools;
    EngineScriptingSettings scripting;
    EngineBuildSettings build;
    EngineDiagnosticsSettings diagnostics;
};

EngineSettings engine_settings_defaults();
void engine_settings_sanitize(EngineSettings& s);
std::filesystem::path engine_settings_path();
bool engine_settings_load(EngineSettings& out, std::string& outError);
bool engine_settings_save(const EngineSettings& s, std::string& outError);

} // namespace kitsu
