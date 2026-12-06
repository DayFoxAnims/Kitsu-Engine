#pragma once

#include "core/math.h"

namespace kitsu {

struct EditorCamera;
struct EditorUI;

// Draws the axis compass in the top-right corner of the viewport. Clicking an
// axis starts a smooth camera transition to that side; clicking the center
// toggles perspective/orthographic. Returns true while the widget is hovered so
// viewport picking can be skipped.
bool view_gizmo_draw(EditorUI& ui,
                     const EditorCamera& camera,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     bool imageHovered);

} // namespace kitsu
