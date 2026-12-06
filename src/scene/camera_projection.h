#pragma once

#include "core/math.h"
#include "scene/components.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace kitsu {

// Shared projection used by the editor camera preview, the Game view and the
// exported runtime so orthographic scene cameras look identical everywhere.
inline Mat4 scene_camera_projection(const CameraComponent& camera, f32 aspect) {
    const f32 safeAspect = std::max(aspect, 0.0001f);
    if (camera.orthographic) {
        const f32 halfHeight = std::max(camera.orthoSize, 0.001f);
        const f32 halfWidth = halfHeight * safeAspect;
        return glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight,
                          camera.nearPlane, camera.farPlane);
    }
    return glm::perspective(camera.fovY, safeAspect,
                            camera.nearPlane, camera.farPlane);
}

} // namespace kitsu
