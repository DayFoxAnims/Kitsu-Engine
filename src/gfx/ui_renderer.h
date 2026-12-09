#pragma once

#include "core/math.h"
#include "gfx/gl.h"
#include "gfx/shader.h"
#include "gfx/ui_font.h"

namespace kitsu {

class Scene;
class TextureCache;

// GPU state for the UI pass. Widgets (panels, images, labels, masks) are
// batched into textured quads grouped by their CanvasComponent.
struct UIRenderer {
    Shader shader;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint uViewProj = -1;
    GLint uModel = -1;
    GLint uTexture = -1;
    UIFontCache fonts;
    bool ready = false;
};

bool ui_renderer_init(UIRenderer& renderer);
void ui_renderer_destroy(UIRenderer& renderer);
void ui_renderer_reload(UIRenderer& renderer);

// Draws UI. `sceneViewProj` is used for World Space canvases and for the
// editor 2D viewport. When `includeScreenSpace` is false only World Space
// canvases are rendered. `surfaceWidth/Height` are the target framebuffer
// dimensions. `editorCanvasSpace` anchors every canvas to its Canvas object
// transform so widgets stay local to the Canvas. `textures` is required for
// textured widgets (owned by SceneRenderer); solid-color widgets work without.
void ui_renderer_draw(UIRenderer& renderer,
                      const Scene& scene,
                      const Mat4& sceneViewProj,
                      int surfaceWidth,
                      int surfaceHeight,
                      bool includeScreenSpace,
                      bool editorCanvasSpace = false,
                      TextureCache* textures = nullptr);

} // namespace kitsu
