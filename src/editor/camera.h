#pragma once

#include "core/math.h"
#include "platform/window.h"

namespace kitsu {

// Serializable snapshot of an editor view, used for smooth view transitions.
struct EditorCameraPose {
    Vec3 position{};
    Vec3 pivot{};
    f32 yaw = 0.0f;
    f32 pitch = 0.0f;
    f32 orthoSize = 5.0f;
    bool orthographic = false;
};

struct EditorCamera {
    Vec3 position{9.0f, 6.5f, 9.0f};
    Vec3 pivot{0.0f};

    f32 yaw = 0.0f;   // radians, rotation around +Y
    f32 pitch = 0.0f; // radians, positive looks up

    f32 flySpeed = 6.0f;
    f32 fovY = 1.04719755f; // 60 degrees
    f32 zNear = 0.1f;
    f32 zFar = 2000.0f;

    // Projection. `projectionBlend` lets transitions morph smoothly between
    // perspective (0) and orthographic (1) instead of snapping.
    bool orthographic = false;
    f32 orthoSize = 5.0f; // half of the visible vertical world height
    bool twoD = false;
    f32 projectionBlend = 0.0f;

    // Smooth camera travel between views (compass, menu views, 2D toggle).
    bool transitioning = false;
    f32 transitionElapsed = 0.0f;
    f32 transitionDuration = 0.28f;
    EditorCameraPose transitionStart{};
    EditorCameraPose transitionTarget{};
    f32 transitionStartBlend = 0.0f;
    f32 transitionTargetBlend = 0.0f;

    // View saved when entering 2D mode so leaving it restores the 3D framing.
    bool has3DReturnPose = false;
    EditorCameraPose return3DPose{};

    bool focusing = false;
    Vec3 focusPosition{};
    Vec3 focusPivot{};
};

Vec3 editor_camera_forward(const EditorCamera& camera);
Vec3 editor_camera_up(const EditorCamera& camera);
Vec3 editor_camera_right(const EditorCamera& camera);
Mat4 editor_camera_view(const EditorCamera& camera);
Mat4 editor_camera_projection(const EditorCamera& camera, f32 aspect);
f32 editor_camera_units_per_pixel(const EditorCamera& camera,
                                  f32 distance,
                                  f32 viewportHeight);

EditorCameraPose editor_camera_pose(const EditorCamera& camera);
void editor_camera_transition_to(EditorCamera& camera,
                                 const EditorCameraPose& target,
                                 f32 duration = 0.28f);
// direction: 0 = +X, 1 = -X, 2 = +Y, 3 = -Y, 4 = +Z, 5 = -Z.
void editor_camera_snap_to_axis(EditorCamera& camera, int direction);
void editor_camera_toggle_orthographic(EditorCamera& camera);
void editor_camera_set_2d(EditorCamera& camera, bool enabled);

void editor_camera_init(EditorCamera& camera);
void editor_camera_update(EditorCamera& camera, const Input& input, f32 dt);

} // namespace kitsu
