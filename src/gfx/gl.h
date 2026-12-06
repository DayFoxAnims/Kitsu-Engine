#pragma once

// GLEW must be included before any OpenGL header.
#include <GL/glew.h>

#include <cstdio>

namespace kitsu {

inline bool gl_has_error(const char* where) {
    bool any = false;
    for (GLenum err = glGetError(); err != GL_NO_ERROR; err = glGetError()) {
        any = true;
        const char* name = "unknown";
        switch (err) {
        case GL_INVALID_ENUM: name = "GL_INVALID_ENUM"; break;
        case GL_INVALID_VALUE: name = "GL_INVALID_VALUE"; break;
        case GL_INVALID_OPERATION: name = "GL_INVALID_OPERATION"; break;
        case GL_INVALID_FRAMEBUFFER_OPERATION: name = "GL_INVALID_FRAMEBUFFER_OPERATION"; break;
        case GL_OUT_OF_MEMORY: name = "GL_OUT_OF_MEMORY"; break;
        default: break;
        }
        std::fprintf(stderr, "[gl    ] %s: %s (0x%04x)\n", where, name, err);
    }
    return any;
}

} // namespace kitsu
