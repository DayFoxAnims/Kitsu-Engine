#pragma once

#include "core/math.h"
#include "scene/scene.h"

#include <vector>

namespace kitsu {

struct EditorCamera;

enum class EditorTool : u8 {
    Select = 0,
    Move,
    Rotate,
    Scale,
};

struct GizmoDrag {
    bool active = false;
    int axis = -1; // 0 = X, 1 = Y, 2 = Z, 3 = uniform scale
    Vec3 pivot{0.0f};
    f32 startParameter = 0.0f;
    f32 startAngle = 0.0f;
    f32 startScreenAngle = 0.0f;
    f32 startScreenDistance = 1.0f;
    f32 handleLength = 1.0f;

    std::vector<entt::entity> targets;
    std::vector<Transform> startTransforms;
    std::vector<Vec3> startWorldPositions;
    std::vector<Mat4> parentWorld;
};

// 2D resize drag used by the Select tool in 2D mode. It edits a sprite's size
// while keeping the opposite edge in place (the Transform is shifted as
// needed), so the handle under the cursor follows the mouse naturally.
struct Gizmo2DResize {
    bool active = false;
    int handle = -1; // 0=L, 1=R, 2=B, 3=T, 4=BL, 5=BR, 6=TR, 7=TL
    entt::entity target = entt::null;
    Mat4 startWorld{1.0f};
    Mat4 parentWorld{1.0f};
    Transform startTransform;
    Vec2 startSize{1.0f};
    Vec2 startPivot{0.5f};
};

// 2D resize/move drag for a UI widget (RectTransform). The rect is edited in
// canvas space; handles resize, the body moves, both respect grid snapping.
struct GizmoUIDrag {
    bool active = false;
    int handle = -1; // -1 = move body, 0..7 = resize handle
    entt::entity target = entt::null;
    RectTransform startRect;
    Vec2 startParentSize{1.0f};
    Vec2 startMouse{0.0f};
};

struct GizmoState {
    EditorTool tool = EditorTool::Move;

    // 2D snapping (magnet). Dragging snaps the moved handle/pivot to the grid
    // and rotation deltas to fixed steps. Only applied in 2D mode.
    bool snapEnabled = false;
    f32 snapGrid = 1.0f;
    bool snapRotation = true;
    f32 snapRotationDegrees = 15.0f;

    bool hovered = false;
    int hoverAxis = -1;
    GizmoDrag drag;

    // Select-tool handles that resize 2D sprites. Only used in 2D mode.
    int hoverResizeHandle = -1;
    Gizmo2DResize resize2D;

    // UI widget rect editing in the 2D viewport (-2 hover body is reported
    // through hoverResizeHandle).
    GizmoUIDrag dragUI;
};

// Draws the active gizmo and processes its mouse interaction. `viewportMin` and
// `viewportSize` describe the viewport image rectangle in screen space. Returns
// true when the gizmo is hovered or being dragged, so viewport click-selection
// can be skipped.
bool gizmo_draw(GizmoState& gizmo,
                Scene& scene,
                const EditorCamera& camera,
                const Mat4& viewProj,
                const Vec2& viewportMin,
                const Vec2& viewportSize,
                bool viewportHovered,
                bool blocked,
                bool twoD = false);

} // namespace kitsu
