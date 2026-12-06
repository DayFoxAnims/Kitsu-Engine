#include "runtime/build_settings.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace kitsu {
namespace {
using json = nlohmann::json;

std::string which(const std::string& name) {
    std::string cmd = "which " + name + " 2>/dev/null";
    std::array<char, 512> buf{};
    std::string out;
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return {};
    while (fgets(buf.data(), (int)buf.size(), p)) out += buf.data();
    pclose(p);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

json preset_to_json(const BuildPreset& p) {
    return json{{"name", p.name}, {"arch", p.arch}, {"generator", p.generator},
                {"outputDir", p.outputDir}, {"packageAssets", p.packageAssets}};
}

BuildPreset preset_from_json(const json& j) {
    BuildPreset p;
    p.name = j.value("name", p.name);
    p.arch = j.value("arch", p.arch);
    p.generator = j.value("generator", p.generator);
    p.outputDir = j.value("outputDir", p.outputDir);
    p.packageAssets = j.value("packageAssets", p.packageAssets);
    return p;
}

} // namespace

BuildSettings BuildSettings::defaults() {
    BuildSettings s;
    BuildPreset linux64;
    linux64.name = "Linux x64";
    linux64.arch = "x64";
    linux64.generator = "Ninja";
    linux64.outputDir = "build/export/linux-x64";
    linux64.packageAssets = false;
    s.presets.push_back(linux64);
    s.selectedPreset = 0;
    return s;
}

BuildSettings build_settings_load(const std::filesystem::path& projectRoot) {
    BuildSettings s = BuildSettings::defaults();
    const auto path = projectRoot / "build_settings.json";
    std::ifstream f(path);
    if (!f) return s;
    json j = json::parse(f, nullptr, false);
    if (j.is_discarded()) {
        log::warn("No se pudo leer build_settings.json, usando defaults");
        return s;
    }
    if (j.contains("presets") && j["presets"].is_array()) {
        s.presets.clear();
        for (auto& jp : j["presets"]) s.presets.push_back(preset_from_json(jp));
        if (s.presets.empty()) s = BuildSettings::defaults();
    }
    s.selectedPreset = j.value("selectedPreset", 0);
    if (s.selectedPreset < 0 || s.selectedPreset >= (int)s.presets.size()) s.selectedPreset = 0;
    return s;
}

bool build_settings_save(const std::filesystem::path& projectRoot, const BuildSettings& s) {
    json j;
    j["selectedPreset"] = s.selectedPreset;
    j["presets"] = json::array();
    for (auto& p : s.presets) j["presets"].push_back(preset_to_json(p));
    std::ofstream f(projectRoot / "build_settings.json");
    if (!f) return false;
    f << j.dump(2);
    return true;
}

bool build_tool_exists(const std::string& name, std::string* outPath) {
    std::string p = which(name);
    if (outPath) *outPath = p;
    return !p.empty();
}

std::vector<ToolStatus> build_settings_check_tools(const BuildPreset& preset) {
    std::vector<ToolStatus> tools;
    auto add = [&](const std::string& name, bool required) {
        ToolStatus t;
        t.name = name;
        t.required = required;
        t.path = which(name);
        t.found = !t.path.empty();
        tools.push_back(t);
    };

    add("cmake", true);
    if (preset.generator == "Ninja") add("ninja", true);
    else add("make", true);
    add("g++", true);
    add("ccache", false);
    add("strip", false);
    return tools;
}

} // namespace kitsu
