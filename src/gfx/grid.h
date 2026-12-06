#pragma once

#include "core/math.h"
#include "gfx/gl.h"
#include "gfx/shader.h"

namespace kitsu {

struct GridRenderer {
    Shader shader;
    GLuint emptyVao = 0;

    GLint uViewProj = -1;
    GLint uInvViewProj = -1;
    GLint uFadeCenter = -1;
    GLint uResolution = -1;
    GLint uFade = -1;
    GLint uPlane = -1;
    GLint uCellSize = -1;

    bool ready = false;
};

bool grid_init(GridRenderer& grid);
void grid_destroy(GridRenderer& grid);
void grid_reload(GridRenderer& grid);

void grid_draw(const GridRenderer& grid,
               const Mat4& viewProj,
               const Mat4& invViewProj,
               const Vec3& fadeCenter,
               int plane,
               f32 cellSize,
               f32 orthoSize,
               int fbWidth,
               int fbHeight);

} // namespace kitsu
