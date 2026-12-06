#pragma once

#include "core/project_settings.h"
#include "platform/window.h"

#include <SDL.h>
#include <unordered_map>
#include <vector>

namespace kitsu {

struct InputMapState {
    std::unordered_map<std::string, bool> actionDown;
    std::unordered_map<std::string, bool> actionPressed;
    std::unordered_map<std::string, bool> actionReleased;
    std::unordered_map<std::string, f32> axisValues;
};

struct InputMapRuntime {
    std::vector<SDL_GameController*> controllers;
};

void input_map_init(InputMapRuntime& rt, const InputSettings& settings);
void input_map_shutdown(InputMapRuntime& rt);
void input_map_poll_controllers(InputMapRuntime& rt);

void input_map_update(InputMapState& state, const InputMapRuntime& rt,
                      const InputSettings& settings, const Input& input);
bool input_action_down(const InputMapState& state, const std::string& name);
bool input_action_pressed(const InputMapState& state, const std::string& name);
f32 input_axis(const InputMapState& state, const std::string& name);

const char* input_sdl_scancode_name(SDL_Scancode sc);
SDL_Scancode input_sdl_scancode_from_name(const std::string& name);

} // namespace kitsu
