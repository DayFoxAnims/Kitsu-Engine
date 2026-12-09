#pragma once

#include "core/log.h"
#include "core/math.h"
#include "core/project_settings.h"
#include "core/engine_settings.h"
#include "core/types.h"
#include "gfx/material.h"
#include "editor/gizmo.h"
#include "editor/camera.h"
#include "editor/icon_cache.h"
#include "platform/window.h"
#include "runtime/build_settings.h"
#include "scene/ui_input.h"
#include "scene/ui_theme.h"

#include <entt/entt.hpp>

#include <filesystem>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace kitsu {

class Scene;
class ScriptSystem;
struct EditorCamera;
struct InputMapState;

enum class AssetViewMode : u8 {
    Grid = 0,
    List,
};

enum class ConsoleViewMode : u8 {
    Compact = 0,
    Verbose,
};

struct ConsoleLine {
    log::Level level = log::Level::Info;
    std::string text;
    u32 count = 1;
};

enum class RuntimeState : u8 {
    Edit = 0,
    Playing,
    Paused,
};

struct EditorUI {
    bool showAbout = false;
    bool quitRequested = false;
    int createPrimitiveRequested = -1; // PrimitiveMesh value, -1 = none
    bool createCameraRequested = false;
    bool createSpriteRequested = false;
    bool create2DCameraRequested = false;
    int createUILayoutRequested = -1; // LayoutGroupType, -1 = none
    int createUIControlRequested = -1; // 0 button, 1 checkbox, 2 toggle, 3 slider, 4 progress
    int createUIAdvancedRequested = -1; // 0 scrollview, 1 input, 2 dropdown, 3 tabs, 4 radio
    bool createLightDirRequested = false;
    bool createLightPointRequested = false;
    bool createLightSpotRequested = false;
    bool createEmptyRequested = false;
    bool createCanvasRequested = false;
    bool createUIPanelRequested = false;
    bool createUIImageRequested = false;
    bool createUILabelRequested = false;

    // Runtime / Project menu actions.
    RuntimeState runtimeState = RuntimeState::Edit;
    bool playRequested = false;
    bool pauseRequested = false;
    bool stopRequested = false;
    bool buildRequested = false;
    bool projectSettingsRequested = false;

    // ScriptSystem vinculado para Play-in-Editor (no propietario).
    ScriptSystem* scriptSystem = nullptr;
    const InputMapState* inputState = nullptr;

    // Snapshot de la escena antes de Play (para restaurar al Stop).
    std::string playSnapshot;
    bool playSnapshotValid = false;
    // UUIDs seleccionadas antes de Play, para restaurar la selección al Stop.
    std::vector<std::string> playSelectedUUIDs;

    // Ventana de Juego: resolución/aspecto seleccionado (index en presets).
    int gameViewPreset = 0; // 0=Free Aspect, 1=16:9, 2=16:10, 3=4:3, 4=21:9, 5=9:16, 6=Custom
    int gameViewWidth = 1920;
    int gameViewHeight = 1080;
    f32 gameViewportWidth = 0.0f;
    f32 gameViewportHeight = 0.0f;
    // Projection used by the Game view renderer this frame (world-space UI
    // hit testing inside the editor).
    Mat4 gameViewProjection{1.0f};
    // Lets the mouse drive the UI while the Game view is open.
    bool playUI = false;
    UIInteraction gameUIInteraction;
    // Theme editor state (Canvas inspector).
    UITheme themeEditor;
    std::string themeEditorPath;

    // Pedir foco a una ventana dockeada (se consume en draw).
    const char* focusWindow = nullptr;

    // Scene file state.
    std::filesystem::path scenePath;
    bool sceneDirty = false;
    bool saveSceneRequested = false;
    bool saveSceneAsRequested = false;
    bool openSceneRequested = false;
    bool newSceneRequested = false;

    // Undo/redo (snapshot history lives in main, these are UI requests).
    bool undoRequested = false;
    bool redoRequested = false;
    bool canUndo = false;
    bool canRedo = false;

    // Asset moves/renames queued for reference remapping (processed by main
    // after the UI frame; pairs are oldPath -> newPath).
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> assetRemapPending;

    // Hierarchy state.
    entt::entity lastClicked = entt::null;
    entt::entity pendingSelect = entt::null;
    entt::entity renaming = entt::null;
    bool renameFocus = false;

    // Properties panel: visual component order per selection context.
    std::vector<std::string> componentOrder;
    std::string componentOrderContext;
    std::string draggingComponent;
    // Component clipboard (copy/paste properties)
    std::string componentClipboardType;
    std::vector<uint8_t> componentClipboardData;

    // Material UI
    int materialSelectedSlot = 0;
    bool materialSaveAsRequest = false;
    bool materialSaveAsLink = true;
    char materialSaveAsName[160] = {};
    MaterialData materialSaveAsData;
    entt::entity materialSaveAsEntity = entt::null;
    int materialSaveAsSlot = 0;

    // Camera preview.
    bool previewCamera = false;
    entt::entity previewCameraEntity = entt::null;

    // Asset browser.
    std::filesystem::path assetRoot;
    std::filesystem::path assetCurrent;
    AssetViewMode assetViewMode = AssetViewMode::Grid;
    f32 assetIconSize = 64.0f;
    IconCache icons;
    std::vector<std::filesystem::path> assetSelection;
    std::filesystem::path assetAnchor;
    std::vector<std::filesystem::path> assetClipboard;
    bool assetClipboardCut = false;
    bool assetRequestImport = false;
    bool assetRequestDeleteConfirm = false;
    // Set by the asset browser context menu; consumed after the asset panel
    // draws so the selection can be turned into a scene sprite.
    std::filesystem::path createSpriteFromAssetPath;
    // Asset naming dialog: 0 none, 1 create folder, 2 create lua, 3 create cpp, 4 rename
    int assetNameMode = 0;
    char assetNameBuf[256] = {};
    std::filesystem::path assetNameTarget;
    bool assetNamePopupRequest = false;

    // Console.
    std::vector<ConsoleLine> consoleLines;
    std::vector<ConsoleLine> consolePending;
    std::mutex consoleMutex;
    ConsoleViewMode consoleViewMode = ConsoleViewMode::Compact;
    f32 consoleFontSize = 14.0f;
    bool consoleAutoScroll = true;
    int consoleSelStart = -1;
    int consoleSelEnd = -1;

    // Infobar (resumen abajo).
    u32 consoleErrorCount = 0;
    u32 consoleWarnCount = 0;
    std::string infoBarMessage;
    log::Level infoBarLevel = log::Level::Info;
    bool focusConsoleRequested = false;

    // Build settings window.
    bool showBuildSettings = false;
    BuildSettings buildSettings;
    bool buildSettingsLoaded = false;
    int buildPresetSelected = 0;
    bool buildExportRequested = false;

    // Project settings window.
    bool showProjectSettings = false;
    ProjectSettings projectSettings;
    bool projectSettingsLoaded = false;
    bool projectSettingsDirty = false;
    int projectSettingsCategory = 0;
    char projectSettingsSearch[128] = {};
    int projectSettingsSelectedAction = 0;
    int projectSettingsSelectedAxis = 0;

    // Engine settings window (global, not per-project).
    bool showEngineSettings = false;
    EngineSettings engineSettings;
    bool engineSettingsLoaded = false;
    bool engineSettingsDirty = false;
    int engineSettingsCategory = 0;
    char engineSettingsSearch[128] = {};

    // Viewport tools and interaction.
    GizmoState gizmo;
    bool viewportSelectArmed = false;
    Vec2 viewportSelectStart{0.0f};

    // View changes requested from the menu, toolbar or compass. main consumes
    // these after editor_camera_update() so transitions start on the next frame.
    int viewSnapRequest = -1; // 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z
    bool viewOrthoToggleRequest = false;
    bool view2DToggleRequest = false;

    // 2D grid/pixel snapping (magnet). `snapGridSize2D` is in world units;
    // 0.01 behaves as one pixel at the engine's reference 100 px/unit.
    bool snapEnabled2D = true;
    f32 snapGridSize2D = 1.0f;
    bool snapRotation2D = true;
    f32 snapRotationDegrees2D = 15.0f;

    // Grid rules for the world grid: visibility and cell size.
    bool gridVisible = true;
    f32 gridCellSize = 1.0f;

    // Editor-only frame that represents the game resolution over the 2D
    // viewport. It is never rendered in the Game view or exported runtime.
    bool showCanvasGuide = true;

    // Viewport currently displayed in the editor: false = 3D, true = 2D.
    bool viewport2D = false;

    // Floating 2D layout tools panel (bottom-right of the viewport).
    bool layoutPanelCollapsed = false;

    // Independent viewport camera for the 2D tab; the 3D tab renders through
    // the editor camera owned by the runtime loop.
    EditorCamera viewportCamera2D;

    // Viewport panel info, consumed by the renderer after the UI is built.
    f32 viewportWidth = 0.0f;
    f32 viewportHeight = 0.0f;
    bool viewportHovered = false;
};

bool editor_ui_init(EditorUI& ui, const Window& window);
void editor_ui_shutdown(EditorUI& ui);

void editor_ui_begin_frame(EditorUI& ui);
void editor_ui_draw(EditorUI& ui,
                    Scene& scene,
                    unsigned int viewportTexture,
                    unsigned int gameTexture,
                    const EditorCamera& camera);
void editor_ui_end_frame(EditorUI& ui);

bool editor_ui_wants_mouse(const EditorUI& ui);
bool editor_ui_wants_keyboard(const EditorUI& ui);

// Matches Window's EventCallback signature.
void editor_ui_process_event(const SDL_Event& event, void* userData);

void editor_ui_push_console(EditorUI& ui, log::Level level, const std::string& text);
void editor_ui_flush_console(EditorUI& ui);

} // namespace kitsu
