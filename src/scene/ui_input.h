#pragma once

#include "core/math.h"

#include <entt/entt.hpp>

namespace kitsu {

class Scene;

// Per-frame input snapshot in target-framebuffer pixels.
struct UIInputState {
    Vec2 mouse{0.0f};
    f32 deltaTime = 0.0f;
    bool mouseDown = false;
    bool mousePressed = false;  // went down this frame
    bool mouseReleased = false; // went up this frame
    bool mouseInside = true;
    f32 wheel = 0.0f;
    bool confirm = false; // Enter/Space pressed
    bool cancel = false;  // Escape pressed
    bool navigateUp = false;
    bool navigateDown = false;
    bool navigateLeft = false;
    bool navigateRight = false;
    bool focusNext = false; // Tab
    bool focusPrev = false; // Shift+Tab
    // Text editing
    std::string textInput; // typed UTF-8 characters this frame
    bool backspace = false;
    bool deleteForward = false;
    bool caretLeft = false;
    bool caretRight = false;
    bool caretHome = false;
    bool caretEnd = false;
    bool selectAll = false;
    bool shift = false;
    bool copy = false;
    bool cut = false;
    bool paste = false;
    std::string clipboard; // clipboard text available for paste this frame
};

// Persistent interaction state owned by the editor or the runtime.
struct UIInteraction {
    entt::entity hovered = entt::null;
    entt::entity pressed = entt::null;
    entt::entity focused = entt::null;
    entt::entity dragging = entt::null;
    entt::entity lastClicked = entt::null;
    int pressedSub = -1; // dropdown item / tab / radio option under the press
    bool mouseCaptured = false;
    // Copy/cut from a focused text field. The host reads this after the update
    // and forwards it to the platform clipboard when clipboardOutSet is true.
    std::string clipboardOut;
    bool clipboardOutSet = false;
};

// Updates hover/press/click/focus and control values for every Canvas widget.
// `sceneViewProj`, surface size and editorCanvasSpace must match the values
// used by ui_renderer_draw for the same pass.
void ui_input_update(Scene& scene,
                     const UIInputState& input,
                     UIInteraction& interaction,
                     const Mat4& sceneViewProj,
                     int surfaceWidth,
                     int surfaceHeight,
                     bool editorCanvasSpace);

} // namespace kitsu
