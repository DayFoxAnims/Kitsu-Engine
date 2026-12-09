#include "gfx/gl.h"

#include "core/asset_guid.h"
#include "core/asset_pack.h"
#include "core/crypto.h"
#include "core/log.h"
#include "core/project_settings.h"
#include "core/input_map.h"
#include "gfx/scene_renderer.h"
#include "gfx/ui_renderer.h"
#include "platform/paths.h"
#include "platform/window.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"
#include "scene/ui_input.h"
#include "scene/camera_projection.h"
#include "scripting/script_system.h"

#include <SDL.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

struct Args {
    std::filesystem::path projectPath;
    std::filesystem::path scenePath;
};

bool parse_args(int argc, char** argv, Args& args) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--project" && i + 1 < argc) args.projectPath = argv[++i];
        else if (a == "--scene" && i + 1 < argc) args.scenePath = argv[++i];
    }
    return true;
}

std::filesystem::path exe_dir() {
    char* base = SDL_GetBasePath();
    std::filesystem::path p = base ? std::filesystem::path(base) : std::filesystem::current_path();
    if (base) SDL_free(base);
    return p;
}

bool resolve_scene_key(const kitsu::AssetPack* pack, const std::filesystem::path& requested,
                       std::string& outKey) {
    if (!pack) return false;
    std::string key = kitsu::asset_pack_normalize_key(requested.generic_string());
    if (kitsu::asset_pack_has(*pack, key)) { outKey = key; return true; }

    // Common mismatch: manifest has assets/scenes/X but pack contains assets/X.
    const std::string filename = requested.filename().generic_string();
    if (!filename.empty()) {
        const std::string byName = kitsu::asset_pack_normalize_key("assets/scenes/" + filename);
        if (kitsu::asset_pack_has(*pack, byName)) { outKey = byName; return true; }
    }

    // Last-resort: pick first scene in pack.
    for (const auto& k : kitsu::asset_pack_keys(*pack)) {
        if (k.rfind("assets/scenes/", 0) == 0 && k.size() > 7 &&
            k.find(".kscene") != std::string::npos) {
            outKey = k;
            return true;
        }
    }
    return false;
}

void log_gl_info() {
    kitsu::log::info("OpenGL %s", (const char*)glGetString(GL_VERSION));
    kitsu::log::info("GPU     %s", (const char*)glGetString(GL_RENDERER));
}

entt::entity find_primary_camera(kitsu::Scene& scene) {
    auto view = scene.registry().view<kitsu::CameraComponent, kitsu::WorldTransform>();
    entt::entity fallback = entt::null;
    for (auto [e, cam, wt] : view.each()) {
        if (fallback == entt::null) fallback = e;
        if (cam.primary) return e;
    }
    return fallback;
}

} // namespace

int main(int argc, char** argv) {
    Args args;
    parse_args(argc, argv, args);

    const auto baseDir = exe_dir();

    kitsu::AssetPack pack;
    bool havePack = kitsu::asset_pack_load_embedded(pack);
    if (!havePack) havePack = kitsu::asset_pack_load_file(baseDir / "game.kpack", pack);
    if (!havePack) havePack = kitsu::asset_pack_load_file(baseDir / "data.kpack", pack);
    if (havePack) {
        // Encrypted pack: single file "__pack.enc" containing encrypted pack bytes.
        std::vector<uint8_t> enc;
        if (kitsu::asset_pack_read_bytes(pack, "__pack.enc", enc) && kitsu::crypto_is_encrypted(enc.data(), enc.size())) {
            const char* key = std::getenv("KITSU_PACK_KEY");
            std::string keyStr = key ? key : "";
            if (keyStr.empty()) {
                // Fallback: try project_settings.json inside pack? no, settings are also inside enc.
                kitsu::log::error("Player: pack encriptado pero falta KITSU_PACK_KEY");
            } else {
                kitsu::crypto_decrypt(enc, keyStr);
                kitsu::AssetPack plain;
                if (kitsu::asset_pack_parse(plain, enc.data(), enc.size())) {
                    pack = std::move(plain);
                    kitsu::log::info("Player: pack desencriptado");
                } else {
                    kitsu::log::error("Player: no se pudo parsear el pack tras desencriptar (clave incorrecta?)");
                }
            }
        }
        kitsu::assets_set_embedded(pack);
        kitsu::asset_guid_mark_dirty();
        kitsu::asset_guid_rebuild();
        kitsu::log::info("Player: datos cargados desde pack");
    }

    kitsu::ProjectSettings settings = kitsu::project_settings_defaults();
    const kitsu::AssetPack* packPtr = kitsu::assets_embedded();

    bool settingsLoaded = false;
    std::string settingsSource;
    std::filesystem::path projectRoot;

    auto load_settings_text = [&](const std::string& text, const std::string& source) {
        kitsu::ProjectSettings loaded;
        std::string loadErr;
        if (!kitsu::project_settings_from_json(text, loaded, loadErr)) {
            kitsu::log::warn("Player: settings inválidos en %s: %s", source.c_str(), loadErr.c_str());
            return false;
        }
        settings = loaded;
        settingsSource = source;
        return true;
    };

    auto load_settings_dir = [&](const std::filesystem::path& dir, const char* sourceLabel) {
        const auto p = dir / "project_settings.json";
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        return load_settings_text(text, std::string(sourceLabel) + p.string());
    };

    // 1) Editor Run/F5 passes --project: use the project's settings directly.
    if (!args.projectPath.empty()) {
        std::error_code ec;
        projectRoot = std::filesystem::is_directory(args.projectPath, ec)
                          ? args.projectPath
                          : args.projectPath.parent_path();
        if (!projectRoot.empty()) settingsLoaded = load_settings_dir(projectRoot, "proyecto ");
    }

    // 2) Exported game: settings embedded in the pack.
    if (!settingsLoaded && packPtr) {
        std::string stext;
        if (kitsu::asset_pack_read_text(*packPtr, "project_settings.json", stext)) {
            settingsLoaded = load_settings_text(stext, "pack");
        }
        if (!settingsLoaded) {
            std::string manifest;
            if (kitsu::asset_pack_read_text(*packPtr, "manifest.json", manifest)) {
                auto j = nlohmann::json::parse(manifest, nullptr, false);
                if (!j.is_discarded()) {
                    settings.general.productName = j.value("name", settings.general.productName);
                    settings.general.startScene = j.value("defaultScene", settings.general.startScene);
                    kitsu::log::info("Player: pack sin project_settings.json; usando manifest");
                }
            }
        }
    }

    // 3) Sidecar/loose-assets export: settings next to the executable or its assets/.
    if (!settingsLoaded) settingsLoaded = load_settings_dir(baseDir, "dist ");
    if (!settingsLoaded) settingsLoaded = load_settings_dir(baseDir / "assets", "dist assets ");
    if (!settingsLoaded) {
        kitsu::log::warn("Player: no se encontró project_settings.json; usando valores por defecto");
    } else {
        kitsu::log::info("Player: settings cargados desde %s", settingsSource.c_str());
    }
    kitsu::project_settings_sanitize(settings);

    kitsu::set_project_root_dir(projectRoot.empty() ? baseDir.string() : projectRoot.string());

    std::string projectName = settings.general.productName.empty() ? "KitsuGame" : settings.general.productName;
    std::string defaultScene = settings.general.startScene.empty() ? "assets/scenes/main.kscene" : settings.general.startScene;

    // CLI explicit scene takes precedence; otherwise project/pack manifest/default.
    if (args.scenePath.empty()) {
        if (!projectRoot.empty()) args.scenePath = projectRoot / defaultScene;
        else args.scenePath = defaultScene;
    }

    kitsu::WindowConfig wc;
    wc.width = settings.window.width;
    wc.height = settings.window.height;
    wc.resizable = settings.window.resizable;
    wc.maximized = settings.window.maximized;
    wc.startCentered = settings.window.startCentered;
    wc.alwaysOnTop = settings.window.alwaysOnTop;
    wc.fullscreen = settings.window.mode != kitsu::WindowMode::Windowed;
    wc.borderlessFullscreen = settings.window.mode == kitsu::WindowMode::BorderlessFullscreen;
    wc.vsync = settings.quality.vsync != kitsu::VSyncMode::Off;
    wc.vsyncAdaptive = settings.quality.vsync == kitsu::VSyncMode::Adaptive;
    wc.msaaSamples = (int)settings.quality.msaa;
    wc.showCursor = settings.window.showCursor;
    wc.minWidth = settings.window.minWidth;
    wc.minHeight = settings.window.minHeight;

    kitsu::Window window;
    if (!kitsu::window_init(window, projectName.c_str(), wc)) {
        return 1;
    }

    // Ensure configured windowed resolution is applied even if WM adjusted it.
    if (settings.window.mode == kitsu::WindowMode::Windowed) {
        if (!settings.window.maximized) SDL_RestoreWindow(window.handle);
        SDL_SetWindowSize(window.handle, settings.window.width, settings.window.height);
        if (settings.window.startCentered) {
            SDL_SetWindowPosition(window.handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
        if (settings.window.maximized) SDL_MaximizeWindow(window.handle);
    }
    kitsu::log::info("Player: ventana %dx%d modo=%d vsync=%d msaa=%d",
                     settings.window.width, settings.window.height,
                     (int)settings.window.mode, (int)settings.quality.vsync, (int)settings.quality.msaa);

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        kitsu::log::error("glewInit fallo");
        kitsu::window_shutdown(window);
        return 1;
    }
    while (glGetError() != GL_NO_ERROR) {}
    log_gl_info();
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    if (wc.msaaSamples > 0) glEnable(GL_MULTISAMPLE);
    SDL_ShowCursor(settings.window.showCursor ? SDL_ENABLE : SDL_DISABLE);

    kitsu::SceneRenderer sceneRenderer;
    if (!kitsu::scene_renderer_init(sceneRenderer)) {
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::UIRenderer uiRenderer;
    if (!kitsu::ui_renderer_init(uiRenderer)) {
        kitsu::log::warn("La UI de Canvas queda desactivada: no se pudo inicializar");
    }

    kitsu::Scene scene;
    std::string err;
    bool sceneLoaded = false;

    if (packPtr) {
        std::string key;
        if (resolve_scene_key(packPtr, args.scenePath, key)) {
            std::string sceneText;
            if (kitsu::asset_pack_read_text(*packPtr, key, sceneText)) {
                sceneLoaded = kitsu::scene_load_from_memory(scene, sceneText, key, err);
                if (sceneLoaded) kitsu::log::info("Player: escena cargada desde pack: %s", key.c_str());
            }
        } else {
            err = "No se encontró ninguna escena .kscene dentro del pack";
        }
    }

    if (!sceneLoaded) {
        std::filesystem::path scenePath = args.scenePath;
        if (scenePath.is_relative()) scenePath = baseDir / scenePath;
        sceneLoaded = kitsu::scene_load(scene, scenePath, err);
        if (sceneLoaded) kitsu::log::info("Player: escena cargada desde disco: %s", scenePath.string().c_str());
    }

    if (!sceneLoaded) {
        kitsu::log::error("No se pudo cargar escena: %s", err.c_str());
        if (packPtr) {
            auto keys = kitsu::asset_pack_keys(*packPtr);
            kitsu::log::error("Contenido del pack (%zu archivos):", keys.size());
            for (size_t i = 0; i < keys.size() && i < 40; ++i) {
                kitsu::log::error("  - %s", keys[i].c_str());
            }
            if (keys.size() > 40) kitsu::log::error("  ... (%zu más)", keys.size() - 40);
        }
        kitsu::ui_renderer_destroy(uiRenderer);
        kitsu::scene_renderer_destroy(sceneRenderer);
        kitsu::window_shutdown(window);
        return 1;
    }

    kitsu::Input input;
    kitsu::InputMapRuntime inputRt;
    kitsu::InputMapState inputState;
    kitsu::input_map_init(inputRt, settings.input);
    if (settings.window.captureCursorOnStart) kitsu::window_set_capture(window, input, true);

    kitsu::ScriptSystem scriptSystem;
    kitsu::ScriptRuntimeConfig scriptCfg;
    scriptCfg.enableLua = true;
    scriptCfg.enableCpp = true;
    scriptCfg.hotReload = true;
    scriptCfg.sandboxLua = true;
    scriptCfg.projectRoot = projectRoot.empty() ? baseDir : projectRoot;
    if (!scriptSystem.init(scriptCfg)) {
        kitsu::log::warn("Player: ScriptSystem no se pudo inicializar");
    } else {
        // track current scene path for scene.reload/current
        if (packPtr) scriptSystem.set_current_scene_path(args.scenePath);
        else {
            std::filesystem::path sp = args.scenePath;
            if (sp.is_relative()) sp = baseDir / sp;
            scriptSystem.set_current_scene_path(sp.string());
        }
    }

    const kitsu::f64 perfFrequency = (kitsu::f64)SDL_GetPerformanceFrequency();
    kitsu::u64 lastCounter = SDL_GetPerformanceCounter();
    bool runtimePaused = false;
    kitsu::UIInteraction uiInteraction;
    bool uiMouseWasDown = false;

    while (!input.quit) {
        kitsu::window_pump(window, input);
        kitsu::input_map_poll_controllers(inputRt);
        kitsu::input_map_update(inputState, inputRt, settings.input, input);

        const kitsu::u64 nowCounter = SDL_GetPerformanceCounter();
        kitsu::f64 dt = (kitsu::f64)(nowCounter - lastCounter) / perfFrequency;
        lastCounter = nowCounter;
        if (dt > settings.physics.maxDeltaTime) dt = settings.physics.maxDeltaTime;

        const Uint32 flags = SDL_GetWindowFlags(window.handle);
        const bool minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
        const bool hasFocus = (flags & SDL_WINDOW_INPUT_FOCUS) || (flags & SDL_WINDOW_MOUSE_FOCUS);
        if (minimized || input.drawableWidth <= 0 || input.drawableHeight <= 0) {
            SDL_Delay(10);
            continue;
        }
        if (!hasFocus && settings.runtime.pauseOnFocusLoss) {
            SDL_Delay((Uint32)std::max(1, 1000 / std::max(1, settings.quality.backgroundFps)));
            lastCounter = SDL_GetPerformanceCounter();
            continue;
        }

        // if (input.pressed[SDL_SCANCODE_ESCAPE]) input.quit = true;
        if (settings.runtime.allowPause && kitsu::input_action_pressed(inputState, "Pause")) runtimePaused = !runtimePaused;
        if (kitsu::input_action_pressed(inputState, "ToggleFullscreen")) {
            Uint32 fs = SDL_GetWindowFlags(window.handle) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP);
            SDL_SetWindowFullscreen(window.handle, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        }

        if (runtimePaused) {
            SDL_Delay(16);
            continue;
        }

        scriptSystem.update(scene, (kitsu::f32)dt, inputState);
        for (const kitsu::ScriptLogEntry& entry : scriptSystem.logs()) {
            if (entry.level == kitsu::log::Level::Error) kitsu::log::error("[Script] %s", entry.message.c_str());
            else if (entry.level == kitsu::log::Level::Warn) kitsu::log::warn("[Script] %s", entry.message.c_str());
            else kitsu::log::info("[Script] %s", entry.message.c_str());
        }
        scriptSystem.clear_logs();

        if (scriptSystem.has_scene_request()) {
            kitsu::ScriptSceneRequest req = scriptSystem.consume_scene_request();
            std::string reqPath = req.path;
            bool ok = false;
            std::string serr;
            if (req.type == kitsu::ScriptSceneRequest::Type::Reload) {
                reqPath = scriptSystem.current_scene_path();
            }
            if (!reqPath.empty()) {
                scriptSystem.shutdown();
                if (packPtr) {
                    std::string key;
                    if (resolve_scene_key(packPtr, reqPath, key)) {
                        std::string text;
                        if (kitsu::asset_pack_read_text(*packPtr, key, text)) {
                            kitsu::Scene loaded;
                            if (kitsu::scene_load_from_memory(loaded, text, key, serr)) {
                                scene = std::move(loaded);
                                scene.rebuild_uuid_map();
                                scriptSystem.init(scriptCfg);
                                scriptSystem.set_current_scene_path(reqPath);
                                ok = true;
                            }
                        } else serr = "no se pudo leer escena del pack";
                    } else serr = "escena no encontrada en pack";
                } else {
                    std::filesystem::path sp(reqPath);
                    if (sp.is_relative()) {
                        std::string s = reqPath;
                        for (char& c : s) if (c == '\\') c = '/';
                        if (s.rfind("assets/", 0) == 0) sp = scriptCfg.projectRoot / s;
                        else sp = scriptCfg.projectRoot / "assets" / "scenes" / s;
                    }
                    kitsu::Scene loaded;
                    if (kitsu::scene_load(loaded, sp, serr)) {
                        scene = std::move(loaded);
                        scene.rebuild_uuid_map();
                        scriptSystem.init(scriptCfg);
                        scriptSystem.set_current_scene_path(sp.string());
                        ok = true;
                    }
                }
                if (ok) kitsu::log::info("[Script] Escena cargada: %s", reqPath.c_str());
                else {
                    kitsu::log::error("[Script] No se pudo cargar escena '%s': %s", reqPath.c_str(), serr.c_str());
                    scriptSystem.init(scriptCfg);
                    scriptSystem.set_current_scene_path(reqPath);
                }
            }
        }

        scene.update_world_transforms();

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, input.drawableWidth, input.drawableHeight);
        glClearColor(settings.rendering.clearColor[0], settings.rendering.clearColor[1], settings.rendering.clearColor[2], settings.rendering.clearColor[3]);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        const kitsu::f32 aspect = (kitsu::f32)input.drawableWidth / (kitsu::f32)input.drawableHeight;
        kitsu::Mat4 view(1.0f);
        kitsu::Mat4 projection = glm::perspective(glm::radians(settings.rendering.cameraFovFallback), aspect, settings.rendering.cameraNearFallback, settings.rendering.cameraFarFallback);
        kitsu::Vec3 cameraPos(0.0f, 2.0f, 5.0f);
        view = glm::lookAt(cameraPos, kitsu::Vec3(0.0f), kitsu::Vec3(0.0f, 1.0f, 0.0f));

        const entt::entity camEntity = find_primary_camera(scene);
        if (camEntity != entt::null && scene.registry().valid(camEntity)) {
            const auto& camComp = scene.registry().get<kitsu::CameraComponent>(camEntity);
            const auto& world = scene.registry().get<kitsu::WorldTransform>(camEntity);
            const kitsu::Vec3 pos = kitsu::Vec3(world.matrix[3]);
            const kitsu::Vec3 forward = glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 0, -1, 0)));
            const kitsu::Vec3 up = glm::normalize(kitsu::Vec3(world.matrix * glm::vec4(0, 1, 0, 0)));
            view = glm::lookAt(pos, pos + forward, up);
            projection = kitsu::scene_camera_projection(camComp, aspect);
            cameraPos = pos;
        } else {
            // Simple fallback camera controlled by input mappings (if configured).
            static kitsu::f32 yaw = -90.0f, pitch = -10.0f;
            static kitsu::Vec3 fpos(0.0f, 2.0f, 5.0f);
            const float sens = settings.input.mouseSensitivity * 0.1f;
            float mx = settings.input.enableMouse ? input.dx * sens : 0.0f;
            float my = settings.input.enableMouse ? input.dy * sens : 0.0f;
            if (settings.input.invertY) my = -my;
            yaw += mx; pitch -= my;
            pitch = std::clamp(pitch, -89.0f, 89.0f);
            kitsu::Vec3 fwd;
            fwd.x = cos(glm::radians(yaw)) * cos(glm::radians(pitch));
            fwd.y = sin(glm::radians(pitch));
            fwd.z = sin(glm::radians(yaw)) * cos(glm::radians(pitch));
            fwd = glm::normalize(fwd);
            kitsu::Vec3 right = glm::normalize(glm::cross(fwd, kitsu::Vec3(0,1,0)));
            float speed = 4.0f * (kitsu::f32)dt;
            if (kitsu::input_action_down(inputState, "Sprint")) speed *= 2.0f;
            float h = kitsu::input_axis(inputState, "Horizontal");
            float v = kitsu::input_axis(inputState, "Vertical");
            // also direct actions if axes not configured
            if (h == 0.0f) { if (kitsu::input_action_down(inputState, "MoveRight")) h += 1; if (kitsu::input_action_down(inputState, "MoveLeft")) h -= 1; }
            if (v == 0.0f) { if (kitsu::input_action_down(inputState, "MoveForward")) v += 1; if (kitsu::input_action_down(inputState, "MoveBackward")) v -= 1; }
            fpos += fwd * (v * speed);
            fpos += right * (h * speed);
            cameraPos = fpos;
            view = glm::lookAt(fpos, fpos + fwd, kitsu::Vec3(0,1,0));
        }

        const kitsu::Mat4 vp = projection * view;

        // UI interaction for screen-space and world-space canvases.
        {
            int mx = 0, my = 0;
            const Uint32 buttons = SDL_GetMouseState(&mx, &my);
            const bool down = (buttons & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
            kitsu::UIInputState uiInput;
            uiInput.deltaTime = (kitsu::f32)dt;
            const kitsu::f32 scaleX = input.width > 0
                ? (kitsu::f32)input.drawableWidth / (kitsu::f32)input.width : 1.0f;
            const kitsu::f32 scaleY = input.height > 0
                ? (kitsu::f32)input.drawableHeight / (kitsu::f32)input.height : 1.0f;
            uiInput.mouse = kitsu::Vec2((kitsu::f32)mx * scaleX,
                                       (kitsu::f32)(input.height - my) * scaleY);
            uiInput.mouseInside = true;
            uiInput.mouseDown = down;
            uiInput.mousePressed = down && !uiMouseWasDown;
            uiInput.mouseReleased = !down && uiMouseWasDown;
            uiInput.wheel = input.wheel;
            uiInput.confirm = input.pressed[SDL_SCANCODE_RETURN] ||
                              input.pressed[SDL_SCANCODE_KP_ENTER];
            uiInput.cancel = input.pressed[SDL_SCANCODE_ESCAPE];
            uiInput.navigateUp = input.pressed[SDL_SCANCODE_UP];
            uiInput.navigateDown = input.pressed[SDL_SCANCODE_DOWN];
            uiInput.navigateLeft = input.pressed[SDL_SCANCODE_LEFT];
            uiInput.navigateRight = input.pressed[SDL_SCANCODE_RIGHT];
            uiInput.backspace = input.pressed[SDL_SCANCODE_BACKSPACE];
            uiInput.deleteForward = input.pressed[SDL_SCANCODE_DELETE];
            uiInput.caretLeft = input.pressed[SDL_SCANCODE_LEFT];
            uiInput.caretRight = input.pressed[SDL_SCANCODE_RIGHT];
            uiInput.caretHome = input.pressed[SDL_SCANCODE_HOME];
            uiInput.caretEnd = input.pressed[SDL_SCANCODE_END];
            const bool shiftDown = input.keys[SDL_SCANCODE_LSHIFT] ||
                                   input.keys[SDL_SCANCODE_RSHIFT];
            const bool ctrlDown = input.keys[SDL_SCANCODE_LCTRL] ||
                                  input.keys[SDL_SCANCODE_RCTRL];
            uiInput.shift = shiftDown;
            uiInput.focusNext =
                input.pressed[SDL_SCANCODE_TAB] && !shiftDown;
            uiInput.focusPrev =
                input.pressed[SDL_SCANCODE_TAB] && shiftDown;
            uiInput.selectAll = ctrlDown && input.pressed[SDL_SCANCODE_A];
            uiInput.copy = ctrlDown && input.pressed[SDL_SCANCODE_C];
            uiInput.cut = ctrlDown && input.pressed[SDL_SCANCODE_X];
            uiInput.paste = ctrlDown && input.pressed[SDL_SCANCODE_V];
            if (uiInput.paste) {
                char* clipboard = SDL_GetClipboardText();
                if (clipboard != nullptr) {
                    uiInput.clipboard = clipboard;
                    SDL_free(clipboard);
                }
            }
            for (kitsu::u32 i = 0; i < input.eventCount; ++i) {
                const SDL_Event& event = input.events[i];
                if (event.type == SDL_TEXTINPUT) {
                    uiInput.textInput += event.text.text;
                }
            }
            kitsu::ui_input_update(scene, uiInput, uiInteraction, vp,
                                   input.drawableWidth, input.drawableHeight,
                                   false);
            if (uiInteraction.clipboardOutSet) {
                SDL_SetClipboardText(uiInteraction.clipboardOut.c_str());
                uiInteraction.clipboardOutSet = false;
            }
            uiMouseWasDown = down;
        }

        // Exported game: never draw editor-only camera/light gizmos, but keep
        // shadows enabled.
        kitsu::scene_renderer_draw(sceneRenderer, scene, vp, cameraPos, false, true);
        kitsu::ui_renderer_draw(uiRenderer, scene, vp,
                                input.drawableWidth, input.drawableHeight, true,
                                false, &sceneRenderer.textures);

        kitsu::window_swap(window);

        if (settings.quality.vsync == kitsu::VSyncMode::Off && settings.quality.fpsLimitMode != kitsu::FpsLimitMode::Unlimited) {
            int limit = settings.quality.fpsLimitCustom;
            switch (settings.quality.fpsLimitMode) {
                case kitsu::FpsLimitMode::Fps30: limit = 30; break;
                case kitsu::FpsLimitMode::Fps60: limit = 60; break;
                case kitsu::FpsLimitMode::Fps120: limit = 120; break;
                case kitsu::FpsLimitMode::Fps144: limit = 144; break;
                default: break;
            }
            if (limit > 0) {
                const kitsu::f64 frameEnd = (kitsu::f64)SDL_GetPerformanceCounter() / perfFrequency;
                const kitsu::f64 frameStart = (kitsu::f64)nowCounter / perfFrequency;
                const kitsu::f64 target = 1.0 / (kitsu::f64)limit;
                const kitsu::f64 remaining = target - (frameEnd - frameStart);
                if (remaining > 0.001) SDL_Delay((Uint32)(remaining * 1000.0));
            }
        }
    }

    scriptSystem.shutdown();
    kitsu::input_map_shutdown(inputRt);
    kitsu::ui_renderer_destroy(uiRenderer);
    kitsu::scene_renderer_destroy(sceneRenderer);
    kitsu::window_shutdown(window);
    return 0;
}
