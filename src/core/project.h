#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace kitsu {

struct ProjectInfo {
    std::string name;
    std::filesystem::path path;          // .kproj file path
    std::filesystem::path rootDirectory; // project root
    std::string version = "0.1.0";
    std::string lastOpened;              // ISO-8601-ish string
    std::string defaultScene = "assets/scenes/main.kscene"; // relative to root
};

struct ProjectRegistry {
    std::vector<ProjectInfo> projects;
};

// Registry stored in user config dir: ~/.config/kitsu/projects.json
std::filesystem::path project_registry_path();
bool project_registry_load(ProjectRegistry& registry);
bool project_registry_save(const ProjectRegistry& registry);
void project_registry_add_or_update(ProjectRegistry& registry,
                                   const ProjectInfo& project);
void project_registry_remove(ProjectRegistry& registry,
                             const std::filesystem::path& projectPath);

// .kproj is JSON. Root directory is parent of .kproj by default.
bool project_create(const std::filesystem::path& directory,
                    const std::string& name,
                    ProjectInfo& outProject,
                    std::string& outError);
bool project_load(const std::filesystem::path& kprojPath,
                  ProjectInfo& outProject,
                  std::string& outError);
bool project_save(const ProjectInfo& project, std::string& outError);
bool project_delete_from_disk(const ProjectInfo& project, std::string& outError);

std::string project_timestamp_now();

} // namespace kitsu
