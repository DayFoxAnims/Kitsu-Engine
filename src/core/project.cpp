#include "core/project.h"

#include "core/log.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace kitsu {
namespace {

using json = nlohmann::json;

std::filesystem::path config_dir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / "kitsu";
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / ".config" / "kitsu";
    }
    return std::filesystem::current_path() / ".kitsu";
}

json project_to_json(const ProjectInfo& project) {
    return json{
        {"name", project.name},
        {"path", project.path.string()},
        {"rootDirectory", project.rootDirectory.string()},
        {"version", project.version},
        {"lastOpened", project.lastOpened},
        {"defaultScene", project.defaultScene},
    };
}

ProjectInfo project_from_json(const json& j) {
    ProjectInfo p;
    p.name = j.value("name", std::string("Untitled"));
    p.path = j.value("path", std::string());
    p.rootDirectory = j.value("rootDirectory", std::string());
    p.version = j.value("version", std::string("0.1.0"));
    p.lastOpened = j.value("lastOpened", std::string());
    p.defaultScene = j.value("defaultScene", std::string("assets/scenes/main.kscene"));
    return p;
}

} // namespace

std::string project_timestamp_now() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t t = system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::ostringstream ss;
    ss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return ss.str();
}

std::filesystem::path project_registry_path() {
    return config_dir() / "projects.json";
}

bool project_registry_load(ProjectRegistry& registry) {
    registry.projects.clear();
    const auto path = project_registry_path();
    if (!std::filesystem::exists(path)) {
        return true; // empty registry is fine
    }

    std::ifstream file(path);
    if (!file.is_open()) {
        log::warn("No se pudo abrir el registro de proyectos: %s", path.c_str());
        return false;
    }

    json j = json::parse(file, nullptr, false);
    if (j.is_discarded()) {
        log::warn("Error leyendo registro de proyectos: JSON inválido");
        return false;
    }
    if (j.contains("projects") && j["projects"].is_array()) {
        for (const auto& item : j["projects"]) {
            registry.projects.push_back(project_from_json(item));
        }
    }

    return true;
}

bool project_registry_save(const ProjectRegistry& registry) {
    const auto path = project_registry_path();
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        log::warn("No se pudo crear directorio de config: %s", ec.message().c_str());
        return false;
    }

    json j;
    j["projects"] = json::array();
    for (const auto& p : registry.projects) {
        j["projects"].push_back(project_to_json(p));
    }

    std::ofstream file(path);
    if (!file.is_open()) {
        log::warn("No se pudo escribir el registro de proyectos: %s", path.c_str());
        return false;
    }
    file << j.dump(2);
    return true;
}

void project_registry_add_or_update(ProjectRegistry& registry,
                                   const ProjectInfo& project) {
    for (auto& p : registry.projects) {
        if (p.path == project.path) {
            p = project;
            return;
        }
    }
    registry.projects.push_back(project);
}

void project_registry_remove(ProjectRegistry& registry,
                             const std::filesystem::path& projectPath) {
    registry.projects.erase(
        std::remove_if(registry.projects.begin(),
                       registry.projects.end(),
                       [&](const ProjectInfo& p) { return p.path == projectPath; }),
        registry.projects.end());
}

bool project_save(const ProjectInfo& project, std::string& outError) {
    std::error_code ec;
    std::filesystem::create_directories(project.rootDirectory, ec);
    if (ec) {
        outError = "No se pudo crear el directorio del proyecto: " + ec.message();
        return false;
    }

    json j;
    j["kprojVersion"] = 1;
    j["name"] = project.name;
    j["version"] = project.version;
    j["lastOpened"] = project.lastOpened;
    j["rootDirectory"] = project.rootDirectory.string();
    j["defaultScene"] = project.defaultScene;

    // Ensure default dirs exist.
    std::filesystem::create_directories(project.rootDirectory / "assets" / "scenes", ec);
    std::filesystem::create_directories(project.rootDirectory / "assets" / "textures", ec);
    std::filesystem::create_directories(project.rootDirectory / "assets" / "models", ec);

    std::ofstream file(project.path);
    if (!file.is_open()) {
        outError = "No se pudo escribir el archivo .kproj: " + project.path.string();
        return false;
    }
    file << j.dump(2);
    return true;
}

bool project_create(const std::filesystem::path& directory,
                    const std::string& name,
                    ProjectInfo& outProject,
                    std::string& outError) {
    if (name.empty()) {
        outError = "El nombre del proyecto no puede estar vacío.";
        return false;
    }

    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(directory / name, ec);
    if (ec) {
        outError = "Ruta de proyecto inválida: " + ec.message();
        return false;
    }

    const auto kprojPath = root / (name + ".kproj");
    if (std::filesystem::exists(kprojPath)) {
        outError = "Ya existe un proyecto en esa ubicación.";
        return false;
    }

    outProject.name = name;
    outProject.path = kprojPath;
    outProject.rootDirectory = root;
    outProject.version = "0.1.0";
    outProject.lastOpened = project_timestamp_now();

    if (!project_save(outProject, outError)) {
        return false;
    }

    // Create an empty default scene placeholder.
    const auto scenePath = root / outProject.defaultScene;
    if (!std::filesystem::exists(scenePath)) {
        json scene;
        scene["sceneVersion"] = 1;
        scene["name"] = "main";
        scene["entities"] = json::array();
        std::ofstream sf(scenePath);
        if (sf.is_open()) {
            sf << scene.dump(2);
        }
    }

    log::info("Proyecto creado: %s (%s)", name.c_str(), kprojPath.c_str());
    return true;
}

bool project_load(const std::filesystem::path& kprojPath,
                  ProjectInfo& outProject,
                  std::string& outError) {
    std::ifstream file(kprojPath);
    if (!file.is_open()) {
        outError = "No se pudo abrir el archivo .kproj: " + kprojPath.string();
        return false;
    }

    json j = json::parse(file, nullptr, false);
    if (j.is_discarded()) {
        outError = "Error leyendo .kproj: JSON inválido";
        return false;
    }

    outProject.name = j.value("name", kprojPath.stem().string());
    outProject.version = j.value("version", std::string("0.1.0"));
    outProject.lastOpened = j.value("lastOpened", std::string());
    outProject.defaultScene = j.value("defaultScene", std::string("assets/scenes/main.kscene"));
    outProject.path = kprojPath;
    if (j.contains("rootDirectory")) {
        outProject.rootDirectory = j["rootDirectory"].get<std::string>();
    } else {
        outProject.rootDirectory = kprojPath.parent_path();
    }

    return true;
}

bool project_delete_from_disk(const ProjectInfo& project, std::string& outError) {
    std::error_code ec;
    const auto& root = project.rootDirectory;
    if (root.empty()) {
        outError = "El directorio raíz del proyecto está vacío.";
        return false;
    }
    if (!std::filesystem::exists(root, ec)) {
        outError = "El directorio del proyecto no existe.";
        return false;
    }

    std::filesystem::remove_all(root, ec);
    if (ec) {
        outError = "No se pudo eliminar el proyecto: " + ec.message();
        return false;
    }
    return true;
}

} // namespace kitsu
