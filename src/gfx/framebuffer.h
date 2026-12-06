#pragma once

#include "gfx/gl.h"

namespace kitsu {

// Offscreen render target for the editor viewport. The resolve target keeps
// the color texture id stable across resizes so ImGui can reference it safely.
struct Framebuffer {
    GLuint resolveFbo = 0;
    GLuint colorTexture = 0;

    GLuint drawFbo = 0;
    GLuint drawColor = 0;
    GLuint drawDepth = 0;

    int width = 0;
    int height = 0;
    int samples = 0;
};

bool framebuffer_create(Framebuffer& framebuffer, int width, int height);
bool framebuffer_resize(Framebuffer& framebuffer, int width, int height);
void framebuffer_destroy(Framebuffer& framebuffer);

// Binds the offscreen target and sets the GL viewport to its size.
void framebuffer_bind(const Framebuffer& framebuffer);

// Resolves MSAA (if enabled) into the color texture, then binds the default
// framebuffer.
void framebuffer_resolve(const Framebuffer& framebuffer);

GLuint framebuffer_texture(const Framebuffer& framebuffer);

} // namespace kitsu
