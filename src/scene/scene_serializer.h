#pragma once

#include "core/project.h"
#include "scene/scene.h"

#include <filesystem>
#include <string>

namespace kitsu {

bool scene_save(const Scene& scene,
                const std::filesystem::path& path,
                std::string& outError);

bool scene_save_to_string(const Scene& scene,
                          std::string& outJson,
                          std::string& outError);

bool scene_load(Scene& scene,
                const std::filesystem::path& path,
                std::string& outError);

bool scene_load_from_memory(Scene& scene,
                            const std::string& jsonText,
                            const std::string& sourceName,
                            std::string& outError);

std::filesystem::path project_default_scene_path(const ProjectInfo& project);

} // namespace kitsu
