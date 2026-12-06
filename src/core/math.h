#pragma once

#include "core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace kitsu {

using Vec2 = glm::vec2;
using Vec3 = glm::vec3;
using Vec4 = glm::vec4;
using Mat3 = glm::mat3;
using Mat4 = glm::mat4;
using Quat = glm::quat;

constexpr f32 kPi = 3.14159265358979323846f;

inline f32 radians(f32 degrees) {
    return degrees * (kPi / 180.0f);
}

inline f32 degrees(f32 radiansValue) {
    return radiansValue * (180.0f / kPi);
}

} // namespace kitsu
