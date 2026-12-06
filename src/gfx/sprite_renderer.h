#pragma once

#include "core/math.h"
#include "gfx/gl.h"
#include "gfx/shader.h"

namespace kitsu {

class Scene;
class TextureCache;

// GPU state for the transparent sprite pass. Owned by SceneRenderer so the
// editor, Game view and exported runtime share the same implementation.
struct SpritePass {
    Shader shader;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLint uViewProj = -1;
    GLint uModel = -1;
    GLint uColor = -1;
    GLint uTexture = -1;
    bool ready = false;
};

bool sprite_pass_init(SpritePass& pass);
void sprite_pass_destroy(SpritePass& pass);
void sprite_pass_reload(SpritePass& pass);

// Draws every visible SpriteRenderer sorted by sortingLayer/orderInLayer.
// Assumes the scene's WorldTransform matrices are up to date.
void sprite_pass_draw(SpritePass& pass,
                      const Scene& scene,
                      const Mat4& viewProj,
                      TextureCache& textures);

} // namespace kitsu
