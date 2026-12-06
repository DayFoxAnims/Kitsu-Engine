#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace kitsu {

struct BuildPreset {
    std::string name = "Linux x64";
    std::string arch = "x64";          // x64, x86 (future)
    std::string generator = "Ninja";   // Ninja, Unix Makefiles
    std::string outputDir = "build/export";
    bool packageAssets = false;
};

struct BuildSettings {
    std::vector<BuildPreset> presets;
    int selectedPreset = 0;

    static BuildSettings defaults();
};

struct ToolStatus {
    std::string name;
    bool found = false;
    std::string path;
    bool required = true;
};

BuildSettings build_settings_load(const std::filesystem::path& projectRoot);
bool build_settings_save(const std::filesystem::path& projectRoot, const BuildSettings& s);

std::vector<ToolStatus> build_settings_check_tools(const BuildPreset& preset);
bool build_tool_exists(const std::string& name, std::string* outPath = nullptr);

} // namespace kitsu
