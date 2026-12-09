#include "gfx/gl.h"

#include "core/asset_guid.h"
#include "core/log.h"
#include "core/project.h"
#include "core/project_settings.h"
#include "editor/asset_refs.h"
#include "editor/camera.h"
#include "editor/editor_ui.h"
#include "editor/project_manager.h"
#include "editor/scene_history.h"
#include "gfx/framebuffer.h"
#include "gfx/grid.h"
#include "gfx/scene_renderer.h"
#include "gfx/ui_renderer.h"
#include "platform/paths.h"
#include "platform/window.h"
#include "runtime/build_exporter.h"
#include "runtime/runtime_process.h"
#include "scripting/script_build_manager.h"
#include "scripting/script_system.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"
#include "scene/camera_projection.h"

#include <SDL.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl2.h>
#include <glm/glm.hpp>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

void log_gl_info() {
    kitsu::log::info("OpenGL %s", (const char*)glGetString(GL_VERSION));
    kitsu::log::info("GPU     %s", (const char*)glGetString(GL_RENDERER));
    kitsu::log::info("GLSL    %s",
                     (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));

    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    kitsu::log::info("MSAA    %d muestras", samples);
}

std::string find_font_file(const char* fileName) {
    std::vector<std::filesystem::path> dirs;
    dirs.emplace_back(std::filesystem::path(kitsu::assets_dir()) / "fonts");

    const std::string projectRoot = kitsu::project_root_dir();
    if (!projectRoot.empty()) {
        dirs.emplace_back(std::filesystem::path(projectRoot) / "assets" / "fonts");
        dirs.emplace_back(std::filesystem::path(projectRoot) / "fonts");
    }

    if (const char* home = std::getenv("HOME")) {
        dirs.emplace_back(std::filesystem::path(home) / ".local" / "share" / "fonts");
        dirs.emplace_back(std::filesystem::path(home) / ".fonts");
    }
    if (const char* xdg = std::getenv("XDG_DATA_HOME")) {
        dirs.emplace_back(std::filesystem::path(xdg) / "fonts");
    }

    dirs.emplace_back("/usr/share/fonts/truetype/open-sans");
    dirs.emplace_back("/usr/share/fonts/truetype/opensans");
    dirs.emplace_back("/usr/share/fonts/opentype/open-sans");
    dirs.emplace_back("/usr/share/fonts/truetype/liberation");
    dirs.emplace_back("/usr/share/fonts/truetype/dejavu");
    dirs.emplace_back("/usr/share/fonts/truetype");
    dirs.emplace_back("/usr/share/fonts/TTF");
    dirs.emplace_back("/usr/local/share/fonts");

    for (const std::filesystem::path& dir : dirs) {
        std::error_code ec;
        const std::filesystem::path path = dir / fileName;
        if (std::filesystem::exists(path, ec)) return path.string();
    }
    return {};
}

ImFont* add_theme_font(ImGuiIO& io,
                       std::initializer_list<const char*> fileNames,
                       float size) {
    for (const char* fileName : fileNames) {
        const std::string path = find_font_file(fileName);
        if (path.empty()) continue;
        if (ImFont* font = io.Fonts->AddFontFromFileTTF(
                path.c_str(), size, nullptr, io.Fonts->GetGlyphRangesDefault())) {
            return font;
        }
    }
    return nullptr;
}

void apply_kitsu_imgui_style() {
    ImGuiStyle* style = &ImGui::GetStyle();

    // Soft gray chrome with generous rounding and orange fox accents.
    style->WindowPadding            = ImVec2(10, 10);
    style->WindowRounding           = 8.0f;
    style->WindowBorderSize         = 1.0f;
    style->WindowTitleAlign         = ImVec2(0.0f, 0.5f);
    style->FramePadding             = ImVec2(7, 4);
    style->FrameRounding            = 6.0f;
    style->FrameBorderSize          = 0.0f;
    style->ItemSpacing              = ImVec2(8, 6);
    style->ItemInnerSpacing         = ImVec2(6, 5);
    style->IndentSpacing            = 20.0f;
    style->ScrollbarSize            = 13.0f;
    style->ScrollbarRounding        = 10.0f;
    style->GrabMinSize              = 10.0f;
    style->GrabRounding             = 6.0f;
    style->PopupRounding            = 7.0f;
    style->ChildRounding            = 6.0f;
    style->TabRounding              = 6.0f;
    style->TabBorderSize            = 0.0f;

    ImGui::StyleColorsDark();
    ImVec4* c = style->Colors;

    const ImVec4 fox       = ImVec4(0.91f, 0.53f, 0.23f, 1.00f);
    const ImVec4 foxBright = ImVec4(0.98f, 0.62f, 0.29f, 1.00f);
    const ImVec4 foxDim    = ImVec4(0.79f, 0.43f, 0.17f, 1.00f);

    c[ImGuiCol_Text]                  = ImVec4(0.91f, 0.91f, 0.93f, 1.00f);
    c[ImGuiCol_TextDisabled]          = ImVec4(0.56f, 0.58f, 0.63f, 1.00f);
    c[ImGuiCol_WindowBg]              = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
    c[ImGuiCol_ChildBg]               = ImVec4(0.12f, 0.13f, 0.15f, 1.00f);
    c[ImGuiCol_PopupBg]               = ImVec4(0.14f, 0.15f, 0.18f, 0.98f);
    c[ImGuiCol_Border]                = ImVec4(0.23f, 0.25f, 0.29f, 1.00f);
    c[ImGuiCol_BorderShadow]          = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_FrameBg]               = ImVec4(0.16f, 0.18f, 0.21f, 1.00f);
    c[ImGuiCol_FrameBgHovered]        = ImVec4(0.22f, 0.25f, 0.29f, 1.00f);
    c[ImGuiCol_FrameBgActive]         = ImVec4(0.27f, 0.30f, 0.35f, 1.00f);
    c[ImGuiCol_TitleBg]               = ImVec4(0.11f, 0.12f, 0.14f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed]      = ImVec4(0.11f, 0.12f, 0.14f, 1.00f);
    c[ImGuiCol_TitleBgActive]         = ImVec4(0.16f, 0.18f, 0.21f, 1.00f);
    c[ImGuiCol_MenuBarBg]             = ImVec4(0.12f, 0.13f, 0.15f, 1.00f);
    c[ImGuiCol_ScrollbarBg]           = ImVec4(0.10f, 0.11f, 0.13f, 1.00f);
    c[ImGuiCol_ScrollbarGrab]         = ImVec4(0.29f, 0.32f, 0.37f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered]  = ImVec4(0.38f, 0.42f, 0.48f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]   = foxDim;
    c[ImGuiCol_CheckMark]             = fox;
    c[ImGuiCol_CheckboxSelectedBg]    = ImVec4(fox.x, fox.y, fox.z, 0.35f);
    c[ImGuiCol_SliderGrab]            = fox;
    c[ImGuiCol_SliderGrabActive]      = foxBright;
    c[ImGuiCol_Button]                = ImVec4(0.18f, 0.20f, 0.24f, 1.00f);
    c[ImGuiCol_ButtonHovered]         = ImVec4(0.25f, 0.28f, 0.33f, 1.00f);
    c[ImGuiCol_ButtonActive]          = foxDim;
    c[ImGuiCol_Header]                = ImVec4(0.18f, 0.20f, 0.24f, 1.00f);
    c[ImGuiCol_HeaderHovered]         = ImVec4(0.24f, 0.27f, 0.32f, 1.00f);
    c[ImGuiCol_HeaderActive]          = ImVec4(foxDim.x, foxDim.y, foxDim.z, 0.85f);
    c[ImGuiCol_Separator]             = ImVec4(0.23f, 0.25f, 0.29f, 1.00f);
    c[ImGuiCol_SeparatorHovered]      = fox;
    c[ImGuiCol_SeparatorActive]       = foxBright;
    c[ImGuiCol_ResizeGrip]            = ImVec4(fox.x, fox.y, fox.z, 0.18f);
    c[ImGuiCol_ResizeGripHovered]     = ImVec4(fox.x, fox.y, fox.z, 0.70f);
    c[ImGuiCol_ResizeGripActive]      = fox;
    c[ImGuiCol_InputTextCursor]       = ImVec4(0.91f, 0.91f, 0.93f, 1.00f);
    c[ImGuiCol_Tab]                   = ImVec4(0.14f, 0.16f, 0.19f, 1.00f);
    c[ImGuiCol_TabHovered]            = ImVec4(0.23f, 0.26f, 0.31f, 1.00f);
    c[ImGuiCol_TabSelected]           = ImVec4(0.20f, 0.23f, 0.27f, 1.00f);
    c[ImGuiCol_TabSelectedOverline]   = fox;
    c[ImGuiCol_TabDimmed]             = ImVec4(0.11f, 0.12f, 0.14f, 1.00f);
    c[ImGuiCol_TabDimmedSelected]     = ImVec4(0.16f, 0.18f, 0.21f, 1.00f);
    c[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(fox.x, fox.y, fox.z, 0.50f);
    c[ImGuiCol_DockingPreview]        = ImVec4(fox.x, fox.y, fox.z, 0.70f);
    c[ImGuiCol_DockingEmptyBg]        = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_PlotLines]             = ImVec4(0.55f, 0.58f, 0.64f, 1.00f);
    c[ImGuiCol_PlotLinesHovered]      = fox;
    c[ImGuiCol_PlotHistogram]         = ImVec4(0.55f, 0.58f, 0.64f, 1.00f);
    c[ImGuiCol_PlotHistogramHovered]  = fox;
    c[ImGuiCol_TableHeaderBg]         = ImVec4(0.15f, 0.17f, 0.20f, 1.00f);
    c[ImGuiCol_TableBorderStrong]     = ImVec4(0.23f, 0.25f, 0.29f, 1.00f);
    c[ImGuiCol_TableBorderLight]      = ImVec4(0.18f, 0.20f, 0.23f, 1.00f);
    c[ImGuiCol_TableRowBg]            = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_TableRowBgAlt]         = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
    c[ImGuiCol_TextLink]              = fox;
    c[ImGuiCol_TextSelectedBg]        = ImVec4(fox.x, fox.y, fox.z, 0.35f);
    c[ImGuiCol_TreeLines]             = ImVec4(0.29f, 0.32f, 0.37f, 1.00f);
    c[ImGuiCol_DragDropTarget]        = foxBright;
    c[ImGuiCol_DragDropTargetBg]      = ImVec4(fox.x, fox.y, fox.z, 0.15f);
    c[ImGuiCol_UnsavedMarker]         = fox;
    c[ImGuiCol_NavCursor]             = fox;
    c[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
    c[ImGuiCol_NavWindowingDimBg]     = ImVec4(0.02f, 0.02f, 0.03f, 0.45f);
    c[ImGuiCol_ModalWindowDimBg]      = ImVec4(0.02f, 0.02f, 0.03f, 0.55f);
}

void init_theme_fonts(ImGuiIO& io) {
    io.Fonts->Clear();
    add_theme_font(io, {"OpenSans-Light.ttf"}, 16.0f);
    add_theme_font(io, {"OpenSans-Regular.ttf", "OpenSans-Light.ttf",
                        "LiberationSans-Regular.ttf"}, 16.0f);
    add_theme_font(io, {"OpenSans-Light.ttf"}, 32.0f);
    add_theme_font(io, {"OpenSans-Regular.ttf", "OpenSans-Light.ttf",
                        "LiberationSans-Regular.ttf"}, 11.0f);
    add_theme_font(io, {"OpenSans-Bold.ttf", "OpenSans-Semibold.ttf",
                        "LiberationSans-Bold.ttf", "OpenSans-Light.ttf"}, 11.0f);
    if (io.Fonts->Fonts.Size == 0) io.Fonts->AddFontDefault();
    // Dear ImGui 1.92+ builds the atlas lazily through the backend once
    // ImGuiBackendFlags_RendererHasTextures is set. Calling Build() here
    // trips an assertion in the new font system.
    ImGui::GetStyle().FontSizeBase = 16.0f;
}

bool init_imgui(kitsu::Window& window, bool docking) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    if (docking) {
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.IniFilename = "kitsu_layout.ini";
    } else {
        io.IniFilename = nullptr;
    }

    init_theme_fonts(io);
    apply_kitsu_imgui_style();

    if (!ImGui_ImplSDL2_InitForOpenGL(window.handle, window.gl)) {
        kitsu::log::error("No se pudo inicializar ImGui SDL2");
        ImGui::DestroyContext();
        return false;
    }
    if (!ImGui_ImplOpenGL3_Init("#version 330 core")) {
        kitsu::log::error("No se pudo inicializar ImGui OpenGL3");
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        return false;
    }
    return true;
}

void shutdown_imgui() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
}

void begin_frame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
}

void end_frame(int drawableW, int drawableH) {
    ImGui::Render();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, drawableW, drawableH);
    glClearColor(0.10f, 0.11f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace

static std::string zenity_file_dialog(bool save, const std::filesystem::path& startDir) {
    std::string cmd = save
        ? "zenity --file-selection --save --confirm-overwrite --title='Guardar escena' --file-filter='Kitsu Scene (*.kscene) | *.kscene' 2>/dev/null"
        : "zenity --file-selection --title='Abrir escena' --file-filter='Kitsu Scene (*.kscene) | *.kscene' 2>/dev/null";
    if (!startDir.empty()) {
        cmd += " --filename=";
        cmd += "'" + (startDir / "").string() + "'";
    }
    std::array<char, 1024> buf{};
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    while (fgets(buf.data(), (int)buf.size(), pipe)) result += buf.data();
    pclose(pipe);
    while (!result.empty() && (result.back()=='\n' || result.back()=='\r')) result.pop_back();
    return result;
}

static void update_window_title(SDL_Window* win, const kitsu::ProjectInfo& project,
                                const std::filesystem::path& scenePath, bool dirty) {
    std::string name = scenePath.empty() ? "Escena sin título" : scenePath.stem().string();
    std::string title = "KitsuEngine - " + project.name + " - " + name;
    if (dirty) title += " *";

    // SDL_SetWindowTitle is relatively expensive (it talks to the window
    // manager). Only update it when the title actually changes instead of
    // rebuilding it every frame.
    static std::string lastTitle;
    if (title == lastTitle) return;
    lastTitle = title;
    SDL_SetWindowTitle(win, title.c_str());
}

// Al salir solo se persiste la escena de edición. Durante Play nunca se guarda
// el estado del sandbox; el snapshot previo a Play sigue siendo la verdad.
static bool confirm_quit_with_unsaved_changes(SDL_Window* win,
                                              kitsu::EditorUI& ui,
                                              kitsu::Scene& scene,
                                              const std::filesystem::path& currentScenePath) {
    if (ui.runtimeState != kitsu::RuntimeState::Edit) return true;
    if (!ui.sceneDirty) return true;

    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 2, "Guardar y salir" },
        { 0, 1, "Salir sin guardar" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancelar" },
    };
    const SDL_MessageBoxData mbd = {
        SDL_MESSAGEBOX_WARNING, win,
        "Cambios sin guardar",
        "La escena actual tiene cambios sin guardar. ¿Qué deseas hacer?",
        SDL_arraysize(buttons), buttons, nullptr
    };
    int buttonid = -1;
    if (SDL_ShowMessageBox(&mbd, &buttonid) != 0) {
        // Si el diálogo falla, no arriesgamos perder datos: cancelamos la salida.
        return false;
    }
    if (buttonid == 0) return false;
    if (buttonid == 1) return true;

    std::filesystem::path target = !currentScenePath.empty() ? currentScenePath : ui.scenePath;
    if (target.empty()) {
        std::string sel = zenity_file_dialog(true, std::filesystem::path{});
        if (sel.empty()) return false;
        target = sel;
        if (target.extension() != ".kscene") target += ".kscene";
    }
    std::string err;
    if (!kitsu::scene_save(scene, target, err)) {
        kitsu::log::error("No se pudo guardar la escena al salir: %s", err.c_str());
        return false;
    }
    ui.scenePath = target;
    ui.sceneDirty = false;
    kitsu::log::info("Escena guardada al salir: %s", target.string().c_str());
    return true;
}

int main(int, char**) {
    // --- Init SDL/GL once ---
    kitsu::Window window;
    if (!kitsu::window_init(window, "KitsuEngine - Gestor de Proyectos", 960, 640)) {
        return 1;
    }

    glewExperimental = GL_TRUE;
    const GLenum glewStatus = glewInit();
    if (glewStatus != GLEW_OK) {
        kitsu::log::error("glewInit fallo: %s",
                          (const char*)glewGetErrorString(glewStatus));
        kitsu::window_shutdown(window);
        return 1;
    }
    while (glGetError() != GL_NO_ERROR) {}
    log_gl_info();

    glEnable(GL_MULTISAMPLE);
    glDisable(GL_CULL_FACE);

    if (!init_imgui(window, false)) {
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::Input input;
    kitsu::window_set_event_callback(
        window, [](const SDL_Event& e, void*) { ImGui_ImplSDL2_ProcessEvent(&e); }, nullptr);

    // --- Phase 1: Project Manager ---
    kitsu::ProjectManagerUI pm;
    kitsu::project_manager_init(pm);

    while (!input.quit && !pm.requestQuit && !pm.requestOpenEditor) {
        kitsu::window_pump(window, input);

        const bool minimized =
            (SDL_GetWindowFlags(window.handle) & SDL_WINDOW_MINIMIZED) != 0;
        if (minimized || input.drawableWidth <= 0 || input.drawableHeight <= 0) {
            SDL_Delay(10);
            continue;
        }

        begin_frame();
        kitsu::project_manager_draw(pm);
        end_frame(input.drawableWidth, input.drawableHeight);
        kitsu::window_swap(window);

        if (input.quit) pm.requestQuit = true;
    }

    kitsu::project_manager_shutdown(pm);

    if (pm.requestQuit || !pm.requestOpenEditor) {
        shutdown_imgui();
        kitsu::window_shutdown(window);
        return 0;
    }

    kitsu::ProjectInfo project = pm.selectedProject;
    kitsu::set_project_root_dir(project.rootDirectory.string());

    // Create missing .meta sidecars once per project so every asset has a
    // stable GUID before scenes/materials start serializing references.
    kitsu::asset_guid_generate_missing(project.rootDirectory);

    kitsu::ProjectSettings projectSettings = kitsu::project_settings_defaults(project.name, project.defaultScene);
    {
        std::string psErr;
        kitsu::project_settings_load(project.rootDirectory, projectSettings, psErr);
        if (!psErr.empty()) kitsu::log::warn("Project settings: %s", psErr.c_str());
        projectSettings.general.productName = project.name;
        kitsu::project_settings_sanitize(projectSettings);
    }

    // --- Transition to Editor ---
    shutdown_imgui();

    SDL_SetWindowTitle(window.handle, ("KitsuEngine - " + project.name).c_str());
    SDL_SetWindowSize(window.handle, 1600, 900);
    SDL_SetWindowPosition(window.handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_MaximizeWindow(window.handle);
    SDL_SetWindowAlwaysOnTop(window.handle, SDL_FALSE);

    if (!init_imgui(window, true)) {
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::window_set_event_callback(
        window, [](const SDL_Event& e, void*) { ImGui_ImplSDL2_ProcessEvent(&e); }, nullptr);

    kitsu::GridRenderer grid;
    if (!kitsu::grid_init(grid)) {
        shutdown_imgui();
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::SceneRenderer sceneRenderer;
    if (!kitsu::scene_renderer_init(sceneRenderer)) {
        kitsu::grid_destroy(grid);
        shutdown_imgui();
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::UIRenderer uiRenderer;
    if (!kitsu::ui_renderer_init(uiRenderer)) {
        kitsu::log::warn("La UI de Canvas queda desactivada: no se pudo inicializar");
    }

    kitsu::Scene scene;
    std::filesystem::path currentScenePath = kitsu::project_default_scene_path(project);
    {
        std::string sceneErr;
        if (std::filesystem::exists(currentScenePath)) {
            if (!kitsu::scene_load(scene, currentScenePath, sceneErr)) {
                kitsu::log::warn("No se pudo cargar la escena: %s", sceneErr.c_str());
            }
        }
    }
    kitsu::SceneHistory sceneHistory;
    kitsu::scene_history_reset(sceneHistory, scene);

    kitsu::RuntimeProcess runtime;
    kitsu::BuildExporter buildExporter;
    kitsu::ScriptBuildManager scriptBuildManager;
    kitsu::ScriptSystem scriptSystemEditor;
    kitsu::InputMapRuntime inputRtEditor;
    kitsu::InputMapState inputStateEditor;

    kitsu::Framebuffer viewportFramebuffer;
    if (!kitsu::framebuffer_create(viewportFramebuffer, 1280, 720)) {
        kitsu::scene_renderer_destroy(sceneRenderer);
        kitsu::grid_destroy(grid);
        shutdown_imgui();
        kitsu::window_shutdown(window);
        return 1;
    }
    kitsu::Framebuffer gameFramebuffer;
    if (!kitsu::framebuffer_create(gameFramebuffer, 1280, 720)) {
        kitsu::framebuffer_destroy(viewportFramebuffer);
        kitsu::scene_renderer_destroy(sceneRenderer);
        kitsu::grid_destroy(grid);
        shutdown_imgui();
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::EditorCamera camera;
    kitsu::editor_camera_init(camera);
    // Default editor view: orthographic, straight from the front.
    camera.orthographic = true;
    camera.projectionBlend = 1.0f;
    camera.orthoSize = 5.0f;
    camera.twoD = false;
    camera.position = kitsu::Vec3(0.0f, 0.0f, 10.0f);
    camera.pivot = kitsu::Vec3(0.0f);
    camera.yaw = 0.0f;
    camera.pitch = 0.0f;

    // Set up EditorUI state (init was refactored; we do minimal setup here)
    kitsu::EditorUI ui;
    kitsu::editor_ui_init(ui, window);
    ui.scriptSystem = &scriptSystemEditor;
    ui.inputState = &inputStateEditor;
    ui.assetRoot = project.rootDirectory;
    ui.assetCurrent = project.rootDirectory;

    kitsu::input_map_init(inputRtEditor, projectSettings.input);
    ui.scenePath = currentScenePath;
    ui.sceneDirty = false;
    ui.projectSettings = projectSettings;
    ui.projectSettingsLoaded = true;

    kitsu::icon_cache_init(ui.icons,
                           std::filesystem::path(kitsu::assets_dir()) / "icons");

    kitsu::log::set_sink([&ui](kitsu::log::Level lvl, const std::string& msg) {
        kitsu::editor_ui_push_console(ui, lvl, msg);
    });

    scriptBuildManager.set_project_root(project.rootDirectory);
    scriptBuildManager.set_log_callback([&ui](kitsu::log::Level lvl, const std::string& msg) {
        kitsu::editor_ui_push_console(ui, lvl, msg);
    });

    // Reset input state
    input = kitsu::Input{};
    kitsu::window_set_event_callback(
        window, kitsu::editor_ui_process_event, &ui);

    const kitsu::f64 perfFrequency = (kitsu::f64)SDL_GetPerformanceFrequency();
    kitsu::u64 lastCounter = SDL_GetPerformanceCounter();

    kitsu::f64 historyAccumulator = 0.0;
    bool historyWasInteracting = false;

    update_window_title(window.handle, project, currentScenePath, ui.sceneDirty);
    auto lastAssetsScan = std::filesystem::file_time_type::min();
    auto scan_assets = [&](bool force){
        auto now = std::chrono::steady_clock::now();
        static auto lastScanWall = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        if (!force && now - lastScanWall < std::chrono::seconds(2)) return;
        lastScanWall = now;
        std::error_code ec;
        auto latest = std::filesystem::file_time_type::min();
        for (auto it = std::filesystem::recursive_directory_iterator(project.rootDirectory / "assets", ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) { ec.clear(); continue; }
            if (it->is_regular_file(ec)) {
                auto wt = it->last_write_time(ec);
                if (!ec && wt > latest) latest = wt;
            }
        }
        if (lastAssetsScan != std::filesystem::file_time_type::min() && latest > lastAssetsScan) {
            kitsu::log::info("Assets: cambios detectados, recargando shaders/iconos");
            kitsu::grid_reload(grid);
            kitsu::scene_renderer_reload(sceneRenderer);
            kitsu::ui_renderer_reload(uiRenderer);
            kitsu::icon_cache_shutdown(ui.icons);
            kitsu::icon_cache_init(ui.icons, std::filesystem::path(kitsu::assets_dir()) / "icons");
        }
        lastAssetsScan = latest;
    };
    scan_assets(true);

    while (!input.quit) {
        kitsu::window_pump(window, input);
        kitsu::input_map_poll_controllers(inputRtEditor);
        kitsu::input_map_update(inputStateEditor, inputRtEditor, projectSettings.input, input);

        const kitsu::u64 nowCounter = SDL_GetPerformanceCounter();
        kitsu::f64 dt = (kitsu::f64)(nowCounter - lastCounter) / perfFrequency;
        lastCounter = nowCounter;
        if (dt > 0.1) dt = 0.1;

        const Uint32 winFlags = SDL_GetWindowFlags(window.handle);
        const bool minimized = (winFlags & SDL_WINDOW_MINIMIZED) != 0;
        const bool focused = (winFlags & SDL_WINDOW_INPUT_FOCUS) != 0 ||
                             (winFlags & SDL_WINDOW_MOUSE_FOCUS) != 0;
        if (minimized || input.drawableWidth <= 0 || input.drawableHeight <= 0) {
            SDL_Delay(16);
            continue;
        }
        if (!focused) {
            runtime.poll();
            kitsu::editor_ui_flush_console(ui);
            static Uint32 lastIdleRender = 0;
            const Uint32 nowMs = SDL_GetTicks();
            // Wake on recent console logs: flush_console already moved pending; track by checking line count change is hard here.
            // Use a simple 1fps idle render; runtime log sink pushes into pending which flush processes on render.
            if (nowMs - lastIdleRender < 1000) {
                SDL_Delay(16);
                continue;
            }
            lastIdleRender = nowMs;
        }

        begin_frame();
        kitsu::editor_ui_draw(ui, scene,
                              kitsu::framebuffer_texture(viewportFramebuffer),
                              kitsu::framebuffer_texture(gameFramebuffer),
                              camera);

        // Play-in-Editor: ejecutar scripts en el loop del editor.
        if (ui.runtimeState == kitsu::RuntimeState::Playing) {
            scriptSystemEditor.update(scene, (kitsu::f32)dt, inputStateEditor);
            for (const kitsu::ScriptLogEntry& entry : scriptSystemEditor.logs()) {
                if (entry.level == kitsu::log::Level::Error) kitsu::log::error("[Script] %s", entry.message.c_str());
                else if (entry.level == kitsu::log::Level::Warn) kitsu::log::warn("[Script] %s", entry.message.c_str());
                else kitsu::log::info("[Script] %s", entry.message.c_str());
            }
            scriptSystemEditor.clear_logs();

            if (scriptSystemEditor.has_scene_request()) {
                kitsu::ScriptSceneRequest req = scriptSystemEditor.consume_scene_request();
                std::filesystem::path target;
                if (req.type == kitsu::ScriptSceneRequest::Type::Reload) {
                    target = currentScenePath;
                } else {
                    std::filesystem::path p(req.path);
                    if (p.is_relative()) {
                        std::string s = req.path;
                        for (char& c : s) if (c == '\\') c = '/';
                        if (s.rfind("assets/", 0) == 0) target = project.rootDirectory / s;
                        else target = project.rootDirectory / "assets" / "scenes" / s;
                    } else target = p;
                }
                if (target.empty()) {
                    kitsu::log::warn("[Script] scene.load/reload: no hay ruta de escena válida");
                } else {
                    std::string err;
                    kitsu::Scene loaded;
                    if (kitsu::scene_load(loaded, target, err)) {
                        scriptSystemEditor.shutdown();
                        scene = std::move(loaded);
                        scene.rebuild_uuid_map();
                        // During Play, scene loads are sandboxed: do not overwrite the
                        // editor's on-disk scene path/state. Stop restores the snapshot.
                        kitsu::ScriptRuntimeConfig cfg{};
                        cfg.enableLua = true; cfg.enableCpp = true; cfg.hotReload = true;
                        cfg.sandboxLua = true; cfg.projectRoot = project.rootDirectory;
                        scriptSystemEditor.init(cfg);
                        scriptSystemEditor.set_current_scene_path(target.string());
                        kitsu::log::info("[Script] Escena cargada (sandbox Play): %s", target.string().c_str());
                    } else {
                        kitsu::log::error("[Script] No se pudo cargar escena '%s': %s",
                                          target.string().c_str(), err.c_str());
                    }
                }
            }
        }

        const bool uiWantsKeyboard = kitsu::editor_ui_wants_keyboard(ui);
        // Escape must never close the editor. Use the File menu or the window
        // close button to quit.
        if (ui.quitRequested) {
            input.quit = true;
        }
        if (input.quit) {
            if (!confirm_quit_with_unsaved_changes(window.handle, ui, scene, currentScenePath)) {
                input.quit = false;
            }
        }

        const bool navigationButton =
            input.mouse[2] ||
            (input.mouse[0] && (input.alt() || input.ctrl())) ||
            input.mouse[1];
        const bool canNavigate = ui.viewportHovered || input.captured;
        const bool wantCapture =
            navigationButton && canNavigate && !uiWantsKeyboard;
        kitsu::window_set_capture(window, input, wantCapture);

        // Scene file actions
        if (ui.newSceneRequested) {
            ui.newSceneRequested = false;
            if (ui.runtimeState != kitsu::RuntimeState::Edit) {
                kitsu::log::warn("Nueva escena bloqueada durante Play: detén Play para cambiar de escena.");
            } else {
                scene = kitsu::Scene{};
                currentScenePath.clear();
                ui.scenePath.clear();
                ui.sceneDirty = false;
                kitsu::scene_history_reset(sceneHistory, scene);
                kitsu::log::info("Nueva escena creada");
            }
        }
        if (ui.openSceneRequested) {
            ui.openSceneRequested = false;
            if (ui.runtimeState != kitsu::RuntimeState::Edit) {
                kitsu::log::warn("Abrir escena bloqueado durante Play: detén Play para cambiar de escena.");
            } else {
                std::string sel = zenity_file_dialog(false, project.rootDirectory / "assets" / "scenes");
                if (!sel.empty()) {
                    std::string err;
                    kitsu::Scene loaded;
                    if (kitsu::scene_load(loaded, sel, err)) {
                        scene = std::move(loaded);
                        currentScenePath = sel;
                        ui.scenePath = currentScenePath;
                        ui.sceneDirty = false;
                        kitsu::scene_history_reset(sceneHistory, scene);
                        kitsu::log::info("Escena abierta: %s", sel.c_str());
                    } else {
                        kitsu::log::error("Error abriendo escena: %s", err.c_str());
                    }
                }
            }
        }
        if (ui.saveSceneRequested) {
            ui.saveSceneRequested = false;
            if (ui.runtimeState != kitsu::RuntimeState::Edit) {
                kitsu::log::warn("Guardar escena bloqueado durante Play: detén Play para guardar cambios.");
            } else {
                std::filesystem::path target = ui.scenePath.empty() ? currentScenePath : ui.scenePath;
                if (target.empty()) {
                    ui.saveSceneAsRequested = true;
                } else {
                    std::string err;
                    if (kitsu::scene_save(scene, target, err)) {
                        currentScenePath = target;
                        ui.scenePath = target;
                        ui.sceneDirty = false;
                        kitsu::scene_history_sync(sceneHistory, scene);
                        kitsu::log::info("Escena guardada: %s", target.string().c_str());
                    } else {
                        kitsu::log::error("Error guardando escena: %s", err.c_str());
                    }
                }
            }
        }
        if (ui.saveSceneAsRequested) {
            ui.saveSceneAsRequested = false;
            if (ui.runtimeState != kitsu::RuntimeState::Edit) {
                kitsu::log::warn("Guardar escena bloqueado durante Play: detén Play para guardar cambios.");
            } else {
                std::string sel = zenity_file_dialog(true, project.rootDirectory / "assets" / "scenes");
                if (!sel.empty()) {
                    std::filesystem::path target = sel;
                    if (target.extension() != ".kscene") target += ".kscene";
                    std::string err;
                    if (kitsu::scene_save(scene, target, err)) {
                        currentScenePath = target;
                        ui.scenePath = target;
                        ui.sceneDirty = false;
                        kitsu::scene_history_sync(sceneHistory, scene);
                        kitsu::log::info("Escena guardada: %s", target.string().c_str());
                    } else {
                        kitsu::log::error("Error guardando escena: %s", err.c_str());
                    }
                }
            }
        }

        // Assets movidos/renombrados: remapear referencias en disco, en la
        // escena viva, en los snapshots del historial y en los settings.
        if (!ui.assetRemapPending.empty()) {
            for (const auto& [oldPath, newPath] : ui.assetRemapPending) {
                kitsu::remap_asset_files(project.rootDirectory, oldPath, newPath);

                if (kitsu::remap_scene_asset_references(scene, project.rootDirectory,
                                                        oldPath, newPath)) {
                    ui.sceneDirty = true;
                }
                kitsu::scene_history_remap_asset(sceneHistory, project.rootDirectory,
                                                 oldPath, newPath);

                const auto remap_setting = [&](std::string& value) {
                    if (const auto rewritten = kitsu::remap_asset_reference(
                            value, project.rootDirectory, oldPath, newPath)) {
                        value = *rewritten;
                    }
                };
                remap_setting(ui.projectSettings.general.startScene);
                remap_setting(ui.projectSettings.general.fallbackScene);
                remap_setting(projectSettings.general.startScene);
                remap_setting(projectSettings.general.fallbackScene);
                remap_setting(project.defaultScene);

                if (!currentScenePath.empty()) {
                    currentScenePath = kitsu::remap_asset_path(
                        currentScenePath, project.rootDirectory, oldPath, newPath);
                    ui.scenePath = currentScenePath;
                }
            }
            ui.assetRemapPending.clear();
        }

        // Undo/redo (solo Edit; el sandbox de Play no se registra).
        if (ui.runtimeState == kitsu::RuntimeState::Edit) {
            // Capturar cualquier edición pendiente antes de deshacer, para que
            // Ctrl+Z inmediato no se salte el último cambio.
            if ((ui.undoRequested || ui.redoRequested) &&
                kitsu::scene_history_tick(sceneHistory, scene, true, false)) {
                ui.sceneDirty = true;
            }
            if (ui.undoRequested) {
                ui.undoRequested = false;
                if (kitsu::scene_history_undo(sceneHistory, scene, true)) {
                    ui.sceneDirty = true;
                    ui.componentOrderContext.clear();
                    ui.gizmo.drag = kitsu::GizmoDrag{};
                    ui.renaming = entt::null;
                    ui.lastClicked = entt::null;
                    ui.pendingSelect = entt::null;
                    ui.previewCamera = false;
                    ui.previewCameraEntity = entt::null;
                    kitsu::log::info("Editor: deshacer");
                }
            }
            if (ui.redoRequested) {
                ui.redoRequested = false;
                if (kitsu::scene_history_redo(sceneHistory, scene, true)) {
                    ui.sceneDirty = true;
                    ui.componentOrderContext.clear();
                    ui.gizmo.drag = kitsu::GizmoDrag{};
                    ui.renaming = entt::null;
                    ui.lastClicked = entt::null;
                    ui.pendingSelect = entt::null;
                    ui.previewCamera = false;
                    ui.previewCameraEntity = entt::null;
                    kitsu::log::info("Editor: rehacer");
                }
            }
        } else {
            ui.undoRequested = false;
            ui.redoRequested = false;
        }

        // Registrar cambios de escena. Mientras un widget/gizmo está activo se
        // agrupa todo el gesto en un único paso de deshacer. Serializar la
        // escena cada frame sería caro, así que solo comprobamos al terminar
        // un gesto, al soltar el ratón/Enter o como máximo cada 250 ms.
        historyAccumulator += dt;
        {
            const bool interacting =
                ui.runtimeState == kitsu::RuntimeState::Edit &&
                (ui.gizmo.drag.active || ui.gizmo.dragUI.active ||
                 ImGui::IsAnyItemActive());
            const bool gestureEnded = historyWasInteracting && !interacting;
            const bool shouldCheck =
                ui.runtimeState == kitsu::RuntimeState::Edit &&
                !interacting &&
                (gestureEnded || historyAccumulator >= 0.25 ||
                 ImGui::IsMouseReleased(ImGuiMouseButton_Left) ||
                 ImGui::IsMouseReleased(ImGuiMouseButton_Right) ||
                 ImGui::IsKeyPressed(ImGuiKey_Enter) ||
                 ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
            if (shouldCheck) {
                historyAccumulator = 0.0;
                if (kitsu::scene_history_tick(sceneHistory, scene, true, false)) {
                    ui.sceneDirty = true;
                }
            }
            historyWasInteracting = interacting;
        }
        ui.canUndo = kitsu::scene_history_can_undo(sceneHistory);
        ui.canRedo = kitsu::scene_history_can_redo(sceneHistory);

        update_window_title(window.handle, project, currentScenePath, ui.sceneDirty);
        scan_assets(false);

        // Runtime requests (F5 handled here; menu sets flags in UI).
        if (!uiWantsKeyboard) {
            if (input.pressed[SDL_SCANCODE_F5]) {
                if (ui.runtimeState == kitsu::RuntimeState::Edit) {
                    ui.playRequested = true;
                } else {
                    ui.stopRequested = true;
                }
            }
        }

        runtime.poll();
        buildExporter.poll();
        scriptBuildManager.poll();

        if (ui.buildExportRequested) {
            ui.buildExportRequested = false;
            if (!ui.buildSettingsLoaded) {
                ui.buildSettings = kitsu::build_settings_load(project.rootDirectory);
                ui.buildSettingsLoaded = true;
            }
            auto& bs = ui.buildSettings;
            if (bs.presets.empty()) bs = kitsu::BuildSettings::defaults();
            int idx = ui.buildPresetSelected;
            if (idx < 0 || idx >= (int)bs.presets.size()) idx = 0;
            buildExporter.start(project, bs.presets[idx],
                [&ui](kitsu::log::Level lvl, const std::string& msg){
                    kitsu::editor_ui_push_console(ui, lvl, msg);
                });
        }

        if (ui.playRequested) {
            ui.playRequested = false;
            if (ui.runtimeState == kitsu::RuntimeState::Edit) {
                // Determine scene to run.
                std::filesystem::path sceneToRun = kitsu::project_default_scene_path(project);
                bool hasDefault = std::filesystem::exists(sceneToRun);
                if (!hasDefault) {
                    // Ask: use current scene or another scene.
                    // Simple SDL message box (blocking, fine for now).
                    const SDL_MessageBoxButtonData buttons[] = {
                        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Escena actual" },
                        { 0, 2, "Otra escena" },
                        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancelar" },
                    };
                    const SDL_MessageBoxData mbd = {
                        SDL_MESSAGEBOX_INFORMATION, window.handle,
                        "Escena por defecto", "No hay escena por defecto. ¿Qué deseas ejecutar?",
                        SDL_arraysize(buttons), buttons, nullptr
                    };
                    int buttonid = 0;
                    SDL_ShowMessageBox(&mbd, &buttonid);
                    if (buttonid == 1) {
                        // Save current scene to a temp runtime scene file.
                        sceneToRun = project.rootDirectory / "assets" / "scenes" / "__runtime_tmp.kscene";
                        std::string saveErr;
                        kitsu::scene_save(scene, sceneToRun, saveErr);
                    } else if (buttonid == 2) {
                        // Ask for a scene via zenity
                        std::string cmd = "zenity --file-selection --title='Seleccionar escena' --file-filter='Kitsu Scene (*.kscene) | *.kscene' 2>/dev/null";
                        std::array<char, 1024> buf{};
                        std::string result;
                        FILE* pipe = popen(cmd.c_str(), "r");
                        if (pipe) {
                            while (fgets(buf.data(), buf.size(), pipe)) result += buf.data();
                            pclose(pipe);
                        }
                        while (!result.empty() && (result.back()=='\n'||result.back()=='\r')) result.pop_back();
                        if (!result.empty()) sceneToRun = result;
                        else sceneToRun.clear();
                    } else {
                        sceneToRun.clear();
                    }
                }

                if (!sceneToRun.empty()) {
                    // If dirty, save temp before run to reflect current state
                    if (ui.sceneDirty || sceneToRun.filename() == "__runtime_tmp.kscene") {
                        auto tmp = project.rootDirectory / "assets" / "scenes" / "__runtime_tmp.kscene";
                        std::string saveErr;
                        if (kitsu::scene_save(scene, tmp, saveErr)) {
                            sceneToRun = tmp;
                        }
                    }
                    // Cerrar cualquier gesto pendiente antes de snapshotear,
                    // para que el historial no pierda la última edición.
                    if (kitsu::scene_history_tick(sceneHistory, scene, true, false)) {
                        ui.sceneDirty = true;
                    }
                    // Snapshot de la escena antes de Play para restaurar al Stop.
                    {
                        std::string snapErr;
                        ui.playSnapshotValid =
                            kitsu::scene_save_to_string(scene, ui.playSnapshot, snapErr);
                        if (!ui.playSnapshotValid) {
                            kitsu::log::error("Editor: no se pudo snapshot la escena: %s", snapErr.c_str());
                        }
                        ui.playSelectedUUIDs.clear();
                        for (entt::entity e : scene.selection()) {
                            if (const kitsu::ID* id = scene.registry().try_get<kitsu::ID>(e)) {
                                ui.playSelectedUUIDs.push_back(kitsu::uuid_to_string(id->value));
                            }
                        }
                    }

                    ui.runtimeState = kitsu::RuntimeState::Playing;
                    ui.focusWindow = "Juego";
                    {
                        kitsu::ScriptRuntimeConfig cfg;
                        cfg.projectRoot = project.rootDirectory;
                        cfg.enableLua = true;
                        cfg.enableCpp = true;
                        cfg.hotReload = true;
                        cfg.sandboxLua = true;
                        if (!scriptSystemEditor.init(cfg)) {
                            kitsu::log::error("Editor: ScriptSystem no se pudo inicializar");
                            ui.runtimeState = kitsu::RuntimeState::Edit;
                            ui.focusWindow = "3D";
                        } else {
                            scriptSystemEditor.set_current_scene_path(currentScenePath.string());
                        }
                    }
                }
            } else if (ui.runtimeState == kitsu::RuntimeState::Paused) {
                ui.runtimeState = kitsu::RuntimeState::Playing;
            }
        }
        if (ui.pauseRequested) {
            ui.pauseRequested = false;
            if (ui.runtimeState == kitsu::RuntimeState::Playing) {
                ui.runtimeState = kitsu::RuntimeState::Paused;
                kitsu::log::info("Runtime: Paused");
            } else if (ui.runtimeState == kitsu::RuntimeState::Paused) {
                ui.runtimeState = kitsu::RuntimeState::Playing;
                kitsu::log::info("Runtime: Resumed");
            }
        }
        if (ui.stopRequested) {
            ui.stopRequested = false;
            scriptSystemEditor.shutdown();
            scriptSystemEditor.clear_logs();

            // Restaurar escena al estado previo al Play.
            if (ui.playSnapshotValid) {
                std::string err;
                kitsu::Scene restored;
                if (kitsu::scene_load_from_memory(restored, ui.playSnapshot, "<play-snapshot>", err)) {
                    scene = std::move(restored);
                    scene.rebuild_uuid_map();
                    // Restaurar también la selección previa al Play.
                    scene.clear_selection();
                    if (!ui.playSelectedUUIDs.empty()) {
                        std::vector<entt::entity> selection;
                        for (const std::string& uuidStr : ui.playSelectedUUIDs) {
                            const entt::entity e =
                                scene.find_by_uuid(kitsu::uuid_from_string(uuidStr));
                            if (e != entt::null && scene.registry().valid(e)) selection.push_back(e);
                        }
                        if (!selection.empty()) scene.set_selection(selection);
                    }
                    kitsu::log::info("Editor: escena restaurada al estado previo al Play");
                } else {
                    kitsu::log::error("Editor: no se pudo restaurar escena: %s", err.c_str());
                }
                ui.playSnapshot.clear();
                ui.playSnapshotValid = false;
            }
            ui.playSelectedUUIDs.clear();

            // El estado restaurado es el nuevo baseline del historial: Play no
            // genera pasos de deshacer/rehacer.
            kitsu::scene_history_sync(sceneHistory, scene);
            ui.canUndo = kitsu::scene_history_can_undo(sceneHistory);
            ui.canRedo = kitsu::scene_history_can_redo(sceneHistory);

            ui.focusWindow = "3D";
            if (ui.runtimeState != kitsu::RuntimeState::Edit) {
                ui.runtimeState = kitsu::RuntimeState::Edit;
                kitsu::log::info("Runtime: Stop");
            }
        }
        if (ui.buildRequested) {
            ui.buildRequested = false;
            ui.showBuildSettings = true;
            ui.buildExportRequested = true;
        }
        // projectSettingsRequested is consumed by editor_ui_draw to open the window.

        // The viewport camera is per-tab: the 2D tab drives its own independent
        // camera, the 3D tab drives the editor camera.
        kitsu::EditorCamera& navCamera = ui.viewport2D ? ui.viewportCamera2D : camera;
        if (navCamera.transitioning) {
            // Transitions own the camera and ignore input; keep animating even
            // when the pointer leaves the viewport (for example after using a
            // menu or the compass).
            kitsu::editor_camera_update(navCamera, input, (kitsu::f32)dt);
        } else if (canNavigate && !uiWantsKeyboard) {
            kitsu::editor_camera_update(navCamera, input, (kitsu::f32)dt);
        }

        // View change requests from the menu, toolbar or compass. They are
        // applied after navigation so the transition always starts from the
        // latest camera pose.
        if (ui.view2DToggleRequest) {
            ui.view2DToggleRequest = false;
            ui.viewport2D = true;
            kitsu::EditorCamera& cam2D = ui.viewportCamera2D;
            cam2D.twoD = true;
            cam2D.orthographic = true;
            cam2D.projectionBlend = 1.0f;
            cam2D.transitioning = false;
            cam2D.transitionTargetBlend = 1.0f;
            cam2D.transitionElapsed = 0.0f;
        }
        if (ui.viewOrthoToggleRequest) {
            ui.viewOrthoToggleRequest = false;
            kitsu::editor_camera_toggle_orthographic(camera);
        }
        if (ui.viewSnapRequest >= 0) {
            if (!navCamera.twoD) {
                kitsu::editor_camera_snap_to_axis(navCamera, ui.viewSnapRequest);
            }
            ui.viewSnapRequest = -1;
        }

        scene.update_world_transforms();

        const int viewportWidth = (int)ui.viewportWidth;
        const int viewportHeight = (int)ui.viewportHeight;

        if (viewportWidth > 0 && viewportHeight > 0) {
            kitsu::framebuffer_resize(viewportFramebuffer,
                                      viewportWidth, viewportHeight);
            kitsu::framebuffer_bind(viewportFramebuffer);

            const kitsu::f32 aspect =
                (kitsu::f32)viewportFramebuffer.width /
                (kitsu::f32)viewportFramebuffer.height;

            // Viewport camera: the 2D tab renders through its own independent
            // 2D camera, the 3D tab through the editor 3D camera.
            kitsu::EditorCamera& viewportCamera =
                ui.viewport2D ? ui.viewportCamera2D : camera;
            kitsu::Mat4 view = kitsu::editor_camera_view(viewportCamera);
            kitsu::Mat4 projection =
                kitsu::editor_camera_projection(viewportCamera, aspect);
            kitsu::Vec3 cameraPos = viewportCamera.position;

            if (ui.previewCamera &&
                scene.registry().valid(ui.previewCameraEntity) &&
                scene.registry().any_of<kitsu::CameraComponent, kitsu::WorldTransform>(
                    ui.previewCameraEntity)) {
                const auto& camComp =
                    scene.registry().get<kitsu::CameraComponent>(ui.previewCameraEntity);
                const auto& world =
                    scene.registry().get<kitsu::WorldTransform>(ui.previewCameraEntity);
                const kitsu::Vec3 pos = kitsu::Vec3(world.matrix[3]);
                const kitsu::Vec3 forward =
                    glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 0, -1, 0)));
                const kitsu::Vec3 up =
                    glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 1, 0, 0)));
                view = glm::lookAt(pos, pos + forward, up);
                projection = kitsu::scene_camera_projection(camComp, aspect);
                cameraPos = pos;
            }

            const kitsu::Mat4 viewProjection = projection * view;
            const kitsu::Mat4 inverseViewProjection = glm::inverse(viewProjection);

            const bool grid2D =
                !ui.previewCamera &&
                std::abs(kitsu::editor_camera_forward(viewportCamera).z) > 0.999f;
            if (ui.gridVisible) {
                kitsu::grid_draw(grid, viewProjection, inverseViewProjection,
                                 grid2D ? kitsu::Vec3(viewportCamera.pivot.x,
                                                      viewportCamera.pivot.y,
                                                      0.0f)
                                        : cameraPos,
                                 grid2D ? 1 : 0,
                                 (grid2D && ui.snapEnabled2D)
                                     ? ui.snapGridSize2D
                                     : ui.gridCellSize,
                                 viewportCamera.orthoSize,
                                 viewportFramebuffer.width,
                                 viewportFramebuffer.height);
            }
            kitsu::scene_renderer_draw(sceneRenderer, scene,
                                       viewProjection, cameraPos,
                                       ui.runtimeState != kitsu::RuntimeState::Playing,
                                       true,
                                       ui.viewport2D);
            // Editor viewport: World Space canvases always; Screen Space and
            // Overlay canvases only while the 2D tab is active, so the game UI
            // panels are finally visible in the 2D viewport. In the 2D tab
            // every canvas is anchored to its Canvas object transform, so the
            // UI is local to the Canvas and does not follow the viewport camera.
            kitsu::ui_renderer_draw(uiRenderer, scene, viewProjection,
                                    viewportFramebuffer.width,
                                    viewportFramebuffer.height, ui.viewport2D, ui.viewport2D,
                                    &sceneRenderer.textures);
            kitsu::framebuffer_resolve(viewportFramebuffer);
        }

        // --- Render vista de Juego (sin grid, sin gizmos, cámara primary) ---
        const int gameW = (int)ui.gameViewportWidth;
        const int gameH = (int)ui.gameViewportHeight;
        if (gameW > 0 && gameH > 0) {
            // Calcular aspect según preset (para la cámara)
            kitsu::f32 gameAspect = (kitsu::f32)gameW / (kitsu::f32)gameH;
            if (ui.gameViewPreset >= 1 && ui.gameViewPreset <= 5) {
                static const int presetW[] = {0,16,16,4,21,9};
                static const int presetH[] = {0,9,10,3,9,16};
                gameAspect = (kitsu::f32)presetW[ui.gameViewPreset] / (kitsu::f32)presetH[ui.gameViewPreset];
            } else if (ui.gameViewPreset == 6 && ui.gameViewHeight > 0) {
                gameAspect = (kitsu::f32)ui.gameViewWidth / (kitsu::f32)ui.gameViewHeight;
            }

            kitsu::framebuffer_resize(gameFramebuffer, gameW, gameH);
            kitsu::framebuffer_bind(gameFramebuffer);

            // Limpiar siempre: el grid hace clear en el viewport, pero la vista
            // de juego no usa grid. Sin esto queda ghosting por frame anterior.
            glDisable(GL_SCISSOR_TEST);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthMask(GL_TRUE);
            glStencilMask(0xFF);
            glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

            const entt::entity primaryCam = scene.primary_camera();
            kitsu::Mat4 gameViewProjection(1.0f);
            if (primaryCam != entt::null && scene.registry().valid(primaryCam) &&
                scene.registry().any_of<kitsu::CameraComponent, kitsu::WorldTransform>(primaryCam)) {
                const auto& camComp = scene.registry().get<kitsu::CameraComponent>(primaryCam);
                const auto& world = scene.registry().get<kitsu::WorldTransform>(primaryCam);
                const kitsu::Vec3 pos = kitsu::Vec3(world.matrix[3]);
                const kitsu::Vec3 forward =
                    glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 0, -1, 0)));
                const kitsu::Vec3 up =
                    glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 1, 0, 0)));
                const kitsu::Mat4 gView = glm::lookAt(pos, pos + forward, up);
                const kitsu::Mat4 gProj = kitsu::scene_camera_projection(camComp, gameAspect);
                gameViewProjection = gProj * gView;
                kitsu::scene_renderer_draw(sceneRenderer, scene, gameViewProjection, pos, false);
            }
            ui.gameViewProjection = gameViewProjection;
            // Game view shows every canvas mode (Overlay, Camera, World Space).
            kitsu::ui_renderer_draw(uiRenderer, scene, gameViewProjection,
                                    gameFramebuffer.width, gameFramebuffer.height,
                                    true, false, &sceneRenderer.textures);
            kitsu::framebuffer_resolve(gameFramebuffer);
        }

        end_frame(input.drawableWidth, input.drawableHeight);
        kitsu::window_swap(window);
    }

    // No autoguardado al salir: la persistencia ocurre solo en Edit y con
    // confirmación (ver confirm_quit_with_unsaved_changes). Al salir durante
    // Play jamás se escribe el estado del sandbox en disco.

    runtime.stop();
    kitsu::log::clear_sink();

    kitsu::icon_cache_shutdown(ui.icons);
    kitsu::editor_ui_shutdown(ui);
    kitsu::ui_renderer_destroy(uiRenderer);
    kitsu::scene_renderer_destroy(sceneRenderer);
    kitsu::framebuffer_destroy(gameFramebuffer);
    kitsu::framebuffer_destroy(viewportFramebuffer);
    kitsu::grid_destroy(grid);
    shutdown_imgui();
    kitsu::window_shutdown(window);
    return 0;
}
