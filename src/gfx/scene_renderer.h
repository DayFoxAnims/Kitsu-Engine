#pragma once

#include "core/math.h"
#include "gfx/material.h"
#include "gfx/mesh.h"
#include "gfx/shader.h"
#include "gfx/sprite_renderer.h"
#include "gfx/texture.h"
#include "scene/scene.h"

#include "gfx/gl.h"

namespace kitsu {

constexpr int kMaxSceneLights = 8;
constexpr int kMaxShadowLights = 4;

struct MaterialUniforms {
    GLint uViewProj=-1,uModel=-1,uNormalMatrix=-1,uCameraPos=-1;
    GLint uLightCount=-1;
    GLint uLightType=-1,uLightPosition=-1,uLightDirection=-1,uLightColor=-1,uLightIntensity=-1;
    GLint uLightRange=-1,uLightSpotInner=-1,uLightSpotOuter=-1;
    // Shadow maps: one slot per shadow-casting light.
    GLint uLightShadowSlot=-1;
    GLint uShadowType=-1,uShadowMatrix=-1,uShadowParams=-1,uShadowLightPos=-1,uShadowNearFar=-1;
    GLint uShadowTexel=-1;
    GLint uShadowMap[4] = {-1, -1, -1, -1};
    GLint uShadowCube[4] = {-1, -1, -1, -1};
    // Per-light shadow flags/biases. Directional and Spot use a 2D depth map,
    // Point uses a cube depth map.
    GLint uLightCastShadow=-1,uLightShadowBias=-1,uLightShadowNormalBias=-1;
    GLint uReceiveShadows=-1;
    GLint uShaderType=-1,uAlbedoColor=-1,uMetallic=-1,uSmoothness=-1,uNormalScale=-1,uOcclusionStrength=-1;
    GLint uEmissionColor=-1,uEmissionIntensity=-1,uSpecularColor=-1,uGlossiness=-1,uAlphaCutoff=-1,uRenderMode=-1;
    GLint uShadingModel=-1,uTwoSided=-1;
    GLint uTiling=-1,uOffset=-1;
    GLint uAlbedoMap=-1,uMetallicMap=-1,uNormalMap=-1,uOcclusionMap=-1,uEmissionMap=-1,uSpecularMap=-1;
    GLint uHasAlbedoMap=-1,uHasMetallicMap=-1,uHasNormalMap=-1,uHasOcclusionMap=-1,uHasEmissionMap=-1,uHasSpecularMap=-1;

    int lightCount = 0;
    int lightType[kMaxSceneLights] = {};
    Vec3 lightPosition[kMaxSceneLights] = {};
    Vec3 lightDirection[kMaxSceneLights] = {};
    Vec3 lightColor[kMaxSceneLights] = {};
    f32 lightIntensity[kMaxSceneLights] = {};
    f32 lightRange[kMaxSceneLights] = {};
    f32 lightSpotInner[kMaxSceneLights] = {};
    f32 lightSpotOuter[kMaxSceneLights] = {};
    int lightCastShadow[kMaxSceneLights] = {};
    f32 lightShadowBias[kMaxSceneLights] = {};
    f32 lightShadowNormalBias[kMaxSceneLights] = {};

    // Shadow map slots. Slot i is used by the scene light whose index is stored
    // in lightShadowSlot[i]; -1 means the light does not cast shadows.
    int lightShadowSlot[kMaxSceneLights] = {-1,-1,-1,-1,-1,-1,-1,-1};
    int shadowType[kMaxShadowLights] = {}; // 0 off, 1 2D, 2 cube
    Mat4 shadowMatrix[kMaxShadowLights];
    Vec4 shadowParams[kMaxShadowLights]; // x=bias y=normalBias z=strength w=softness
    Vec3 shadowLightPos[kMaxShadowLights];
    Vec2 shadowNearFar[kMaxShadowLights];
    f32 shadowTexel[kMaxShadowLights] = {};
};

struct ShadowMapSlot {
    GLuint fbo = 0;
    GLuint texture = 0;
    int resolution = 0;
    bool cube = false;
};

struct SceneRenderer {
    Shader materialShader;
    MaterialUniforms mu;
    Mesh primitiveMeshes[(int)PrimitiveMesh::Count];

    Shader outlineShader;
    GLint uOutlineViewProj = -1;
    GLint uOutlineModel = -1;
    GLint uOutlineThickness = -1;
    GLint uOutlineColor = -1;

    // Debug lines (camera gizmos, etc.): pos(3) + color(3)
    Shader debugShader;
    GLuint debugVao = 0;
    GLuint debugVbo = 0;
    GLint uDebugViewProj = -1;

    // Depth-only shader used for shadow maps.
    Shader depthShader;
    GLint uDepthLightViewProj = -1;
    GLint uDepthModel = -1;
    ShadowMapSlot shadowSlots[kMaxShadowLights];

    TextureCache textures;
    MaterialCache materials;
    SpritePass sprites;

    bool ready = false;
};

bool scene_renderer_init(SceneRenderer& renderer);
void scene_renderer_destroy(SceneRenderer& renderer);
void scene_renderer_reload(SceneRenderer& renderer);

void scene_renderer_draw(SceneRenderer& renderer,
                         const Scene& scene,
                         const Mat4& viewProj,
                         const Vec3& cameraPos,
                         bool drawCameraGizmos = true,
                         bool enableShadows = true,
                         bool only2D = false);

} // namespace kitsu
