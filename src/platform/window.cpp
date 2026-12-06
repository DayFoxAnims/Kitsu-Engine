#include "platform/window.h"

#include "core/log.h"

#include <algorithm>
#include <cstring>

namespace kitsu {
namespace {

void set_gl_attribute(SDL_GLattr attr, int value) {
    if (SDL_GL_SetAttribute(attr, value) != 0) {
        log::warn("No se pudo configurar el atributo GL %d: %s", (int)attr, SDL_GetError());
    }
}

} // namespace

bool window_init(Window& window, const char* title, int width, int height) {
    WindowConfig cfg;
    cfg.width = width;
    cfg.height = height;
    return window_init(window, title, cfg);
}

void window_set_vsync(bool vsync, bool adaptive) {
    if (!vsync) {
        SDL_GL_SetSwapInterval(0);
        return;
    }
    if (adaptive) {
        if (SDL_GL_SetSwapInterval(-1) == 0) return;
    }
    if (SDL_GL_SetSwapInterval(1) != 0) {
        log::warn("V-Sync no disponible, se usa swap interval 0");
        SDL_GL_SetSwapInterval(0);
    }
}

void window_apply_config(Window& window, const WindowConfig& config) {
    window.config = config;
    if (window.handle == nullptr) return;

    // Leave fullscreen first so size/position changes reliably reach the WM.
    SDL_SetWindowFullscreen(window.handle, 0);
    SDL_SetWindowResizable(window.handle, config.resizable ? SDL_TRUE : SDL_FALSE);
    SDL_SetWindowMinimumSize(window.handle, std::max(1, config.minWidth), std::max(1, config.minHeight));
    SDL_SetWindowAlwaysOnTop(window.handle, config.alwaysOnTop ? SDL_TRUE : SDL_FALSE);

    if (config.fullscreen) {
        if (config.borderlessFullscreen) {
            SDL_SetWindowFullscreen(window.handle, SDL_WINDOW_FULLSCREEN_DESKTOP);
        } else {
            // Exclusive fullscreen: ask SDL for the requested display mode.
            SDL_DisplayMode requested{};
            requested.w = config.width;
            requested.h = config.height;
            requested.refresh_rate = 0;
            requested.format = SDL_PIXELFORMAT_UNKNOWN;
            SDL_DisplayMode closest{};
            if (SDL_GetClosestDisplayMode(0, &requested, &closest) != nullptr) {
                if (SDL_SetWindowDisplayMode(window.handle, &closest) != 0) {
                    log::warn("No se pudo aplicar el modo de pantalla %dx%d: %s",
                              config.width, config.height, SDL_GetError());
                }
            }
            SDL_SetWindowFullscreen(window.handle, SDL_WINDOW_FULLSCREEN);
        }
    } else {
        if (!config.maximized) SDL_RestoreWindow(window.handle);
        SDL_SetWindowSize(window.handle, std::max(1, config.width), std::max(1, config.height));
        if (config.startCentered) {
            SDL_SetWindowPosition(window.handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
        if (config.maximized) SDL_MaximizeWindow(window.handle);
    }

    SDL_ShowCursor(config.showCursor ? SDL_ENABLE : SDL_DISABLE);
    window_set_vsync(config.vsync, config.vsyncAdaptive);

    int actualW = 0, actualH = 0;
    SDL_GetWindowSize(window.handle, &actualW, &actualH);
    log::info("Ventana aplicada: solicitada %dx%d, real %dx%d, modo=%s%s",
              config.width, config.height, actualW, actualH,
              config.fullscreen ? (config.borderlessFullscreen ? "borderless" : "exclusive") : "windowed",
              config.maximized ? " maximizada" : "");
}

bool window_init(Window& window, const char* title, const WindowConfig& config) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0) {
        log::error("SDL_Init fallo: %s", SDL_GetError());
        return false;
    }

    set_gl_attribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    set_gl_attribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    set_gl_attribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    set_gl_attribute(SDL_GL_DOUBLEBUFFER, 1);
    set_gl_attribute(SDL_GL_DEPTH_SIZE, 24);
    set_gl_attribute(SDL_GL_STENCIL_SIZE, 8);
    const int msaa = config.msaaSamples > 0 ? config.msaaSamples : 0;
    set_gl_attribute(SDL_GL_MULTISAMPLEBUFFERS, msaa > 0 ? 1 : 0);
    set_gl_attribute(SDL_GL_MULTISAMPLESAMPLES, msaa);

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_SHOWN;
    if (config.resizable) flags |= SDL_WINDOW_RESIZABLE;
    // Fullscreen is applied by window_apply_config so exclusive mode can pick
    // the configured display mode first.

    const int x = config.startCentered ? SDL_WINDOWPOS_CENTERED : SDL_WINDOWPOS_UNDEFINED;
    const int y = config.startCentered ? SDL_WINDOWPOS_CENTERED : SDL_WINDOWPOS_UNDEFINED;
    window.handle = SDL_CreateWindow(title, x, y, config.width, config.height, flags);

    if (window.handle == nullptr) {
        log::error("SDL_CreateWindow fallo: %s", SDL_GetError());
        SDL_Quit();
        return false;
    }

    window.gl = SDL_GL_CreateContext(window.handle);
    if (window.gl == nullptr && msaa > 0) {
        log::warn("Contexto con MSAA %dx fallo (%s); reintentando sin MSAA", msaa, SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        window.gl = SDL_GL_CreateContext(window.handle);
    }

    if (window.gl == nullptr) {
        log::error("SDL_GL_CreateContext fallo: %s", SDL_GetError());
        SDL_DestroyWindow(window.handle);
        window.handle = nullptr;
        SDL_Quit();
        return false;
    }

    if (SDL_GL_MakeCurrent(window.handle, window.gl) != 0) {
        log::warn("SDL_GL_MakeCurrent fallo: %s", SDL_GetError());
    }

    window.config = config;
    window_apply_config(window, config);

    const char* driver = SDL_GetCurrentVideoDriver();
    log::info("Video driver: %s", driver != nullptr ? driver : "desconocido");

    return true;
}

void window_shutdown(Window& window) {
    if (window.gl != nullptr) {
        SDL_GL_DeleteContext(window.gl);
        window.gl = nullptr;
    }
    if (window.handle != nullptr) {
        SDL_DestroyWindow(window.handle);
        window.handle = nullptr;
    }
    SDL_Quit();
}

void window_set_capture(Window& window, Input& input, bool capture) {
    (void)window;
    if (capture == input.captured) {
        return;
    }

    if (SDL_SetRelativeMouseMode(capture ? SDL_TRUE : SDL_FALSE) != 0) {
        log::warn("SDL_SetRelativeMouseMode fallo: %s", SDL_GetError());
    }

    input.captured = capture;
    input.dx = 0.0f;
    input.dy = 0.0f;
    input.wheel = 0.0f;
}

void window_set_event_callback(Window& window, EventCallback callback, void* userData) {
    window.eventCallback = callback;
    window.eventUserData = userData;
}

void window_pump(Window& window, Input& input) {
    input.dx = 0.0f;
    input.dy = 0.0f;
    input.wheel = 0.0f;
    input.resized = false;
    input.eventCount = 0;
    std::memset(input.pressed, 0, sizeof(input.pressed));

    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
        if (input.eventCount < Input::kMaxEvents) {
            input.events[input.eventCount++] = event;
        }
        if (window.eventCallback != nullptr) {
            window.eventCallback(event, window.eventUserData);
        }

        switch (event.type) {
        case SDL_QUIT:
            input.quit = true;
            break;

        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                std::memset(input.keys, 0, sizeof(input.keys));
                input.mouse[0] = input.mouse[1] = input.mouse[2] = false;
                window_set_capture(window, input, false);
            }
            if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                event.window.event == SDL_WINDOWEVENT_RESIZED) {
                input.resized = true;
            }
            break;

        case SDL_MOUSEBUTTONDOWN:
            if (event.button.button >= SDL_BUTTON_LEFT && event.button.button <= SDL_BUTTON_RIGHT) {
                input.mouse[event.button.button - 1] = true;
            }
            break;

        case SDL_MOUSEBUTTONUP:
            if (event.button.button >= SDL_BUTTON_LEFT && event.button.button <= SDL_BUTTON_RIGHT) {
                input.mouse[event.button.button - 1] = false;
            }
            break;

        case SDL_MOUSEWHEEL:
            input.wheel += (f32)event.wheel.y *
                           (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f);
            break;

        case SDL_MOUSEMOTION:
            if (input.captured) {
                input.dx += (f32)event.motion.xrel;
                input.dy += (f32)event.motion.yrel;
            }
            break;

        case SDL_KEYDOWN:
            if (!event.key.repeat) {
                input.pressed[event.key.keysym.scancode] = true;
            }
            break;

        default:
            break;
        }
    }

    const Uint8* keyboard = SDL_GetKeyboardState(nullptr);
    for (int i = 0; i < SDL_NUM_SCANCODES; ++i) {
        input.keys[i] = keyboard[i] != 0;
    }

    SDL_GetWindowSize(window.handle, &input.width, &input.height);
    SDL_GL_GetDrawableSize(window.handle, &input.drawableWidth, &input.drawableHeight);
}

void window_swap(Window& window) {
    SDL_GL_SwapWindow(window.handle);
}

} // namespace kitsu
