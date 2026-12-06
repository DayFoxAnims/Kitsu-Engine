#include "editor/picking.h"

#include "scene/scene.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <limits>

namespace kitsu {
namespace {

constexpr f32 kEpsilon = 1e-7f;

} // namespace

Ray screen_ray(const Mat4& inverseViewProjection,
               const Vec2& mouse,
               const Vec2& viewportMin,
               const Vec2& viewportSize) {
    Ray ray;

    if (viewportSize.x <= 0.0f || viewportSize.y <= 0.0f) {
        ray.direction = Vec3(0.0f, 0.0f, -1.0f);
        return ray;
    }

    const Vec2 ndc((mouse.x - viewportMin.x) / viewportSize.x * 2.0f - 1.0f,
                   1.0f - (mouse.y - viewportMin.y) / viewportSize.y * 2.0f);

    // Unproject the near and far planes. In perspective the origin ends up on
    // the near plane; in orthographic both points share the same screen-space
    // position and the direction is parallel to the view, which is exactly what
    // ray picking needs.
    const Vec4 nearClip = inverseViewProjection * Vec4(ndc.x, ndc.y, -1.0f, 1.0f);
    const Vec4 farClip = inverseViewProjection * Vec4(ndc.x, ndc.y, 1.0f, 1.0f);
    if (std::abs(nearClip.w) < kEpsilon || std::abs(farClip.w) < kEpsilon) {
        ray.direction = Vec3(0.0f, 0.0f, -1.0f);
        return ray;
    }

    const Vec3 nearPoint = Vec3(nearClip) / nearClip.w;
    const Vec3 farPoint = Vec3(farClip) / farClip.w;
    ray.origin = nearPoint;
    const Vec3 direction = farPoint - nearPoint;
    const f32 length = glm::length(direction);
    ray.direction = length > kEpsilon ? direction / length
                                      : Vec3(0.0f, 0.0f, -1.0f);
    return ray;
}

bool ray_unit_cube(const Ray& ray, const Mat4& world, f32& distance) {
    const Mat4 inverseWorld = glm::inverse(world);
    const Vec3 localOrigin = Vec3(inverseWorld * Vec4(ray.origin, 1.0f));
    const Vec3 localDirection = Vec3(inverseWorld * Vec4(ray.direction, 0.0f));

    f32 tMin = -std::numeric_limits<f32>::infinity();
    f32 tMax = std::numeric_limits<f32>::infinity();

    for (int axis = 0; axis < 3; ++axis) {
        const f32 origin = localOrigin[axis];
        const f32 direction = localDirection[axis];

        if (std::abs(direction) < kEpsilon) {
            if (origin < -0.5f || origin > 0.5f) {
                return false;
            }
            continue;
        }

        f32 t1 = (-0.5f - origin) / direction;
        f32 t2 = (0.5f - origin) / direction;
        if (t1 > t2) {
            const f32 temporary = t1;
            t1 = t2;
            t2 = temporary;
        }

        tMin = glm::max(tMin, t1);
        tMax = glm::min(tMax, t2);
        if (tMin > tMax) {
            return false;
        }
    }

    if (tMax < 0.0f) {
        return false;
    }

    distance = tMin >= 0.0f ? tMin : tMax;
    return true;
}

entt::entity pick_entity(const Scene& scene, const Ray& ray, bool only2D) {
    entt::entity best = entt::null;
    f32 bestDistance = std::numeric_limits<f32>::infinity();

    if (!only2D) {
        auto meshView =
            scene.registry().view<MeshRenderer, WorldTransform, Visibility>();
        meshView.each([&](entt::entity entity,
                          const MeshRenderer&,
                          const WorldTransform& worldTransform,
                          const Visibility& visibility) {
            if (!visibility.visible) {
                return;
            }

            f32 distance = 0.0f;
            if (ray_unit_cube(ray, worldTransform.matrix, distance) &&
                distance < bestDistance) {
                bestDistance = distance;
                best = entity;
            }
        });
    }

    auto spriteView =
        scene.registry().view<SpriteRenderer, WorldTransform, Visibility>();
    spriteView.each([&](entt::entity entity,
                        const SpriteRenderer& sprite,
                        const WorldTransform& worldTransform,
                        const Visibility& visibility) {
        if (!visibility.visible) {
            return;
        }

        // The sprite quad lives on local XY; add a small thickness so the ray
        // test is stable when looking straight at it.
        Mat4 pickMatrix = sprite_model_matrix(worldTransform.matrix, sprite);
        pickMatrix = glm::scale(pickMatrix, Vec3(1.0f, 1.0f, 0.02f));

        f32 distance = 0.0f;
        if (ray_unit_cube(ray, pickMatrix, distance) &&
            distance < bestDistance) {
            bestDistance = distance;
            best = entity;
        }
    });

    if (!only2D) {
        auto cameraView =
            scene.registry().view<CameraComponent, WorldTransform, Visibility>();
        cameraView.each([&](entt::entity entity,
                            const CameraComponent&,
                            const WorldTransform& worldTransform,
                            const Visibility& visibility) {
            if (!visibility.visible) {
                return;
            }

            // Use a small box around the camera gizmo body for picking.
            Mat4 pickMatrix = worldTransform.matrix;
            pickMatrix = glm::scale(pickMatrix, Vec3(0.5f, 0.35f, 0.7f));

            f32 distance = 0.0f;
            if (ray_unit_cube(ray, pickMatrix, distance) &&
                distance < bestDistance) {
                bestDistance = distance;
                best = entity;
            }
        });

        // Empty/Transform-only objects: pick the small axis-cross icon drawn by
        // the debug pass so they remain selectable in both 2D and 3D.
        auto emptyView = scene.registry().view<WorldTransform, Visibility>();
        emptyView.each([&](entt::entity entity,
                           const WorldTransform& worldTransform,
                           const Visibility& visibility) {
            if (!visibility.visible) {
                return;
            }
            if (scene.registry().any_of<MeshRenderer, SpriteRenderer,
                                        CameraComponent, LightComponent,
                                        CanvasComponent, RectTransform,
                                        UIPanel>(entity)) {
                return;
            }

            const Vec3 position(worldTransform.matrix[3]);
            Mat4 pickMatrix = glm::translate(Mat4(1.0f), position);
            pickMatrix = glm::scale(pickMatrix, Vec3(0.3f));

            f32 distance = 0.0f;
            if (ray_unit_cube(ray, pickMatrix, distance) &&
                distance < bestDistance) {
                bestDistance = distance;
                best = entity;
            }
        });
    }

    return best;
}

} // namespace kitsu
