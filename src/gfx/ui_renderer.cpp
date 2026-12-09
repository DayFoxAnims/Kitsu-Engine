#include "gfx/ui_renderer.h"

#include "core/log.h"
#include "gfx/texture.h"
#include "platform/paths.h"
#include "scene/scene.h"
#include "scene/ui_layout.h"
#include "scene/ui_theme.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {
namespace {

constexpr int kMaxTilesPerAxis = 64;

// One vertex of the batched UI stream. `params` carries the fragment mode and
// the local quad size used by the rounded-box SDF; `border` carries its color
// and width.
struct UIVertex {
    Vec2 position;
    Vec2 uv;
    Vec4 color;
    Vec4 params;
    Vec4 border;
};

enum : int {
    kModeTexture = 0,
    kModeShape = 1,
    kModeText = 2,
};

f32 entity_angle(const entt::registry& registry, entt::entity entity) {
    if (const Transform* transform = registry.try_get<Transform>(entity)) {
        return 2.0f * std::atan2(transform->rotation.z, transform->rotation.w);
    }
    return 0.0f;
}

Vec2 rotate_around(const Vec2& point, const Vec2& center, f32 angle) {
    if (angle == 0.0f) return point;
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);
    const Vec2 d = point - center;
    return center + Vec2(d.x * c - d.y * s, d.x * s + d.y * c);
}

UIRect intersect_rect(const UIRect& a, const UIRect& b) {
    UIRect out;
    out.min = glm::max(a.min, b.min);
    out.max = glm::min(a.max, b.max);
    out.max = glm::max(out.max, out.min);
    return out;
}

UIRect expand_rect(const UIRect& rect, f32 amount) {
    UIRect out;
    out.min = rect.min - Vec2(amount);
    out.max = rect.max + Vec2(amount);
    return out;
}

// Immediate-mode batched drawing for one canvas.
struct DrawState {
    UIRenderer& renderer;
    const entt::registry& registry;
    TextureCache* textures = nullptr;
    const UITheme* theme = nullptr;
    Mat4 viewProj{1.0f};
    Mat4 model{1.0f};
    Vec2 canvasSize{1.0f};
    int surfaceWidth = 1;
    int surfaceHeight = 1;
    std::vector<UIRect> masks;
    std::vector<UIVertex> vertices;
    struct PendingDropdown {
        UIRect rect;
        const UIDropdown* dropdown = nullptr;
        f32 angle = 0.0f;
        Vec2 center;
        f32 alpha = 1.0f;
    };
    std::vector<PendingDropdown> dropdownPopups;
    GLuint currentTexture = (GLuint)-1;
    f32 alpha = 1.0f;
    bool scissorActive = false;
    int scissorRect[4] = {0, 0, 0, 0};

    void flush() {
        if (vertices.empty()) return;
        shader_bind(renderer.shader);
        glUniformMatrix4fv(renderer.uViewProj, 1, GL_FALSE,
                           glm::value_ptr(viewProj));
        glUniformMatrix4fv(renderer.uModel, 1, GL_FALSE,
                           glm::value_ptr(model));
        glUniform1i(renderer.uTexture, 0);
        glBindVertexArray(renderer.vao);
        glBindBuffer(GL_ARRAY_BUFFER, renderer.vbo);
        glBufferData(GL_ARRAY_BUFFER,
                     (GLsizeiptr)(vertices.size() * sizeof(UIVertex)),
                     vertices.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertices.size());
        vertices.clear();
    }

    void set_texture(GLuint texture) {
        if (texture == currentTexture) return;
        flush();
        currentTexture = texture;
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
    }

    void apply_scissor(bool enabled, int x, int y, int w, int h) {
        if (enabled == scissorActive && (!enabled || (x == scissorRect[0] &&
            y == scissorRect[1] && w == scissorRect[2] && h == scissorRect[3]))) {
            return;
        }
        flush();
        scissorActive = enabled;
        scissorRect[0] = x;
        scissorRect[1] = y;
        scissorRect[2] = w;
        scissorRect[3] = h;
        if (enabled) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(x, y, w, h);
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
    }

    void update_scissor() {
        if (masks.empty()) {
            apply_scissor(false, 0, 0, surfaceWidth, surfaceHeight);
            return;
        }
        const UIRect& clip = masks.back();
        const Vec2 points[4] = {
            {clip.min.x, clip.min.y},
            {clip.max.x, clip.min.y},
            {clip.max.x, clip.max.y},
            {clip.min.x, clip.max.y},
        };
        Vec2 min(std::numeric_limits<f32>::max());
        Vec2 max(-std::numeric_limits<f32>::max());
        for (const Vec2& point : points) {
            const Vec4 world = model * Vec4(point.x, point.y, 0.0f, 1.0f);
            const Vec4 clipPos = viewProj * world;
            if (clipPos.w <= 0.0001f) {
                min = Vec2(0.0f);
                max = Vec2((f32)surfaceWidth, (f32)surfaceHeight);
                break;
            }
            const Vec2 ndc(clipPos.x / clipPos.w, clipPos.y / clipPos.w);
            const Vec2 screen((ndc.x * 0.5f + 0.5f) * (f32)surfaceWidth,
                              (ndc.y * 0.5f + 0.5f) * (f32)surfaceHeight);
            min = glm::min(min, screen);
            max = glm::max(max, screen);
        }
        int x = std::clamp((int)std::floor(min.x), 0, surfaceWidth);
        int y = std::clamp((int)std::floor(min.y), 0, surfaceHeight);
        int w = std::clamp((int)std::ceil(max.x), 0, surfaceWidth) - x;
        int h = std::clamp((int)std::ceil(max.y), 0, surfaceHeight) - y;
        apply_scissor(true, x, y, std::max(w, 0), std::max(h, 0));
    }

    void push_mask(const UIRect& rect) {
        UIRect clip = rect;
        if (!masks.empty()) clip = intersect_rect(masks.back(), clip);
        masks.push_back(clip);
        update_scissor();
    }

    void pop_mask() {
        if (!masks.empty()) masks.pop_back();
        update_scissor();
    }

    void push_vertex(const Vec2& position, const Vec2& uv, const Vec4& color,
                     const Vec4& params, const Vec4& border) {
        vertices.push_back({position, uv,
                            Vec4(color.x, color.y, color.z, color.w * alpha),
                            params, border});
    }

    void emit_quad(const Vec2& min, const Vec2& max, const Vec2& uvMin,
                   const Vec2& uvMax, const Vec4& color, int mode, f32 radius,
                   const Vec4& borderColor, f32 borderWidth, f32 angle,
                   const Vec2& pivotCenter) {
        Vec2 corners[4] = {
            {min.x, min.y}, {max.x, min.y}, {max.x, max.y}, {min.x, max.y}};
        Vec2 uvs[4] = {
            {uvMin.x, uvMin.y}, {uvMax.x, uvMin.y},
            {uvMax.x, uvMax.y}, {uvMin.x, uvMax.y}};
        if (angle != 0.0f) {
            for (Vec2& corner : corners) {
                corner = rotate_around(corner, pivotCenter, angle);
            }
        }
        const Vec2 size = max - min;
        const Vec4 params((f32)mode, size.x, size.y, radius);
        const Vec4 border(borderColor.x, borderColor.y, borderColor.z,
                          borderWidth);
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int i : order) {
            push_vertex(corners[i], uvs[i], color, params, border);
        }
    }

    void emit_shape(const UIRect& rect, const Vec4& color, f32 radius,
                    const Vec4& borderColor, f32 borderWidth, f32 angle,
                    const Vec2& pivotCenter) {
        set_texture(textures != nullptr ? textures->white() : 0);
        emit_quad(rect.min, rect.max, Vec2(0.0f), Vec2(1.0f), color,
                  kModeShape, radius, borderColor, borderWidth, angle,
                  pivotCenter);
    }

    void emit_textured(const UIRect& rect, const Vec2& uvMin,
                       const Vec2& uvMax, const Vec4& tint, f32 angle,
                       const Vec2& pivotCenter) {
        emit_quad(rect.min, rect.max, uvMin, uvMax, tint, kModeTexture, 0.0f,
                  Vec4(0.0f), 0.0f, angle, pivotCenter);
    }

    // ---- Sprite mapping -------------------------------------------------
    void draw_sprite(const UIRect& rect, const UISprite& sprite, f32 angle,
                     const Vec2& pivotCenter) {
        if (!sprite.has_texture() || textures == nullptr) {
            emit_shape(rect, sprite.tint, 0.0f, Vec4(0.0f), 0.0f, angle,
                       pivotCenter);
            return;
        }
        TextureRef ref;
        ref.path = sprite.texturePath;
        ref.filter = sprite.filter;
        ref.wrap = sprite.wrap;
        Texture2D info;
        if (!textures->info(ref, info) || info.width <= 0 || info.height <= 0) {
            emit_shape(rect, sprite.tint, 0.0f, Vec4(0.0f), 0.0f, angle,
                       pivotCenter);
            return;
        }
        set_texture(textures->get(ref));

        UIRect target = rect;
        if (sprite.preserveAspect && rect.size().x > 0.0f &&
            rect.size().y > 0.0f) {
            const f32 sourceAspect = (f32)info.width / (f32)info.height;
            const f32 targetAspect = rect.size().x / rect.size().y;
            if (targetAspect > sourceAspect) {
                const f32 width = rect.size().y * sourceAspect;
                const f32 centerX = rect.center().x;
                target.min.x = centerX - width * 0.5f;
                target.max.x = centerX + width * 0.5f;
            } else {
                const f32 height = rect.size().x / sourceAspect;
                const f32 centerY = rect.center().y;
                target.min.y = centerY - height * 0.5f;
                target.max.y = centerY + height * 0.5f;
            }
        }

        switch (sprite.drawType) {
        case UIDrawType::Sliced:
            draw_sliced(target, sprite, info, angle, pivotCenter);
            break;
        case UIDrawType::Tiled:
            draw_tiled(target, sprite, info, angle, pivotCenter);
            break;
        case UIDrawType::Filled:
            draw_filled(target, sprite, angle, pivotCenter);
            break;
        case UIDrawType::Simple:
        default:
            emit_textured(target, Vec2(sprite.uvRect.x, sprite.uvRect.y),
                          Vec2(sprite.uvRect.x + sprite.uvRect.z,
                               sprite.uvRect.y + sprite.uvRect.w),
                          sprite.tint, angle, pivotCenter);
            break;
        }
    }

    void draw_sliced(const UIRect& rect, const UISprite& sprite,
                     const Texture2D& info, f32 angle, const Vec2& pivot) {
        const f32 sourceW = (f32)info.width;
        const f32 sourceH = (f32)info.height;
        f32 left = std::max(sprite.borderLeft, 0.0f);
        f32 right = std::max(sprite.borderRight, 0.0f);
        f32 bottom = std::max(sprite.borderBottom, 0.0f);
        f32 top = std::max(sprite.borderTop, 0.0f);
        const Vec2 size = rect.size();
        // Shrink borders proportionally when the target is too small.
        const f32 sx = (left + right) > size.x && (left + right) > 0.0f
                           ? size.x / (left + right) : 1.0f;
        const f32 sy = (bottom + top) > size.y && (bottom + top) > 0.0f
                           ? size.y / (bottom + top) : 1.0f;
        left *= sx; right *= sx; bottom *= sy; top *= sy;

        const f32 xs[4] = {rect.min.x, rect.min.x + left,
                           rect.max.x - right, rect.max.x};
        const f32 ys[4] = {rect.min.y, rect.min.y + bottom,
                           rect.max.y - top, rect.max.y};
        const f32 u0 = sprite.uvRect.x;
        const f32 v0 = sprite.uvRect.y;
        const f32 uw = sprite.uvRect.z;
        const f32 vh = sprite.uvRect.w;
        const f32 us[4] = {u0, u0 + uw * (left / sourceW),
                           u0 + uw * (1.0f - right / sourceW), u0 + uw};
        const f32 vs[4] = {v0, v0 + vh * (bottom / sourceH),
                           v0 + vh * (1.0f - top / sourceH), v0 + vh};

        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                if (!sprite.fillCenter && row == 1 && column == 1) continue;
                const Vec2 min(xs[column], ys[row]);
                const Vec2 max(xs[column + 1], ys[row + 1]);
                if (max.x <= min.x || max.y <= min.y) continue;
                emit_quad(min, max, Vec2(us[column], vs[row]),
                          Vec2(us[column + 1], vs[row + 1]), sprite.tint,
                          kModeTexture, 0.0f, Vec4(0.0f), 0.0f, angle, pivot);
            }
        }
    }

    void draw_tiled(const UIRect& rect, const UISprite& sprite,
                    const Texture2D& info, f32 angle, const Vec2& pivot) {
        const Vec2 size = rect.size();
        if (size.x <= 0.0f || size.y <= 0.0f) return;
        const f32 tileW = std::max((f32)info.width, 1.0f);
        const f32 tileH = std::max((f32)info.height, 1.0f);
        const int countX = std::clamp((int)std::ceil(size.x / tileW), 1,
                                     kMaxTilesPerAxis);
        const int countY = std::clamp((int)std::ceil(size.y / tileH), 1,
                                     kMaxTilesPerAxis);
        const f32 stepX = size.x / (f32)countX;
        const f32 stepY = size.y / (f32)countY;
        for (int y = 0; y < countY; ++y) {
            for (int x = 0; x < countX; ++x) {
                const Vec2 min(rect.min.x + (f32)x * stepX,
                               rect.min.y + (f32)y * stepY);
                const Vec2 max(min.x + stepX, min.y + stepY);
                const f32 u0 = sprite.uvRect.x +
                               sprite.uvRect.z * ((f32)x * stepX / tileW -
                                                  std::floor((f32)x * stepX / tileW));
                const f32 v0 = sprite.uvRect.y +
                               sprite.uvRect.w * ((f32)y * stepY / tileH -
                                                  std::floor((f32)y * stepY / tileH));
                const f32 u1 = std::min(u0 + sprite.uvRect.z * (stepX / tileW),
                                       sprite.uvRect.x + sprite.uvRect.z);
                const f32 v1 = std::min(v0 + sprite.uvRect.w * (stepY / tileH),
                                       sprite.uvRect.y + sprite.uvRect.w);
                emit_quad(min, max, Vec2(u0, v0), Vec2(u1, v1), sprite.tint,
                          kModeTexture, 0.0f, Vec4(0.0f), 0.0f, angle, pivot);
            }
        }
    }

    Vec2 fill_uv(const UIRect& rect, const Vec2& point,
                 const UISprite& sprite) const {
        const Vec2 size = glm::max(rect.size(), Vec2(0.0001f));
        const Vec2 local = (point - rect.min) / size;
        return Vec2(sprite.uvRect.x + local.x * sprite.uvRect.z,
                    sprite.uvRect.y + local.y * sprite.uvRect.w);
    }

    void emit_filled_vertex(const Vec2& position, const UISprite& sprite,
                            const UIRect& rect) {
        push_vertex(position, fill_uv(rect, position, sprite), sprite.tint,
                    Vec4((f32)kModeTexture, 0.0f, 0.0f, 0.0f), Vec4(0.0f));
    }

    void draw_filled(const UIRect& rect, const UISprite& sprite, f32 angle,
                     const Vec2& pivot) {
        const f32 amount = std::clamp(sprite.fillAmount, 0.0f, 1.0f);
        if (amount <= 0.0f) return;

        if (sprite.fillDirection == UIFillDirection::Horizontal ||
            sprite.fillDirection == UIFillDirection::Vertical) {
            UIRect filled = rect;
            Vec2 uvMin(sprite.uvRect.x, sprite.uvRect.y);
            Vec2 uvMax(sprite.uvRect.x + sprite.uvRect.z,
                       sprite.uvRect.y + sprite.uvRect.w);
            if (sprite.fillDirection == UIFillDirection::Horizontal) {
                filled.max.x = rect.min.x + rect.size().x * amount;
                uvMax.x = uvMin.x + sprite.uvRect.z * amount;
            } else {
                filled.max.y = rect.min.y + rect.size().y * amount;
                uvMax.y = uvMin.y + sprite.uvRect.w * amount;
            }
            emit_quad(filled.min, filled.max, uvMin, uvMax, sprite.tint,
                      kModeTexture, 0.0f, Vec4(0.0f), 0.0f, angle, pivot);
            return;
        }

        // Radial fills: a triangle fan from the rect center.
        f32 maxSweep = kPi * 2.0f;
        if (sprite.fillDirection == UIFillDirection::Radial90) maxSweep = kPi * 0.5f;
        else if (sprite.fillDirection == UIFillDirection::Radial180) maxSweep = kPi;
        const f32 sweep = maxSweep * amount;
        const f32 start = kPi * 0.5f; // top, clockwise
        const Vec2 center = rect.center();
        const f32 radius = glm::length(rect.size()) * 0.5f;
        const int segments =
            std::max((int)std::ceil(sweep / (kPi * 2.0f) * 48.0f), 1);
        for (int i = 0; i < segments; ++i) {
            const f32 a0 = start - sweep * (f32)i / (f32)segments;
            const f32 a1 = start - sweep * (f32)(i + 1) / (f32)segments;
            Vec2 p0 = center + Vec2(std::cos(a0), std::sin(a0)) * radius;
            Vec2 p1 = center + Vec2(std::cos(a1), std::sin(a1)) * radius;
            if (angle != 0.0f) {
                p0 = rotate_around(p0, pivot, angle);
                p1 = rotate_around(p1, pivot, angle);
            }
            Vec2 c = center;
            if (angle != 0.0f) c = rotate_around(c, pivot, angle);
            // UVs use the unrotated positions relative to the rect.
            const Vec2 cUV = fill_uv(rect, center, sprite);
            const Vec2 p0UV = fill_uv(
                rect, center + Vec2(std::cos(a0), std::sin(a0)) * radius, sprite);
            const Vec2 p1UV = fill_uv(
                rect, center + Vec2(std::cos(a1), std::sin(a1)) * radius, sprite);
            push_vertex(c, cUV, sprite.tint,
                        Vec4((f32)kModeTexture, 0.0f, 0.0f, 0.0f), Vec4(0.0f));
            push_vertex(p0, p0UV, sprite.tint,
                        Vec4((f32)kModeTexture, 0.0f, 0.0f, 0.0f), Vec4(0.0f));
            push_vertex(p1, p1UV, sprite.tint,
                        Vec4((f32)kModeTexture, 0.0f, 0.0f, 0.0f), Vec4(0.0f));
        }
    }

    // ---- Widgets --------------------------------------------------------
    void draw_panel(const UIRect& rect, const UIPanel& panel, f32 angle,
                    const Vec2& center) {
        if (panel.shadowColor.a > 0.001f) {
            UIRect shadow = rect;
            shadow.min += panel.shadowOffset;
            shadow.max += panel.shadowOffset;
            const int layers = panel.shadowBlur > 0.5f ? 3 : 1;
            for (int i = 0; i < layers; ++i) {
                const f32 grow =
                    panel.shadowBlur * (f32)(i + 1) / (f32)layers;
                Vec4 color = panel.shadowColor;
                if (layers > 1) color.a /= (f32)layers;
                emit_shape(expand_rect(shadow, grow), color,
                           panel.cornerRadius + grow, Vec4(0.0f), 0.0f,
                           angle, center);
            }
        }
        draw_sprite(rect, panel.background, angle, center);
        if (panel.borderWidth > 0.001f) {
            emit_shape(rect, Vec4(panel.borderColor.x, panel.borderColor.y,
                                  panel.borderColor.z, 0.0f),
                       panel.cornerRadius, panel.borderColor,
                       panel.borderWidth, angle, center);
        }
    }

    void draw_text_style(const UIRect& rect, const UITextStyle& style,
                         f32 angle, const Vec2& center) {
        std::string fontPath = style.fontPath;
        if (fontPath.empty() && theme != nullptr) fontPath = theme->fontPath;
        f32 fontSize = style.fontSize;
        if (style.bestFit) {
            // One cheap refinement pass: scale to the box, clamped.
            const UIFontAtlas* probe =
                renderer.fonts.get(fontPath, std::max(fontSize, 1.0f));
            if (probe != nullptr && rect.size().x > 1.0f) {
                const f32 width = ui_text_width(*probe, style.text);
                if (width > rect.size().x) {
                    fontSize = std::max(style.minFontSize,
                                        fontSize * rect.size().x / width);
                }
            }
            fontSize = std::clamp(fontSize, style.minFontSize,
                                  style.maxFontSize);
        }
        const UIFontAtlas* atlas = renderer.fonts.get(fontPath, fontSize);
        if (atlas == nullptr) return;
        set_texture(atlas->texture);
        std::vector<UITextQuad> quads;
        ui_text_layout(*atlas, style.text, rect, style.align,
                       style.verticalAlign, style.wordWrap, style.lineSpacing,
                       quads);
        for (const UITextQuad& quad : quads) {
            emit_quad(quad.min, quad.max, quad.uvMin, quad.uvMax, style.color,
                      kModeText, 0.0f, Vec4(0.0f), 0.0f, angle, center);
        }
    }

    void draw_label(const UIRect& rect, const UILabel& widget, f32 angle,
                    const Vec2& center) {
        draw_text_style(rect, widget.text, angle, center);
    }

    // Thin rotated line used for check marks and simple icons.
    void draw_stroke(Vec2 a, Vec2 b, f32 thickness, const Vec4& color,
                     const Vec2& widgetCenter, f32 widgetAngle) {
        a = rotate_around(a, widgetCenter, widgetAngle);
        b = rotate_around(b, widgetCenter, widgetAngle);
        const Vec2 delta = b - a;
        const f32 length = glm::length(delta);
        if (length < 0.0001f) return;
        const Vec2 mid = (a + b) * 0.5f;
        UIRect rect;
        rect.min = mid - Vec2(length * 0.5f, thickness * 0.5f);
        rect.max = mid + Vec2(length * 0.5f, thickness * 0.5f);
        emit_shape(rect, color, thickness * 0.5f, Vec4(0.0f), 0.0f,
                   std::atan2(delta.y, delta.x), mid);
    }

    void draw_button(const UIRect& rect, const UIButton& button, f32 angle,
                     const Vec2& center) {
        const UISprite* sprite = &button.normal;
        if (!button.interactable) sprite = &button.disabled;
        else if (button.state.pressed) sprite = &button.pressed;
        else if (button.state.hovered) sprite = &button.hovered;
        if (!sprite->has_texture()) {
            emit_shape(rect, sprite->tint,
                       theme != nullptr ? theme->buttonRadius : 6.0f,
                       Vec4(0.0f), 0.0f, angle, center);
        } else {
            draw_sprite(rect, *sprite, angle, center);
        }
        if (button.state.focused && theme != nullptr) {
            emit_shape(rect, Vec4(0.0f), button.normal.borderLeft > 0.0f
                                            ? button.normal.borderLeft
                                            : 6.0f,
                       theme->accent, 1.5f, angle, center);
        }
        if (!button.text.empty()) {
            UITextStyle style;
            style.text = button.text;
            style.fontPath = button.fontPath;
            style.fontSize = button.fontSize;
            style.color = button.textColor;
            style.align = UITextAlign::Center;
            style.verticalAlign = UIVerticalAlign::Middle;
            draw_text_style(rect, style, angle, center);
        }
    }

    void draw_checkbox(const UIRect& rect, const UICheckbox& checkbox,
                       f32 angle, const Vec2& center) {
        const f32 box = std::min(checkbox.boxSize, rect.size().y);
        UIRect boxRect;
        boxRect.min = Vec2(rect.min.x, center.y - box * 0.5f);
        boxRect.max = Vec2(rect.min.x + box, center.y + box * 0.5f);
        emit_shape(boxRect, checkbox.boxColor, 4.0f, checkbox.borderColor,
                   1.2f, angle, center);
        if (checkbox.checked) {
            const Vec2 c = boxRect.center();
            draw_stroke(c + Vec2(-box * 0.22f, 0.0f),
                        c + Vec2(-box * 0.03f, -box * 0.2f), 2.2f,
                        checkbox.checkColor, center, angle);
            draw_stroke(c + Vec2(-box * 0.03f, -box * 0.2f),
                        c + Vec2(box * 0.26f, box * 0.22f), 2.2f,
                        checkbox.checkColor, center, angle);
        }
        if (!checkbox.label.empty()) {
            UIRect textRect = rect;
            textRect.min.x = boxRect.max.x + 6.0f;
            UITextStyle style;
            style.text = checkbox.label;
            style.fontSize = checkbox.fontSize;
            style.color = checkbox.textColor;
            style.verticalAlign = UIVerticalAlign::Middle;
            draw_text_style(textRect, style, angle, center);
        }
    }

    void draw_toggle(const UIRect& rect, const UIToggle& toggle, f32 angle,
                     const Vec2& center) {
        const f32 height = std::max(rect.size().y, 1.0f);
        const f32 radius = height * 0.5f;
        emit_shape(rect, toggle.on ? toggle.trackOn : toggle.trackOff, radius,
                   Vec4(0.0f), 0.0f, angle, center);
        const f32 knobRadius = std::max(radius - 3.0f, 1.0f);
        const f32 knobX = toggle.on ? rect.max.x - radius : rect.min.x + radius;
        UIRect knob;
        knob.min = Vec2(knobX - knobRadius, center.y - knobRadius);
        knob.max = Vec2(knobX + knobRadius, center.y + knobRadius);
        emit_shape(knob, toggle.knobColor, knobRadius, Vec4(0.0f), 0.0f,
                   angle, center);
    }

    void draw_slider(const UIRect& rect, const UISlider& slider, f32 angle,
                     const Vec2& center) {
        const f32 span = slider.maxValue - slider.minValue;
        const f32 normalized =
            span > 0.0001f
                ? std::clamp((slider.value - slider.minValue) / span, 0.0f, 1.0f)
                : 0.0f;
        const f32 thickness = std::min(
            slider.vertical ? rect.size().x : rect.size().y, 8.0f);
        const f32 handleSize =
            std::min(slider.vertical ? rect.size().x : rect.size().y, 18.0f);

        UIRect track = rect;
        if (slider.vertical) {
            const f32 cx = rect.center().x;
            track.min.x = cx - thickness * 0.5f;
            track.max.x = cx + thickness * 0.5f;
        } else {
            const f32 cy = rect.center().y;
            track.min.y = cy - thickness * 0.5f;
            track.max.y = cy + thickness * 0.5f;
        }
        emit_shape(track, slider.trackColor, thickness * 0.5f, Vec4(0.0f),
                   0.0f, angle, center);

        UIRect fill = track;
        if (slider.vertical) {
            fill.min.y = track.min.y + track.size().y * normalized;
        } else {
            fill.max.x = track.min.x + track.size().x * normalized;
        }
        if (fill.size().x > 0.0f && fill.size().y > 0.0f) {
            emit_shape(fill, slider.fillColor, thickness * 0.5f, Vec4(0.0f),
                       0.0f, angle, center);
        }

        const Vec2 handleCenter =
            slider.vertical
                ? Vec2(rect.center().x,
                       rect.min.y + rect.size().y * normalized)
                : Vec2(rect.min.x + rect.size().x * normalized,
                       rect.center().y);
        UIRect handle;
        handle.min = handleCenter - Vec2(handleSize * 0.5f);
        handle.max = handleCenter + Vec2(handleSize * 0.5f);
        emit_shape(handle, slider.handleColor, handleSize * 0.5f,
                   Vec4(0.0f), 0.0f, angle, center);
    }

    void draw_progress_bar(const UIRect& rect, const UIProgressBar& bar,
                           f32 angle, const Vec2& center) {
        if (bar.background.has_texture()) {
            draw_sprite(rect, bar.background, angle, center);
        } else {
            emit_shape(rect, bar.backgroundColor, 4.0f, Vec4(0.0f), 0.0f,
                       angle, center);
        }
        const f32 span = bar.maxValue - bar.minValue;
        const f32 normalized =
            span > 0.0001f
                ? std::clamp((bar.value - bar.minValue) / span, 0.0f, 1.0f)
                : 0.0f;
        UIRect fill = rect;
        if (bar.vertical) {
            fill.min.y = rect.min.y + rect.size().y * (1.0f - normalized);
        } else {
            fill.max.x = rect.min.x + rect.size().x * normalized;
        }
        if (fill.size().x <= 0.0f || fill.size().y <= 0.0f) return;
        if (bar.fill.has_texture()) {
            UISprite sprite = bar.fill;
            sprite.fillAmount = normalized;
            draw_sprite(fill, sprite, angle, center);
        } else {
            emit_shape(fill, bar.fillColor, 4.0f, Vec4(0.0f), 0.0f, angle,
                       center);
        }
    }

    void draw_scrollbar(const UIRect& rect, const UIScrollbar& bar, f32 angle,
                        const Vec2& center) {
        emit_shape(rect, bar.trackColor, 4.0f, Vec4(0.0f), 0.0f, angle, center);
        const f32 size = std::clamp(bar.size, 0.05f, 1.0f);
        const f32 value = std::clamp(bar.value, 0.0f, 1.0f);
        UIRect handle = rect;
        if (bar.horizontal) {
            const f32 w = rect.size().x * size;
            const f32 x = rect.min.x + (rect.size().x - w) * value;
            handle.min.x = x;
            handle.max.x = x + w;
        } else {
            const f32 h = rect.size().y * size;
            const f32 y = rect.max.y - h - (rect.size().y - h) * value;
            handle.min.y = y;
            handle.max.y = y + h;
        }
        emit_shape(handle,
                   bar.state.hovered || bar.state.pressed ? bar.handleHoverColor
                                                          : bar.handleColor,
                   4.0f, Vec4(0.0f), 0.0f, angle, center);
    }

    void draw_input_field(const UIRect& rect, const UIInputField& field,
                          f32 angle, const Vec2& center) {
        emit_shape(rect, field.backgroundColor, 6.0f, field.borderColor,
                   field.state.focused ? 1.6f : 1.0f, angle, center);
        const f32 padding = 8.0f;
        UIRect textRect = rect;
        textRect.min.x += padding;
        textRect.max.x -= padding;
        textRect.min.y += 4.0f;
        textRect.max.y -= 4.0f;

        const std::string shown =
            field.password ? std::string(field.text.size(), '*') : field.text;
        std::string fontPath = field.fontPath;
        if (fontPath.empty() && theme != nullptr) fontPath = theme->fontPath;
        const UIFontAtlas* atlas =
            renderer.fonts.get(fontPath, field.fontSize);

        // Selection highlight (single-line only: multiline offsets need the
        // full text layout, so the caret alone is drawn there).
        if (atlas != nullptr && field.state.focused && !field.multiline) {
            const int caret = std::clamp(field.caret, 0,
                                         (int)field.text.size());
            const int anchor = std::clamp(field.selectionAnchor, 0,
                                          (int)field.text.size());
            const int begin = std::min(caret, anchor);
            const int end = std::max(caret, anchor);
            if (begin != end) {
                const f32 x0 = textRect.min.x +
                               ui_text_width(*atlas, shown.substr(0, (size_t)begin));
                const f32 x1 = x0 + ui_text_width(
                    *atlas, shown.substr((size_t)begin,
                                         (size_t)(end - begin)));
                UIRect selection;
                selection.min = Vec2(std::max(x0, textRect.min.x),
                                     textRect.min.y + 1.0f);
                selection.max = Vec2(std::min(x1, textRect.max.x),
                                     textRect.max.y - 1.0f);
                if (selection.size().x > 0.0f) {
                    emit_shape(selection,
                               Vec4(field.caretColor.x, field.caretColor.y,
                                    field.caretColor.z, 0.28f),
                               2.0f, Vec4(0.0f), 0.0f, angle, center);
                }
            }
        }

        UITextStyle style;
        style.text = shown.empty() ? field.placeholder : shown;
        style.fontPath = field.fontPath;
        style.fontSize = field.fontSize;
        style.color = shown.empty() ? field.placeholderColor : field.textColor;
        style.align = UITextAlign::Left;
        style.verticalAlign = UIVerticalAlign::Middle;
        style.wordWrap = field.multiline;
        draw_text_style(textRect, style, angle, center);

        if (!field.state.focused || atlas == nullptr) return;
        // Blink: visible for the first half of each second after an edit.
        if (field.caretBlink > 0.0f &&
            std::fmod(field.caretBlink, 1.0f) >= 0.5f) {
            return;
        }
        const size_t caret = (size_t)std::clamp(
            field.caret, 0, (int)field.text.size());
        const std::string prefix =
            field.password
                ? std::string(std::min(caret, shown.size()), '*')
                : shown.substr(0, caret);
        const f32 x = textRect.min.x + ui_text_width(*atlas, prefix);
        UIRect caretRect;
        caretRect.min = Vec2(x, textRect.min.y + 2.0f);
        caretRect.max = Vec2(x + 1.5f, textRect.max.y - 2.0f);
        emit_shape(caretRect, field.caretColor, 0.5f, Vec4(0.0f), 0.0f,
                   angle, center);
    }

    void draw_dropdown(const UIRect& rect, const UIDropdown& dropdown,
                       f32 angle, const Vec2& center) {
        emit_shape(rect, dropdown.backgroundColor, 6.0f,
                   Vec4(0.2f, 0.22f, 0.27f, 1.0f), 1.0f, angle, center);
        UITextStyle style;
        if (!dropdown.options.empty()) {
            const int index = std::clamp(dropdown.selected, 0,
                                         (int)dropdown.options.size() - 1);
            style.text = dropdown.options[(size_t)index];
        }
        style.fontSize = dropdown.fontSize;
        style.color = dropdown.textColor;
        style.align = UITextAlign::Left;
        style.verticalAlign = UIVerticalAlign::Middle;
        UIRect textRect = rect;
        textRect.min.x += 10.0f;
        textRect.max.x -= 26.0f;
        draw_text_style(textRect, style, angle, center);

        // Arrow (two strokes forming a chevron).
        const Vec2 tip(rect.max.x - 14.0f, center.y - 2.0f);
        draw_stroke(Vec2(tip.x - 5.0f, tip.y + 3.0f), tip, 1.8f,
                    dropdown.textColor, center, angle);
        draw_stroke(tip, Vec2(tip.x + 5.0f, tip.y + 3.0f), 1.8f,
                    dropdown.textColor, center, angle);
    }

    // Popup list, drawn after the whole canvas so it is never covered by
    // later siblings and escapes scroll masks.
    void draw_dropdown_popup(const UIRect& rect, const UIDropdown& dropdown,
                             f32 angle, const Vec2& center) {
        if (dropdown.options.empty()) return;
        const f32 height = dropdown.itemHeight * (f32)dropdown.options.size();
        UIRect list;
        list.min = Vec2(rect.min.x, rect.min.y - height);
        list.max = Vec2(rect.max.x, rect.min.y);
        emit_shape(expand_rect(list, 1.0f), dropdown.backgroundColor, 6.0f,
                   Vec4(0.2f, 0.22f, 0.27f, 1.0f), 1.0f, angle, center);
        UITextStyle style;
        style.fontSize = dropdown.fontSize;
        style.color = dropdown.textColor;
        style.align = UITextAlign::Left;
        style.verticalAlign = UIVerticalAlign::Middle;
        for (size_t i = 0; i < dropdown.options.size(); ++i) {
            UIRect item;
            item.min = Vec2(list.min.x,
                            list.max.y - dropdown.itemHeight * (f32)(i + 1));
            item.max = Vec2(list.max.x,
                            list.max.y - dropdown.itemHeight * (f32)i);
            if ((int)i == dropdown.hoveredItem ||
                (int)i == dropdown.selected) {
                const Vec4 color =
                    (int)i == dropdown.hoveredItem
                        ? dropdown.highlightColor
                        : Vec4(dropdown.highlightColor.x,
                               dropdown.highlightColor.y,
                               dropdown.highlightColor.z, 0.35f);
                emit_shape(expand_rect(item, -1.0f), color, 4.0f, Vec4(0.0f),
                           0.0f, angle, center);
            }
            UITextStyle itemStyle = style;
            itemStyle.text = dropdown.options[i];
            UIRect itemText = item;
            itemText.min.x += 10.0f;
            draw_text_style(itemText, itemStyle, angle, center);
        }
    }

    void draw_pending_dropdowns() {
        if (dropdownPopups.empty()) return;
        const f32 savedAlpha = alpha;
        for (const PendingDropdown& pending : dropdownPopups) {
            if (pending.dropdown == nullptr) continue;
            alpha = pending.alpha;
            draw_dropdown_popup(pending.rect, *pending.dropdown, pending.angle,
                                pending.center);
        }
        alpha = savedAlpha;
        dropdownPopups.clear();
    }

    void draw_tab_bar(const UIRect& rect, const UITabBar& bar, f32 angle,
                      const Vec2& center) {
        emit_shape(rect, bar.backgroundColor, 6.0f,
                   Vec4(0.2f, 0.22f, 0.27f, 1.0f), 1.0f, angle, center);
        if (bar.tabs.empty()) return;
        const f32 width = rect.size().x / (f32)bar.tabs.size();
        for (size_t i = 0; i < bar.tabs.size(); ++i) {
            UIRect tab;
            tab.min = Vec2(rect.min.x + width * (f32)i, rect.min.y);
            tab.max = Vec2(tab.min.x + width, rect.max.y);
            const bool selected = (int)i == bar.selected;
            if (selected) {
                emit_shape(expand_rect(tab, -2.0f),
                           Vec4(bar.selectedColor.x, bar.selectedColor.y,
                                bar.selectedColor.z, 0.16f),
                           5.0f, Vec4(0.0f), 0.0f, angle, center);
                UIRect underline;
                underline.min = Vec2(tab.min.x + 6.0f, tab.min.y + 1.0f);
                underline.max = Vec2(tab.max.x - 6.0f, tab.min.y + 3.0f);
                emit_shape(underline, bar.selectedColor, 1.0f, Vec4(0.0f),
                           0.0f, angle, center);
            }
            UITextStyle style;
            style.text = bar.tabs[i];
            style.fontSize = bar.fontSize;
            style.color = selected ? bar.selectedColor : bar.textColor;
            style.align = UITextAlign::Center;
            style.verticalAlign = UIVerticalAlign::Middle;
            draw_text_style(tab, style, angle, center);
        }
    }

    void draw_radio_group(const UIRect& rect, const UIRadioGroup& group,
                          f32 angle, const Vec2& center) {
        if (group.options.empty()) return;
        const f32 lineHeight = std::max(group.fontSize + 6.0f, 18.0f);
        f32 cursorX = rect.min.x;
        f32 cursorY = rect.max.y - lineHeight * 0.5f;
        for (size_t i = 0; i < group.options.size(); ++i) {
            const Vec2 position =
                group.horizontal ? Vec2(cursorX, center.y) : Vec2(rect.min.x, cursorY);
            UIRect circle;
            circle.min = position - Vec2(7.0f, 7.0f);
            circle.max = position + Vec2(7.0f, 7.0f);
            const bool selected = (int)i == group.selected;
            emit_shape(circle, Vec4(0.137f, 0.153f, 0.184f, 1.0f), 7.0f,
                       selected ? group.markColor
                                : Vec4(0.2f, 0.22f, 0.27f, 1.0f),
                       1.2f, angle, center);
            if (selected) {
                UIRect dot = circle;
                dot.min += Vec2(3.5f);
                dot.max -= Vec2(3.5f);
                emit_shape(dot, group.markColor, 3.5f, Vec4(0.0f), 0.0f,
                           angle, center);
            }
            UITextStyle style;
            style.text = group.options[i];
            style.fontSize = group.fontSize;
            style.color = group.textColor;
            style.verticalAlign = UIVerticalAlign::Middle;
            UIRect textRect;
            textRect.min = Vec2(position.x + 12.0f, position.y - lineHeight * 0.5f);
            textRect.max = Vec2(rect.max.x, position.y + lineHeight * 0.5f);
            draw_text_style(textRect, style, angle, center);
            const f32 optionWidth = 28.0f +
                ui_option_text_width(group, group.options[i]);
            if (group.horizontal) cursorX += optionWidth + group.optionSpacing;
            else cursorY -= lineHeight;
        }
    }

    f32 ui_option_text_width(const UIRadioGroup& group,
                             const std::string& text) const {
        std::string fontPath;
        if (theme != nullptr) fontPath = theme->fontPath;
        const UIFontAtlas* atlas = renderer.fonts.get(fontPath, group.fontSize);
        return atlas != nullptr ? ui_text_width(*atlas, text) : 0.0f;
    }

    void draw_tooltip(const UIRect& rect, const UITooltip& tooltip, f32 angle,
                      const Vec2& center) {
        std::string fontPath;
        if (theme != nullptr) fontPath = theme->fontPath;
        const UIFontAtlas* atlas = renderer.fonts.get(fontPath, tooltip.fontSize);
        if (atlas == nullptr) return;
        const f32 width =
            ui_text_width(*atlas, tooltip.text) + tooltip.padding.x * 2.0f;
        const f32 height = tooltip.fontSize + tooltip.padding.y * 2.0f;
        UIRect box;
        box.min = Vec2(rect.min.x, rect.max.y + 4.0f);
        box.max = box.min + Vec2(width, height);
        emit_shape(box, tooltip.backgroundColor, 4.0f,
                   Vec4(0.2f, 0.22f, 0.27f, 1.0f), 1.0f, angle, center);
        UITextStyle style;
        style.text = tooltip.text;
        style.fontSize = tooltip.fontSize;
        style.color = tooltip.textColor;
        style.align = UITextAlign::Center;
        style.verticalAlign = UIVerticalAlign::Middle;
        draw_text_style(box, style, angle, center);
    }

    // True when any interactive control on this entity is hovered.
    bool entity_hovered(entt::entity entity) const {
        if (const UIButton* c = registry.try_get<UIButton>(entity))
            if (c->state.hovered) return true;
        if (const UICheckbox* c = registry.try_get<UICheckbox>(entity))
            if (c->state.hovered) return true;
        if (const UIToggle* c = registry.try_get<UIToggle>(entity))
            if (c->state.hovered) return true;
        if (const UISlider* c = registry.try_get<UISlider>(entity))
            if (c->state.hovered) return true;
        if (const UIScrollbar* c = registry.try_get<UIScrollbar>(entity))
            if (c->state.hovered) return true;
        if (const UIInputField* c = registry.try_get<UIInputField>(entity))
            if (c->state.hovered) return true;
        if (const UIDropdown* c = registry.try_get<UIDropdown>(entity))
            if (c->state.hovered) return true;
        if (const UIRadioGroup* c = registry.try_get<UIRadioGroup>(entity))
            if (c->state.hovered) return true;
        return false;
    }

    // ---- Hierarchy ------------------------------------------------------
    std::vector<entt::entity> sorted_children(entt::entity entity) const {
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

    void draw_entity(entt::entity entity) {
        if (!registry.valid(entity)) return;
        if (const Visibility* visibility = registry.try_get<Visibility>(entity)) {
            if (!visibility->visible) return;
        }
        const f32 savedAlpha = alpha;
        if (const UICanvasGroup* group =
                registry.try_get<UICanvasGroup>(entity)) {
            alpha *= std::clamp(group->alpha, 0.0f, 1.0f);
        }

        const RectTransform* rectTransform =
            registry.try_get<RectTransform>(entity);
        const bool isMask = registry.any_of<UIMask>(entity);
        UIRect rect;
        f32 angle = 0.0f;
        Vec2 center(0.0f);
        if (rectTransform != nullptr) {
            rect = ui_resolve_rect(registry, entity, canvasSize);
            angle = entity_angle(registry, entity);
            center = rect.center();
            if (isMask) push_mask(rect);
        }
        bool showGraphic = true;
        if (isMask) {
            showGraphic = registry.get<UIMask>(entity).showMaskGraphic;
        }
        if (rectTransform != nullptr && showGraphic && alpha > 0.001f) {
            if (const UIPanel* panel = registry.try_get<UIPanel>(entity)) {
                draw_panel(rect, *panel, angle, center);
            }
            if (const UIImage* image = registry.try_get<UIImage>(entity)) {
                draw_sprite(rect, image->sprite, angle, center);
            }
            if (const UILabel* label = registry.try_get<UILabel>(entity)) {
                draw_label(rect, *label, angle, center);
            }
            if (const UIButton* button = registry.try_get<UIButton>(entity)) {
                draw_button(rect, *button, angle, center);
            }
            if (const UICheckbox* checkbox =
                    registry.try_get<UICheckbox>(entity)) {
                draw_checkbox(rect, *checkbox, angle, center);
            }
            if (const UIToggle* toggle = registry.try_get<UIToggle>(entity)) {
                draw_toggle(rect, *toggle, angle, center);
            }
            if (const UISlider* slider = registry.try_get<UISlider>(entity)) {
                draw_slider(rect, *slider, angle, center);
            }
            if (const UIProgressBar* bar =
                    registry.try_get<UIProgressBar>(entity)) {
                draw_progress_bar(rect, *bar, angle, center);
            }
            if (const UIScrollbar* scrollbar =
                    registry.try_get<UIScrollbar>(entity)) {
                draw_scrollbar(rect, *scrollbar, angle, center);
            }
            if (const UIInputField* field =
                    registry.try_get<UIInputField>(entity)) {
                draw_input_field(rect, *field, angle, center);
            }
            if (const UIDropdown* dropdown =
                    registry.try_get<UIDropdown>(entity)) {
                draw_dropdown(rect, *dropdown, angle, center);
                if (dropdown->open && !dropdown->options.empty()) {
                    dropdownPopups.push_back(
                        PendingDropdown{rect, dropdown, angle, center, alpha});
                }
            }
            if (const UITabBar* tabBar = registry.try_get<UITabBar>(entity)) {
                draw_tab_bar(rect, *tabBar, angle, center);
            }
            if (const UIRadioGroup* radio =
                    registry.try_get<UIRadioGroup>(entity)) {
                draw_radio_group(rect, *radio, angle, center);
            }
            if (const UITooltip* tooltip = registry.try_get<UITooltip>(entity)) {
                if (entity_hovered(entity)) {
                    draw_tooltip(rect, *tooltip, angle, center);
                }
            }
        }
        for (entt::entity child : sorted_children(entity)) draw_entity(child);
        if (isMask && rectTransform != nullptr) pop_mask();
        alpha = savedAlpha;
    }
};

struct CanvasItem {
    entt::entity entity = entt::null;
    const CanvasComponent* canvas = nullptr;
    int sortOrder = 0;
    u32 tie = 0;
};

bool canvas_visible(const entt::registry& registry, entt::entity entity) {
    const Visibility* visibility = registry.try_get<Visibility>(entity);
    return visibility == nullptr || visibility->visible;
}

} // namespace

bool ui_renderer_init(UIRenderer& renderer) {
    const std::string dir = assets_dir() + "shaders/";
    if (!shader_load(renderer.shader, dir + "ui.vert", dir + "ui.frag")) {
        log::error("No se pudo cargar el shader de UI");
        return false;
    }
    renderer.uViewProj = shader_uniform(renderer.shader, "u_viewProj");
    renderer.uModel = shader_uniform(renderer.shader, "u_model");
    renderer.uTexture = shader_uniform(renderer.shader, "u_texture");
    if (renderer.uViewProj < 0 || renderer.uModel < 0 ||
        renderer.uTexture < 0) {
        log::error("Faltan uniforms en el shader de UI");
        shader_destroy(renderer.shader);
        return false;
    }

    glGenVertexArrays(1, &renderer.vao);
    glGenBuffers(1, &renderer.vbo);
    glBindVertexArray(renderer.vao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer.vbo);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)offsetof(UIVertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)offsetof(UIVertex, uv));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)offsetof(UIVertex, color));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)offsetof(UIVertex, params));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)offsetof(UIVertex, border));
    glBindVertexArray(0);

    renderer.fonts.init();
    renderer.ready = true;
    return true;
}

void ui_renderer_destroy(UIRenderer& renderer) {
    renderer.fonts.shutdown();
    if (renderer.vbo != 0) {
        glDeleteBuffers(1, &renderer.vbo);
        renderer.vbo = 0;
    }
    if (renderer.vao != 0) {
        glDeleteVertexArrays(1, &renderer.vao);
        renderer.vao = 0;
    }
    shader_destroy(renderer.shader);
    renderer.ready = false;
}

void ui_renderer_reload(UIRenderer& renderer) {
    if (!renderer.ready) return;
    shader_reload(renderer.shader);
    renderer.uViewProj = shader_uniform(renderer.shader, "u_viewProj");
    renderer.uModel = shader_uniform(renderer.shader, "u_model");
    renderer.uTexture = shader_uniform(renderer.shader, "u_texture");
}

void ui_renderer_draw(UIRenderer& renderer,
                      const Scene& scene,
                      const Mat4& sceneViewProj,
                      int surfaceWidth,
                      int surfaceHeight,
                      bool includeScreenSpace,
                      bool editorCanvasSpace,
                      TextureCache* textures) {
    if (!renderer.ready) return;
    const entt::registry& registry = scene.registry();

    std::vector<CanvasItem> worldCanvases;
    std::vector<CanvasItem> screenCanvases;
    auto canvasView = registry.view<CanvasComponent>();
    canvasView.each([&](entt::entity entity, const CanvasComponent& canvas) {
        if (!canvas_visible(registry, entity)) return;
        if (canvas.renderMode != CanvasRenderMode::WorldSpace &&
            !includeScreenSpace) {
            return;
        }
        CanvasItem item;
        item.entity = entity;
        item.canvas = &canvas;
        item.sortOrder = canvas.sortOrder;
        item.tie = (u32)entt::to_integral(entity);
        if (canvas.renderMode == CanvasRenderMode::WorldSpace) {
            worldCanvases.push_back(item);
        } else {
            screenCanvases.push_back(item);
        }
    });
    if (worldCanvases.empty() && screenCanvases.empty()) return;

    const auto sort_canvases = [](std::vector<CanvasItem>& items) {
        std::stable_sort(items.begin(), items.end(),
                         [](const CanvasItem& a, const CanvasItem& b) {
                             if (a.sortOrder != b.sortOrder)
                                 return a.sortOrder < b.sortOrder;
                             return a.tie < b.tie;
                         });
    };
    sort_canvases(worldCanvases);
    sort_canvases(screenCanvases);

    glBindVertexArray(renderer.vao);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const auto draw_canvas = [&](const CanvasItem& item, const Mat4& viewProj,
                                 const Mat4& model, const Vec2& canvasSize) {
        DrawState state{renderer, registry, textures,
                        &theme_for_canvas(*item.canvas)};
        state.viewProj = viewProj;
        state.model = model;
        state.canvasSize = canvasSize;
        state.surfaceWidth = std::max(surfaceWidth, 1);
        state.surfaceHeight = std::max(surfaceHeight, 1);

        // Canvas background.
        if (item.canvas->backgroundColor.w > 0.001f) {
            const UIRect full{Vec2(0.0f), canvasSize};
            state.emit_shape(full, item.canvas->backgroundColor, 0.0f,
                             Vec4(0.0f), 0.0f, 0.0f, full.center());
        }
        // Children of the canvas, in hierarchy draw order.
        for (entt::entity child : state.sorted_children(item.entity)) {
            state.draw_entity(child);
        }
        state.apply_scissor(false, 0, 0, 0, 0);
        state.draw_pending_dropdowns();
        state.flush();
    };

    // --- World-space canvases: depth tested against the scene.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    for (const CanvasItem& item : worldCanvases) {
        const UICanvasSpace space = ui_canvas_space(
            registry, item.entity, sceneViewProj, surfaceWidth, surfaceHeight,
            false);
        draw_canvas(item, space.viewProj, space.model, space.size);
    }

    // --- Screen-space canvases (and the editor 2D canvas space).
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    for (const CanvasItem& item : screenCanvases) {
        const UICanvasSpace space = ui_canvas_space(
            registry, item.entity, sceneViewProj, surfaceWidth, surfaceHeight,
            editorCanvasSpace);
        draw_canvas(item, space.viewProj, space.model, space.size);
    }

    // Restore the state the rest of the frame expects.
    glBindVertexArray(0);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glUseProgram(0);
}

} // namespace kitsu
