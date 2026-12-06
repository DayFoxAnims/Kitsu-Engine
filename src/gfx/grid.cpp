#include "gfx/grid.h"

#include "core/log.h"
#include "platform/paths.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace kitsu {
namespace {

bool load_shader_pair(GridRenderer& grid, const std::string& dir) {
    if (!shader_load(grid.shader, dir + "grid.vert", dir + "grid.frag")) {
        return false;
    }

    grid.uViewProj = shader_uniform(grid.shader, "u_viewProj");
    grid.uInvViewProj = shader_uniform(grid.shader, "u_invViewProj");
    grid.uFadeCenter = shader_uniform(grid.shader, "u_fadeCenter");
    grid.uResolution = shader_uniform(grid.shader, "u_resolution");
    grid.uFade = shader_uniform(grid.shader, "u_fade");
    grid.uPlane = shader_uniform(grid.shader, "u_plane");
    grid.uCellSize = shader_uniform(grid.shader, "u_cellSize");

    return grid.uViewProj >= 0 && grid.uInvViewProj >= 0 &&
           grid.uFadeCenter >= 0 && grid.uResolution >= 0 &&
           grid.uFade >= 0 && grid.uPlane >= 0 &&
           grid.uCellSize >= 0;
}

} // namespace

bool grid_init(GridRenderer& grid) {
    const std::string dir = assets_dir() + "shaders/";
    if (!load_shader_pair(grid, dir)) {
        log::error("No se pudo inicializar el shader del grid (%s)", dir.c_str());
        return false;
    }

    glGenVertexArrays(1, &grid.emptyVao);
    if (grid.emptyVao == 0) {
        log::error("No se pudo crear el VAO del grid");
        return false;
    }

    grid.ready = true;
    return true;
}

void grid_destroy(GridRenderer& grid) {
    if (grid.emptyVao != 0) {
        glDeleteVertexArrays(1, &grid.emptyVao);
        grid.emptyVao = 0;
    }
    shader_destroy(grid.shader);
    grid.ready = false;
}

void grid_reload(GridRenderer& grid) {
    if (!grid.ready) {
        return;
    }

    const std::string dir = assets_dir() + "shaders/";
    if (!load_shader_pair(grid, dir)) {
        log::warn("Recarga de shaders fallida; se conserva la version anterior");
        return;
    }
    log::info("Shaders recargados (R)");
}

void grid_draw(const GridRenderer& grid,
               const Mat4& viewProj,
               const Mat4& invViewProj,
               const Vec3& fadeCenter,
               int plane,
               f32 cellSize,
               f32 orthoSize,
               int fbWidth,
               int fbHeight) {
    if (!grid.ready) {
        return;
    }

    // The grid shader composites the background itself and outputs opaque
    // pixels, so this is a single fullscreen pass with no blending.
    glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    shader_bind(grid.shader);
    glUniformMatrix4fv(grid.uViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));
    glUniformMatrix4fv(grid.uInvViewProj, 1, GL_FALSE, glm::value_ptr(invViewProj));
    glUniform3f(grid.uFadeCenter, fadeCenter.x, fadeCenter.y, fadeCenter.z);
    glUniform1i(grid.uPlane, plane);
    glUniform1f(grid.uCellSize, std::max(cellSize, 0.0001f));
    glUniform2f(grid.uResolution, (f32)fbWidth, (f32)fbHeight);

    // Show more grid when the camera is high above the plane, but always fade
    // it out before the horizon to avoid moire and visual noise. The 2D view
    // fades around the pivot instead of the camera so the whole visible area
    // stays usable while zooming.
    f32 fadeEnd = 0.0f;
    if (plane == 1) {
        fadeEnd = std::clamp(std::max(orthoSize, 0.5f) * 60.0f, 90.0f, 8000.0f);
    } else {
        const f32 height = std::max(std::abs(fadeCenter.y), 1.0f);
        fadeEnd = std::clamp(height * 28.0f, 140.0f, 1400.0f);
    }
    glUniform2f(grid.uFade, fadeEnd * 0.30f, fadeEnd);

    glBindVertexArray(grid.emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace kitsu
