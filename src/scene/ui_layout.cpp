#include "scene/ui_layout.h"

#include "scene/components.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace kitsu {
namespace {

Vec2 scaled(const Vec2& normalized, const Vec2& size) {
    return Vec2(normalized.x * size.x, normalized.y * size.y);
}

} // namespace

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
    const entt::entity parent = ui_parent(registry, entity);
    // The Canvas defines the root space; only widget parents nest.
    if (parent != entt::null && !registry.any_of<CanvasComponent>(parent)) {
        const UIRect parentRect = ui_resolve_rect(registry, parent, canvasSize);
        parentSize = parentRect.size();
        parentOrigin = parentRect.min;

        // A LayoutGroup parent controls the child position; anchors and
        // anchoredPosition are ignored while the container owns the layout.
        UIRect slot;
        if (ui_layout_slot(registry, entity, parentRect, slot)) {
            return slot;
        }
    }

    UIRect local = ui_rect_from_transform(*rect, parentSize);
    local.min += parentOrigin;
    local.max += parentOrigin;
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

    switch (group->type) {
    case LayoutGroupType::HBox: {
        const f32 totalSpacing = group->spacing * (f32)std::max(count - 1, 0);
        const f32 slotWidth = std::max((content.x - totalSpacing) /
                                           (f32)std::max(count, 1),
                                       0.0f);
        const RectTransform* childRect =
            registry.try_get<RectTransform>(children[index].second);
        const f32 width =
            group->expandChildren || childRect == nullptr
                ? slotWidth
                : std::min(std::max(childRect->sizeDelta.x, 0.0f), slotWidth);
        const f32 height = group->expandChildren ? content.y
                                                 : (childRect != nullptr
                                                        ? std::min(childRect->sizeDelta.y,
                                                                   content.y)
                                                        : content.y);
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
        const f32 height =
            group->expandChildren || childRect == nullptr
                ? slotHeight
                : std::min(std::max(childRect->sizeDelta.y, 0.0f), slotHeight);
        const f32 width = group->expandChildren ? content.x
                                                : (childRect != nullptr
                                                       ? std::min(childRect->sizeDelta.x,
                                                                  content.x)
                                                       : content.x);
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
