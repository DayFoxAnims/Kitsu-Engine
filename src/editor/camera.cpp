#include "editor/camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace kitsu {
namespace {

constexpr f32 kLookSensitivity = 0.0026f;  // radians per pixel
constexpr f32 kOrbitSensitivity = 0.0045f; // radians per pixel
constexpr f32 kPitchLimit = 1.5533431f;    // ~89 degrees
constexpr f32 kFocusDistance = 9.0f;

Vec3 direction_from_angles(f32 yaw, f32 pitch) {
    const f32 cp = std::cos(pitch);
    return Vec3(cp * std::sin(yaw), std::sin(pitch), -cp * std::cos(yaw));
}

void aim_at_pivot(EditorCamera& camera) {
    const Vec3 toPivot = camera.pivot - camera.position;
    const f32 length = glm::length(toPivot);
    if (length < 1e-5f) {
        return;
    }
    const Vec3 direction = toPivot / length;
    camera.yaw = std::atan2(direction.x, -direction.z);
    camera.pitch = std::asin(std::clamp(direction.y, -1.0f, 1.0f));
}

void apply_look(EditorCamera& camera, f32 dx, f32 dy, f32 sensitivity) {
    camera.yaw += dx * sensitivity;
    camera.pitch -= dy * sensitivity;
    camera.pitch = std::clamp(camera.pitch, -kPitchLimit, kPitchLimit);
    camera.focusing = false;
}

} // namespace

Vec3 editor_camera_forward(const EditorCamera& camera) {
    return direction_from_angles(camera.yaw, camera.pitch);
}

Vec3 editor_camera_up(const EditorCamera& camera) {
    const Vec3 forward = editor_camera_forward(camera);
    // Derive the up vector from the horizontal right vector instead of the
    // world up. This stays continuous at the top/bottom poles (where lookAt
    // with world-up would flip) and gives smooth transitions to vertical views.
    const Vec3 right(std::cos(camera.yaw), 0.0f, std::sin(camera.yaw));
    return glm::normalize(glm::cross(right, forward));
}

Vec3 editor_camera_right(const EditorCamera& camera) {
    return Vec3(std::cos(camera.yaw), 0.0f, std::sin(camera.yaw));
}

Mat4 editor_camera_view(const EditorCamera& camera) {
    const Vec3 forward = editor_camera_forward(camera);
    return glm::lookAt(camera.position,
                       camera.position + forward,
                       editor_camera_up(camera));
}

Mat4 editor_camera_projection(const EditorCamera& camera, f32 aspect) {
    const f32 safeAspect = std::max(aspect, 0.0001f);
    const Mat4 perspective = glm::perspective(camera.fovY, safeAspect,
                                              camera.zNear, camera.zFar);

    const f32 halfHeight = std::max(camera.orthoSize, 0.001f);
    const f32 halfWidth = halfHeight * safeAspect;
    const Mat4 ortho = glm::ortho(-halfWidth, halfWidth, -halfHeight,
                                  halfHeight, camera.zNear, camera.zFar);

    const f32 blend = std::clamp(camera.projectionBlend, 0.0f, 1.0f);
    if (blend <= 0.0001f) {
        return perspective;
    }
    if (blend >= 0.9999f) {
        return ortho;
    }
    return perspective * (1.0f - blend) + ortho * blend;
}

f32 editor_camera_units_per_pixel(const EditorCamera& camera,
                                  f32 distance,
                                  f32 viewportHeight) {
    const f32 height = std::max(viewportHeight, 1.0f);
    const f32 orthoUnits = (2.0f * std::max(camera.orthoSize, 0.001f)) / height;
    const f32 perspUnits =
        (2.0f * std::max(distance, 0.05f) *
         std::tan(camera.fovY * 0.5f)) / height;
    const f32 blend = std::clamp(camera.projectionBlend, 0.0f, 1.0f);
    return perspUnits + (orthoUnits - perspUnits) * blend;
}

EditorCameraPose editor_camera_pose(const EditorCamera& camera) {
    EditorCameraPose pose;
    pose.position = camera.position;
    pose.pivot = camera.pivot;
    pose.yaw = camera.yaw;
    pose.pitch = camera.pitch;
    pose.orthoSize = camera.orthoSize;
    pose.orthographic = camera.orthographic;
    return pose;
}

void editor_camera_transition_to(EditorCamera& camera,
                                 const EditorCameraPose& target,
                                 f32 duration) {
    camera.transitionStart = editor_camera_pose(camera);
    camera.transitionTarget = target;
    camera.transitionStartBlend = camera.projectionBlend;
    camera.transitionTargetBlend = target.orthographic ? 1.0f : 0.0f;
    camera.transitionElapsed = 0.0f;
    camera.transitionDuration = std::max(duration, 0.01f);
    camera.transitioning = true;
    camera.focusing = false;
    // The UI reflects the destination immediately while the projection morphs.
    camera.orthographic = target.orthographic;
}

void editor_camera_snap_to_axis(EditorCamera& camera, int direction) {
    Vec3 side(0.0f);
    switch (direction) {
    case 0:
        side = Vec3(1.0f, 0.0f, 0.0f);
        break;
    case 1:
        side = Vec3(-1.0f, 0.0f, 0.0f);
        break;
    case 2:
        side = Vec3(0.0f, 1.0f, 0.0f);
        break;
    case 3:
        side = Vec3(0.0f, -1.0f, 0.0f);
        break;
    case 4:
        side = Vec3(0.0f, 0.0f, 1.0f);
        break;
    default:
        side = Vec3(0.0f, 0.0f, -1.0f);
        break;
    }

    f32 distance =
        std::max(glm::length(camera.position - camera.pivot), 0.05f);
    if (camera.orthographic || camera.twoD) {
        distance = std::max(distance, camera.orthoSize * 2.0f);
    }

    EditorCameraPose target = editor_camera_pose(camera);
    target.position = camera.pivot + side * distance;
    const Vec3 forward = glm::normalize(camera.pivot - target.position);
    target.pitch = std::asin(std::clamp(forward.y, -1.0f, 1.0f));
    target.yaw = std::atan2(forward.x, -forward.z);
    editor_camera_transition_to(camera, target);
}

void editor_camera_toggle_orthographic(EditorCamera& camera) {
    // 2D mode is always orthographic; leaving it is done through the 3D toggle.
    if (camera.twoD) {
        return;
    }

    EditorCameraPose target = editor_camera_pose(camera);
    const Vec3 forward = editor_camera_forward(camera);

    if (camera.orthographic) {
        // Preserve the apparent vertical size when going back to perspective.
        const f32 halfFovTan = std::tan(std::max(camera.fovY * 0.5f, 0.001f));
        const f32 distance =
            std::max(camera.orthoSize / halfFovTan, 0.05f);
        target.orthographic = false;
        target.position = camera.pivot - forward * distance;
    } else {
        const f32 distance =
            std::max(glm::length(camera.position - camera.pivot), 0.05f);
        target.orthographic = true;
        target.orthoSize =
            std::max(distance * std::tan(camera.fovY * 0.5f), 0.01f);
    }

    editor_camera_transition_to(camera, target);
}

void editor_camera_set_2d(EditorCamera& camera, bool enabled) {
    if (enabled == camera.twoD) {
        return;
    }

    if (enabled) {
        camera.return3DPose = editor_camera_pose(camera);
        camera.has3DReturnPose = true;

        const f32 distance =
            std::max(glm::length(camera.position - camera.pivot), 0.05f);
        const bool alreadyOrtho =
            camera.orthographic || camera.projectionBlend > 0.5f;
        const f32 halfHeight =
            alreadyOrtho
                ? std::max(camera.orthoSize, 0.05f)
                : std::max(distance * std::tan(camera.fovY * 0.5f), 0.05f);
        const f32 targetDistance =
            std::max(distance, halfHeight * 2.0f);

        EditorCameraPose target = editor_camera_pose(camera);
        target.pivot = camera.pivot;
        target.yaw = 0.0f;
        target.pitch = 0.0f;
        target.position = camera.pivot + Vec3(0.0f, 0.0f, targetDistance);
        target.orthographic = true;
        target.orthoSize = halfHeight;

        camera.twoD = true;
        editor_camera_transition_to(camera, target, 0.35f);
    } else {
        camera.twoD = false;

        EditorCameraPose target = camera.has3DReturnPose
                                      ? camera.return3DPose
                                      : editor_camera_pose(camera);
        if (!camera.has3DReturnPose) {
            target.orthographic = false;
        }
        camera.has3DReturnPose = false;
        editor_camera_transition_to(camera, target, 0.35f);
    }
}

void editor_camera_init(EditorCamera& camera) {
    camera.position = Vec3(9.0f, 6.5f, 9.0f);
    camera.pivot = Vec3(0.0f);
    camera.flySpeed = 6.0f;
    camera.fovY = 1.04719755f;
    camera.zNear = 0.1f;
    camera.zFar = 2000.0f;
    camera.orthographic = false;
    camera.orthoSize = 5.0f;
    camera.twoD = false;
    camera.projectionBlend = 0.0f;
    camera.transitioning = false;
    camera.transitionElapsed = 0.0f;
    camera.transitionDuration = 0.28f;
    camera.has3DReturnPose = false;
    camera.focusing = false;
    aim_at_pivot(camera);
}

void editor_camera_update(EditorCamera& camera, const Input& input, f32 dt) {
    // A view transition owns the camera until it finishes. Input is ignored for
    // its short duration so a click on the compass always lands on the target.
    if (camera.transitioning) {
        camera.transitionElapsed += dt;
        const f32 rawT = camera.transitionDuration > 0.0f
                             ? camera.transitionElapsed / camera.transitionDuration
                             : 1.0f;
        const f32 t = std::clamp(rawT, 0.0f, 1.0f);
        const f32 e = t * t * (3.0f - 2.0f * t);

        const f32 startRadius =
            std::max(glm::length(camera.transitionStart.position -
                                 camera.transitionStart.pivot),
                     0.05f);
        const f32 targetRadius =
            std::max(glm::length(camera.transitionTarget.position -
                                 camera.transitionTarget.pivot),
                     0.05f);
        const f32 radius = startRadius + (targetRadius - startRadius) * e;
        const Vec3 pivot = glm::mix(camera.transitionStart.pivot,
                                    camera.transitionTarget.pivot, e);

        f32 yawDelta = camera.transitionTarget.yaw - camera.transitionStart.yaw;
        while (yawDelta > kPi) {
            yawDelta -= 2.0f * kPi;
        }
        while (yawDelta < -kPi) {
            yawDelta += 2.0f * kPi;
        }

        const f32 yaw = camera.transitionStart.yaw + yawDelta * e;
        const f32 pitch =
            camera.transitionStart.pitch +
            (camera.transitionTarget.pitch - camera.transitionStart.pitch) * e;
        const Vec3 forward = direction_from_angles(yaw, pitch);

        camera.pivot = pivot;
        camera.yaw = yaw;
        camera.pitch = pitch;
        camera.position = pivot - forward * radius;
        camera.orthoSize =
            camera.transitionStart.orthoSize +
            (camera.transitionTarget.orthoSize -
             camera.transitionStart.orthoSize) * e;
        camera.projectionBlend =
            camera.transitionStartBlend +
            (camera.transitionTargetBlend - camera.transitionStartBlend) * e;

        if (t >= 1.0f) {
            camera.position = camera.transitionTarget.position;
            camera.pivot = camera.transitionTarget.pivot;
            camera.yaw = camera.transitionTarget.yaw;
            camera.pitch = camera.transitionTarget.pitch;
            camera.orthoSize = camera.transitionTarget.orthoSize;
            camera.orthographic = camera.transitionTarget.orthographic;
            camera.projectionBlend = camera.transitionTargetBlend;
            camera.transitioning = false;
        }
        return;
    }

    const bool rightMouse = input.mouse[2];
    const bool leftMouse = input.mouse[0];
    const bool middleMouse = input.mouse[1];
    const bool panModifier = leftMouse && (input.alt() || input.ctrl());

    // Unity-style bindings. Ctrl+LMB is a fallback for window managers that
    // intercept Alt+LMB (common on X11 desktops). In 2D the modifier pans and
    // orbiting/looking are disabled so the view stays on the XY plane.
    const bool orbit = !camera.twoD && !rightMouse && panModifier;
    const bool look = !camera.twoD && rightMouse;
    const bool pan =
        !rightMouse && !orbit && (middleMouse || (camera.twoD && panModifier));

    if (orbit) {
        if (input.dx != 0.0f || input.dy != 0.0f) {
            const f32 distance =
                std::max(glm::length(camera.position - camera.pivot), 0.05f);
            apply_look(camera, input.dx, input.dy, kOrbitSensitivity);
            camera.position = camera.pivot - editor_camera_forward(camera) * distance;
        }
    } else if (look) {
        if (input.dx != 0.0f || input.dy != 0.0f) {
            apply_look(camera, input.dx, input.dy, kLookSensitivity);
        }
    } else if (pan) {
        if (input.dx != 0.0f || input.dy != 0.0f) {
            const f32 distance =
                std::max(glm::length(camera.position - camera.pivot), 0.05f);
            const f32 height = (f32)std::max(input.drawableHeight, 1);
            const f32 unitsPerPixel =
                editor_camera_units_per_pixel(camera, distance, height);

            const Vec3 forward = editor_camera_forward(camera);
            const Vec3 right = editor_camera_right(camera);
            const Vec3 screenUp = glm::normalize(glm::cross(right, forward));
            const Vec3 delta =
                (right * (-input.dx) + screenUp * input.dy) * unitsPerPixel;

            camera.position += delta;
            camera.pivot += delta;
            camera.focusing = false;
        }
    }

    if (look) {
        f32 speed = camera.flySpeed;
        if (input.shift()) {
            speed *= 4.0f;
        }
        if (input.ctrl()) {
            speed *= 0.25f;
        }

        const Vec3 forward = editor_camera_forward(camera);
        const Vec3 right = editor_camera_right(camera);
        const Vec3 worldUp(0.0f, 1.0f, 0.0f);

        Vec3 move(0.0f);
        if (input.key(SDL_SCANCODE_W)) {
            move += forward;
        }
        if (input.key(SDL_SCANCODE_S)) {
            move -= forward;
        }
        if (input.key(SDL_SCANCODE_D)) {
            move += right;
        }
        if (input.key(SDL_SCANCODE_A)) {
            move -= right;
        }
        if (input.key(SDL_SCANCODE_E)) {
            move += worldUp;
        }
        if (input.key(SDL_SCANCODE_Q)) {
            move -= worldUp;
        }

        if (glm::dot(move, move) > 0.0f) {
            move = glm::normalize(move) * (speed * dt);
            camera.position += move;
            camera.pivot += move;
            camera.focusing = false;
        }
    }

    if (input.wheel != 0.0f) {
        const bool orthoView =
            camera.orthographic || camera.projectionBlend > 0.5f;
        if (orthoView) {
            camera.orthoSize = std::clamp(
                camera.orthoSize * std::pow(0.85f, input.wheel),
                0.05f, 10000.0f);
            camera.focusing = false;
        } else if (rightMouse) {
            // Unity: scroll while holding RMB adjusts fly speed.
            camera.flySpeed =
                std::clamp(camera.flySpeed * std::pow(1.15f, input.wheel),
                           0.1f, 200.0f);
        } else if (orbit) {
            f32 distance =
                std::max(glm::length(camera.position - camera.pivot), 0.05f);
            distance = std::clamp(distance * std::pow(0.85f, input.wheel),
                                  0.2f, camera.zFar * 0.9f);
            camera.position = camera.pivot - editor_camera_forward(camera) * distance;
            camera.focusing = false;
        } else {
            const Vec3 forward = editor_camera_forward(camera);
            const f32 step = camera.flySpeed * 0.25f * input.wheel;
            camera.position += forward * step;
            camera.pivot += forward * step;
            camera.focusing = false;
        }
    }

    if (input.pressed[SDL_SCANCODE_F]) {
        const Vec3 forward = editor_camera_forward(camera);
        camera.focusPivot = Vec3(0.0f);
        camera.focusPosition = camera.focusPivot - forward * kFocusDistance;
        camera.focusing = true;
    }

    if (input.pressed[SDL_SCANCODE_HOME]) {
        if (camera.twoD) {
            EditorCameraPose target = editor_camera_pose(camera);
            target.pivot = Vec3(0.0f);
            const f32 distance =
                std::max(glm::length(camera.position - camera.pivot),
                         camera.orthoSize * 2.0f);
            target.position = Vec3(0.0f, 0.0f, distance);
            editor_camera_transition_to(camera, target);
        } else {
            EditorCameraPose target{};
            target.position = Vec3(9.0f, 6.5f, 9.0f);
            target.pivot = Vec3(0.0f);
            const Vec3 direction =
                glm::normalize(target.pivot - target.position);
            target.yaw = std::atan2(direction.x, -direction.z);
            target.pitch =
                std::asin(std::clamp(direction.y, -1.0f, 1.0f));
            target.orthographic = camera.orthographic;
            target.orthoSize = camera.orthoSize;
            editor_camera_transition_to(camera, target);
        }
    }

    if (camera.focusing) {
        const f32 blend = 1.0f - std::exp(-14.0f * dt);
        camera.position = glm::mix(camera.position, camera.focusPosition, blend);
        camera.pivot = glm::mix(camera.pivot, camera.focusPivot, blend);

        if (glm::distance(camera.position, camera.focusPosition) < 0.01f) {
            camera.position = camera.focusPosition;
            camera.pivot = camera.focusPivot;
            camera.focusing = false;
        }
    }
}

} // namespace kitsu
