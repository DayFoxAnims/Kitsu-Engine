#pragma once

#include "core/math.h"

namespace kitsu {

struct SceneRenderer;
class Scene;

void debug_renderer_draw_camera_gizmos(SceneRenderer& renderer,
                                       const Scene& scene,
                                       const Mat4& viewProj);

// Draws wireframe gizmos for every visible light: a direction arrow for
// directional lights, range circles for point lights and a cone for spots.
void debug_renderer_draw_light_gizmos(SceneRenderer& renderer,
                                      const Scene& scene,
                                      const Mat4& viewProj);

} // namespace kitsu
