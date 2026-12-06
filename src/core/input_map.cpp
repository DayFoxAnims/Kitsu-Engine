#include "core/input_map.h"

#include <algorithm>
#include <cmath>

namespace kitsu {
namespace {

bool is_mouse_button(const std::string& code) {
    return code == "Left" || code == "Middle" || code == "Right";
}

int mouse_button_index(const std::string& code) {
    if (code == "Left") return 0;
    if (code == "Middle") return 1;
    if (code == "Right") return 2;
    return -1;
}

SDL_GameControllerButton gamepad_button_from_name(const std::string& n) {
    return SDL_GameControllerGetButtonFromString(n.c_str());
}

SDL_GameControllerAxis gamepad_axis_from_name(const std::string& n) {
    return SDL_GameControllerGetAxisFromString(n.c_str());
}

f32 apply_deadzone(f32 v, f32 dz) {
    const f32 av = std::abs(v);
    if (av < dz) return 0.0f;
    const f32 sign = v < 0.0f ? -1.0f : 1.0f;
    return sign * (av - dz) / (1.0f - dz);
}

f32 normalized_axis(Sint16 v) {
    if (v <= -32768) return -1.0f;
    return (f32)v / 32767.0f;
}

} // namespace

const char* input_sdl_scancode_name(SDL_Scancode sc) {
    const char* n = SDL_GetScancodeName(sc);
    return (n && *n) ? n : "Unknown";
}

SDL_Scancode input_sdl_scancode_from_name(const std::string& name) {
    if (name.empty()) return SDL_SCANCODE_UNKNOWN;
    return SDL_GetScancodeFromName(name.c_str());
}

void input_map_init(InputMapRuntime& rt, const InputSettings& settings) {
    input_map_shutdown(rt);
    if (!settings.enableGamepad) return;
    const int n = SDL_NumJoysticks();
    for (int i = 0; i < n; ++i) {
        if (!SDL_IsGameController(i)) continue;
        SDL_GameController* c = SDL_GameControllerOpen(i);
        if (c) rt.controllers.push_back(c);
    }
}

void input_map_shutdown(InputMapRuntime& rt) {
    for (auto* c : rt.controllers) if (c) SDL_GameControllerClose(c);
    rt.controllers.clear();
}

void input_map_poll_controllers(InputMapRuntime& rt) {
    for (auto* c : rt.controllers) {
        if (c) SDL_GameControllerUpdate();
    }
}

static bool binding_down(const InputBinding& b, const InputMapRuntime& rt, const InputSettings& settings, const Input& input) {
    switch (b.type) {
    case InputBindingType::Key:
        if (!settings.enableKeyboard) return false;
        return input.key(input_sdl_scancode_from_name(b.code));
    case InputBindingType::MouseButton:
        if (!settings.enableMouse) return false;
        { int idx = mouse_button_index(b.code); return idx >= 0 && input.mouse[idx]; }
    case InputBindingType::GamepadButton:
        if (!settings.enableGamepad) return false;
        for (auto* c : rt.controllers) {
            if (!c) continue;
            auto btn = gamepad_button_from_name(b.code);
            if (btn != SDL_CONTROLLER_BUTTON_INVALID && SDL_GameControllerGetButton(c, btn)) return true;
        }
        return false;
    case InputBindingType::GamepadAxis:
        if (!settings.enableGamepad) return false;
        for (auto* c : rt.controllers) {
            if (!c) continue;
            auto ax = gamepad_axis_from_name(b.code);
            if (ax == SDL_CONTROLLER_AXIS_INVALID) continue;
            f32 v = normalized_axis(SDL_GameControllerGetAxis(c, ax)) * b.scale;
            if (std::abs(v) > settings.gamepadDeadzone) return true;
        }
        return false;
    case InputBindingType::MouseAxis:
        return false;
    }
    return false;
}

static bool binding_pressed(const InputBinding& b, const InputMapRuntime& rt, const InputSettings& settings, const Input& input) {
    switch (b.type) {
    case InputBindingType::Key:
        if (!settings.enableKeyboard) return false;
        return input.pressed[input_sdl_scancode_from_name(b.code)];
    case InputBindingType::MouseButton:
        // Input doesn't track mouse pressed edge; approximate with down+event in pump would be better.
        // For now, pressed is not exact for mouse; runtime actions use down where possible.
        if (!settings.enableMouse) return false;
        { int idx = mouse_button_index(b.code); return idx >= 0 && input.mouse[idx]; }
    case InputBindingType::GamepadButton:
    case InputBindingType::GamepadAxis:
    case InputBindingType::MouseAxis:
        return binding_down(b, rt, settings, input);
    }
    return false;
}

void input_map_update(InputMapState& state, const InputMapRuntime& rt,
                      const InputSettings& settings, const Input& input) {
    state.actionPressed.clear();
    state.actionReleased.clear();

    std::unordered_map<std::string, bool> prevDown = state.actionDown;
    state.actionDown.clear();
    state.axisValues.clear();

    for (const auto& action : settings.actions) {
        bool down = false;
        bool pressed = false;
        for (const auto& b : action.bindings) {
            down = down || binding_down(b, rt, settings, input);
            pressed = pressed || binding_pressed(b, rt, settings, input);
        }
        state.actionDown[action.name] = down;
        bool was = prevDown.count(action.name) ? prevDown[action.name] : false;
        state.actionPressed[action.name] = down && !was;
        state.actionReleased[action.name] = !down && was;
        state.axisValues[action.name] = down ? 1.0f : 0.0f; // simple digital axis
    }

    for (const auto& axis : settings.axes) {
        f32 value = 0.0f;
        if (!axis.negativeAction.empty() && input_action_down(state, axis.negativeAction)) value -= 1.0f;
        if (!axis.positiveAction.empty() && input_action_down(state, axis.positiveAction)) value += 1.0f;

        if (!axis.gamepadAxis.empty() && settings.enableGamepad) {
            for (auto* c : rt.controllers) {
                if (!c) continue;
                auto ax = gamepad_axis_from_name(axis.gamepadAxis);
                if (ax == SDL_CONTROLLER_AXIS_INVALID) continue;
                f32 gv = normalized_axis(SDL_GameControllerGetAxis(c, ax));
                gv = apply_deadzone(gv, std::max(axis.deadzone, settings.gamepadDeadzone));
                gv *= axis.sensitivity;
                if (axis.invert) gv = -gv;
                if (std::abs(gv) > std::abs(value)) value = gv;
            }
        }
        if (axis.snap && ((value > 0 && input_action_down(state, axis.negativeAction)) ||
                          (value < 0 && input_action_down(state, axis.positiveAction)))) {
            value = 0.0f;
        }
        state.axisValues[axis.name] = std::clamp(value, -1.0f, 1.0f);
    }
}

bool input_action_down(const InputMapState& state, const std::string& name) {
    auto it = state.actionDown.find(name);
    return it != state.actionDown.end() && it->second;
}
bool input_action_pressed(const InputMapState& state, const std::string& name) {
    auto it = state.actionPressed.find(name);
    return it != state.actionPressed.end() && it->second;
}
f32 input_axis(const InputMapState& state, const std::string& name) {
    auto it = state.axisValues.find(name);
    return it != state.axisValues.end() ? it->second : 0.0f;
}

} // namespace kitsu
