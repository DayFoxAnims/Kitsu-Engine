#include "scene/ui_input.h"

#include "scene/components.h"
#include "scene/scene.h"
#include "scene/ui_layout.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace kitsu {
namespace {

Vec2 rotate_around(const Vec2& point, const Vec2& center, f32 angle) {
    if (angle == 0.0f) return point;
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);
    const Vec2 d = point - center;
    return center + Vec2(d.x * c - d.y * s, d.x * s + d.y * c);
}

bool contains(const UIRect& rect, const Vec2& point) {
    return point.x >= rect.min.x && point.x <= rect.max.x &&
           point.y >= rect.min.y && point.y <= rect.max.y;
}

f32 entity_angle(const entt::registry& registry, entt::entity entity) {
    if (const Transform* transform = registry.try_get<Transform>(entity)) {
        return 2.0f * std::atan2(transform->rotation.z, transform->rotation.w);
    }
    return 0.0f;
}

bool is_interactive(const entt::registry& registry, entt::entity entity) {
    if (const UIButton* c = registry.try_get<UIButton>(entity))
        if (c->interactable) return true;
    if (const UICheckbox* c = registry.try_get<UICheckbox>(entity))
        if (c->interactable) return true;
    if (const UIToggle* c = registry.try_get<UIToggle>(entity))
        if (c->interactable) return true;
    if (const UISlider* c = registry.try_get<UISlider>(entity))
        if (c->interactable) return true;
    if (const UIScrollView* c = registry.try_get<UIScrollView>(entity))
        if (c->vertical || c->horizontal) return true;
    if (registry.any_of<UIScrollbar>(entity)) return true;
    if (const UIInputField* c = registry.try_get<UIInputField>(entity))
        if (c->interactable) return true;
    if (const UIDropdown* c = registry.try_get<UIDropdown>(entity))
        if (c->interactable) return true;
    if (registry.any_of<UITabBar>(entity)) return true;
    if (const UIRadioGroup* c = registry.try_get<UIRadioGroup>(entity))
        if (c->interactable) return true;
    return false;
}

struct HitEntry {
    entt::entity entity = entt::null;
    UIRect rect;
    Vec2 mouse;
    Vec2 canvasSize;
    f32 angle = 0.0f;
    int subIndex = -1; // dropdown item / tab / radio option
};

struct CanvasItem {
    entt::entity entity = entt::null;
    int sortOrder = 0;
    u32 tie = 0;
};

std::vector<entt::entity> sorted_children(const entt::registry& registry,
                                         entt::entity entity) {
    std::vector<entt::entity> children;
    const Hierarchy* hierarchy = registry.try_get<Hierarchy>(entity);
    if (hierarchy == nullptr) return children;
    children = hierarchy->children;
    const auto order_of = [&](entt::entity child) {
        const Hierarchy* h = registry.try_get<Hierarchy>(child);
        return h != nullptr ? h->order : 0;
    };
    std::stable_sort(children.begin(), children.end(),
                     [&](entt::entity a, entt::entity b) {
                         return order_of(a) < order_of(b);
                     });
    return children;
}

// Approximate text width without touching the GPU font cache.
f32 approximate_text_width(const std::string& text, f32 fontSize) {
    return (f32)text.size() * fontSize * 0.55f;
}

// Option rects of tab bars / radio groups, mirrored by the renderer.
std::vector<UIRect> tab_rects(const UIRect& rect, const UITabBar& bar) {
    std::vector<UIRect> rects;
    if (bar.tabs.empty()) return rects;
    const f32 width = rect.size().x / (f32)bar.tabs.size();
    for (size_t i = 0; i < bar.tabs.size(); ++i) {
        UIRect tab;
        tab.min = Vec2(rect.min.x + width * (f32)i, rect.min.y);
        tab.max = Vec2(tab.min.x + width, rect.max.y);
        rects.push_back(tab);
    }
    return rects;
}

std::vector<UIRect> radio_rects(const UIRect& rect,
                               const UIRadioGroup& group) {
    std::vector<UIRect> rects;
    const f32 lineHeight = std::max(group.fontSize + 6.0f, 18.0f);
    f32 cursorX = rect.min.x;
    f32 cursorY = rect.max.y - lineHeight * 0.5f;
    for (size_t i = 0; i < group.options.size(); ++i) {
        UIRect option;
        if (group.horizontal) {
            const f32 width =
                28.0f + approximate_text_width(group.options[i], group.fontSize);
            option.min = Vec2(cursorX, rect.center().y - lineHeight * 0.5f);
            option.max = Vec2(cursorX + width,
                              rect.center().y + lineHeight * 0.5f);
            cursorX += width + group.optionSpacing;
        } else {
            option.min = Vec2(rect.min.x, cursorY - lineHeight * 0.5f);
            option.max = Vec2(rect.max.x, cursorY + lineHeight * 0.5f);
            cursorY -= lineHeight;
        }
        rects.push_back(option);
    }
    return rects;
}

struct CollectContext {
    const entt::registry& registry;
    Vec2 canvasSize;
    Vec2 mouse;
    std::vector<UIRect> masks;
    bool blocked = false;
    bool collectAll = false; // keyboard focus traversal ignores the mouse
    std::vector<HitEntry> entries;
};

void collect_hits(CollectContext& ctx, entt::entity entity) {
    const entt::registry& registry = ctx.registry;
    if (!registry.valid(entity)) return;
    if (const Visibility* visibility = registry.try_get<Visibility>(entity)) {
        if (!visibility->visible) return;
    }

    const RectTransform* rectTransform =
        registry.try_get<RectTransform>(entity);
    bool pushedMask = false;
    UIRect rect;
    if (rectTransform != nullptr) {
        rect = ui_resolve_rect(registry, entity, ctx.canvasSize);
        if (registry.any_of<UIMask>(entity)) {
            UIRect clip = rect;
            if (!ctx.masks.empty()) {
                clip.min = glm::max(ctx.masks.back().min, rect.min);
                clip.max = glm::min(ctx.masks.back().max, rect.max);
            }
            ctx.masks.push_back(clip);
            pushedMask = true;
        }
    }

    const bool savedBlocked = ctx.blocked;
    if (const UICanvasGroup* group =
            registry.try_get<UICanvasGroup>(entity)) {
        if (!group->interactable || !group->blocksRaycasts) ctx.blocked = true;
    }

    bool clipped = false;
    if (!ctx.collectAll) {
        for (const UIRect& mask : ctx.masks) {
            if (!contains(mask, ctx.mouse)) {
                clipped = true;
                break;
            }
        }
    }

    if (rectTransform != nullptr && !ctx.blocked && !clipped &&
        is_interactive(registry, entity)) {
        const f32 angle = entity_angle(registry, entity);
        const Vec2 local = rotate_around(ctx.mouse, rect.center(), -angle);
        const auto add = [&](const UIRect& hitRect, int subIndex) {
            HitEntry entry;
            entry.entity = entity;
            entry.rect = hitRect;
            entry.mouse = ctx.mouse;
            entry.canvasSize = ctx.canvasSize;
            entry.angle = angle;
            entry.subIndex = subIndex;
            ctx.entries.push_back(entry);
        };

        if (ctx.collectAll) {
            add(rect, -1);
        } else {
            if (contains(rect, local)) add(rect, -1);

            // Popup / sub-item hit areas extend beyond the widget rect.
            if (const UIDropdown* dropdown =
                    registry.try_get<UIDropdown>(entity)) {
                if (dropdown->open) {
                    for (size_t i = 0; i < dropdown->options.size(); ++i) {
                        UIRect item;
                        item.min =
                            Vec2(rect.min.x, rect.min.y -
                                     dropdown->itemHeight * (f32)(i + 1));
                        item.max =
                            Vec2(rect.max.x,
                                 rect.min.y - dropdown->itemHeight * (f32)i);
                        if (contains(item, ctx.mouse)) add(item, (int)i);
                    }
                }
            }
            if (const UITabBar* tabBar =
                    registry.try_get<UITabBar>(entity)) {
                const std::vector<UIRect> tabs = tab_rects(rect, *tabBar);
                for (size_t i = 0; i < tabs.size(); ++i) {
                    if (contains(tabs[i], ctx.mouse)) add(tabs[i], (int)i);
                }
            }
            if (const UIRadioGroup* radio =
                    registry.try_get<UIRadioGroup>(entity)) {
                const std::vector<UIRect> options = radio_rects(rect, *radio);
                for (size_t i = 0; i < options.size(); ++i) {
                    if (contains(options[i], ctx.mouse)) add(options[i], (int)i);
                }
            }
        }
    }

    for (entt::entity child : sorted_children(registry, entity)) {
        collect_hits(ctx, child);
    }

    if (pushedMask) ctx.masks.pop_back();
    ctx.blocked = savedBlocked;
}

void reset_state(UIWidgetState& state) {
    state.hovered = false;
    state.pressed = false;
    state.held = false;
    state.clicked = false;
    state.focused = false;
}

template <typename Component>
void sync_focus_flags(entt::registry& registry, entt::entity focused) {
    for (auto [entity, c] : registry.view<Component>().each()) {
        c.state.focused = entity == focused;
    }
}

int codepoint_count(const std::string& text) {
    int count = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) ++count;
    }
    return count;
}

// Snaps a horizontal text offset to the closest UTF-8 codepoint boundary.
int caret_at_x(const std::string& text, f32 localX, f32 textWidth) {
    if (text.empty()) return 0;
    const f32 clampedX = std::clamp(localX, 0.0f, std::max(textWidth, 0.0f));
    const int count = codepoint_count(text);
    const f32 step = textWidth / (f32)std::max(count, 1);
    const int target = (int)std::lround(clampedX / std::max(step, 0.0001f));
    int best = 0;
    int bestDistance = 1 << 30;
    int codepoint = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() ||
            ((unsigned char)text[i] & 0xC0) != 0x80) {
            const int distance = std::abs(codepoint - target);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = (int)i;
            }
            ++codepoint;
        }
    }
    return best;
}

int previous_codepoint(const std::string& text, int position) {
    if (position <= 0) return 0;
    int index = position - 1;
    while (index > 0 &&
           ((unsigned char)text[(size_t)index] & 0xC0) == 0x80) {
        --index;
    }
    return index;
}

int next_codepoint(const std::string& text, int position) {
    const int size = (int)text.size();
    if (position >= size) return size;
    int index = position + 1;
    while (index < size &&
           ((unsigned char)text[(size_t)index] & 0xC0) == 0x80) {
        ++index;
    }
    return index;
}

} // namespace

void ui_input_update(Scene& scene,
                     const UIInputState& input,
                     UIInteraction& interaction,
                     const Mat4& sceneViewProj,
                     int surfaceWidth,
                     int surfaceHeight,
                     bool editorCanvasSpace) {
    entt::registry& registry = scene.registry();

    // Recompute scroll content sizes from the children rects.
    for (auto [entity, scroll] : registry.view<UIScrollView>().each()) {
        const entt::entity canvas = ui_canvas(registry, entity);
        if (canvas == entt::null) continue;
        const UICanvasSpace space = ui_canvas_space(
            registry, canvas, sceneViewProj, surfaceWidth, surfaceHeight,
            editorCanvasSpace);
        const UIRect viewRect = ui_resolve_rect(registry, entity, space.size);
        Vec2 min = viewRect.min;
        Vec2 max = viewRect.max;
        for (entt::entity child : sorted_children(registry, entity)) {
            UIRect childRect = ui_resolve_rect(registry, child, space.size);
            childRect.min -= scroll.scrollPosition;
            childRect.max -= scroll.scrollPosition;
            min = glm::min(min, childRect.min);
            max = glm::max(max, childRect.max);
        }
        scroll.contentSize =
            glm::max(max - min, viewRect.size());
        const f32 maxY = std::max(scroll.contentSize.y - viewRect.size().y, 0.0f);
        const f32 maxX = std::max(scroll.contentSize.x - viewRect.size().x, 0.0f);
        scroll.scrollPosition.y =
            std::clamp(scroll.scrollPosition.y, 0.0f, maxY);
        scroll.scrollPosition.x =
            std::clamp(scroll.scrollPosition.x, -maxX, 0.0f);
    }

    // Hit candidates in draw order. The last match is the topmost widget.
    std::vector<HitEntry> entries;
    std::vector<CanvasItem> canvases;
    auto canvasView = registry.view<CanvasComponent>();
    canvasView.each([&](entt::entity entity, const CanvasComponent& canvas) {
        if (const Visibility* visibility = registry.try_get<Visibility>(entity)) {
            if (!visibility->visible) return;
        }
        canvases.push_back({entity, canvas.sortOrder,
                            (u32)entt::to_integral(entity)});
    });
    std::stable_sort(canvases.begin(), canvases.end(),
                     [](const CanvasItem& a, const CanvasItem& b) {
                         if (a.sortOrder != b.sortOrder)
                             return a.sortOrder < b.sortOrder;
                         return a.tie < b.tie;
                     });

    if (input.mouseInside) {
        for (const CanvasItem& canvas : canvases) {
            const UICanvasSpace space = ui_canvas_space(
                registry, canvas.entity, sceneViewProj, surfaceWidth,
                surfaceHeight, editorCanvasSpace);
            Vec2 canvasMouse;
            if (!ui_screen_to_canvas(space, input.mouse, surfaceWidth,
                                    surfaceHeight, canvasMouse)) {
                continue;
            }
            CollectContext ctx{registry, space.size, canvasMouse};
            for (entt::entity child : sorted_children(registry, canvas.entity)) {
                collect_hits(ctx, child);
            }
            entries.insert(entries.end(), ctx.entries.begin(),
                           ctx.entries.end());
        }
    }

    // Reset per-frame flags.
    for (auto [entity, c] : registry.view<UIButton>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UICheckbox>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIToggle>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UISlider>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIScrollView>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIScrollbar>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIInputField>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIDropdown>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UITabBar>().each()) {
        (void)entity;
        reset_state(c.state);
    }
    for (auto [entity, c] : registry.view<UIRadioGroup>().each()) {
        (void)entity;
        reset_state(c.state);
    }

    // Open dropdown items are drawn on top of every sibling, so make them the
    // topmost hit candidates too.
    std::stable_sort(entries.begin(), entries.end(),
                     [&](const HitEntry& a, const HitEntry& b) {
                         const auto popup_item = [&](const HitEntry& e) {
                             if (e.subIndex < 0) return false;
                             const UIDropdown* dropdown =
                                 registry.try_get<UIDropdown>(e.entity);
                             return dropdown != nullptr && dropdown->open;
                         };
                         return !popup_item(a) && popup_item(b);
                     });

    interaction.hovered = entries.empty() ? entt::null : entries.back().entity;
    const int hoveredSub =
        entries.empty() ? -1 : entries.back().subIndex;

    if (input.mousePressed) {
        interaction.pressed = interaction.hovered;
        interaction.pressedSub = hoveredSub;
        interaction.focused = interaction.hovered;
        if (interaction.hovered != entt::null &&
            registry.any_of<UISlider>(interaction.hovered)) {
            interaction.dragging = interaction.hovered;
        }
    }

    // Keyboard / gamepad focus navigation. Arrow keys move to the nearest
    // interactive widget in that direction and Tab cycles in hierarchy order.
    // While a text field owns the focus the arrows edit its caret instead.
    const bool textFocus =
        interaction.focused != entt::null &&
        registry.any_of<UIInputField>(interaction.focused);
    const bool directional = input.navigateUp || input.navigateDown ||
                             input.navigateLeft || input.navigateRight;
    if ((directional && !textFocus) || input.focusNext || input.focusPrev) {
        std::vector<HitEntry> focusables;
        for (const CanvasItem& canvas : canvases) {
            const UICanvasSpace space = ui_canvas_space(
                registry, canvas.entity, sceneViewProj, surfaceWidth,
                surfaceHeight, editorCanvasSpace);
            CollectContext ctx{registry, space.size, Vec2(0.0f)};
            ctx.collectAll = true;
            for (entt::entity child :
                 sorted_children(registry, canvas.entity)) {
                collect_hits(ctx, child);
            }
            for (const HitEntry& entry : ctx.entries) {
                bool seen = false;
                for (const HitEntry& existing : focusables) {
                    if (existing.entity == entry.entity) {
                        seen = true;
                        break;
                    }
                }
                if (!seen) focusables.push_back(entry);
            }
        }

        entt::entity next = entt::null;
        if (!focusables.empty() && (input.focusNext || input.focusPrev)) {
            int index = -1;
            for (size_t i = 0; i < focusables.size(); ++i) {
                if (focusables[i].entity == interaction.focused) {
                    index = (int)i;
                    break;
                }
            }
            const int count = (int)focusables.size();
            const int step = input.focusNext ? 1 : -1;
            if (index < 0) index = input.focusNext ? -1 : 0;
            index = ((index + step) % count + count) % count;
            next = focusables[(size_t)index].entity;
        } else if (!focusables.empty()) {
            Vec2 origin(0.0f);
            bool hasOrigin = false;
            for (const HitEntry& entry : focusables) {
                if (entry.entity == interaction.focused) {
                    origin = entry.rect.center();
                    hasOrigin = true;
                    break;
                }
            }
            if (!hasOrigin) {
                next = focusables.front().entity;
            } else {
                f32 bestScore = 0.0f;
                for (const HitEntry& entry : focusables) {
                    if (entry.entity == interaction.focused) continue;
                    const Vec2 delta = entry.rect.center() - origin;
                    f32 primary = 0.0f;
                    f32 secondary = 0.0f;
                    if (input.navigateRight) {
                        if (delta.x <= 1.0f) continue;
                        primary = delta.x;
                        secondary = std::abs(delta.y);
                    } else if (input.navigateLeft) {
                        if (delta.x >= -1.0f) continue;
                        primary = -delta.x;
                        secondary = std::abs(delta.y);
                    } else if (input.navigateUp) {
                        if (delta.y <= 1.0f) continue;
                        primary = delta.y;
                        secondary = std::abs(delta.x);
                    } else if (input.navigateDown) {
                        if (delta.y >= -1.0f) continue;
                        primary = -delta.y;
                        secondary = std::abs(delta.x);
                    }
                    const f32 score = primary + secondary * 0.6f;
                    if (next == entt::null || score < bestScore) {
                        bestScore = score;
                        next = entry.entity;
                    }
                }
                if (next == entt::null) {
                    // No widget that way: stay on the current one.
                    next = interaction.focused;
                }
            }
        }

        if (next != interaction.focused) {
            interaction.focused = next;
            if (next != entt::null) {
                if (UIInputField* field =
                        registry.try_get<UIInputField>(next)) {
                    field->caret = (int)field->text.size();
                    field->selectionAnchor = field->caret;
                    field->caretBlink = 0.0f;
                }
            }
        }
    }

    entt::entity activated = entt::null;
    int activatedSub = -1;
    if (input.mouseReleased) {
        if (interaction.pressed != entt::null &&
            interaction.pressed == interaction.hovered) {
            activated = interaction.hovered;
            activatedSub = hoveredSub;
        }
        interaction.pressed = entt::null;
        interaction.pressedSub = -1;
    }
    if (!input.mouseDown) {
        interaction.pressed = entt::null;
        interaction.dragging = entt::null;
    }
    if (input.confirm && interaction.focused != entt::null) {
        activated = interaction.focused;
        activatedSub = -1;
    }
    if (input.cancel) interaction.focused = entt::null;
    if (activated != entt::null) interaction.lastClicked = activated;

    // Per-entry state, wheel scrolling and slider/scrollbar dragging.
    for (const HitEntry& entry : entries) {
        const entt::entity entity = entry.entity;
        const bool hovered = interaction.hovered == entity;
        const bool held =
            input.mouseDown &&
            (interaction.pressed == entity || interaction.dragging == entity);

        if (UIButton* c = registry.try_get<UIButton>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
        }
        if (UICheckbox* c = registry.try_get<UICheckbox>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
        }
        if (UIToggle* c = registry.try_get<UIToggle>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
        }
        if (UISlider* c = registry.try_get<UISlider>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
            if (held) {
                const UIRect& rect = entry.rect;
                const f32 span = c->maxValue - c->minValue;
                f32 t = c->vertical
                            ? (entry.mouse.y - rect.min.y) /
                                  std::max(rect.size().y, 1.0f)
                            : (entry.mouse.x - rect.min.x) /
                                  std::max(rect.size().x, 1.0f);
                t = std::clamp(t, 0.0f, 1.0f);
                f32 value = c->minValue + t * span;
                if (c->wholeNumbers) value = std::round(value);
                c->value = std::clamp(value, c->minValue, c->maxValue);
            }
        }
        if (UIScrollView* c = registry.try_get<UIScrollView>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            if (hovered && input.wheel != 0.0f) {
                if (c->vertical) c->scrollPosition.y -= input.wheel * c->wheelSpeed;
                if (c->horizontal) c->scrollPosition.x += input.wheel * c->wheelSpeed;
                const f32 maxY =
                    std::max(c->contentSize.y - entry.rect.size().y, 0.0f);
                const f32 maxX =
                    std::max(c->contentSize.x - entry.rect.size().x, 0.0f);
                c->scrollPosition.y =
                    std::clamp(c->scrollPosition.y, 0.0f, maxY);
                c->scrollPosition.x =
                    std::clamp(c->scrollPosition.x, -maxX, 0.0f);
            }
            // Keep child scrollbars in sync with the visible/content ratio.
            for (entt::entity child : sorted_children(registry, entity)) {
                UIScrollbar* bar = registry.try_get<UIScrollbar>(child);
                if (bar == nullptr) continue;
                const f32 viewY = std::max(entry.rect.size().y, 1.0f);
                const f32 viewX = std::max(entry.rect.size().x, 1.0f);
                if (!bar->horizontal && c->vertical &&
                    c->contentSize.y > viewY) {
                    bar->size =
                        std::clamp(viewY / c->contentSize.y, 0.05f, 1.0f);
                } else if (bar->horizontal && c->horizontal &&
                           c->contentSize.x > viewX) {
                    bar->size =
                        std::clamp(viewX / c->contentSize.x, 0.05f, 1.0f);
                }
            }
        }
        if (UIScrollbar* c = registry.try_get<UIScrollbar>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            UIScrollView* scroll = nullptr;
            UIRect scrollRect;
            if (const Hierarchy* hierarchy =
                    registry.try_get<Hierarchy>(entity)) {
                if (hierarchy->parent != entt::null) {
                    scroll = registry.try_get<UIScrollView>(hierarchy->parent);
                    if (scroll != nullptr) {
                        scrollRect = ui_resolve_rect(registry, hierarchy->parent,
                                                     entry.canvasSize);
                    }
                }
            }
            if (scroll != nullptr) {
                const f32 rangeY =
                    std::max(scroll->contentSize.y - scrollRect.size().y, 0.0f);
                const f32 rangeX =
                    std::max(scroll->contentSize.x - scrollRect.size().x, 0.0f);
                if (held) {
                    const UIRect& rect = entry.rect;
                    const f32 t =
                        c->horizontal
                            ? (entry.mouse.x - rect.min.x) /
                                  std::max(rect.size().x, 1.0f)
                            : (rect.max.y - entry.mouse.y) /
                                  std::max(rect.size().y, 1.0f);
                    c->value = std::clamp(t, 0.0f, 1.0f);
                    if (c->horizontal) {
                        scroll->scrollPosition.x = -rangeX * c->value;
                    } else {
                        scroll->scrollPosition.y = rangeY * c->value;
                    }
                } else {
                    c->value = c->horizontal
                                   ? (rangeX > 0.0f
                                          ? -scroll->scrollPosition.x / rangeX
                                          : 0.0f)
                                   : (rangeY > 0.0f
                                          ? scroll->scrollPosition.y / rangeY
                                          : 0.0f);
                }
            }
        }
        if (UIInputField* c = registry.try_get<UIInputField>(entity)) {
            c->state.hovered = hovered;
            c->state.focused = interaction.focused == entity;
        }
        if (UIDropdown* c = registry.try_get<UIDropdown>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
            c->hoveredItem = hovered ? hoveredSub : -1;
        }
        if (UITabBar* c = registry.try_get<UITabBar>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
        }
        if (UIRadioGroup* c = registry.try_get<UIRadioGroup>(entity)) {
            c->state.hovered = hovered;
            c->state.pressed = held;
            c->state.held = held;
            c->state.focused = interaction.focused == entity;
        }
    }

    // Focused text field editing.
    if (UIInputField* field = registry.try_get<UIInputField>(
            interaction.focused)) {
        const int size = (int)field->text.size();
        int caret = std::clamp(field->caret, 0, size);
        int anchor = std::clamp(field->selectionAnchor, 0, size);
        bool edited = false;
        const auto selection_begin = [&]() { return std::min(caret, anchor); };
        const auto selection_end = [&]() { return std::max(caret, anchor); };
        const auto erase_selection = [&]() {
            const int begin = selection_begin();
            const int end = selection_end();
            if (begin == end) return;
            field->text.erase((size_t)begin, (size_t)(end - begin));
            caret = begin;
            anchor = begin;
            edited = true;
        };
        const auto insert_text = [&](const std::string& raw) {
            if (raw.empty()) return;
            erase_selection();
            std::string insert = raw;
            if (!field->multiline) {
                std::string filtered;
                filtered.reserve(insert.size());
                for (char c : insert) {
                    if (c != '\n' && c != '\r') filtered += c;
                }
                insert.swap(filtered);
            }
            if (insert.empty()) return;
            if (field->characterLimit > 0) {
                const int remaining =
                    field->characterLimit - codepoint_count(field->text);
                if (remaining <= 0) return;
                int count = 0;
                size_t end = 0;
                while (end < insert.size() && count < remaining) {
                    ++end;
                    while (end < insert.size() &&
                           ((unsigned char)insert[end] & 0xC0) == 0x80) {
                        ++end;
                    }
                    ++count;
                }
                insert.resize(end);
            }
            field->text.insert((size_t)caret, insert);
            caret += (int)insert.size();
            anchor = caret;
            edited = true;
        };
        const auto move_caret = [&](int next, bool extend) {
            caret = std::clamp(next, 0, (int)field->text.size());
            if (!extend) anchor = caret;
            field->caretBlink = 0.0f;
        };

        if (input.selectAll) {
            anchor = 0;
            caret = (int)field->text.size();
            field->caretBlink = 0.0f;
        }
        if (input.backspace || input.deleteForward) {
            if (caret != anchor) {
                erase_selection();
            } else if (input.backspace && caret > 0) {
                const int previous = previous_codepoint(field->text, caret);
                field->text.erase((size_t)previous,
                                  (size_t)(caret - previous));
                caret = previous;
                anchor = previous;
                edited = true;
            } else if (input.deleteForward &&
                       caret < (int)field->text.size()) {
                const int next = next_codepoint(field->text, caret);
                field->text.erase((size_t)caret, (size_t)(next - caret));
                anchor = caret;
                edited = true;
            }
        }
        insert_text(input.textInput);
        if (input.paste) insert_text(input.clipboard);

        if (input.caretLeft) {
            if (!input.shift && caret != anchor) {
                move_caret(selection_begin(), false);
            } else {
                move_caret(previous_codepoint(field->text, caret), input.shift);
            }
        }
        if (input.caretRight) {
            if (!input.shift && caret != anchor) {
                move_caret(selection_end(), false);
            } else {
                move_caret(next_codepoint(field->text, caret), input.shift);
            }
        }
        if (input.caretHome) move_caret(0, input.shift);
        if (input.caretEnd) {
            move_caret((int)field->text.size(), input.shift);
        }
        if ((input.copy || input.cut) && caret != anchor) {
            const int begin = selection_begin();
            const int end = selection_end();
            interaction.clipboardOut =
                field->text.substr((size_t)begin, (size_t)(end - begin));
            interaction.clipboardOutSet = true;
            if (input.cut) erase_selection();
        }

        if (edited) field->caretBlink = 0.0f;
        field->caret = std::clamp(caret, 0, (int)field->text.size());
        field->selectionAnchor =
            std::clamp(anchor, 0, (int)field->text.size());
        field->caretBlink += std::max(input.deltaTime, 0.0f);
        if (input.cancel || (input.confirm && !field->multiline)) {
            interaction.focused = entt::null;
            field->state.focused = false;
            field->selectionAnchor = field->caret;
            if (input.confirm) activated = entt::null;
        }
    }

    // Keep focus visuals in sync even when the focused widget is not under the
    // mouse (keyboard navigation) or when the focus was just cleared.
    sync_focus_flags<UIButton>(registry, interaction.focused);
    sync_focus_flags<UICheckbox>(registry, interaction.focused);
    sync_focus_flags<UIToggle>(registry, interaction.focused);
    sync_focus_flags<UISlider>(registry, interaction.focused);
    sync_focus_flags<UIScrollView>(registry, interaction.focused);
    sync_focus_flags<UIScrollbar>(registry, interaction.focused);
    sync_focus_flags<UIInputField>(registry, interaction.focused);
    sync_focus_flags<UIDropdown>(registry, interaction.focused);
    sync_focus_flags<UITabBar>(registry, interaction.focused);
    sync_focus_flags<UIRadioGroup>(registry, interaction.focused);

    if (activated == entt::null) {
        interaction.mouseCaptured = interaction.hovered != entt::null ||
                                    interaction.pressed != entt::null ||
                                    interaction.dragging != entt::null;
        return;
    }

    if (UIButton* c = registry.try_get<UIButton>(activated)) {
        c->state.clicked = true;
        if (c->isToggle) c->isOn = !c->isOn;
    }
    if (UICheckbox* c = registry.try_get<UICheckbox>(activated)) {
        c->state.clicked = true;
        c->checked = !c->checked;
    }
    if (UIToggle* c = registry.try_get<UIToggle>(activated)) {
        c->state.clicked = true;
        c->on = !c->on;
    }
    if (UISlider* c = registry.try_get<UISlider>(activated)) {
        c->state.clicked = true;
    }
    if (UIDropdown* c = registry.try_get<UIDropdown>(activated)) {
        c->state.clicked = true;
        if (activatedSub >= 0 &&
            activatedSub < (int)c->options.size()) {
            c->selected = activatedSub;
            c->open = false;
        } else {
            c->open = !c->open;
        }
    }
    if (UITabBar* c = registry.try_get<UITabBar>(activated)) {
        c->state.clicked = true;
        if (activatedSub >= 0 && activatedSub < (int)c->tabs.size()) {
            c->selected = activatedSub;
        }
    }
    if (UIRadioGroup* c = registry.try_get<UIRadioGroup>(activated)) {
        c->state.clicked = true;
        if (activatedSub >= 0 && activatedSub < (int)c->options.size()) {
            c->selected = activatedSub;
        }
    }
    if (UIInputField* c = registry.try_get<UIInputField>(activated)) {
        c->state.focused = true;
        int caret = (int)c->text.size();
        for (const HitEntry& entry : entries) {
            if (entry.entity != activated || entry.subIndex >= 0) continue;
            const f32 padding = 8.0f;
            const f32 usable = std::max(entry.rect.size().x - padding * 2.0f,
                                        1.0f);
            const f32 textWidth = std::min(
                approximate_text_width(c->text, c->fontSize), usable);
            caret = caret_at_x(c->text, entry.mouse.x - entry.rect.min.x -
                                            padding, textWidth);
            break;
        }
        c->caret = caret;
        c->selectionAnchor = caret;
        c->caretBlink = 0.0f;
    }

    interaction.mouseCaptured = interaction.hovered != entt::null ||
                                interaction.pressed != entt::null ||
                                interaction.dragging != entt::null;
}

} // namespace kitsu
