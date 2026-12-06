#pragma once

#include "core/types.h"

#include <SDL.h>

namespace kitsu {

using EventCallback = void (*)(const SDL_Event& event, void* userData);

struct WindowConfig {
    int width = 1280;
    int height = 720;
    bool resizable = true;
    bool maximized = false;
    bool startCentered = true;
    bool alwaysOnTop = false;
    bool fullscreen = false;
    bool borderlessFullscreen = false;
    bool vsync = true;
    bool vsyncAdaptive = false;
    int msaaSamples = 4;
    bool showCursor = true;
    int minWidth = 320;
    int minHeight = 240;
};

struct Window {
    SDL_Window* handle = nullptr;
    SDL_GLContext gl = nullptr;
    EventCallback eventCallback = nullptr;
    void* eventUserData = nullptr;
    WindowConfig config;
};

// Per-frame input snapshot. Mouse deltas are in pixels and only accumulate
// while the cursor is captured (relative mouse mode).
struct Input {
    bool keys[SDL_NUM_SCANCODES] = {};
    bool pressed[SDL_NUM_SCANCODES] = {};
    bool mouse[3] = {}; // left, middle, right

    f32 dx = 0.0f;
    f32 dy = 0.0f;
    f32 wheel = 0.0f;

    bool captured = false;
    bool quit = false;
    bool resized = false;

    int width = 0;          // logical window size
    int height = 0;
    int drawableWidth = 0;  // pixel size, HiDPI aware
    int drawableHeight = 0;

    // Raw events for this frame (for custom handling like runtime pause).
    static constexpr u32 kMaxEvents = 64;
    SDL_Event events[kMaxEvents];
    u32 eventCount = 0;

    bool key(SDL_Scancode code) const { return keys[code]; }

    bool alt() const {
        return keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT];
    }
    bool ctrl() const {
        return keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
    }
    bool shift() const {
        return keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    }
};

bool window_init(Window& window, const char* title, const WindowConfig& config);
bool window_init(Window& window, const char* title, int width, int height);
void window_apply_config(Window& window, const WindowConfig& config);
void window_set_vsync(bool vsync, bool adaptive = false);
void window_shutdown(Window& window);

// Pumps events and refreshes the input snapshot. Call once per frame.
void window_pump(Window& window, Input& input);

// Enables/disables relative mouse mode (editor camera navigation).
void window_set_capture(Window& window, Input& input, bool capture);

// Optional per-event hook (used by UI backends). Called for every SDL event.
void window_set_event_callback(Window& window, EventCallback callback, void* userData);

void window_swap(Window& window);

} // namespace kitsu
