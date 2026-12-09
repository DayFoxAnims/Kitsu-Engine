#include "editor/gizmo.h"

#include "editor/camera.h"
#include "editor/picking.h"
#include "scene/ui_layout.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace kitsu {
namespace {

constexpr f32 kHandlePixels = 85.0f;
constexpr f32 kRotatePixels = 90.0f;
constexpr f32 kPickPixels = 8.0f;
constexpr f32 kCenterPickPixels = 11.0f;
constexpr f32 kEpsilon = 1e-6f;

Vec3 axis_vector(int axis) {
    switch (axis) {
    case 0:
        return Vec3(1.0f, 0.0f, 0.0f);
    case 1:
        return Vec3(0.0f, 1.0f, 0.0f);
    default:
        return Vec3(0.0f, 0.0f, 1.0f);
    }
}

void plane_basis(int axis, Vec3& u, Vec3& v) {
    if (axis == 0) {
        u = Vec3(0.0f, 1.0f, 0.0f);
        v = Vec3(0.0f, 0.0f, 1.0f);
    } else if (axis == 1) {
        u = Vec3(0.0f, 0.0f, 1.0f);
        v = Vec3(1.0f, 0.0f, 0.0f);
    } else {
        u = Vec3(1.0f, 0.0f, 0.0f);
        v = Vec3(0.0f, 1.0f, 0.0f);
    }
}

ImVec2 to_imgui(const Vec2& value) {
    return ImVec2(value.x, value.y);
}

ImU32 axis_color(int axis, bool hot, int alpha = 255) {
    if (hot) {
        return IM_COL32(255, 214, 64, alpha);
    }
    switch (axis) {
    case 0:
        return IM_COL32(226, 74, 74, alpha);
    case 1:
        return IM_COL32(92, 206, 92, alpha);
    default:
        return IM_COL32(82, 140, 246, alpha);
    }
}

bool project_point(const Mat4& viewProj,
                   const Vec3& point,
                   const Vec2& viewportMin,
                   const Vec2& viewportSize,
                   Vec2& out) {
    const Vec4 clip = viewProj * Vec4(point, 1.0f);
    if (clip.w <= kEpsilon) {
        return false;
    }

    const Vec3 ndc = Vec3(clip) / clip.w;
    out.x = viewportMin.x + (ndc.x * 0.5f + 0.5f) * viewportSize.x;
    out.y = viewportMin.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * viewportSize.y;
    return true;
}

f32 distance_to_segment(const Vec2& point, const Vec2& a, const Vec2& b) {
    const Vec2 ab = b - a;
    const f32 lengthSquared = glm::dot(ab, ab);
    if (lengthSquared < kEpsilon) {
        return glm::length(point - a);
    }

    f32 t = glm::dot(point - a, ab) / lengthSquared;
    t = glm::clamp(t, 0.0f, 1.0f);
    return glm::length(point - (a + ab * t));
}

// Parameter along the axis line that is closest to the mouse ray.
f32 closest_axis_parameter(const Ray& ray,
                           const Vec3& axisOrigin,
                           const Vec3& axisDirection,
                           bool& valid) {
    const Vec3 w0 = ray.origin - axisOrigin;
    const f32 a = glm::dot(ray.direction, ray.direction);
    const f32 b = glm::dot(ray.direction, axisDirection);
    const f32 c = glm::dot(axisDirection, axisDirection);
    const f32 d = glm::dot(ray.direction, w0);
    const f32 e = glm::dot(axisDirection, w0);
    const f32 denominator = a * c - b * b;

    if (std::abs(denominator) < 1e-5f) {
        valid = false;
        return 0.0f;
    }

    valid = true;
    return (a * e - b * d) / denominator;
}

bool ray_plane(const Ray& ray,
               const Vec3& planePoint,
               const Vec3& planeNormal,
               Vec3& hit) {
    const f32 denominator = glm::dot(ray.direction, planeNormal);
    if (std::abs(denominator) < 1e-4f) {
        return false;
    }

    const f32 t = glm::dot(planePoint - ray.origin, planeNormal) / denominator;
    if (t < 0.0f) {
        return false;
    }

    hit = ray.origin + ray.direction * t;
    return true;
}

Vec3 world_position(const Scene& scene, entt::entity entity) {
    if (const WorldTransform* world = scene.registry().try_get<WorldTransform>(entity)) {
        return Vec3(world->matrix[3]);
    }
    if (const Transform* transform = scene.registry().try_get<Transform>(entity)) {
        return transform->position;
    }
    return Vec3(0.0f);
}

Mat4 parent_world(const Scene& scene, entt::entity entity) {
    const Hierarchy* hierarchy = scene.registry().try_get<Hierarchy>(entity);
    if (hierarchy == nullptr || hierarchy->parent == entt::null ||
        !scene.registry().valid(hierarchy->parent)) {
        return Mat4(1.0f);
    }

    if (const WorldTransform* parent =
            scene.registry().try_get<WorldTransform>(hierarchy->parent)) {
        return parent->matrix;
    }
    return Mat4(1.0f);
}

bool has_selected_ancestor(const Scene& scene, entt::entity entity) {
    const Hierarchy* hierarchy = scene.registry().try_get<Hierarchy>(entity);
    while (hierarchy != nullptr && hierarchy->parent != entt::null &&
           scene.registry().valid(hierarchy->parent)) {
        const entt::entity parent = hierarchy->parent;
        if (scene.is_selected(parent)) {
            return true;
        }
        hierarchy = scene.registry().try_get<Hierarchy>(parent);
    }
    return false;
}

std::vector<entt::entity> selected_targets(const Scene& scene) {
    std::vector<entt::entity> targets;
    targets.reserve(scene.selection().size());

    for (entt::entity entity : scene.selection()) {
        if (!scene.registry().valid(entity) ||
            scene.registry().try_get<Transform>(entity) == nullptr) {
            continue;
        }
        if (!has_selected_ancestor(scene, entity)) {
            targets.push_back(entity);
        }
    }

    return targets;
}

Vec3 selection_pivot(const Scene& scene) {
    Vec3 sum(0.0f);
    int count = 0;

    for (entt::entity entity : scene.selection()) {
        if (!scene.registry().valid(entity) ||
            scene.registry().try_get<Transform>(entity) == nullptr) {
            continue;
        }
        sum += world_position(scene, entity);
        ++count;
    }

    return count > 0 ? sum / (f32)count : Vec3(0.0f);
}

f32 handle_world_length(const EditorCamera& camera,
                        const Vec3& pivot,
                        const Vec2& viewportSize,
                        f32 pixels) {
    if (viewportSize.y <= 0.0f) {
        return 1.0f;
    }

    const f32 distance =
        std::max(glm::length(pivot - camera.position), 0.05f);
    return pixels *
           editor_camera_units_per_pixel(camera, distance, viewportSize.y);
}

f32 min_ring_distance(const Mat4& viewProj,
                      const Vec3& pivot,
                      int axis,
                      f32 radius,
                      const Vec2& viewportMin,
                      const Vec2& viewportSize,
                      const Vec2& mouse,
                      bool& anyValid) {
    Vec3 u;
    Vec3 v;
    plane_basis(axis, u, v);

    constexpr int kSegments = 72;
    Vec2 previous;
    bool previousValid = false;
    f32 best = std::numeric_limits<f32>::infinity();
    anyValid = false;

    for (int i = 0; i <= kSegments; ++i) {
        const f32 angle = (f32)i / (f32)kSegments * 2.0f * kPi;
        const Vec3 point =
            pivot + (u * std::cos(angle) + v * std::sin(angle)) * radius;

        Vec2 screen;
        const bool valid = project_point(viewProj,
                                         point,
                                         viewportMin,
                                         viewportSize,
                                         screen);
        if (valid && previousValid) {
            best = std::min(best, distance_to_segment(mouse, previous, screen));
            anyValid = true;
        }
        previous = screen;
        previousValid = valid;
    }

    return best;
}

void draw_ring(ImDrawList* drawList,
               const Mat4& viewProj,
               const Vec3& pivot,
               int axis,
               f32 radius,
               const Vec2& viewportMin,
               const Vec2& viewportSize,
               bool hot) {
    Vec3 u;
    Vec3 v;
    plane_basis(axis, u, v);

    constexpr int kSegments = 72;
    Vec2 previous;
    bool previousValid = false;

    for (int i = 0; i <= kSegments; ++i) {
        const f32 angle = (f32)i / (f32)kSegments * 2.0f * kPi;
        const Vec3 point =
            pivot + (u * std::cos(angle) + v * std::sin(angle)) * radius;

        Vec2 screen;
        const bool valid = project_point(viewProj,
                                         point,
                                         viewportMin,
                                         viewportSize,
                                         screen);
        if (valid && previousValid) {
            drawList->AddLine(to_imgui(previous),
                              to_imgui(screen),
                              IM_COL32(0, 0, 0, 110),
                              hot ? 4.5f : 3.5f);
            drawList->AddLine(to_imgui(previous),
                              to_imgui(screen),
                              axis_color(axis, hot),
                              hot ? 3.0f : 2.0f);
        }
        previous = screen;
        previousValid = valid;
    }
}

void draw_arrow(ImDrawList* drawList,
                const Vec2& from,
                const Vec2& to,
                int axis,
                bool hot) {
    const Vec2 direction = to - from;
    const f32 length = glm::length(direction);
    if (length < kEpsilon) {
        return;
    }

    const Vec2 unit = direction / length;
    const Vec2 perpendicular(-unit.y, unit.x);
    const Vec2 base = to - unit * 12.0f;
    const f32 halfWidth = 5.0f;

    drawList->AddLine(to_imgui(from),
                      to_imgui(base),
                      IM_COL32(0, 0, 0, 110),
                      hot ? 5.0f : 4.0f);
    drawList->AddLine(to_imgui(from),
                      to_imgui(base),
                      axis_color(axis, hot),
                      hot ? 3.2f : 2.4f);
    drawList->AddTriangleFilled(
        to_imgui(to),
        to_imgui(base + perpendicular * halfWidth),
        to_imgui(base - perpendicular * halfWidth),
        axis_color(axis, hot));
}

constexpr f32 kResizeHandlePixels = 8.0f;
constexpr f32 kResizeHandleDrawSize = 4.0f;
constexpr f32 kMinSpriteSize = 0.01f;

// 0=L, 1=R, 2=B, 3=T, 4=BL, 5=BR, 6=TR, 7=TL.
void resize_handle_directions(int handle, int& dx, int& dy) {
    dx = 0;
    dy = 0;
    switch (handle) {
    case 0:
        dx = -1;
        break;
    case 1:
        dx = 1;
        break;
    case 2:
        dy = -1;
        break;
    case 3:
        dy = 1;
        break;
    case 4:
        dx = -1;
        dy = -1;
        break;
    case 5:
        dx = 1;
        dy = -1;
        break;
    case 6:
        dx = 1;
        dy = 1;
        break;
    case 7:
        dx = -1;
        dy = 1;
        break;
    default:
        break;
    }
}

// Projects the eight resize handles (edges and corners) of a sprite quad.
bool sprite_2d_handle_positions(const Mat4& viewProj,
                                const Vec2& viewportMin,
                                const Vec2& viewportSize,
                                const Mat4& world,
                                const SpriteRenderer& sprite,
                                Vec2 handles[8]) {
    const Mat4 model = sprite_model_matrix(world, sprite);
    const Vec2 local[4] = {{-0.5f, -0.5f},
                           {0.5f, -0.5f},
                           {0.5f, 0.5f},
                           {-0.5f, 0.5f}};
    Vec2 corners[4];
    for (int i = 0; i < 4; ++i) {
        const Vec4 clip = model * Vec4(local[i].x, local[i].y, 0.0f, 1.0f);
        if (!project_point(viewProj,
                           Vec3(clip),
                           viewportMin,
                           viewportSize,
                           corners[i])) {
            return false;
        }
    }

    handles[0] = (corners[0] + corners[3]) * 0.5f; // left
    handles[1] = (corners[1] + corners[2]) * 0.5f; // right
    handles[2] = (corners[0] + corners[1]) * 0.5f; // bottom
    handles[3] = (corners[3] + corners[2]) * 0.5f; // top
    handles[4] = corners[0];                       // bottom-left
    handles[5] = corners[1];                       // bottom-right
    handles[6] = corners[2];                       // top-right
    handles[7] = corners[3];                       // top-left
    return true;
}

void draw_resize_2d_gizmo(ImDrawList* drawList,
                          const Vec2 handles[8],
                          int hoverHandle) {
    const ImU32 outline = IM_COL32(255, 152, 48, 210);
    drawList->AddLine(to_imgui(handles[4]), to_imgui(handles[5]), outline, 1.6f);
    drawList->AddLine(to_imgui(handles[5]), to_imgui(handles[6]), outline, 1.6f);
    drawList->AddLine(to_imgui(handles[6]), to_imgui(handles[7]), outline, 1.6f);
    drawList->AddLine(to_imgui(handles[7]), to_imgui(handles[4]), outline, 1.6f);

    for (int i = 0; i < 8; ++i) {
        const bool hot = i == hoverHandle;
        const f32 half =
            hot ? kResizeHandleDrawSize + 1.0f : kResizeHandleDrawSize;
        const ImU32 fill = hot ? IM_COL32(255, 214, 64, 255)
                               : IM_COL32(240, 242, 246, 235);
        const ImVec2 min(handles[i].x - half, handles[i].y - half);
        const ImVec2 max(handles[i].x + half, handles[i].y + half);
        drawList->AddRectFilled(min, max, fill);
        drawList->AddRect(min, max, IM_COL32(0, 0, 0, 180));
    }
}

void apply_resize_2d(GizmoState& gizmo,
                     Scene& scene,
                     const Mat4& viewProj,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     const Vec2& mouse) {
    Gizmo2DResize& drag = gizmo.resize2D;
    if (!drag.active || drag.target == entt::null) {
        return;
    }

    SpriteRenderer* sprite =
        scene.registry().try_get<SpriteRenderer>(drag.target);
    Transform* transform = scene.registry().try_get<Transform>(drag.target);
    if (sprite == nullptr || transform == nullptr) {
        drag.active = false;
        return;
    }

    const Mat4 inverseViewProjection = glm::inverse(viewProj);
    const Ray ray = screen_ray(inverseViewProjection,
                               mouse,
                               viewportMin,
                               viewportSize);

    Vec3 normal = Vec3(drag.startWorld[2]);
    const f32 normalLength = glm::length(normal);
    normal = normalLength > kEpsilon ? normal / normalLength
                                     : Vec3(0.0f, 0.0f, 1.0f);

    Vec3 hit;
    if (!ray_plane(ray, Vec3(drag.startWorld[3]), normal, hit)) {
        return;
    }

    // Mouse position in the sprite's local space (before the sprite's own
    // size/pivot are applied). Keeping the start matrix makes the drag stable
    // even while the Transform is moved to keep the opposite edge fixed.
    const Vec3 local =
        Vec3(glm::inverse(drag.startWorld) * Vec4(hit, 1.0f));

    const f32 left0 = -drag.startPivot.x * drag.startSize.x;
    const f32 right0 = (1.0f - drag.startPivot.x) * drag.startSize.x;
    const f32 bottom0 = -drag.startPivot.y * drag.startSize.y;
    const f32 top0 = (1.0f - drag.startPivot.y) * drag.startSize.y;

    int dx = 0;
    int dy = 0;
    resize_handle_directions(drag.handle, dx, dy);

    f32 sizeX = drag.startSize.x;
    f32 sizeY = drag.startSize.y;
    f32 shiftX = 0.0f;
    f32 shiftY = 0.0f;

    if (dx > 0) {
        sizeX = std::max(local.x - left0, kMinSpriteSize);
        shiftX = drag.startPivot.x * (sizeX - drag.startSize.x);
    } else if (dx < 0) {
        sizeX = std::max(right0 - local.x, kMinSpriteSize);
        shiftX = (1.0f - drag.startPivot.x) *
                 (drag.startSize.x - sizeX);
    }

    if (dy > 0) {
        sizeY = std::max(local.y - bottom0, kMinSpriteSize);
        shiftY = drag.startPivot.y * (sizeY - drag.startSize.y);
    } else if (dy < 0) {
        sizeY = std::max(top0 - local.y, kMinSpriteSize);
        shiftY = (1.0f - drag.startPivot.y) *
                 (drag.startSize.y - sizeY);
    }

    sprite->size = Vec2(sizeX, sizeY);

    const Vec3 worldDelta =
        Mat3(drag.startWorld) * Vec3(shiftX, shiftY, 0.0f);
    const Vec3 localDelta =
        Vec3(glm::inverse(Mat3(drag.parentWorld)) * worldDelta);
    transform->position = drag.startTransform.position + localDelta;
}

void begin_drag(GizmoState& gizmo,
                const Scene& scene,
                const EditorCamera& camera,
                const Mat4& viewProj,
                const Vec2& viewportMin,
                const Vec2& viewportSize,
                const Vec2& mouse,
                const Vec3& pivot,
                const std::vector<entt::entity>& targets,
                int axis,
                f32 handleLength,
                const Ray& ray) {
    GizmoDrag& drag = gizmo.drag;
    drag.active = true;
    drag.axis = axis;
    drag.pivot = pivot;
    drag.handleLength = handleLength;
    drag.targets = targets;
    drag.startTransforms.clear();
    drag.startWorldPositions.clear();
    drag.parentWorld.clear();

    for (entt::entity entity : targets) {
        const Transform* transform = scene.registry().try_get<Transform>(entity);
        if (transform == nullptr) {
            continue;
        }
        drag.startTransforms.push_back(*transform);
        drag.startWorldPositions.push_back(world_position(scene, entity));
        drag.parentWorld.push_back(parent_world(scene, entity));
    }

    Vec2 pivotScreen;
    const bool pivotVisible =
        project_point(viewProj, pivot, viewportMin, viewportSize, pivotScreen);

    if (gizmo.tool == EditorTool::Move ||
        (gizmo.tool == EditorTool::Scale && axis < 3)) {
        bool valid = false;
        drag.startParameter =
            closest_axis_parameter(ray, pivot, axis_vector(axis), valid);
        if (!valid) {
            drag.startParameter = 0.0f;
        }
    } else if (gizmo.tool == EditorTool::Rotate) {
        const Vec3 normal = axis_vector(axis);
        Vec3 hit;
        if (ray_plane(ray, pivot, normal, hit)) {
            Vec3 u;
            Vec3 v;
            plane_basis(axis, u, v);
            const Vec3 offset = hit - pivot;
            drag.startAngle =
                std::atan2(glm::dot(offset, v), glm::dot(offset, u));
        } else {
            drag.startAngle = 0.0f;
        }

        if (pivotVisible) {
            const Vec2 offset = mouse - pivotScreen;
            drag.startScreenAngle = std::atan2(offset.y, offset.x);
        } else {
            drag.startScreenAngle = 0.0f;
        }
    } else if (gizmo.tool == EditorTool::Scale) {
        drag.startScreenDistance =
            pivotVisible ? std::max(glm::length(mouse - pivotScreen), 4.0f)
                         : 32.0f;
    }

    (void)camera;
}

void apply_drag(GizmoState& gizmo,
                Scene& scene,
                const EditorCamera& camera,
                const Mat4& viewProj,
                const Vec2& viewportMin,
                const Vec2& viewportSize,
                const Vec2& mouse,
                bool twoD) {
    GizmoDrag& drag = gizmo.drag;
    if (!drag.active || drag.targets.empty()) {
        return;
    }

    const Mat4 inverseViewProjection = glm::inverse(viewProj);
    const Ray ray = screen_ray(inverseViewProjection,
                               mouse,
                               viewportMin,
                               viewportSize);

    const int axis = drag.axis;
    const Vec3 axisDirection = axis_vector(axis);

    if (gizmo.tool == EditorTool::Move) {
        bool valid = false;
        const f32 parameter =
            closest_axis_parameter(ray, drag.pivot, axisDirection, valid);
        if (!valid) {
            return;
        }

        const Vec3 worldDelta =
            axisDirection * (parameter - drag.startParameter);
        const f32 grid = std::max(gizmo.snapGrid, 1e-5f);
        const int coordinate = std::clamp(axis, 0, 2);
        for (size_t i = 0; i < drag.targets.size(); ++i) {
            Transform* transform =
                scene.registry().try_get<Transform>(drag.targets[i]);
            if (transform == nullptr) {
                continue;
            }

            // Snap every selected object's final world coordinate along the
            // active axis so multi-selection lands on the grid as well.
            Vec3 delta = worldDelta;
            if (twoD && gizmo.snapEnabled) {
                const f32 start = drag.startWorldPositions[i][coordinate];
                const f32 target = start + worldDelta[coordinate];
                const f32 snapped = std::round(target / grid) * grid;
                delta[coordinate] = snapped - start;
            }

            const Vec3 localDelta =
                Vec3(glm::inverse(Mat3(drag.parentWorld[i])) * delta);
            transform->position =
                drag.startTransforms[i].position + localDelta;
        }
    } else if (gizmo.tool == EditorTool::Rotate) {
        f32 angleDelta = 0.0f;
        Vec3 hit;
        if (ray_plane(ray, drag.pivot, axisDirection, hit)) {
            Vec3 u;
            Vec3 v;
            plane_basis(axis, u, v);
            const Vec3 offset = hit - drag.pivot;
            const f32 angle =
                std::atan2(glm::dot(offset, v), glm::dot(offset, u));
            angleDelta = angle - drag.startAngle;
        } else {
            Vec2 pivotScreen;
            if (project_point(viewProj,
                              drag.pivot,
                              viewportMin,
                              viewportSize,
                              pivotScreen)) {
                const Vec2 offset = mouse - pivotScreen;
                const f32 angle = std::atan2(offset.y, offset.x);
                const f32 screenDelta = angle - drag.startScreenAngle;
                const f32 facing =
                    glm::dot(axisDirection, editor_camera_forward(camera));
                angleDelta = screenDelta * (facing > 0.0f ? 1.0f : -1.0f);
            }
        }

        // Keep the delta in (-pi, pi] so a drag across the seam does not spin.
        while (angleDelta > kPi) {
            angleDelta -= 2.0f * kPi;
        }
        while (angleDelta < -kPi) {
            angleDelta += 2.0f * kPi;
        }

        if (twoD && gizmo.snapEnabled && gizmo.snapRotation) {
            const f32 step =
                glm::radians(std::max(gizmo.snapRotationDegrees, 0.01f));
            angleDelta = std::round(angleDelta / step) * step;
        }

        const Quat worldRotation = glm::angleAxis(angleDelta, axisDirection);

        for (size_t i = 0; i < drag.targets.size(); ++i) {
            Transform* transform =
                scene.registry().try_get<Transform>(drag.targets[i]);
            if (transform == nullptr) {
                continue;
            }

            const Mat4 parentMatrix = drag.parentWorld[i];
            const Quat parentRotation =
                glm::normalize(glm::quat_cast(Mat3(parentMatrix)));

            const Vec3 startWorld = drag.startWorldPositions[i];
            const Vec3 newWorld =
                drag.pivot + worldRotation * (startWorld - drag.pivot);
            const Vec3 localPosition =
                Vec3(glm::inverse(parentMatrix) * Vec4(newWorld, 1.0f));

            transform->position = localPosition;
            transform->rotation =
                glm::normalize(glm::inverse(parentRotation) * worldRotation *
                               parentRotation * drag.startTransforms[i].rotation);
        }
    } else if (gizmo.tool == EditorTool::Scale) {
        f32 factor = 1.0f;

        if (axis == 3) {
            Vec2 pivotScreen;
            if (project_point(viewProj,
                              drag.pivot,
                              viewportMin,
                              viewportSize,
                              pivotScreen)) {
                const f32 distance =
                    std::max(glm::length(mouse - pivotScreen), 4.0f);
                factor = distance / drag.startScreenDistance;
            }
        } else {
            bool valid = false;
            const f32 parameter =
                closest_axis_parameter(ray, drag.pivot, axisDirection, valid);
            if (!valid) {
                return;
            }
            factor = 1.0f + (parameter - drag.startParameter) /
                                std::max(drag.handleLength, kEpsilon);
        }

        factor = std::max(factor, 0.001f);

        for (size_t i = 0; i < drag.targets.size(); ++i) {
            if (scene.registry().any_of<CameraComponent>(drag.targets[i])) {
                continue;
            }

            Transform* transform =
                scene.registry().try_get<Transform>(drag.targets[i]);
            if (transform == nullptr) {
                continue;
            }

            Vec3 offset = drag.startWorldPositions[i] - drag.pivot;
            if (axis == 3) {
                offset *= factor;
            } else {
                offset[axis] *= factor;
            }

            const Vec3 newWorld = drag.pivot + offset;
            transform->position =
                Vec3(glm::inverse(drag.parentWorld[i]) * Vec4(newWorld, 1.0f));

            Vec3 scale = drag.startTransforms[i].scale;
            if (axis == 3) {
                scale *= factor;
            } else {
                scale[axis] *= factor;
            }
            transform->scale = scale;
        }
    }
}

void draw_move_gizmo(ImDrawList* drawList,
                     const Mat4& viewProj,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     const Vec3& pivot,
                     f32 handleLength,
                     int hoverAxis,
                     bool twoD) {
    Vec2 origin;
    if (!project_point(viewProj, pivot, viewportMin, viewportSize, origin)) {
        return;
    }

    const int axisCount = twoD ? 2 : 3;
    for (int axis = 0; axis < axisCount; ++axis) {
        Vec2 end;
        if (!project_point(viewProj,
                           pivot + axis_vector(axis) * handleLength,
                           viewportMin,
                           viewportSize,
                           end)) {
            continue;
        }
        draw_arrow(drawList, origin, end, axis, hoverAxis == axis);
    }

    drawList->AddCircleFilled(to_imgui(origin),
                              3.5f,
                              IM_COL32(245, 245, 245, 200));
}

void draw_scale_gizmo(ImDrawList* drawList,
                      const Mat4& viewProj,
                      const Vec2& viewportMin,
                      const Vec2& viewportSize,
                      const Vec3& pivot,
                      f32 handleLength,
                      int hoverAxis,
                      bool twoD) {
    Vec2 origin;
    if (!project_point(viewProj, pivot, viewportMin, viewportSize, origin)) {
        return;
    }

    const int axisCount = twoD ? 2 : 3;
    for (int axis = 0; axis < axisCount; ++axis) {
        Vec2 end;
        if (!project_point(viewProj,
                           pivot + axis_vector(axis) * handleLength,
                           viewportMin,
                           viewportSize,
                           end)) {
            continue;
        }

        const bool hot = hoverAxis == axis;
        drawList->AddLine(to_imgui(origin),
                          to_imgui(end),
                          IM_COL32(0, 0, 0, 110),
                          hot ? 5.0f : 4.0f);
        drawList->AddLine(to_imgui(origin),
                          to_imgui(end),
                          axis_color(axis, hot),
                          hot ? 3.2f : 2.4f);

        const f32 half = hot ? 5.5f : 4.5f;
        drawList->AddRectFilled(ImVec2(end.x - half, end.y - half),
                                ImVec2(end.x + half, end.y + half),
                                axis_color(axis, hot));
    }

    const bool centerHot = hoverAxis == 3;
    const ImU32 centerColor =
        centerHot ? IM_COL32(255, 214, 64, 255) : IM_COL32(235, 235, 235, 220);
    drawList->AddRectFilled(ImVec2(origin.x - 5.0f, origin.y - 5.0f),
                            ImVec2(origin.x + 5.0f, origin.y + 5.0f),
                            centerColor);
    drawList->AddRect(ImVec2(origin.x - 5.0f, origin.y - 5.0f),
                      ImVec2(origin.x + 5.0f, origin.y + 5.0f),
                      IM_COL32(0, 0, 0, 160));
}

constexpr f32 kUiWorldScale = 0.01f;
constexpr f32 kMinUiSizePixels = 1.0f;

struct UISpace {
    Mat4 canvasWorld{1.0f};
    Vec2 parentOrigin{0.0f};
    Vec2 parentSize{1.0f};
};

// Canvas transform and parent space for a UI entity, in canvas pixels.
bool ui_space_for(const Scene& scene, entt::entity entity, UISpace& out) {
    const entt::registry& registry = scene.registry();
    const entt::entity canvasEntity = ui_canvas(registry, entity);
    if (canvasEntity == entt::null) {
        return false;
    }
    const CanvasComponent* canvas =
        registry.try_get<CanvasComponent>(canvasEntity);
    if (canvas == nullptr) {
        return false;
    }

    const Vec2 canvasSize = canvas->referenceResolution;
    out.parentSize = canvasSize;
    out.parentOrigin = Vec2(0.0f);
    const entt::entity parent = ui_parent(registry, entity);
    if (parent != entt::null && parent != canvasEntity) {
        const UIRect parentRect = ui_resolve_rect(registry, parent, canvasSize);
        out.parentSize = parentRect.size();
        out.parentOrigin = parentRect.min;
    }

    Mat4 canvasLocal(1.0f);
    if (const Transform* transform = registry.try_get<Transform>(canvasEntity)) {
        canvasLocal = transform->local_matrix();
    }
    out.canvasWorld = parent_world(scene, canvasEntity) * canvasLocal *
                      glm::scale(Mat4(1.0f), Vec3(kUiWorldScale));
    return true;
}

// Mouse position in the widget's parent space (canvas pixels).
bool mouse_in_ui_space(const Mat4& viewProj,
                       const Vec2& viewportMin,
                       const Vec2& viewportSize,
                       const Vec2& mouse,
                       const UISpace& space,
                       Vec2& out) {
    const Mat4 inverseViewProjection = glm::inverse(viewProj);
    const Ray ray = screen_ray(inverseViewProjection,
                               mouse,
                               viewportMin,
                               viewportSize);
    Vec3 hit;
    if (!ray_plane(ray, Vec3(0.0f), Vec3(0.0f, 0.0f, 1.0f), hit)) {
        return false;
    }
    const Vec3 canvasPoint =
        Vec3(glm::inverse(space.canvasWorld) * Vec4(hit, 1.0f));
    out = Vec2(canvasPoint.x - space.parentOrigin.x,
               canvasPoint.y - space.parentOrigin.y);
    return true;
}

bool ui_rect_corners(const Mat4& viewProj,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     const UISpace& space,
                     const UIRect& rect,
                     f32 angle,
                     Vec2 corners[4]) {
    const Vec2 center = rect.center();
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);
    const auto rotate = [&](const Vec2& p) {
        const Vec2 d = p - center;
        return center + Vec2(d.x * c - d.y * s, d.x * s + d.y * c);
    };
    const Vec2 points[4] = {
        rotate({rect.min.x, rect.min.y}),
        rotate({rect.max.x, rect.min.y}),
        rotate({rect.max.x, rect.max.y}),
        rotate({rect.min.x, rect.max.y}),
    };
    for (int i = 0; i < 4; ++i) {
        const Vec3 world = Vec3(space.canvasWorld *
                               Vec4(points[i].x + space.parentOrigin.x,
                                    points[i].y + space.parentOrigin.y,
                                    0.0f, 1.0f));
        if (!project_point(viewProj, world, viewportMin, viewportSize,
                           corners[i])) {
            return false;
        }
    }
    return true;
}

f32 ui_entity_angle(const Scene& scene, entt::entity entity) {
    if (const Transform* transform = scene.registry().try_get<Transform>(entity)) {
        return 2.0f * std::atan2(transform->rotation.z, transform->rotation.w);
    }
    return 0.0f;
}

void ui_handles_from_corners(const Vec2 corners[4], Vec2 handles[8]) {
    handles[0] = (corners[0] + corners[3]) * 0.5f; // left
    handles[1] = (corners[1] + corners[2]) * 0.5f; // right
    handles[2] = (corners[0] + corners[1]) * 0.5f; // bottom
    handles[3] = (corners[3] + corners[2]) * 0.5f; // top
    handles[4] = corners[0];                       // bottom-left
    handles[5] = corners[1];                       // bottom-right
    handles[6] = corners[2];                       // top-right
    handles[7] = corners[3];                       // top-left
}

// Projects a point given in the widget's parent space to screen space.
bool ui_point_to_screen(const Mat4& viewProj,
                        const Vec2& viewportMin,
                        const Vec2& viewportSize,
                        const UISpace& space,
                        const Vec2& parentPoint,
                        Vec2& out) {
    const Vec3 world =
        Vec3(space.canvasWorld * Vec4(parentPoint.x + space.parentOrigin.x,
                                     parentPoint.y + space.parentOrigin.y,
                                     0.0f, 1.0f));
    return project_point(viewProj, world, viewportMin, viewportSize, out);
}

// Anchor box (lines) and pivot marker (cross) of the selected widget.
void draw_ui_layout_guides(ImDrawList* drawList,
                           const Mat4& viewProj,
                           const Vec2& viewportMin,
                           const Vec2& viewportSize,
                           const UISpace& space,
                           const RectTransform& rect,
                           const UIRect& localRect) {
    const Vec2 anchorMin(rect.anchorMin.x * space.parentSize.x,
                         rect.anchorMin.y * space.parentSize.y);
    const Vec2 anchorMax(rect.anchorMax.x * space.parentSize.x,
                         rect.anchorMax.y * space.parentSize.y);

    Vec2 corners[4];
    const Vec2 anchorPoints[4] = {
        {anchorMin.x, anchorMin.y},
        {anchorMax.x, anchorMin.y},
        {anchorMax.x, anchorMax.y},
        {anchorMin.x, anchorMax.y},
    };
    bool anchorVisible = true;
    for (int i = 0; i < 4; ++i) {
        anchorVisible =
            anchorVisible &&
            ui_point_to_screen(viewProj, viewportMin, viewportSize, space,
                               anchorPoints[i], corners[i]);
    }
    if (anchorVisible) {
        const ImU32 anchorColor = IM_COL32(86, 178, 255, 210);
        for (int i = 0; i < 4; ++i) {
            drawList->AddLine(to_imgui(corners[i]),
                              to_imgui(corners[(i + 1) % 4]), anchorColor,
                              1.2f);
        }
        for (int i = 0; i < 4; ++i) {
            drawList->AddCircleFilled(to_imgui(corners[i]), 2.4f, anchorColor);
        }
        if (anchorMin.x == anchorMax.x && anchorMin.y == anchorMax.y) {
            const ImVec2 p = to_imgui(corners[0]);
            drawList->AddLine(ImVec2(p.x - 5.0f, p.y),
                              ImVec2(p.x + 5.0f, p.y), anchorColor, 1.2f);
            drawList->AddLine(ImVec2(p.x, p.y - 5.0f),
                              ImVec2(p.x, p.y + 5.0f), anchorColor, 1.2f);
        }
    }

    const Vec2 pivotParent =
        localRect.min +
        Vec2(rect.pivot.x * localRect.size().x,
             rect.pivot.y * localRect.size().y);
    Vec2 pivotScreen;
    if (ui_point_to_screen(viewProj, viewportMin, viewportSize, space,
                           pivotParent, pivotScreen)) {
        const ImU32 pivotColor = IM_COL32(255, 210, 90, 235);
        const ImVec2 p = to_imgui(pivotScreen);
        drawList->AddCircle(p, 5.0f, pivotColor, 0, 1.4f);
        drawList->AddCircleFilled(p, 1.6f, pivotColor);
        drawList->AddLine(ImVec2(p.x - 8.0f, p.y), ImVec2(p.x + 8.0f, p.y),
                          pivotColor, 1.0f);
        drawList->AddLine(ImVec2(p.x, p.y - 8.0f), ImVec2(p.x, p.y + 8.0f),
                          pivotColor, 1.0f);
    }
}

void draw_ui_2d_gizmo(ImDrawList* drawList,
                     const Vec2 handles[8],
                     int hoverHandle) {    const ImU32 outline = hoverHandle == -2 ? IM_COL32(255, 214, 64, 240)
                                           : IM_COL32(255, 152, 48, 220);
    drawList->AddLine(to_imgui(handles[4]), to_imgui(handles[5]), outline, 1.8f);
    drawList->AddLine(to_imgui(handles[5]), to_imgui(handles[6]), outline, 1.8f);
    drawList->AddLine(to_imgui(handles[6]), to_imgui(handles[7]), outline, 1.8f);
    drawList->AddLine(to_imgui(handles[7]), to_imgui(handles[4]), outline, 1.8f);

    for (int i = 0; i < 8; ++i) {
        const bool hot = i == hoverHandle;
        const f32 half =
            hot ? kResizeHandleDrawSize + 1.0f : kResizeHandleDrawSize;
        const ImU32 fill = hot ? IM_COL32(255, 214, 64, 255)
                               : IM_COL32(240, 242, 246, 235);
        const ImVec2 min(handles[i].x - half, handles[i].y - half);
        const ImVec2 max(handles[i].x + half, handles[i].y + half);
        drawList->AddRectFilled(min, max, fill);
        drawList->AddRect(min, max, IM_COL32(0, 0, 0, 180));
    }
}

void apply_ui_2d(GizmoState& gizmo,
                 Scene& scene,
                 const Mat4& viewProj,
                 const Vec2& viewportMin,
                 const Vec2& viewportSize,
                 const Vec2& mouse) {
    GizmoUIDrag& drag = gizmo.dragUI;
    if (!drag.active || drag.target == entt::null) {
        return;
    }
    RectTransform* rect = scene.registry().try_get<RectTransform>(drag.target);
    if (rect == nullptr) {
        drag.active = false;
        return;
    }

    UISpace space;
    if (!ui_space_for(scene, drag.target, space)) {
        return;
    }
    Vec2 mouseParent;
    if (!mouse_in_ui_space(viewProj, viewportMin, viewportSize, mouse, space,
                           mouseParent)) {
        return;
    }

    const Vec2 delta = mouseParent - drag.startMouse;
    const UIRect start =
        ui_rect_from_transform(drag.startRect, drag.startParentSize);
    UIRect out = start;
    const f32 grid = std::max(gizmo.snapGrid, 1e-4f);

    if (drag.handle < 0) {
        // Move the whole rect.
        out.min += delta;
        out.max += delta;
        if (gizmo.snapEnabled) {
            out.min.x = std::round(out.min.x / grid) * grid;
            out.min.y = std::round(out.min.y / grid) * grid;
            out.max = out.min + start.size();
        }
    } else {
        int dx = 0;
        int dy = 0;
        resize_handle_directions(drag.handle, dx, dy);
        if (dx < 0) {
            out.min.x = start.min.x + delta.x;
        } else if (dx > 0) {
            out.max.x = start.max.x + delta.x;
        }
        if (dy < 0) {
            out.min.y = start.min.y + delta.y;
        } else if (dy > 0) {
            out.max.y = start.max.y + delta.y;
        }

        // Keep a minimum size while dragging.
        if (out.max.x - out.min.x < kMinUiSizePixels) {
            if (dx < 0) {
                out.min.x = out.max.x - kMinUiSizePixels;
            } else if (dx > 0) {
                out.max.x = out.min.x + kMinUiSizePixels;
            }
        }
        if (out.max.y - out.min.y < kMinUiSizePixels) {
            if (dy < 0) {
                out.min.y = out.max.y - kMinUiSizePixels;
            } else if (dy > 0) {
                out.max.y = out.min.y + kMinUiSizePixels;
            }
        }

        if (gizmo.snapEnabled) {
            if (dx < 0) {
                out.min.x = std::round(out.min.x / grid) * grid;
            } else if (dx > 0) {
                out.max.x = std::round(out.max.x / grid) * grid;
            }
            if (dy < 0) {
                out.min.y = std::round(out.min.y / grid) * grid;
            } else if (dy > 0) {
                out.max.y = std::round(out.max.y / grid) * grid;
            }
        }
    }

    // Convert the edited rect back to the RectTransform. Anchors and pivot stay
    // as they were at drag start.
    const Vec2 anchorMin(drag.startRect.anchorMin.x * drag.startParentSize.x,
                         drag.startRect.anchorMin.y * drag.startParentSize.y);
    const Vec2 anchorMax(drag.startRect.anchorMax.x * drag.startParentSize.x,
                         drag.startRect.anchorMax.y * drag.startParentSize.y);
    UIOffsets offsets;
    offsets.left = out.min.x - anchorMin.x;
    offsets.bottom = out.min.y - anchorMin.y;
    offsets.right = anchorMax.x - out.max.x;
    offsets.top = anchorMax.y - out.max.y;

    rect->anchorMin = drag.startRect.anchorMin;
    rect->anchorMax = drag.startRect.anchorMax;
    rect->pivot = drag.startRect.pivot;
    ui_apply_offsets(*rect, drag.startParentSize, offsets);
}

bool gizmo_draw_ui_2d(GizmoState& gizmo,
                     Scene& scene,
                     const Mat4& viewProj,
                     const Vec2& viewportMin,
                     const Vec2& viewportSize,
                     bool viewportHovered,
                     bool blocked,
                     entt::entity target) {
    gizmo.hoverResizeHandle = -1;

    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 mouse(io.MousePos.x, io.MousePos.y);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    UISpace space;
    if (!ui_space_for(scene, target, space)) {
        gizmo.dragUI.active = false;
        return false;
    }
    RectTransform* rect = scene.registry().try_get<RectTransform>(target);
    if (rect == nullptr) {
        gizmo.dragUI.active = false;
        return false;
    }

    if (gizmo.dragUI.active) {
        apply_ui_2d(gizmo, scene, viewProj, viewportMin, viewportSize, mouse);
        rect = scene.registry().try_get<RectTransform>(target);
        if (rect == nullptr) {
            gizmo.dragUI.active = false;
            return false;
        }
        gizmo.hovered = true;
        gizmo.hoverResizeHandle =
            gizmo.dragUI.handle >= 0 ? gizmo.dragUI.handle : -2;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            gizmo.dragUI.active = false;
        }
        ui_space_for(scene, target, space);
    }

    const UIRect localRect = ui_rect_from_transform(*rect, space.parentSize);
    const f32 angle = ui_entity_angle(scene, target);
    Vec2 corners[4];
    if (!ui_rect_corners(viewProj, viewportMin, viewportSize, space, localRect,
                        angle, corners)) {
        return gizmo.hovered;
    }
    Vec2 handles[8];
    ui_handles_from_corners(corners, handles);

    const bool interactive =
        viewportHovered && !blocked && !io.KeyAlt && !io.KeyCtrl;
    if (!gizmo.dragUI.active && interactive) {
        f32 best = std::numeric_limits<f32>::infinity();
        int bestHandle = -1;
        for (int i = 0; i < 8; ++i) {
            const f32 distance = glm::length(mouse - handles[i]);
            if (distance <= kResizeHandlePixels && distance < best) {
                best = distance;
                bestHandle = i;
            }
        }

        Vec2 mouseParent;
        const bool hasMouseParent = mouse_in_ui_space(
            viewProj, viewportMin, viewportSize, mouse, space, mouseParent);
        // Undo the widget rotation for the body hit test.
        Vec2 local = mouseParent;
        if (hasMouseParent && angle != 0.0f) {
            const Vec2 center = localRect.center();
            const Vec2 d = mouseParent - center;
            const f32 c = std::cos(-angle);
            const f32 s = std::sin(-angle);
            local = center + Vec2(d.x * c - d.y * s, d.x * s + d.y * c);
        }
        const bool bodyHover =
            hasMouseParent && local.x >= localRect.min.x &&
            local.x <= localRect.max.x && local.y >= localRect.min.y &&
            local.y <= localRect.max.y;

        gizmo.hoverResizeHandle =
            bestHandle >= 0 ? bestHandle : (bodyHover ? -2 : -1);
        gizmo.hovered = bestHandle >= 0 || bodyHover;

        if (gizmo.hovered && hasMouseParent &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            GizmoUIDrag& drag = gizmo.dragUI;
            drag.active = true;
            drag.handle = bestHandle;
            drag.target = target;
            drag.startRect = *rect;
            drag.startParentSize = space.parentSize;
            drag.startMouse = mouseParent;
        }
    }

    draw_ui_layout_guides(drawList, viewProj, viewportMin, viewportSize, space,
                          *rect, localRect);
    draw_ui_2d_gizmo(drawList, handles,
                     gizmo.dragUI.active
                         ? (gizmo.dragUI.handle >= 0 ? gizmo.dragUI.handle : -2)
                         : gizmo.hoverResizeHandle);
    return gizmo.hovered || gizmo.dragUI.active;
}

// Select tool in 2D mode: draw resize handles around a single selected sprite
// and let the user drag them. Other tools keep their usual behaviour.
bool gizmo_draw_select_2d(GizmoState& gizmo,
                          Scene& scene,
                          const Mat4& viewProj,
                          const Vec2& viewportMin,
                          const Vec2& viewportSize,
                          bool viewportHovered,
                          bool blocked) {
    gizmo.hoverResizeHandle = -1;

    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 mouse(io.MousePos.x, io.MousePos.y);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    entt::entity target = entt::null;
    if (gizmo.dragUI.active) {
        target = gizmo.dragUI.target;
    } else if (gizmo.resize2D.active) {
        target = gizmo.resize2D.target;
    } else if (scene.selection().size() == 1) {
        target = *scene.selection().begin();
    }

    if (target == entt::null || !scene.registry().valid(target)) {
        gizmo.resize2D.active = false;
        gizmo.dragUI.active = false;
        return false;
    }

    // UI widgets are edited through their RectTransform rect handles.
    if (scene.registry().any_of<RectTransform>(target)) {
        // Children of a LayoutGroup are positioned by the container; their
        // rect cannot be dragged freely.
        if (ui_is_controlled_by_layout(scene.registry(), target)) {
            gizmo.dragUI.active = false;
            gizmo.resize2D.active = false;
            return false;
        }
        gizmo.resize2D.active = false;
        return gizmo_draw_ui_2d(gizmo, scene, viewProj, viewportMin,
                                viewportSize, viewportHovered, blocked, target);
    }

    gizmo.dragUI.active = false;

    const SpriteRenderer* sprite =
        scene.registry().try_get<SpriteRenderer>(target);
    const Transform* transform = scene.registry().try_get<Transform>(target);
    if (sprite == nullptr || transform == nullptr) {
        gizmo.resize2D.active = false;
        return false;
    }

    const Mat4 parentWorld = parent_world(scene, target);

    if (gizmo.resize2D.active) {
        apply_resize_2d(gizmo, scene, viewProj, viewportMin, viewportSize,
                        mouse);
        sprite = scene.registry().try_get<SpriteRenderer>(target);
        transform = scene.registry().try_get<Transform>(target);
        if (sprite == nullptr || transform == nullptr) {
            gizmo.resize2D.active = false;
            return false;
        }
        gizmo.hovered = true;
        gizmo.hoverResizeHandle = gizmo.resize2D.handle;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            gizmo.resize2D.active = false;
        }
    }

    // Build the current world matrix from the live Transform instead of the
    // cached WorldTransform, which is refreshed at the start of the next frame.
    const Mat4 liveWorld = parentWorld * transform->local_matrix();

    Vec2 handles[8];
    if (!sprite_2d_handle_positions(viewProj, viewportMin, viewportSize,
                                    liveWorld, *sprite, handles)) {
        return gizmo.hovered;
    }

    const bool interactive =
        viewportHovered && !blocked && !io.KeyAlt && !io.KeyCtrl;

    if (!gizmo.resize2D.active && interactive) {
        f32 best = std::numeric_limits<f32>::infinity();
        int bestHandle = -1;
        for (int i = 0; i < 8; ++i) {
            const f32 distance = glm::length(mouse - handles[i]);
            if (distance <= kResizeHandlePixels && distance < best) {
                best = distance;
                bestHandle = i;
            }
        }

        gizmo.hoverResizeHandle = bestHandle;
        gizmo.hovered = bestHandle >= 0;

        if (gizmo.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            Gizmo2DResize& drag = gizmo.resize2D;
            drag.active = true;
            drag.handle = bestHandle;
            drag.target = target;
            drag.startWorld = liveWorld;
            drag.parentWorld = parentWorld;
            drag.startTransform = *transform;
            drag.startSize = sprite->size;
            drag.startPivot = sprite->pivot;
        }
    }

    draw_resize_2d_gizmo(drawList, handles,
                         gizmo.resize2D.active ? gizmo.resize2D.handle
                                               : gizmo.hoverResizeHandle);

    return gizmo.hovered || gizmo.resize2D.active;
}

} // namespace

bool gizmo_draw(GizmoState& gizmo,
                Scene& scene,
                const EditorCamera& camera,
                const Mat4& viewProj,
                const Vec2& viewportMin,
                const Vec2& viewportSize,
                bool viewportHovered,
                bool blocked,
                bool twoD) {
    gizmo.hovered = false;
    gizmo.hoverAxis = -1;

    // In 2D, UI widgets are edited with rect handles for every tool except
    // rotate: moving/scaling the Transform would not change the UI layout.
    if (twoD && gizmo.tool != EditorTool::Rotate &&
        scene.selection().size() == 1 &&
        scene.registry().any_of<RectTransform>(*scene.selection().begin())) {
        gizmo.drag.active = false;
        return gizmo_draw_select_2d(gizmo, scene, viewProj, viewportMin,
                                    viewportSize, viewportHovered, blocked);
    }

    if (gizmo.tool == EditorTool::Select) {
        gizmo.drag.active = false;
        if (twoD) {
            return gizmo_draw_select_2d(gizmo,
                                        scene,
                                        viewProj,
                                        viewportMin,
                                        viewportSize,
                                        viewportHovered,
                                        blocked);
        }
        gizmo.resize2D.active = false;
        gizmo.dragUI.active = false;
        gizmo.hoverResizeHandle = -1;
        return false;
    }

    gizmo.resize2D.active = false;
    gizmo.dragUI.active = false;
    gizmo.hoverResizeHandle = -1;

    if (scene.selection().empty()) {
        gizmo.drag.active = false;
        return false;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 mouse(io.MousePos.x, io.MousePos.y);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const std::vector<entt::entity> targets = selected_targets(scene);
    if (targets.empty()) {
        gizmo.drag.active = false;
        return false;
    }

    const Vec3 pivot =
        gizmo.drag.active ? gizmo.drag.pivot : selection_pivot(scene);
    const f32 handleLength =
        gizmo.drag.active
            ? gizmo.drag.handleLength
            : handle_world_length(camera, pivot, viewportSize, kHandlePixels);
    const f32 rotateRadius =
        gizmo.drag.active
            ? gizmo.drag.handleLength
            : handle_world_length(camera, pivot, viewportSize, kRotatePixels);

    Vec2 pivotScreen;
    const bool pivotVisible =
        project_point(viewProj, pivot, viewportMin, viewportSize, pivotScreen);

    // Update an active drag before drawing so the gizmo follows the mouse.
    if (gizmo.drag.active) {
        apply_drag(gizmo,
                   scene,
                   camera,
                   viewProj,
                   viewportMin,
                   viewportSize,
                   mouse,
                   twoD);
        gizmo.hovered = true;
        gizmo.hoverAxis = gizmo.drag.axis;

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            gizmo.drag.active = false;
        }
    }

    const bool interactive =
        viewportHovered && !blocked && !io.KeyAlt && !io.KeyCtrl;

    if (!gizmo.drag.active) {
        int hoverAxis = -1;

        if (interactive) {
            if (gizmo.tool == EditorTool::Rotate) {
                f32 best = std::numeric_limits<f32>::infinity();
                const int firstAxis = twoD ? 2 : 0;
                for (int axis = firstAxis; axis < 3; ++axis) {
                    bool anyValid = false;
                    const f32 distance = min_ring_distance(viewProj,
                                                           pivot,
                                                           axis,
                                                           rotateRadius,
                                                           viewportMin,
                                                           viewportSize,
                                                           mouse,
                                                           anyValid);
                    if (anyValid && distance <= kPickPixels && distance < best) {
                        best = distance;
                        hoverAxis = axis;
                    }
                }
            } else {
                f32 best = std::numeric_limits<f32>::infinity();
                const int axisCount = twoD ? 2 : 3;
                for (int axis = 0; axis < axisCount; ++axis) {
                    Vec2 origin;
                    Vec2 end;
                    if (!project_point(viewProj,
                                       pivot,
                                       viewportMin,
                                       viewportSize,
                                       origin) ||
                        !project_point(viewProj,
                                       pivot + axis_vector(axis) * handleLength,
                                       viewportMin,
                                       viewportSize,
                                       end)) {
                        continue;
                    }
                    const f32 distance =
                        distance_to_segment(mouse, origin, end);
                    if (distance <= kPickPixels && distance < best) {
                        best = distance;
                        hoverAxis = axis;
                    }
                }

                if (gizmo.tool == EditorTool::Scale && pivotVisible &&
                    glm::length(mouse - pivotScreen) <= kCenterPickPixels) {
                    hoverAxis = 3;
                }
            }
        }

        gizmo.hoverAxis = hoverAxis;
        gizmo.hovered = hoverAxis >= 0;

        if (gizmo.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const Mat4 inverseViewProjection = glm::inverse(viewProj);
            const Ray ray = screen_ray(inverseViewProjection,
                                       mouse,
                                       viewportMin,
                                       viewportSize);
            begin_drag(gizmo,
                       scene,
                       camera,
                       viewProj,
                       viewportMin,
                       viewportSize,
                       mouse,
                       pivot,
                       targets,
                       hoverAxis,
                       handleLength,
                       ray);
            gizmo.hoverAxis = hoverAxis;
        }
    }

    // Drawing.
    if (gizmo.tool == EditorTool::Move) {
        draw_move_gizmo(drawList,
                        viewProj,
                        viewportMin,
                        viewportSize,
                        pivot,
                        handleLength,
                        gizmo.hoverAxis,
                        twoD);
    } else if (gizmo.tool == EditorTool::Rotate) {
        const int firstAxis = twoD ? 2 : 0;
        for (int axis = firstAxis; axis < 3; ++axis) {
            draw_ring(drawList,
                      viewProj,
                      pivot,
                      axis,
                      rotateRadius,
                      viewportMin,
                      viewportSize,
                      gizmo.hoverAxis == axis);
        }

        if (pivotVisible) {
            drawList->AddCircleFilled(to_imgui(pivotScreen),
                                      3.0f,
                                      IM_COL32(240, 240, 240, 200));
        }
    } else if (gizmo.tool == EditorTool::Scale) {
        draw_scale_gizmo(drawList,
                         viewProj,
                         viewportMin,
                         viewportSize,
                         pivot,
                         handleLength,
                         gizmo.hoverAxis,
                         twoD);
    }

    return gizmo.hovered || gizmo.drag.active;
}

} // namespace kitsu
