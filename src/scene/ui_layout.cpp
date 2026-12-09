#include "scene/ui_layout.h"

#include "scene/camera_projection.h"
#include "scene/components.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace kitsu {
namespace {

Vec2 scaled(const Vec2& normalized, const Vec2& size) {
    return Vec2(normalized.x * size.x, normalized.y * size.y);
}

entt::entity find_camera(const entt::registry& registry, const UUID& id) {
    if (id.valid()) {
        auto view = registry.view<const ID>();
        for (entt::entity entity : view) {
            const ID& entityId = view.get<const ID>(entity);
            if (entityId.value == id &&
                registry.any_of<CameraComponent, WorldTransform>(entity)) {
                return entity;
            }
        }
    }
    // No explicit camera: use the primary camera, then any camera.
    entt::entity fallback = entt::null;
    auto cameras = registry.view<const CameraComponent>();
    for (entt::entity entity : cameras) {
        if (fallback == entt::null) fallback = entity;
        if (cameras.get<const CameraComponent>(entity).primary) return entity;
    }
    return fallback;
}

} // namespace

Vec2 ui_canvas_logical_size(const CanvasComponent& canvas,
                           int surfaceWidth,
                           int surfaceHeight) {
    const f32 width = (f32)std::max(surfaceWidth, 1);
    const f32 height = (f32)std::max(surfaceHeight, 1);
    f32 scale = 1.0f;
    switch (canvas.scaleMode) {
    case CanvasScaleMode::ConstantPixelSize:
        scale = std::max(canvas.scaleFactor, 0.0001f);
        break;
    case CanvasScaleMode::ScaleWithScreenSize: {
        const f32 refW = std::max(canvas.referenceResolution.x, 1.0f);
        const f32 refH = std::max(canvas.referenceResolution.y, 1.0f);
        switch (canvas.screenMatchMode) {
        case CanvasScreenMatchMode::Expand:
            scale = std::min(width / refW, height / refH);
            break;
        case CanvasScreenMatchMode::Shrink:
            scale = std::max(width / refW, height / refH);
            break;
        case CanvasScreenMatchMode::MatchWidthOrHeight:
        default: {
            const f32 match = std::clamp(canvas.matchWidthOrHeight, 0.0f, 1.0f);
            // match = 0 -> follow width, match = 1 -> follow height.
            scale = std::pow(width / refW, 1.0f - match) *
                    std::pow(height / refH, match);
            break;
        }
        }
        break;
    }
    case CanvasScaleMode::ConstantPhysicalSize: {
        f32 unitsPerInch = 1.0f;
        switch (canvas.physicalUnit) {
        case CanvasPhysicalUnit::Centimeters: unitsPerInch = 2.54f; break;
        case CanvasPhysicalUnit::Millimeters: unitsPerInch = 25.4f; break;
        case CanvasPhysicalUnit::Inches: unitsPerInch = 1.0f; break;
        case CanvasPhysicalUnit::Points: unitsPerInch = 72.0f; break;
        case CanvasPhysicalUnit::Picas: unitsPerInch = 6.0f; break;
        }
        scale = std::max(canvas.fallbackScreenDPI, 1.0f) /
                std::max(unitsPerInch, 0.0001f);
        break;
    }
    }
    const f32 safeScale = std::max(scale, 0.0001f);
    Vec2 size(width / safeScale, height / safeScale);
    if (canvas.pixelPerfect) {
        size.x = std::round(size.x);
        size.y = std::round(size.y);
    }
    return size;
}

UICanvasSpace ui_canvas_space(const entt::registry& registry,
                              entt::entity canvasEntity,
                              const Mat4& sceneViewProj,
                              int surfaceWidth,
                              int surfaceHeight,
                              bool editorCanvasSpace) {
    UICanvasSpace space;
    const CanvasComponent* canvas =
        registry.try_get<CanvasComponent>(canvasEntity);
    if (canvas == nullptr) return space;

    if (editorCanvasSpace ||
        canvas->renderMode == CanvasRenderMode::WorldSpace) {
        const WorldTransform* world =
            registry.try_get<WorldTransform>(canvasEntity);
        // One canvas pixel = 1 / referencePixelsPerUnit world units.
        const f32 pixelsPerUnit =
            std::max(canvas->referencePixelsPerUnit, 0.0001f);
        space.model =
            (world != nullptr ? world->matrix : Mat4(1.0f)) *
            glm::scale(Mat4(1.0f), Vec3(1.0f / pixelsPerUnit));
        space.viewProj = sceneViewProj;
        space.size = canvas->referenceResolution;
        space.screenSpace = false;
        return space;
    }

    // Screen Space - Camera: the canvas is a plane in front of the target
    // camera. It keeps the same logical size as an overlay canvas, but is
    // projected by that camera (and can therefore be occluded by 3D geometry).
    if (canvas->renderMode == CanvasRenderMode::ScreenSpaceCamera) {
        const entt::entity cameraEntity =
            find_camera(registry, canvas->targetCamera);
        const CameraComponent* camera =
            registry.try_get<CameraComponent>(cameraEntity);
        const WorldTransform* world =
            registry.try_get<WorldTransform>(cameraEntity);
        if (camera != nullptr && world != nullptr) {
            const f32 width = (f32)std::max(surfaceWidth, 1);
            const f32 height = (f32)std::max(surfaceHeight, 1);
            const f32 aspect = width / height;
            const Vec3 position(world->matrix[3]);
            const Vec3 forward = glm::normalize(
                Vec3(world->matrix * Vec4(0.0f, 0.0f, -1.0f, 0.0f)));
            const Vec3 up = glm::normalize(
                Vec3(world->matrix * Vec4(0.0f, 1.0f, 0.0f, 0.0f)));
            const Mat4 view =
                glm::lookAt(position, position + forward, up);
            space.size =
                ui_canvas_logical_size(*canvas, surfaceWidth, surfaceHeight);
            const f32 distance = std::max(canvas->planeDistance, 0.01f);
            const f32 visibleHeight =
                camera->orthographic
                    ? 2.0f * std::max(camera->orthoSize, 0.001f)
                    : 2.0f * distance * std::tan(camera->fovY * 0.5f);
            const f32 scale =
                visibleHeight / std::max(space.size.y, 1.0f);
            space.model =
                world->matrix *
                glm::translate(Mat4(1.0f), Vec3(0.0f, 0.0f, -distance)) *
                glm::scale(Mat4(1.0f), Vec3(scale));
            space.viewProj = scene_camera_projection(*camera, aspect) * view;
            space.screenSpace = false;
            return space;
        }
        // Without a usable camera, fall through to the overlay projection so
        // the canvas remains visible instead of disappearing.
    }

    space.size =
        ui_canvas_logical_size(*canvas, surfaceWidth, surfaceHeight);
    space.viewProj =
        glm::ortho(0.0f, space.size.x, 0.0f, space.size.y, -1.0f, 1.0f);
    space.model = Mat4(1.0f);
    space.screenSpace = true;
    return space;
}

bool ui_screen_to_canvas(const UICanvasSpace& space,
                        const Vec2& screenPoint,
                        int surfaceWidth,
                        int surfaceHeight,
                        Vec2& out) {
    const f32 width = (f32)std::max(surfaceWidth, 1);
    const f32 height = (f32)std::max(surfaceHeight, 1);
    if (space.screenSpace) {
        out = Vec2(screenPoint.x / width * space.size.x,
                   screenPoint.y / height * space.size.y);
        return true;
    }

    const Vec2 ndc(screenPoint.x / width * 2.0f - 1.0f,
                   screenPoint.y / height * 2.0f - 1.0f);
    const Mat4 inverseViewProj = glm::inverse(space.viewProj);
    const Vec4 nearH = inverseViewProj * Vec4(ndc.x, ndc.y, -1.0f, 1.0f);
    const Vec4 farH = inverseViewProj * Vec4(ndc.x, ndc.y, 1.0f, 1.0f);
    if (std::abs(nearH.w) < 1e-6f || std::abs(farH.w) < 1e-6f) return false;
    const Vec3 nearPoint = Vec3(nearH) / nearH.w;
    const Vec3 farPoint = Vec3(farH) / farH.w;

    const Mat4 inverseModel = glm::inverse(space.model);
    const Vec3 nearLocal = Vec3(inverseModel * Vec4(nearPoint, 1.0f));
    const Vec3 farLocal = Vec3(inverseModel * Vec4(farPoint, 1.0f));
    const Vec3 direction = farLocal - nearLocal;
    if (std::abs(direction.z) < 1e-6f) return false;
    const f32 t = -nearLocal.z / direction.z;
    if (t < 0.0f) return false;
    const Vec3 hit = nearLocal + direction * t;
    out = Vec2(hit.x, hit.y);
    return true;
}

entt::entity ui_parent(const entt::registry& registry, entt::entity entity) {
    const Hierarchy* hierarchy = registry.try_get<Hierarchy>(entity);
    entt::entity current = hierarchy != nullptr ? hierarchy->parent : entt::null;
    u32 guard = 0;
    while (current != entt::null && registry.valid(current) && guard < 512) {
        if (registry.any_of<RectTransform>(current)) {
            return current;
        }
        const Hierarchy* parentHierarchy = registry.try_get<Hierarchy>(current);
        current = parentHierarchy != nullptr ? parentHierarchy->parent : entt::null;
        ++guard;
    }
    return entt::null;
}

UIRect ui_rect_from_transform(const RectTransform& rect, const Vec2& parentSize) {
    const Vec2 anchorMin = scaled(rect.anchorMin, parentSize);
    const Vec2 anchorMax = scaled(rect.anchorMax, parentSize);
    const Vec2 anchorSpan = anchorMax - anchorMin;
    const Vec2 size = anchorSpan + rect.sizeDelta;
    const Vec2 pivotPos =
        anchorMin + anchorSpan * rect.pivot + rect.anchoredPosition;
    const Vec2 bottomLeft = pivotPos - rect.pivot * size;
    UIRect out;
    out.min = bottomLeft;
    out.max = bottomLeft + size;
    return out;
}

UIRect ui_resolve_rect(const entt::registry& registry,
                       entt::entity entity,
                       const Vec2& canvasSize) {
    UIRect out;
    out.min = Vec2(0.0f);
    out.max = canvasSize;
    if (entity == entt::null || !registry.valid(entity)) {
        return out;
    }
    const RectTransform* rect = registry.try_get<RectTransform>(entity);
    if (rect == nullptr) {
        return out;
    }

    Vec2 parentSize = canvasSize;
    Vec2 parentOrigin(0.0f);
    Vec2 scrollOffset(0.0f);
    const entt::entity parent = ui_parent(registry, entity);
    // The Canvas defines the root space; only widget parents nest.
    if (parent != entt::null && !registry.any_of<CanvasComponent>(parent)) {
        const UIRect parentRect = ui_resolve_rect(registry, parent, canvasSize);
        parentSize = parentRect.size();
        parentOrigin = parentRect.min;
        if (const UIScrollView* scroll =
                registry.try_get<UIScrollView>(parent)) {
            scrollOffset = scroll->scrollPosition;
        }

        // A LayoutGroup parent controls the child position; anchors and
        // anchoredPosition are ignored while the container owns the layout.
        UIRect slot;
        if (ui_layout_slot(registry, entity, parentRect, slot)) {
            slot.min += scrollOffset;
            slot.max += scrollOffset;
            return slot;
        }
    }

    UIRect local = ui_rect_from_transform(*rect, parentSize);
    local.min += parentOrigin + scrollOffset;
    local.max += parentOrigin + scrollOffset;
    return local;
}

Vec2 ui_parent_size(const entt::registry& registry,
                    entt::entity entity,
                    const Vec2& canvasSize) {
    if (entity == entt::null || !registry.valid(entity)) {
        return canvasSize;
    }
    const entt::entity parent = ui_parent(registry, entity);
    if (parent == entt::null || registry.any_of<CanvasComponent>(parent)) {
        return canvasSize;
    }
    // Layout-controlled children are laid out in their container slot.
    if (registry.any_of<LayoutGroup>(parent)) {
        return ui_resolve_rect(registry, entity, canvasSize).size();
    }
    return ui_resolve_rect(registry, parent, canvasSize).size();
}

bool ui_is_controlled_by_layout(const entt::registry& registry,
                               entt::entity entity) {
    const entt::entity parent = ui_parent(registry, entity);
    return parent != entt::null && registry.any_of<LayoutGroup>(parent);
}

bool ui_layout_slot(const entt::registry& registry,
                    entt::entity child,
                    const UIRect& parentRect,
                    UIRect& out) {
    const entt::entity parent = ui_parent(registry, child);
    if (parent == entt::null) {
        return false;
    }
    const LayoutGroup* group = registry.try_get<LayoutGroup>(parent);
    if (group == nullptr) {
        return false;
    }
    const Hierarchy* parentHierarchy = registry.try_get<Hierarchy>(parent);
    if (parentHierarchy == nullptr) {
        return false;
    }

    // Children participating in the layout, in hierarchy order.
    std::vector<std::pair<int, entt::entity>> children;
    for (entt::entity candidate : parentHierarchy->children) {
        if (!registry.valid(candidate) ||
            !registry.any_of<RectTransform>(candidate)) {
            continue;
        }
        const Hierarchy* h = registry.try_get<Hierarchy>(candidate);
        children.emplace_back(h != nullptr ? h->order : 0, candidate);
    }
    std::stable_sort(children.begin(), children.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });

    int index = -1;
    for (size_t i = 0; i < children.size(); ++i) {
        if (children[i].second == child) {
            index = (int)i;
            break;
        }
    }
    if (index < 0) {
        return false;
    }
    const int count = (int)children.size();

    const Vec2 contentMin = parentRect.min + Vec2(group->padding);
    const Vec2 contentMax = parentRect.max - Vec2(group->padding);
    const Vec2 content = glm::max(contentMax - contentMin, Vec2(0.0f));

    // Size of a child inside its slot: container expansion, then explicit
    // RectTransform size, then LayoutElement preferred/min overrides.
    const auto child_size = [&](entt::entity child, const RectTransform* rect,
                                bool horizontalAxis,
                                f32 slotSize) {
        f32 value = slotSize;
        if (!group->expandChildren && rect != nullptr) {
            value = std::min(horizontalAxis ? rect->sizeDelta.x : rect->sizeDelta.y,
                             slotSize);
        }
        if (const UILayoutElement* element =
                registry.try_get<UILayoutElement>(child)) {
            const f32 preferred = horizontalAxis ? element->preferredSize.x
                                                 : element->preferredSize.y;
            const f32 minimum = horizontalAxis ? element->minSize.x
                                               : element->minSize.y;
            if (preferred >= 0.0f) value = std::min(preferred, slotSize);
            value = std::max(value, std::min(minimum, slotSize));
        }
        return std::clamp(value, 0.0f, slotSize);
    };

    switch (group->type) {
    case LayoutGroupType::HBox: {
        const f32 totalSpacing = group->spacing * (f32)std::max(count - 1, 0);
        const f32 slotWidth = std::max((content.x - totalSpacing) /
                                           (f32)std::max(count, 1),
                                       0.0f);
        const RectTransform* childRect =
            registry.try_get<RectTransform>(children[index].second);
        const f32 width = child_size(children[index].second, childRect, true,
                                     slotWidth);
        const f32 height = child_size(children[index].second, childRect, false,
                                      content.y);
        const f32 x = contentMin.x + (f32)index * (slotWidth + group->spacing) +
                      (slotWidth - width) * 0.5f;
        const f32 y = contentMin.y + (content.y - height) * group->align.y;
        out.min = Vec2(x, y);
        out.max = Vec2(x + width, y + height);
        return true;
    }
    case LayoutGroupType::VBox: {
        const f32 totalSpacing = group->spacing * (f32)std::max(count - 1, 0);
        const f32 slotHeight = std::max((content.y - totalSpacing) /
                                            (f32)std::max(count, 1),
                                        0.0f);
        const RectTransform* childRect =
            registry.try_get<RectTransform>(children[index].second);
        const f32 height = child_size(children[index].second, childRect, false,
                                      slotHeight);
        const f32 width = child_size(children[index].second, childRect, true,
                                     content.x);
        const f32 rowFromTop = (f32)(count - 1 - index);
        const f32 y = contentMin.y + rowFromTop * (slotHeight + group->spacing) +
                      (slotHeight - height) * 0.5f;
        const f32 x = contentMin.x + (content.x - width) * group->align.x;
        out.min = Vec2(x, y);
        out.max = Vec2(x + width, y + height);
        return true;
    }
    case LayoutGroupType::Grid: {
        const int columns = std::max(group->columns, 1);
        const int row = index / columns;
        const int column = index % columns;
        const f32 cellW = group->cellSize.x > 0.0f ? group->cellSize.x
                                                   : (content.x / (f32)columns);
        const f32 cellH = group->cellSize.y > 0.0f ? group->cellSize.y
                                                   : cellW;
        const f32 x = contentMin.x + (f32)column * (cellW + group->spacing);
        const f32 y = contentMax.y - (f32)(row + 1) * cellH -
                      (f32)row * group->spacing;
        out.min = Vec2(x, y);
        out.max = Vec2(x + cellW, y + cellH);
        return true;
    }
    case LayoutGroupType::Margin: {
        out.min = contentMin;
        out.max = contentMin + content;
        return true;
    }
    }
    return false;
}

entt::entity ui_canvas(const entt::registry& registry, entt::entity entity) {
    entt::entity current = entity;
    u32 guard = 0;
    while (current != entt::null && registry.valid(current) && guard < 512) {
        if (registry.any_of<CanvasComponent>(current)) {
            return current;
        }
        const Hierarchy* hierarchy = registry.try_get<Hierarchy>(current);
        current = hierarchy != nullptr ? hierarchy->parent : entt::null;
        ++guard;
    }
    return entt::null;
}

UIOffsets ui_offsets_from_rect(const RectTransform& rect,
                               const Vec2& parentSize) {
    const Vec2 anchorMin = scaled(rect.anchorMin, parentSize);
    const Vec2 anchorMax = scaled(rect.anchorMax, parentSize);
    const UIRect r = ui_rect_from_transform(rect, parentSize);
    UIOffsets out;
    out.left = r.min.x - anchorMin.x;
    out.bottom = r.min.y - anchorMin.y;
    out.right = anchorMax.x - r.max.x;
    out.top = anchorMax.y - r.max.y;
    return out;
}

void ui_apply_offsets(RectTransform& rect,
                      const Vec2& parentSize,
                      const UIOffsets& offsets) {
    const Vec2 anchorMin = scaled(rect.anchorMin, parentSize);
    const Vec2 anchorMax = scaled(rect.anchorMax, parentSize);
    const Vec2 anchorSpan = anchorMax - anchorMin;
    const Vec2 minPos = anchorMin + Vec2(offsets.left, offsets.bottom);
    const Vec2 maxPos = anchorMax - Vec2(offsets.right, offsets.top);
    const Vec2 size = maxPos - minPos;
    rect.sizeDelta = size - anchorSpan;
    rect.anchoredPosition =
        Vec2(offsets.left, offsets.bottom) + rect.pivot * (size - anchorSpan);
}

void ui_set_anchors_keeping_rect(RectTransform& rect,
                                const Vec2& anchorMin,
                                const Vec2& anchorMax,
                                const Vec2& parentSize) {
    const UIRect current = ui_rect_from_transform(rect, parentSize);
    rect.anchorMin = anchorMin;
    rect.anchorMax = anchorMax;

    const Vec2 newAnchorMin = scaled(anchorMin, parentSize);
    const Vec2 anchorSpan = scaled(anchorMax, parentSize) - newAnchorMin;
    const Vec2 size = current.size();
    rect.sizeDelta = size - anchorSpan;
    rect.anchoredPosition =
        current.min - newAnchorMin - anchorSpan * rect.pivot +
        rect.pivot * size;
}

void ui_set_pivot_keeping_rect(RectTransform& rect,
                              const Vec2& pivot,
                              const Vec2& parentSize) {
    const UIRect current = ui_rect_from_transform(rect, parentSize);
    const Vec2 anchorMin = scaled(rect.anchorMin, parentSize);
    const Vec2 anchorSpan = scaled(rect.anchorMax, parentSize) - anchorMin;
    rect.pivot = pivot;
    rect.anchoredPosition =
        current.min - anchorMin - anchorSpan * pivot + pivot * current.size();
}

} // namespace kitsu
