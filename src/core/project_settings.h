#pragma once

#include "core/types.h"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace kitsu {

enum class WindowMode : u8 { Windowed = 0, BorderlessFullscreen, ExclusiveFullscreen };
enum class VSyncMode : u8 { Off = 0, On, Adaptive };
enum class QualityPreset : u8 { Low = 0, Medium, High, Ultra, Custom };
enum class MsaaMode : u8 { Off = 0, X2 = 2, X4 = 4, X8 = 8 };
enum class FpsLimitMode : u8 { Unlimited = 0, Fps30, Fps60, Fps120, Fps144, Custom };
enum class AspectMode : u8 { Free = 0, Keep16x9, Keep16x10, Keep4x3, Keep21x9 };
enum class ExportDataMode : u8 { EmbeddedPack = 0, SidecarPack, LooseAssets };
enum class LogLevelSetting : u8 { Error = 0, Warn, Info, Debug };

enum class InputBindingType : u8 { Key = 0, MouseButton, MouseAxis, GamepadButton, GamepadAxis };

struct InputBinding {
    InputBindingType type = InputBindingType::Key;
    std::string code;      // SDL scancode name, mouse button name, gamepad button/axis name
    f32 scale = 1.0f;      // for axes: 1 or -1
    bool invert = false;
};

struct InputAction {
    std::string name;
    std::string label;
    std::vector<InputBinding> bindings;
};

struct InputAxis {
    std::string name;
    std::string label;
    std::string negativeAction; // action name for -1
    std::string positiveAction; // action name for +1
    std::string gamepadAxis;    // optional direct axis
    f32 deadzone = 0.15f;
    f32 sensitivity = 1.0f;
    bool invert = false;
    bool snap = true;
};

struct GeneralSettings {
    std::string productName;
    std::string version = "0.1.0";
    std::string company;
    std::string startScene = "assets/scenes/main.kscene";
    std::string fallbackScene = "assets/scenes/main.kscene";
    bool safeModeOnSceneError = true;
};

struct WindowSettings {
    WindowMode mode = WindowMode::Windowed;
    int width = 1280;
    int height = 720;
    bool resizable = true;
    bool maximized = false;
    bool startCentered = true;
    bool alwaysOnTop = false;
    bool showCursor = true;
    bool captureCursorOnStart = false;
    int minWidth = 640;
    int minHeight = 360;
};

struct QualitySettings {
    QualityPreset preset = QualityPreset::High;
    VSyncMode vsync = VSyncMode::On;
    FpsLimitMode fpsLimitMode = FpsLimitMode::Fps60;
    int fpsLimitCustom = 60;
    int backgroundFps = 10;
    MsaaMode msaa = MsaaMode::X4;
    f32 renderScale = 1.0f;
    bool shadows = true;
    f32 shadowDistance = 100.0f;
    int textureQuality = 2; // 0 low..3 ultra
    int anisotropicFiltering = 2;
};

struct RenderingSettings {
    f32 clearColor[4] = {0.08f, 0.09f, 0.10f, 1.0f};
    f32 cameraFovFallback = 60.0f;
    f32 cameraNearFallback = 0.1f;
    f32 cameraFarFallback = 1000.0f;
    AspectMode aspectMode = AspectMode::Free;
    bool hdr = false;
    bool postProcessing = false;
};

struct AudioSettings {
    bool enabled = true;
    f32 masterVolume = 1.0f;
    f32 musicVolume = 1.0f;
    f32 sfxVolume = 1.0f;
    f32 uiVolume = 1.0f;
    bool muteInBackground = false;
};

struct InputSettings {
    f32 mouseSensitivity = 1.0f;
    bool invertY = false;
    f32 gamepadDeadzone = 0.15f;
    bool enableKeyboard = true;
    bool enableMouse = true;
    bool enableGamepad = true;
    std::vector<InputAction> actions;
    std::vector<InputAxis> axes;
};

struct PhysicsSettings {
    f32 fixedTimestep = 1.0f / 60.0f;
    f32 gravityY = -9.81f;
    f32 maxDeltaTime = 0.1f;
    int solverIterations = 8;
};

struct RuntimeSettings {
    bool pauseOnFocusLoss = false;
    bool allowPause = true;
    bool showFpsOverlay = false;
    bool singleInstance = false;
    bool confirmOnQuit = false;
};

struct DebugSettings {
    LogLevelSetting logLevel = LogLevelSetting::Info;
    bool logToFile = false;
    std::string logFile = "kitsu.log";
    bool verboseConsole = false;
    bool showStats = false;
};

struct AssetSettings {
    ExportDataMode exportDataMode = ExportDataMode::EmbeddedPack;
    bool encryptPack = false;
    std::string encryptionKey;
    bool includeEngineShaders = true;
    bool validateOnLoad = true;
    std::vector<std::string> excludePatterns = {"*.psd", "*.blend", "*.blend1", ".git/**"};
};

struct ProjectSettings {
    u32 settingsVersion = 1;
    GeneralSettings general;
    WindowSettings window;
    QualitySettings quality;
    RenderingSettings rendering;
    AudioSettings audio;
    InputSettings input;
    PhysicsSettings physics;
    RuntimeSettings runtime;
    DebugSettings debug;
    AssetSettings assets;
};

ProjectSettings project_settings_defaults(const std::string& projectName = "KitsuGame",
                                         const std::string& defaultScene = "assets/scenes/main.kscene");
void project_settings_sanitize(ProjectSettings& s);
nlohmann::json project_settings_to_json(const ProjectSettings& s);
bool project_settings_load(const std::filesystem::path& projectRoot, ProjectSettings& out,
                           std::string& outError);
bool project_settings_from_json(const std::string& text, ProjectSettings& out,
                                std::string& outError);
bool project_settings_save(const std::filesystem::path& projectRoot, const ProjectSettings& s,
                           std::string& outError);
std::filesystem::path project_settings_path(const std::filesystem::path& projectRoot);

const char* window_mode_name(WindowMode m);
const char* vsync_mode_name(VSyncMode m);
const char* quality_preset_name(QualityPreset p);
const char* msaa_mode_name(MsaaMode m);
const char* export_data_mode_name(ExportDataMode m);

} // namespace kitsu
