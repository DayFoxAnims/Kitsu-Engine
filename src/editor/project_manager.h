#pragma once

#include "core/project.h"

#include <string>

namespace kitsu {

struct ProjectManagerUI {
    bool open = true;
    bool requestQuit = false;
    bool requestOpenEditor = false;
    ProjectInfo selectedProject;

    ProjectRegistry registry;
    int selectedIndex = -1;

    // New project modal
    bool showNewProject = false;
    char newProjectName[128] = "NuevoProyecto";
    char newProjectDir[512] = "";

    // Edit project modal
    bool showEditProject = false;
    char editProjectName[128] = "";

    // Import
    bool showImportError = false;
    std::string importError;

    // Delete confirm
    bool showDeleteConfirm = false;

    std::string statusMessage;
};

bool project_manager_init(ProjectManagerUI& pm);
void project_manager_shutdown(ProjectManagerUI& pm);
void project_manager_draw(ProjectManagerUI& pm);

} // namespace kitsu
