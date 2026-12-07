#include "gfx/ui_renderer.h"

#include "core/log.h"
#include "platform/paths.h"
#include "scene/scene.h"
#include "scene/ui_layout.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace kitsu {
namespace {

struct UIVertex {
    Vec2 position;
};

const UIVertex kQuadVertices[] = {
    {{-0.5f, -0.5f}},
    {{ 0.5f, -0.5f}},
    {{ 0.5f,  0.5f}},
    {{-0.5f,  0.5f}},
};

const u32 kQuadIndices[] = {0, 1, 2, 0, 2, 3};

// World-space canvases use one canvas pixel = 0.01 world units (100 px/unit).
constexpr f32 kWorldUiScale = 0.01f;

Vec2 canvas_logical_size(const CanvasComponent& canvas,
                         int surfaceWidth,
                         int surfaceHeight) {
    const f32 width = (f32)std::max(surfaceWidth, 1);
    const f32 height = (f32)std::max(surfaceHeight, 1);
    if (canvas.scaleMode == CanvasScaleMode::ConstantPixelSize) {
        return Vec2(width, height);
    }
    const f32 refW = std::max(canvas.referenceResolution.x, 1.0f);
    const f32 refH = std::max(canvas.referenceResolution.y, 1.0f);
    const f32 match = std::clamp(canvas.matchWidthOrHeight, 0.0f, 1.0f);
    const f32 scale = std::pow(width / refW, match) *
                      std::pow(height / refH, 1.0f - match);
    const f32 safeScale = std::max(scale, 0.0001f);
    return Vec2(width / safeScale, height / safeScale);
}

Mat4 quad_model(const Vec2& center, const Vec2& size) {
    Mat4 model = glm::translate(Mat4(1.0f), Vec3(center.x, center.y, 0.0f));
    return glm::scale(model, Vec3(std::max(size.x, 0.0001f),
                                  std::max(size.y, 0.0001f), 1.0f));
}

// Walks up the hierarchy to find the CanvasComponent that owns this panel.
entt::entity canvas_for_entity(const Scene& scene, entt::entity entity) {
    const entt::registry& registry = scene.registry();
    entt::entity current = entity;
    u32 guard = 0;
    while (current != entt::null && registry.valid(current) && guard < 512) {
        if (registry.any_of<CanvasComponent>(current)) return current;
        const Hierarchy* hierarchy = registry.try_get<Hierarchy>(current);
        current = hierarchy != nullptr ? hierarchy->parent : entt::null;
        ++guard;
    }
    return entt::null;
}

struct CanvasItem {
    entt::entity entity = entt::null;
    const CanvasComponent* canvas = nullptr;
    int sortOrder = 0;
    u32 tie = 0;
};

struct PanelItem {
    entt::entity entity = entt::null;
    entt::entity canvas = entt::null;
    const RectTransform* rect = nullptr;
    const UIPanel* panel = nullptr;
    int order = 0;
    u32 tie = 0;
};

bool canvas_visible(const Scene& scene, entt::entity entity) {
    const Visibility* visibility = scene.registry().try_get<Visibility>(entity);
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
    renderer.uColor = shader_uniform(renderer.shader, "u_color");
    if (renderer.uViewProj < 0 || renderer.uModel < 0 || renderer.uColor < 0) {
        log::error("Faltan uniforms en el shader de UI");
        shader_destroy(renderer.shader);
        return false;
    }

    glGenVertexArrays(1, &renderer.vao);
    glGenBuffers(1, &renderer.vbo);
    glGenBuffers(1, &renderer.ebo);

    glBindVertexArray(renderer.vao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices,
                 GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, renderer.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kQuadIndices), kQuadIndices,
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex),
                          (void*)0);
    glBindVertexArray(0);

    renderer.ready = true;
    return true;
}

void ui_renderer_destroy(UIRenderer& renderer) {
    if (renderer.ebo != 0) { glDeleteBuffers(1, &renderer.ebo); renderer.ebo = 0; }
    if (renderer.vbo != 0) { glDeleteBuffers(1, &renderer.vbo); renderer.vbo = 0; }
    if (renderer.vao != 0) { glDeleteVertexArrays(1, &renderer.vao); renderer.vao = 0; }
    shader_destroy(renderer.shader);
    renderer.ready = false;
}

void ui_renderer_reload(UIRenderer& renderer) {
    if (!renderer.ready) return;
    shader_reload(renderer.shader);
    renderer.uViewProj = shader_uniform(renderer.shader, "u_viewProj");
    renderer.uModel = shader_uniform(renderer.shader, "u_model");
    renderer.uColor = shader_uniform(renderer.shader, "u_color");
}

void ui_renderer_draw(UIRenderer& renderer,
                      const Scene& scene,
                      const Mat4& sceneViewProj,
                      int surfaceWidth,
                      int surfaceHeight,
                      bool includeScreenSpace,
                      bool editorCanvasSpace) {
    if (!renderer.ready) return;

    const entt::registry& registry = scene.registry();

    std::vector<CanvasItem> worldCanvases;
    std::vector<CanvasItem> cameraCanvases;
    std::vector<CanvasItem> overlayCanvases;

    auto canvasView = registry.view<CanvasComponent>();
    canvasView.each([&](entt::entity entity, const CanvasComponent& canvas) {
        if (!canvas_visible(scene, entity)) return;
        if (canvas.renderMode != CanvasRenderMode::WorldSpace &&
            !includeScreenSpace) {
            return;
        }
        CanvasItem item;
        item.entity = entity;
        item.canvas = &canvas;
        item.sortOrder = canvas.sortOrder;
        item.tie = (u32)entt::to_integral(entity);
        switch (canvas.renderMode) {
            case CanvasRenderMode::WorldSpace:
                worldCanvases.push_back(item);
                break;
            case CanvasRenderMode::ScreenSpaceCamera:
                cameraCanvases.push_back(item);
                break;
            case CanvasRenderMode::ScreenSpaceOverlay:
                overlayCanvases.push_back(item);
                break;
        }
    });

    if (worldCanvases.empty() && cameraCanvases.empty() &&
        overlayCanvases.empty()) {
        return;
    }

    const auto sort_canvases = [](std::vector<CanvasItem>& items) {
        std::stable_sort(items.begin(), items.end(),
                         [](const CanvasItem& a, const CanvasItem& b) {
                             if (a.sortOrder != b.sortOrder)
                                 return a.sortOrder < b.sortOrder;
                             return a.tie < b.tie;
                         });
    };
    sort_canvases(worldCanvases);
    sort_canvases(cameraCanvases);
    sort_canvases(overlayCanvases);

    std::vector<PanelItem> panels;
    auto panelView = registry.view<RectTransform, UIPanel>();
    panelView.each([&](entt::entity entity, const RectTransform& rect,
                       const UIPanel& panel) {
        if (!canvas_visible(scene, entity)) return;
        const entt::entity canvas = canvas_for_entity(scene, entity);
        if (canvas == entt::null) return;
        PanelItem item;
        item.entity = entity;
        item.canvas = canvas;
        item.rect = &rect;
        item.panel = &panel;
        item.tie = (u32)entt::to_integral(entity);
        if (const Hierarchy* hierarchy = registry.try_get<Hierarchy>(entity))
            item.order = hierarchy->order;
        panels.push_back(item);
    });
    std::stable_sort(panels.begin(), panels.end(),
                     [](const PanelItem& a, const PanelItem& b) {
                         if (a.order != b.order) return a.order < b.order;
                         return a.tie < b.tie;
                     });

    shader_bind(renderer.shader);
    glUniform1i(renderer.uColor, 0);
    glBindVertexArray(renderer.vao);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);

    auto draw_quad = [&](const Mat4& viewProj, const Mat4& model,
                         const Vec4& color) {
        glUniformMatrix4fv(renderer.uViewProj, 1, GL_FALSE,
                           glm::value_ptr(viewProj));
        glUniformMatrix4fv(renderer.uModel, 1, GL_FALSE,
                           glm::value_ptr(model));
        glUniform4f(renderer.uColor, color.r, color.g, color.b, color.w);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    };

    // World-space quad for a UI widget: translated to its rect center, rotated
    // around Z by the entity Transform when present, then scaled to its size.
    const auto widget_model = [&](const Mat4& canvasTransform,
                                  entt::entity entity,
                                  const Vec2& center,
                                  const Vec2& size) {
        f32 angle = 0.0f;
        if (const Transform* transform = registry.try_get<Transform>(entity)) {
            const Quat& q = transform->rotation;
            angle = 2.0f * std::atan2(q.z, q.w);
        }
        Mat4 model = canvasTransform *
                     glm::translate(Mat4(1.0f), Vec3(center.x, center.y, 0.0f));
        if (angle != 0.0f) {
            model = glm::rotate(model, angle, Vec3(0.0f, 0.0f, 1.0f));
        }
        return glm::scale(model, Vec3(std::max(size.x, 0.0001f),
                                      std::max(size.y, 0.0001f), 1.0f));
    };

    const auto draw_canvas_contents = [&](const CanvasItem& item,
                                          const Mat4& viewProj,
                                          const Vec2& canvasSize,
                                          const Mat4& canvasTransform,
                                          bool screenSpace) {
        if (item.canvas->backgroundColor.w > 0.001f) {
            const Mat4 model = canvasTransform *
                quad_model(canvasSize * 0.5f, canvasSize);
            draw_quad(viewProj, model, item.canvas->backgroundColor);
        }

        for (const PanelItem& panelItem : panels) {
            if (panelItem.canvas != item.entity) continue;
            if (panelItem.panel->color.w <= 0.001f) continue;
            const UIRect rect =
                ui_resolve_rect(registry, panelItem.entity, canvasSize);
            const Mat4 model = widget_model(canvasTransform, panelItem.entity,
                                            rect.center(), rect.size());
            draw_quad(viewProj, model, panelItem.panel->color);
        }
        (void)screenSpace;
    };

    // --- World-space canvases: depth tested against the scene, no depth write.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const auto canvas_world_transform = [&](entt::entity entity) {
        const WorldTransform* world = registry.try_get<WorldTransform>(entity);
        return world != nullptr ? world->matrix : Mat4(1.0f);
    };

    for (const CanvasItem& item : worldCanvases) {
        const Mat4 base =
            canvas_world_transform(item.entity) *
            glm::scale(Mat4(1.0f), Vec3(kWorldUiScale));
        draw_canvas_contents(item, sceneViewProj,
                             item.canvas->referenceResolution, base, false);
    }

    // --- Screen-space canvases: flat orthographic pass in canvas pixels.
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    const auto draw_screen_canvas = [&](const CanvasItem& item) {
        // Editor 2D viewport: anchor the canvas to its Canvas object transform
        // in the world, so widgets are local to the Canvas and do not follow
        // the viewport camera.
        if (editorCanvasSpace) {
            const Mat4 base =
                canvas_world_transform(item.entity) *
                glm::scale(Mat4(1.0f), Vec3(kWorldUiScale));
            draw_canvas_contents(item, sceneViewProj,
                                 item.canvas->referenceResolution, base,
                                 false);
            return;
        }
        const Vec2 canvasSize = canvas_logical_size(
            *item.canvas, surfaceWidth, surfaceHeight);
        const Mat4 ortho = glm::ortho(0.0f, canvasSize.x, 0.0f, canvasSize.y,
                                      -1.0f, 1.0f);
        draw_canvas_contents(item, ortho, canvasSize, Mat4(1.0f), true);
    };

    for (const CanvasItem& item : cameraCanvases) draw_screen_canvas(item);
    for (const CanvasItem& item : overlayCanvases) draw_screen_canvas(item);

    // Restore the state the rest of the frame expects.
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glUseProgram(0);
}

} // namespace kitsu
