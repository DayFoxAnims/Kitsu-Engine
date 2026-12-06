#include "editor/project_manager.h"

#include "core/log.h"

#include <imgui.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>

namespace kitsu {
namespace {

void refresh_selection(ProjectManagerUI& pm) {
    if (pm.selectedIndex < 0 ||
        pm.selectedIndex >= (int)pm.registry.projects.size()) {
        pm.selectedIndex = pm.registry.projects.empty() ? -1 : 0;
    }
}

void open_selected(ProjectManagerUI& pm) {
    if (pm.selectedIndex < 0 ||
        pm.selectedIndex >= (int)pm.registry.projects.size()) {
        return;
    }
    ProjectInfo& p = pm.registry.projects[pm.selectedIndex];
    p.lastOpened = project_timestamp_now();
    std::string err;
    project_save(p, err); // update lastOpened in .kproj
    project_registry_save(pm.registry);
    pm.selectedProject = p;
    pm.requestOpenEditor = true;
}

// Simple file/folder dialogs via zenity (available on this system).
// Returns empty string on cancel/error.
std::string run_zenity(const std::string& cmd) {
    std::array<char, 1024> buffer{};
    std::string result;
    std::unique_ptr<FILE, int (*)(FILE*)> pipe(popen(cmd.c_str(), "r"), pclose);
    if (!pipe) return {};
    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
        result += buffer.data();
    }
    // Trim trailing newline
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
        result.pop_back();
    }
    return result;
}

std::string dialog_open_kproj() {
    return run_zenity(
        "zenity --file-selection --title='Importar proyecto Kitsu' "
        "--file-filter='Kitsu Project (*.kproj) | *.kproj' 2>/dev/null");
}

std::string dialog_pick_folder() {
    return run_zenity(
        "zenity --file-selection --directory --title='Seleccionar directorio' "
        "2>/dev/null");
}

} // namespace

bool project_manager_init(ProjectManagerUI& pm) {
    project_registry_load(pm.registry);

    // Default new project dir to ~/KitsuProjects
    const char* home = std::getenv("HOME");
    std::filesystem::path defaultDir =
        home ? std::filesystem::path(home) / "KitsuProjects"
             : std::filesystem::current_path() / "KitsuProjects";
    std::snprintf(pm.newProjectDir, sizeof(pm.newProjectDir), "%s",
                  defaultDir.c_str());

    refresh_selection(pm);
    return true;
}

void project_manager_shutdown(ProjectManagerUI& pm) {
    project_registry_save(pm.registry);
}

void project_manager_draw(ProjectManagerUI& pm) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);

    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin("KitsuEngine - Gestor de Proyectos", nullptr, flags);

    ImGui::Text("Proyectos");
    ImGui::Separator();

    // Layout: left list, right buttons
    const float rightPanelWidth = 200.0f;
    ImVec2 contentSize = ImGui::GetContentRegionAvail();

    // Left: project list
    ImGui::BeginChild("##project_list",
                      ImVec2(contentSize.x - rightPanelWidth - 8.0f, 0),
                      true);

    for (int i = 0; i < (int)pm.registry.projects.size(); ++i) {
        const ProjectInfo& p = pm.registry.projects[i];
        ImGui::PushID(i);

        const bool selected = (pm.selectedIndex == i);
        std::string label = p.name;
        if (label.empty()) label = "(sin nombre)";

        if (ImGui::Selectable(label.c_str(), selected,
                              ImGuiSelectableFlags_AllowDoubleClick,
                              ImVec2(0, 0))) {
            pm.selectedIndex = i;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                open_selected(pm);
            }
        }

        // Project info below name
        ImGui::TextDisabled("  %s", p.path.string().c_str());
        if (!p.lastOpened.empty()) {
            ImGui::TextDisabled("  Último acceso: %s", p.lastOpened.c_str());
        }
        ImGui::TextDisabled("  Versión: %s", p.version.c_str());
        ImGui::Separator();

        ImGui::PopID();
    }

    if (pm.registry.projects.empty()) {
        ImGui::TextDisabled("No hay proyectos. Crea uno nuevo o importa uno existente.");
    }

    ImGui::EndChild();

    ImGui::SameLine();

    // Right: action buttons
    ImGui::BeginChild("##project_actions", ImVec2(0, 0), false);

    const float btnWidth = -1.0f;

    if (ImGui::Button("Nuevo Proyecto", ImVec2(btnWidth, 0))) {
        pm.showNewProject = true;
        std::memset(pm.newProjectName, 0, sizeof(pm.newProjectName));
        std::snprintf(pm.newProjectName, sizeof(pm.newProjectName), "NuevoProyecto");
    }

    const bool hasSelection =
        pm.selectedIndex >= 0 &&
        pm.selectedIndex < (int)pm.registry.projects.size();

    if (!hasSelection) ImGui::BeginDisabled();
    if (ImGui::Button("Abrir", ImVec2(btnWidth, 0))) {
        open_selected(pm);
    }
    if (!hasSelection) ImGui::EndDisabled();

    if (!hasSelection) ImGui::BeginDisabled();
    if (ImGui::Button("Editar", ImVec2(btnWidth, 0))) {
        pm.showEditProject = true;
        const auto& p = pm.registry.projects[pm.selectedIndex];
        std::snprintf(pm.editProjectName, sizeof(pm.editProjectName), "%s",
                      p.name.c_str());
    }
    if (!hasSelection) ImGui::EndDisabled();

    if (ImGui::Button("Importar", ImVec2(btnWidth, 0))) {
        const std::string path = dialog_open_kproj();
        if (!path.empty()) {
            ProjectInfo imported;
            std::string err;
            if (project_load(path, imported, err)) {
                imported.lastOpened = project_timestamp_now();
                project_registry_add_or_update(pm.registry, imported);
                project_registry_save(pm.registry);
                for (int i = 0; i < (int)pm.registry.projects.size(); ++i) {
                    if (pm.registry.projects[i].path == imported.path) {
                        pm.selectedIndex = i;
                        break;
                    }
                }
                pm.statusMessage = "Proyecto importado: " + imported.name;
            } else {
                pm.importError = err;
                pm.showImportError = true;
            }
        }
    }

    if (!hasSelection) ImGui::BeginDisabled();
    if (ImGui::Button("Eliminar", ImVec2(btnWidth, 0))) {
        pm.showDeleteConfirm = true;
    }
    if (!hasSelection) ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button("Salir", ImVec2(btnWidth, 0))) {
        pm.requestQuit = true;
    }

    if (!pm.statusMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", pm.statusMessage.c_str());
    }

    ImGui::EndChild();

    // --- Modals ---

    // New Project
    if (pm.showNewProject) {
        ImGui::OpenPopup("Nuevo Proyecto");
        pm.showNewProject = false;
    }
    if (ImGui::BeginPopupModal("Nuevo Proyecto", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("Nombre", pm.newProjectName, sizeof(pm.newProjectName));
        ImGui::InputText("Directorio", pm.newProjectDir, sizeof(pm.newProjectDir));
        ImGui::SameLine();
        if (ImGui::Button("...##browse_dir")) {
            const std::string dir = dialog_pick_folder();
            if (!dir.empty()) {
                std::snprintf(pm.newProjectDir, sizeof(pm.newProjectDir), "%s",
                              dir.c_str());
            }
        }

        ImGui::Separator();
        if (ImGui::Button("Crear", ImVec2(120, 0))) {
            ProjectInfo newProject;
            std::string err;
            if (project_create(pm.newProjectDir, pm.newProjectName, newProject, err)) {
                project_registry_add_or_update(pm.registry, newProject);
                project_registry_save(pm.registry);
                // select the new one
                for (int i = 0; i < (int)pm.registry.projects.size(); ++i) {
                    if (pm.registry.projects[i].path == newProject.path) {
                        pm.selectedIndex = i;
                        break;
                    }
                }
                pm.statusMessage = "Proyecto creado: " + newProject.name;
                ImGui::CloseCurrentPopup();
            } else {
                pm.statusMessage = "Error: " + err;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(120, 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Edit Project
    if (pm.showEditProject) {
        ImGui::OpenPopup("Editar Proyecto");
        pm.showEditProject = false;
    }
    if (ImGui::BeginPopupModal("Editar Proyecto", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::InputText("Nombre", pm.editProjectName, sizeof(pm.editProjectName));

        ImGui::Separator();
        if (ImGui::Button("Guardar", ImVec2(120, 0))) {
            if (hasSelection) {
                ProjectInfo& p = pm.registry.projects[pm.selectedIndex];
                p.name = pm.editProjectName;
                std::string err;
                project_save(p, err);
                project_registry_save(pm.registry);
                pm.statusMessage = "Proyecto actualizado.";
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(120, 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Delete confirm
    if (pm.showDeleteConfirm) {
        ImGui::OpenPopup("Eliminar Proyecto");
        pm.showDeleteConfirm = false;
    }
    if (ImGui::BeginPopupModal("Eliminar Proyecto", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        if (hasSelection) {
            const ProjectInfo& p = pm.registry.projects[pm.selectedIndex];
            ImGui::Text("Proyecto: %s", p.name.c_str());
            ImGui::TextDisabled("%s", p.path.string().c_str());
        }
        ImGui::Separator();
        ImGui::TextWrapped("¿Qué deseas hacer?");

        if (ImGui::Button("Quitar de la lista", ImVec2(180, 0))) {
            if (hasSelection) {
                project_registry_remove(pm.registry,
                                        pm.registry.projects[pm.selectedIndex].path);
                project_registry_save(pm.registry);
                pm.selectedIndex = -1;
                refresh_selection(pm);
                pm.statusMessage = "Proyecto eliminado de la lista.";
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Eliminar del disco", ImVec2(180, 0))) {
            if (hasSelection) {
                ProjectInfo& p = pm.registry.projects[pm.selectedIndex];
                std::string err;
                if (project_delete_from_disk(p, err)) {
                    project_registry_remove(pm.registry, p.path);
                    project_registry_save(pm.registry);
                    pm.selectedIndex = -1;
                    refresh_selection(pm);
                    pm.statusMessage = "Proyecto eliminado del disco.";
                } else {
                    pm.statusMessage = "Error: " + err;
                }
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(120, 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Import error
    if (pm.showImportError) {
        ImGui::OpenPopup("Error de importación");
        pm.showImportError = false;
    }
    if (ImGui::BeginPopupModal("Error de importación", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("%s", pm.importError.c_str());
        if (ImGui::Button("OK", ImVec2(120, 0))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::End();
}

} // namespace kitsu
