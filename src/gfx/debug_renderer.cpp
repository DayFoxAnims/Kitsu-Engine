#include "gfx/debug_renderer.h"

#include "gfx/scene_renderer.h"
#include "scene/scene.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace kitsu {
namespace {

void add_line(std::vector<f32>& vertices,
              const Vec3& a,
              const Vec3& b,
              const Vec3& color) {
    const f32 line[] = {
        a.x, a.y, a.z, color.r, color.g, color.b,
        b.x, b.y, b.z, color.r, color.g, color.b,
    };
    vertices.insert(vertices.end(), line, line + 12);
}

void add_frustum(std::vector<f32>& vertices,
                 const CameraComponent& camera,
                 const Mat4& world,
                 const Vec3& color) {
    const f32 aspect = 16.0f / 9.0f;
    const f32 tanHalf = std::tan(camera.fovY * 0.5f);
    const f32 nearHalfH = tanHalf * camera.nearPlane;
    const f32 nearHalfW = nearHalfH * aspect;
    const f32 farHalfH = tanHalf * std::min(camera.farPlane, 6.0f);
    const f32 farHalfW = farHalfH * aspect;
    const f32 farDist = std::min(camera.farPlane, 6.0f);

    auto transform = [&](f32 x, f32 y, f32 z) {
        return Vec3(world * Vec4(x, y, z, 1.0f));
    };

    // Camera points in -Z in local space.
    const Vec3 n0 = transform(-nearHalfW, -nearHalfH, -camera.nearPlane);
    const Vec3 n1 = transform(nearHalfW, -nearHalfH, -camera.nearPlane);
    const Vec3 n2 = transform(nearHalfW, nearHalfH, -camera.nearPlane);
    const Vec3 n3 = transform(-nearHalfW, nearHalfH, -camera.nearPlane);

    const Vec3 f0 = transform(-farHalfW, -farHalfH, -farDist);
    const Vec3 f1 = transform(farHalfW, -farHalfH, -farDist);
    const Vec3 f2 = transform(farHalfW, farHalfH, -farDist);
    const Vec3 f3 = transform(-farHalfW, farHalfH, -farDist);

    const Vec3 apex = transform(0.0f, 0.0f, 0.0f);

    // Body: small pyramid to near plane.
    add_line(vertices, apex, n0, color);
    add_line(vertices, apex, n1, color);
    add_line(vertices, apex, n2, color);
    add_line(vertices, apex, n3, color);

    // Near rectangle.
    add_line(vertices, n0, n1, color);
    add_line(vertices, n1, n2, color);
    add_line(vertices, n2, n3, color);
    add_line(vertices, n3, n0, color);

    // Far rectangle.
    add_line(vertices, f0, f1, color);
    add_line(vertices, f1, f2, color);
    add_line(vertices, f2, f3, color);
    add_line(vertices, f3, f0, color);

    // Connect near to far.
    add_line(vertices, n0, f0, color);
    add_line(vertices, n1, f1, color);
    add_line(vertices, n2, f2, color);
    add_line(vertices, n3, f3, color);

    // Small up indicator on top of near plane.
    const Vec3 topMid = transform(0.0f, nearHalfH, -camera.nearPlane);
    const Vec3 topTip =
        transform(0.0f, nearHalfH + nearHalfH * 0.7f, -camera.nearPlane);
    add_line(vertices, topMid, topTip, color);
    add_line(vertices, topTip, n2, color);
    add_line(vertices, topTip, n3, color);
}

constexpr f32 kPi = 3.14159265358979323846f;

Vec3 normalized_or(const Vec3& value, const Vec3& fallback) {
    const f32 length = glm::length(value);
    return length > 1e-5f ? value / length : fallback;
}

void add_circle(std::vector<f32>& vertices,
                const Vec3& center,
                const Vec3& axisU,
                const Vec3& axisV,
                f32 radius,
                int segments,
                const Vec3& color) {
    if (segments < 3 || radius <= 0.0f) return;

    Vec3 previous = center + axisU * radius;
    for (int i = 1; i <= segments; ++i) {
        const f32 angle = (f32)i / (f32)segments * 2.0f * kPi;
        const Vec3 point = center + axisU * (std::cos(angle) * radius) +
                           axisV * (std::sin(angle) * radius);
        add_line(vertices, previous, point, color);
        previous = point;
    }
}

void add_arrow(std::vector<f32>& vertices,
               const Vec3& from,
               const Vec3& to,
               const Vec3& color,
               f32 headSize) {
    const Vec3 direction = normalized_or(to - from, Vec3(0.0f, 0.0f, -1.0f));
    add_line(vertices, from, to, color);

    Vec3 up = std::abs(direction.y) < 0.99f ? Vec3(0.0f, 1.0f, 0.0f)
                                            : Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 right =
        normalized_or(glm::cross(direction, up), Vec3(1.0f, 0.0f, 0.0f));
    up = normalized_or(glm::cross(right, direction), Vec3(0.0f, 1.0f, 0.0f));

    const Vec3 base = to - direction * headSize;
    add_line(vertices, to, base + right * headSize * 0.55f, color);
    add_line(vertices, to, base - right * headSize * 0.55f, color);
    add_line(vertices, to, base + up * headSize * 0.55f, color);
    add_line(vertices, to, base - up * headSize * 0.55f, color);
}

void add_directional_light(std::vector<f32>& vertices,
                           const Vec3& position,
                           const Vec3& forward,
                           const Vec3& color) {
    const Vec3 direction =
        normalized_or(forward, Vec3(0.0f, 0.0f, -1.0f));
    Vec3 up = std::abs(direction.y) < 0.99f ? Vec3(0.0f, 1.0f, 0.0f)
                                            : Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 right =
        normalized_or(glm::cross(direction, up), Vec3(1.0f, 0.0f, 0.0f));
    up = normalized_or(glm::cross(right, direction), Vec3(0.0f, 1.0f, 0.0f));

    // Sun disc plus a main direction arrow and two parallel rays.
    add_circle(vertices, position, right, up, 0.25f, 20, color);
    add_arrow(vertices, position, position + direction * 2.2f, color, 0.22f);

    const Vec3 offsets[2] = {right * 0.45f, up * 0.45f};
    for (const Vec3& offset : offsets) {
        add_arrow(vertices,
                  position + offset + direction * 0.5f,
                  position + offset + direction * 1.8f,
                  color,
                  0.14f);
    }
}

void add_point_light(std::vector<f32>& vertices,
                     const Vec3& position,
                     f32 range,
                     const Vec3& color) {
    const f32 radius = std::clamp(range, 0.25f, 25.0f);
    add_circle(vertices, position, Vec3(1.0f, 0.0f, 0.0f),
               Vec3(0.0f, 1.0f, 0.0f), radius, 40, color);
    add_circle(vertices, position, Vec3(1.0f, 0.0f, 0.0f),
               Vec3(0.0f, 0.0f, 1.0f), radius, 40, color);
    add_circle(vertices, position, Vec3(0.0f, 1.0f, 0.0f),
               Vec3(0.0f, 0.0f, 1.0f), radius, 40, color);
    // Small core so the light position stays readable when the range is large.
    add_circle(vertices, position, Vec3(1.0f, 0.0f, 0.0f),
               Vec3(0.0f, 1.0f, 0.0f), 0.18f, 12, color);
}

void add_spot_light(std::vector<f32>& vertices,
                    const Vec3& position,
                    const Vec3& forward,
                    f32 range,
                    f32 innerAngle,
                    f32 outerAngle,
                    const Vec3& color) {
    const Vec3 direction =
        normalized_or(forward, Vec3(0.0f, 0.0f, -1.0f));
    Vec3 up = std::abs(direction.y) < 0.99f ? Vec3(0.0f, 1.0f, 0.0f)
                                            : Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 right =
        normalized_or(glm::cross(direction, up), Vec3(1.0f, 0.0f, 0.0f));
    up = normalized_or(glm::cross(right, direction), Vec3(0.0f, 1.0f, 0.0f));

    const f32 distance = std::clamp(range, 0.25f, 20.0f);
    // Keep the cone sane even if the stored angle approaches 90 degrees.
    const f32 outer = std::clamp(outerAngle, 0.01f, 1.3962634f);
    const f32 inner = std::clamp(innerAngle, 0.005f, outer);

    const Vec3 tip = position + direction * distance;
    const f32 outerRadius = std::tan(outer) * distance;
    const f32 innerRadius = std::tan(inner) * distance;

    const Vec3 spokes[4] = {right, up, -right, -up};
    for (const Vec3& spoke : spokes) {
        add_line(vertices, position, tip + spoke * outerRadius, color);
    }
    add_circle(vertices, tip, right, up, outerRadius, 40, color);
    if (innerRadius > 0.01f) {
        add_circle(vertices, tip, right, up, innerRadius, 32, color);
    }

    add_arrow(vertices,
              position,
              position + direction * std::min(distance, 2.0f),
              color,
              0.18f);
}

} // namespace

void debug_renderer_draw_camera_gizmos(SceneRenderer& renderer,
                                       const Scene& scene,
                                       const Mat4& viewProj) {
    if (!renderer.ready || renderer.debugVao == 0) {
        return;
    }

    std::vector<f32> vertices;
    const auto view =
        scene.registry().view<CameraComponent, WorldTransform, Visibility>();
    view.each([&](entt::entity entity,
                  const CameraComponent& camera,
                  const WorldTransform& worldTransform,
                  const Visibility& visibility) {
        if (!visibility.visible) {
            return;
        }

        const bool selected = scene.is_selected(entity);
        const Vec3 color = selected ? Vec3(1.0f, 0.70f, 0.20f)
                                    : Vec3(0.85f, 0.85f, 0.85f);
        add_frustum(vertices, camera, worldTransform.matrix, color);
    });

    // Axis-cross icon for empty/Transform-only objects so they can be seen and
    // selected in the viewport in both 2D and 3D.
    auto emptyView = scene.registry().view<WorldTransform, Visibility>();
    emptyView.each([&](entt::entity entity,
                       const WorldTransform& worldTransform,
                       const Visibility& visibility) {
        if (!visibility.visible) {
            return;
        }
        if (scene.registry().any_of<CameraComponent, LightComponent,
                                    MeshRenderer, SpriteRenderer,
                                    CanvasComponent, UIPanel>(entity)) {
            return;
        }

        const Vec3 position(worldTransform.matrix[3]);
        const f32 size = 0.25f;
        Vec3 xColor(0.92f, 0.28f, 0.28f);
        Vec3 yColor(0.30f, 0.85f, 0.35f);
        Vec3 zColor(0.30f, 0.55f, 0.95f);
        if (scene.is_selected(entity)) {
            xColor = yColor = zColor = Vec3(1.0f, 0.70f, 0.20f);
        }
        add_line(vertices, position - Vec3(size, 0.0f, 0.0f),
                 position + Vec3(size, 0.0f, 0.0f), xColor);
        add_line(vertices, position - Vec3(0.0f, size, 0.0f),
                 position + Vec3(0.0f, size, 0.0f), yColor);
        add_line(vertices, position - Vec3(0.0f, 0.0f, size),
                 position + Vec3(0.0f, 0.0f, size), zColor);
    });

    if (vertices.empty()) {
        return;
    }

    shader_bind(renderer.debugShader);
    glUniformMatrix4fv(
        renderer.uDebugViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));

    glBindVertexArray(renderer.debugVao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer.debugVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 (GLsizeiptr)(vertices.size() * sizeof(f32)),
                 vertices.data(),
                 GL_DYNAMIC_DRAW);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glLineWidth(1.5f);

    glDrawArrays(GL_LINES, 0, (GLsizei)(vertices.size() / 6));

    glLineWidth(1.0f);
    glBindVertexArray(0);
    glUseProgram(0);
}

void debug_renderer_draw_light_gizmos(SceneRenderer& renderer,
                                      const Scene& scene,
                                      const Mat4& viewProj) {
    if (!renderer.ready || renderer.debugVao == 0) {
        return;
    }

    std::vector<f32> vertices;
    const auto view =
        scene.registry().view<LightComponent, WorldTransform, Visibility>();
    view.each([&](entt::entity entity,
                  const LightComponent& light,
                  const WorldTransform& worldTransform,
                  const Visibility& visibility) {
        if (!visibility.visible) {
            return;
        }

        const bool selected = scene.is_selected(entity);
        Vec3 base = glm::clamp(light.color, Vec3(0.0f), Vec3(1.0f));
        if (glm::length(base) < 0.15f) {
            base = Vec3(0.85f, 0.85f, 0.85f);
        }
        const Vec3 color = selected ? Vec3(1.0f, 0.70f, 0.20f) : base;

        const Vec3 position(worldTransform.matrix[3]);
        const Vec3 forward =
            normalized_or(Vec3(worldTransform.matrix * Vec4(0.0f, 0.0f, -1.0f, 0.0f)),
                          Vec3(0.0f, 0.0f, -1.0f));

        switch (light.type) {
        case LightType::Directional:
            add_directional_light(vertices, position, forward, color);
            break;
        case LightType::Point:
            add_point_light(vertices, position, light.range, color);
            break;
        case LightType::Spot:
            add_spot_light(vertices, position, forward, light.range,
                           light.spotInner, light.spotOuter, color);
            break;
        }
    });

    if (vertices.empty()) {
        return;
    }

    shader_bind(renderer.debugShader);
    glUniformMatrix4fv(
        renderer.uDebugViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));

    glBindVertexArray(renderer.debugVao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer.debugVbo);
    glBufferData(GL_ARRAY_BUFFER,
                 (GLsizeiptr)(vertices.size() * sizeof(f32)),
                 vertices.data(),
                 GL_DYNAMIC_DRAW);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glLineWidth(1.5f);

    glDrawArrays(GL_LINES, 0, (GLsizei)(vertices.size() / 6));

    glLineWidth(1.0f);
    glDepthMask(GL_TRUE);
    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace kitsu
