#pragma once

#include "core/math.h"

#include <entt/entt.hpp>

namespace kitsu {

class Scene;

struct Ray {
    Vec3 origin{0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
};

// Builds a world-space ray from a mouse position inside the viewport image.
// Unprojecting both the near and far planes makes the function work for
// perspective and orthographic projections alike.
Ray screen_ray(const Mat4& inverseViewProjection,
               const Vec2& mouse,
               const Vec2& viewportMin,
               const Vec2& viewportSize);

// Ray versus the unit cube [-0.5, 0.5]^3 transformed by `world`.
bool ray_unit_cube(const Ray& ray, const Mat4& world, f32& distance);

// Closest entity with a MeshRenderer, or entt::null. When `only2D` is true only
// sprites are considered, matching the viewport's 2D-only filter.
entt::entity pick_entity(const Scene& scene, const Ray& ray, bool only2D = false);

} // namespace kitsu
