#include "gfx/framebuffer.h"

#include "core/log.h"

#include <algorithm>

namespace kitsu {
namespace {

bool check_complete(const char* label) {
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status == GL_FRAMEBUFFER_COMPLETE) {
        return true;
    }

    log::error("Framebuffer incompleto (%s): 0x%04X", label, (unsigned)status);
    return false;
}

bool allocate_storage(Framebuffer& framebuffer) {
    glBindTexture(GL_TEXTURE_2D, framebuffer.colorTexture);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 GL_RGBA8,
                 framebuffer.width,
                 framebuffer.height,
                 0,
                 GL_RGBA,
                 GL_UNSIGNED_BYTE,
                 nullptr);

    glBindRenderbuffer(GL_RENDERBUFFER, framebuffer.drawColor);

    if (framebuffer.samples > 1) {
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,
                                         framebuffer.samples,
                                         GL_RGBA8,
                                         framebuffer.width,
                                         framebuffer.height);
        glBindRenderbuffer(GL_RENDERBUFFER, framebuffer.drawDepth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,
                                         framebuffer.samples,
                                         GL_DEPTH24_STENCIL8,
                                         framebuffer.width,
                                         framebuffer.height);
    } else {
        glRenderbufferStorage(GL_RENDERBUFFER,
                              GL_RGBA8,
                              framebuffer.width,
                              framebuffer.height);
        glBindRenderbuffer(GL_RENDERBUFFER, framebuffer.drawDepth);
        glRenderbufferStorage(GL_RENDERBUFFER,
                              GL_DEPTH24_STENCIL8,
                              framebuffer.width,
                              framebuffer.height);
    }

    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    return true;
}

bool create_targets(Framebuffer& framebuffer) {
    glGenFramebuffers(1, &framebuffer.resolveFbo);
    glGenTextures(1, &framebuffer.colorTexture);
    glGenFramebuffers(1, &framebuffer.drawFbo);
    glGenRenderbuffers(1, &framebuffer.drawColor);
    glGenRenderbuffers(1, &framebuffer.drawDepth);

    if (framebuffer.resolveFbo == 0 || framebuffer.colorTexture == 0 ||
        framebuffer.drawFbo == 0 || framebuffer.drawColor == 0 ||
        framebuffer.drawDepth == 0) {
        log::error("No se pudieron crear los buffers del viewport");
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, framebuffer.colorTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    framebuffer.samples = std::clamp((int)maxSamples, 0, 4);
    if (framebuffer.samples < 2) {
        framebuffer.samples = 1;
    }

    // Storage must exist before attaching anything, otherwise the resolve FBO
    // reports GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT.
    allocate_storage(framebuffer);

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.resolveFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,
                           GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D,
                           framebuffer.colorTexture,
                           0);
    if (!check_complete("resolve")) {
        return false;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer.drawFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,
                              GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER,
                              framebuffer.drawColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,
                              GL_DEPTH_STENCIL_ATTACHMENT,
                              GL_RENDERBUFFER,
                              framebuffer.drawDepth);

    if (!check_complete("draw")) {
        // Fall back to a single-sample target if MSAA is unavailable.
        if (framebuffer.samples > 1) {
            framebuffer.samples = 1;
            allocate_storage(framebuffer);
            if (!check_complete("draw (sin MSAA)")) {
                return false;
            }
        } else {
            return false;
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

} // namespace

bool framebuffer_create(Framebuffer& framebuffer, int width, int height) {
    framebuffer.width = std::max(width, 1);
    framebuffer.height = std::max(height, 1);

    if (!create_targets(framebuffer)) {
        framebuffer_destroy(framebuffer);
        return false;
    }

    log::info("Viewport FBO %dx%d (%d muestras MSAA)",
              framebuffer.width,
              framebuffer.height,
              framebuffer.samples);

    return true;
}

bool framebuffer_resize(Framebuffer& framebuffer, int width, int height) {
    width = std::max(width, 1);
    height = std::max(height, 1);

    if (width == framebuffer.width && height == framebuffer.height) {
        return true;
    }

    if (framebuffer.resolveFbo == 0) {
        return framebuffer_create(framebuffer, width, height);
    }

    framebuffer.width = width;
    framebuffer.height = height;
    allocate_storage(framebuffer);
    return true;
}

void framebuffer_destroy(Framebuffer& framebuffer) {
    if (framebuffer.drawDepth != 0) {
        glDeleteRenderbuffers(1, &framebuffer.drawDepth);
        framebuffer.drawDepth = 0;
    }
    if (framebuffer.drawColor != 0) {
        glDeleteRenderbuffers(1, &framebuffer.drawColor);
        framebuffer.drawColor = 0;
    }
    if (framebuffer.drawFbo != 0) {
        glDeleteFramebuffers(1, &framebuffer.drawFbo);
        framebuffer.drawFbo = 0;
    }
    if (framebuffer.colorTexture != 0) {
        glDeleteTextures(1, &framebuffer.colorTexture);
        framebuffer.colorTexture = 0;
    }
    if (framebuffer.resolveFbo != 0) {
        glDeleteFramebuffers(1, &framebuffer.resolveFbo);
        framebuffer.resolveFbo = 0;
    }

    framebuffer.width = 0;
    framebuffer.height = 0;
    framebuffer.samples = 0;
}

void framebuffer_bind(const Framebuffer& framebuffer) {
    const GLuint target =
        framebuffer.samples > 1 ? framebuffer.drawFbo : framebuffer.resolveFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, framebuffer.width, framebuffer.height);
}

void framebuffer_resolve(const Framebuffer& framebuffer) {
    if (framebuffer.samples > 1) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer.drawFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer.resolveFbo);

        glBlitFramebuffer(0,
                          0,
                          framebuffer.width,
                          framebuffer.height,
                          0,
                          0,
                          framebuffer.width,
                          framebuffer.height,
                          GL_COLOR_BUFFER_BIT,
                          GL_NEAREST);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

GLuint framebuffer_texture(const Framebuffer& framebuffer) {
    return framebuffer.colorTexture;
}

} // namespace kitsu
