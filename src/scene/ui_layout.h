#pragma once

#include "core/math.h"

#include <entt/entt.hpp>

namespace kitsu {

struct RectTransform;
struct CanvasComponent;

// One canvas pixel = 0.01 world units for World Space / editor 2D canvases.
constexpr f32 kUICanvasWorldScale = 0.01f;

// Resolved transform of a canvas for the current pass. Screen-space canvases
// use an orthographic projection in canvas pixels; world-space and editor 2D
// canvases use the scene camera with the Canvas object's world transform.
struct UICanvasSpace {
    Mat4 viewProj{1.0f};
    Mat4 model{1.0f};
    Vec2 size{1.0f};
    bool screenSpace = true;
};

UICanvasSpace ui_canvas_space(const entt::registry& registry,
                              entt::entity canvasEntity,
                              const Mat4& sceneViewProj,
                              int surfaceWidth,
                              int surfaceHeight,
                              bool editorCanvasSpace);

// Logical canvas size for a target framebuffer (screen-space scaling rules).
Vec2 ui_canvas_logical_size(const CanvasComponent& canvas,
                           int surfaceWidth,
                           int surfaceHeight);

// Maps a point in framebuffer pixels to canvas pixels.
bool ui_screen_to_canvas(const UICanvasSpace& space,
                        const Vec2& screenPoint,
                        int surfaceWidth,
                        int surfaceHeight,
                        Vec2& out);

// Axis-aligned rect in canvas pixels.
struct UIRect {
    Vec2 min{0.0f};
    Vec2 max{0.0f};

    Vec2 size() const { return max - min; }
    Vec2 center() const { return (min + max) * 0.5f; }
};

// Left/Bottom/Right/Top offsets between a widget rect and its anchor rect.
// This is the "stretch" representation used by the inspector and the gizmos.
struct UIOffsets {
    f32 left = 0.0f;
    f32 bottom = 0.0f;
    f32 right = 0.0f;
    f32 top = 0.0f;
};

// Local rect of a RectTransform inside a parent of `parentSize` pixels.
UIRect ui_rect_from_transform(const RectTransform& rect, const Vec2& parentSize);

// Rect of `entity` in canvas pixel space. Nested UI parents are resolved
// recursively: a widget is laid out inside its closest UI ancestor rect, and
// only the root is laid out inside the Canvas.
UIRect ui_resolve_rect(const entt::registry& registry,
                       entt::entity entity,
                       const Vec2& canvasSize);

// Size of the space `entity` is laid out in: its closest UI ancestor rect, or
// the canvas when there is none.
Vec2 ui_parent_size(const entt::registry& registry,
                    entt::entity entity,
                    const Vec2& canvasSize);

// Closest ancestor that owns a RectTransform (a widget or the Canvas).
entt::entity ui_parent(entt::registry const& registry, entt::entity entity);

// Closest ancestor (or the entity itself) that owns a CanvasComponent.
entt::entity ui_canvas(const entt::registry& registry, entt::entity entity);

// Slot rect that a LayoutGroup parent assigns to `child`, in parent-local
// pixels. Returns false when the parent has no LayoutGroup.
bool ui_layout_slot(const entt::registry& registry,
                    entt::entity child,
                    const UIRect& parentRect,
                    UIRect& out);

// True when the closest UI ancestor of `entity` owns a LayoutGroup, i.e. the
// widget position is controlled by the container.
bool ui_is_controlled_by_layout(const entt::registry& registry,
                               entt::entity entity);

// Anchored offsets derived from the current rect (stretch representation).
UIOffsets ui_offsets_from_rect(const RectTransform& rect, const Vec2& parentSize);

// Writes the rect represented by `offsets` back into the RectTransform.
void ui_apply_offsets(RectTransform& rect,
                      const Vec2& parentSize,
                      const UIOffsets& offsets);

// Anchor/pivot edits that keep the widget visually in place.
void ui_set_anchors_keeping_rect(RectTransform& rect,
                                const Vec2& anchorMin,
                                const Vec2& anchorMax,
                                const Vec2& parentSize);
void ui_set_pivot_keeping_rect(RectTransform& rect,
                              const Vec2& pivot,
                              const Vec2& parentSize);

} // namespace kitsu
