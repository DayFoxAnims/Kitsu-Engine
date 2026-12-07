#pragma once

#include "core/math.h"
#include "gfx/gl.h"
#include "gfx/shader.h"

namespace kitsu {

class Scene;

// GPU state for the UI pass. Panels are solid-colored quads driven by
// RectTransform + UIPanel and grouped by their CanvasComponent.
struct UIRenderer {
    Shader shader;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLint uViewProj = -1;
    GLint uModel = -1;
    GLint uColor = -1;
    bool ready = false;
};

bool ui_renderer_init(UIRenderer& renderer);
void ui_renderer_destroy(UIRenderer& renderer);
void ui_renderer_reload(UIRenderer& renderer);

// Draws UI. `sceneViewProj` is used for World Space canvases. When
// `includeScreenSpace` is false (editor scene viewport) only World Space
// canvases are rendered. `surfaceWidth/Height` are the target framebuffer
// dimensions used to scale screen-space canvases. `canvasPixelLayout` lays
// every canvas out in canvas pixel space (fixed to the canvas) instead of in
// world space, used by the editor 2D viewport.
void ui_renderer_draw(UIRenderer& renderer,
                      const Scene& scene,
                      const Mat4& sceneViewProj,
                      int surfaceWidth,
                      int surfaceHeight,
                      bool includeScreenSpace,
                      bool canvasPixelLayout = false);

} // namespace kitsu
