#include "gfx/scene_renderer.h"

#include "core/log.h"
#include "gfx/debug_renderer.h"
#include "platform/paths.h"

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace kitsu {
namespace {

void fetch_material_uniforms(SceneRenderer& r) {
    Shader& s = r.materialShader; MaterialUniforms& u = r.mu;
    u.uViewProj=shader_uniform(s,"u_viewProj"); u.uModel=shader_uniform(s,"u_model"); u.uNormalMatrix=shader_uniform(s,"u_normalMatrix");
    u.uCameraPos=shader_uniform(s,"u_cameraPos");
    u.uLightCount=shader_uniform(s,"u_lightCount");
    u.uLightType=shader_uniform(s,"u_lightType[0]");
    u.uLightPosition=shader_uniform(s,"u_lightPosition[0]");
    u.uLightDirection=shader_uniform(s,"u_lightDirection[0]");
    u.uLightColor=shader_uniform(s,"u_lightColor[0]");
    u.uLightIntensity=shader_uniform(s,"u_lightIntensity[0]");
    u.uLightRange=shader_uniform(s,"u_lightRange[0]");
    u.uLightSpotInner=shader_uniform(s,"u_lightSpotInner[0]");
    u.uLightSpotOuter=shader_uniform(s,"u_lightSpotOuter[0]");
    u.uLightCastShadow=shader_uniform(s,"u_lightCastShadow[0]");
    u.uLightShadowBias=shader_uniform(s,"u_lightShadowBias[0]");
    u.uLightShadowNormalBias=shader_uniform(s,"u_lightShadowNormalBias[0]");
    u.uReceiveShadows=shader_uniform(s,"u_receiveShadows");
    u.uLightShadowSlot=shader_uniform(s,"u_lightShadowSlot[0]");
    u.uShadowType=shader_uniform(s,"u_shadowType[0]");
    u.uShadowMatrix=shader_uniform(s,"u_shadowMatrix[0]");
    u.uShadowParams=shader_uniform(s,"u_shadowParams[0]");
    u.uShadowLightPos=shader_uniform(s,"u_shadowLightPos[0]");
    u.uShadowNearFar=shader_uniform(s,"u_shadowNearFar[0]");
    u.uShadowTexel=shader_uniform(s,"u_shadowTexel[0]");
    u.uShadowMap[0]=shader_uniform(s,"u_shadowMap0");
    u.uShadowMap[1]=shader_uniform(s,"u_shadowMap1");
    u.uShadowMap[2]=shader_uniform(s,"u_shadowMap2");
    u.uShadowMap[3]=shader_uniform(s,"u_shadowMap3");
    u.uShadowCube[0]=shader_uniform(s,"u_shadowCube0");
    u.uShadowCube[1]=shader_uniform(s,"u_shadowCube1");
    u.uShadowCube[2]=shader_uniform(s,"u_shadowCube2");
    u.uShadowCube[3]=shader_uniform(s,"u_shadowCube3");
    u.uShaderType=shader_uniform(s,"u_shaderType"); u.uAlbedoColor=shader_uniform(s,"u_albedoColor"); u.uMetallic=shader_uniform(s,"u_metallic"); u.uSmoothness=shader_uniform(s,"u_smoothness");
    u.uNormalScale=shader_uniform(s,"u_normalScale"); u.uOcclusionStrength=shader_uniform(s,"u_occlusionStrength"); u.uEmissionColor=shader_uniform(s,"u_emissionColor"); u.uEmissionIntensity=shader_uniform(s,"u_emissionIntensity");
    u.uSpecularColor=shader_uniform(s,"u_specularColor"); u.uGlossiness=shader_uniform(s,"u_glossiness"); u.uAlphaCutoff=shader_uniform(s,"u_alphaCutoff"); u.uRenderMode=shader_uniform(s,"u_renderMode");
    u.uShadingModel=shader_uniform(s,"u_shadingModel"); u.uTwoSided=shader_uniform(s,"u_twoSided");
    u.uTiling=shader_uniform(s,"u_tiling"); u.uOffset=shader_uniform(s,"u_offset");
    u.uAlbedoMap=shader_uniform(s,"u_albedoMap"); u.uMetallicMap=shader_uniform(s,"u_metallicMap"); u.uNormalMap=shader_uniform(s,"u_normalMap"); u.uOcclusionMap=shader_uniform(s,"u_occlusionMap"); u.uEmissionMap=shader_uniform(s,"u_emissionMap"); u.uSpecularMap=shader_uniform(s,"u_specularMap");
    u.uHasAlbedoMap=shader_uniform(s,"u_hasAlbedoMap"); u.uHasMetallicMap=shader_uniform(s,"u_hasMetallicMap"); u.uHasNormalMap=shader_uniform(s,"u_hasNormalMap"); u.uHasOcclusionMap=shader_uniform(s,"u_hasOcclusionMap"); u.uHasEmissionMap=shader_uniform(s,"u_hasEmissionMap"); u.uHasSpecularMap=shader_uniform(s,"u_hasSpecularMap");
}

bool fetch_uniforms(SceneRenderer& renderer) {
    fetch_material_uniforms(renderer);
    renderer.uOutlineViewProj = shader_uniform(renderer.outlineShader, "u_viewProj");
    renderer.uOutlineModel = shader_uniform(renderer.outlineShader, "u_model");
    renderer.uOutlineThickness = shader_uniform(renderer.outlineShader, "u_outline");
    renderer.uOutlineColor = shader_uniform(renderer.outlineShader, "u_outlineColor");
    renderer.uDebugViewProj = shader_uniform(renderer.debugShader, "u_viewProj");
    renderer.uDepthLightViewProj = shader_uniform(renderer.depthShader, "u_lightViewProj");
    renderer.uDepthModel = shader_uniform(renderer.depthShader, "u_model");
    return renderer.mu.uViewProj >= 0 && renderer.mu.uModel >= 0 && renderer.uOutlineViewProj >= 0 && renderer.uDebugViewProj >= 0 && renderer.uDepthLightViewProj >= 0 && renderer.uDepthModel >= 0;
}

GLuint bind_tex(GLuint unit, GLint samplerLoc, GLint hasLoc, GLuint tex, bool has) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (samplerLoc >= 0) glUniform1i(samplerLoc, (GLint)unit);
    if (hasLoc >= 0) glUniform1i(hasLoc, has ? 1 : 0);
    return unit + 1;
}

// Applies culling for a material. `mirrored` flips the winding so negative
// scaled models keep their front faces correct.
void apply_cull_mode(CullMode mode, bool mirrored) {
    glFrontFace(mirrored ? GL_CW : GL_CCW);
    if (mode == CullMode::None) {
        glDisable(GL_CULL_FACE);
    } else {
        glEnable(GL_CULL_FACE);
        glCullFace(mode == CullMode::Front ? GL_FRONT : GL_BACK);
    }
}

void apply_blend_mode(BlendMode mode) {
    switch (mode) {
        case BlendMode::Alpha:
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case BlendMode::Additive:
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            break;
        case BlendMode::Multiply:
            glBlendFunc(GL_DST_COLOR, GL_ZERO);
            break;
        case BlendMode::Premultiplied:
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
    }
}

struct MeshDrawItem {
    entt::entity entity = entt::null;
    const MeshRenderer* mesh = nullptr;
    const WorldTransform* world = nullptr;
    const MaterialData* material = nullptr;
    bool useFallback = false;
    int queue = 2000;
    bool transparent = false;
    f32 distance = 0.0f;
    u32 tie = 0;
};

void apply_material(SceneRenderer& r, const MaterialData& m, const Vec4& fallbackColor) {
    auto& u = r.mu;
    glUniform1i(u.uShaderType, (int)m.shader);
    glUniform1i(u.uRenderMode, (int)m.renderMode);
    if (u.uShadingModel >= 0) glUniform1i(u.uShadingModel, (int)m.shading);
    if (u.uTwoSided >= 0) glUniform1i(u.uTwoSided, m.cull == CullMode::None ? 1 : 0);
    Vec4 albedo = m.albedoColor;
    // If legacy fallback was used, override albedo
    if (fallbackColor.w >= 0.0f) albedo = fallbackColor;
    glUniform4f(u.uAlbedoColor, albedo.r, albedo.g, albedo.b, albedo.a);
    glUniform1f(u.uMetallic, m.metallic);
    glUniform1f(u.uSmoothness, m.smoothness);
    glUniform1f(u.uNormalScale, m.normalScale);
    glUniform1f(u.uOcclusionStrength, m.occlusionStrength);
    glUniform3f(u.uEmissionColor, m.emissionColor.r, m.emissionColor.g, m.emissionColor.b);
    glUniform1f(u.uEmissionIntensity, m.emissionIntensity);
    glUniform4f(u.uSpecularColor, m.specularColor.r, m.specularColor.g, m.specularColor.b, m.specularColor.a);
    glUniform1f(u.uGlossiness, m.glossiness);
    glUniform1f(u.uAlphaCutoff, m.alphaCutoff);

    // Use per-texture UV settings when a texture is present; fall back to legacy
    // material tiling/offset for untextured/simple cases.
    const TextureRef& uvSource = !m.albedoMap.empty() ? m.albedoMap
        : (!m.normalMap.empty() ? m.normalMap : m.albedoMap);
    const Vec2 tiling = !uvSource.empty() ? uvSource.tiling : m.tiling;
    const Vec2 offset = !uvSource.empty() ? uvSource.offset : m.offset;
    glUniform2f(u.uTiling, tiling.x, tiling.y);
    glUniform2f(u.uOffset, offset.x, offset.y);

    GLuint unit = 0;
    unit = bind_tex(unit, u.uAlbedoMap, u.uHasAlbedoMap, m.albedoMap.empty()?r.textures.white():r.textures.get(m.albedoMap), !m.albedoMap.empty());
    unit = bind_tex(unit, u.uMetallicMap, u.uHasMetallicMap, m.metallicMap.empty()?r.textures.white():r.textures.get(m.metallicMap), !m.metallicMap.empty());
    unit = bind_tex(unit, u.uNormalMap, u.uHasNormalMap, m.normalMap.empty()?r.textures.flatNormal():r.textures.get(m.normalMap), !m.normalMap.empty());
    unit = bind_tex(unit, u.uOcclusionMap, u.uHasOcclusionMap, m.occlusionMap.empty()?r.textures.white():r.textures.get(m.occlusionMap), !m.occlusionMap.empty());
    unit = bind_tex(unit, u.uEmissionMap, u.uHasEmissionMap, m.emissionMap.empty()?r.textures.white():r.textures.get(m.emissionMap), !m.emissionMap.empty());
    unit = bind_tex(unit, u.uSpecularMap, u.uHasSpecularMap, m.specularMap.empty()?r.textures.white():r.textures.get(m.specularMap), !m.specularMap.empty());
    glActiveTexture(GL_TEXTURE0);
}

const MaterialData& resolve_material(SceneRenderer& r, const Scene& scene, entt::entity e, const MeshRenderer& mr, bool& useFallbackColor) {
    useFallbackColor = false;
    if (const auto* mc = scene.registry().try_get<MaterialComponent>(e)) {
        if (!mc->slots.empty()) {
            const MaterialSlot& slot = mc->slots[0];
            if (slot.local) return slot.data;
            if (!slot.materialPath.empty()) {
                const MaterialAsset& a = r.materials.get(slot.materialPath);
                if (a.valid) return a.data;
            }
        }
    }
    // legacy fallback: use MeshRenderer.baseColor as albedo over default standard
    useFallbackColor = true;
    return r.materials.default_data();
}

struct GpuLight {
    int type = 0;
    Vec3 position{0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    Vec3 color{1.0f};
    f32 intensity = 1.0f;
    f32 range = 10.0f;
    f32 spotInner = 0.523599f;
    f32 spotOuter = 0.785398f;
    bool castShadows = false;
    f32 shadowBias = 0.0015f;
    f32 shadowNormalBias = 0.02f;
    f32 shadowStrength = 1.0f;
    f32 shadowSoftness = 1.5f;
    int shadowResolution = 1024;
    f32 shadowNear = 0.1f;
    f32 shadowFar = 50.0f;
    f32 shadowDistance = 30.0f;
};

void collect_lights(const Scene& scene, MaterialUniforms& mu,
                    std::vector<GpuLight>& lights) {
    lights.clear();
    lights.reserve(kMaxSceneLights);

    auto lightView = scene.registry().view<LightComponent, WorldTransform, Visibility>();
    lightView.each([&](const LightComponent& lc, const WorldTransform& wt, const Visibility& vis) {
        if (!vis.visible) return;

        GpuLight light;
        light.type = (int)lc.type;
        light.position = Vec3(wt.matrix[3]);
        light.direction = glm::normalize(Vec3(wt.matrix * Vec4(0.0f, 0.0f, -1.0f, 0.0f)));
        light.color = lc.color;
        light.intensity = lc.intensity;
        light.range = lc.range;
        light.spotInner = lc.spotInner;
        light.spotOuter = lc.spotOuter;
        light.castShadows = lc.castShadows;
        light.shadowBias = lc.shadowBias;
        light.shadowNormalBias = lc.shadowNormalBias;
        light.shadowStrength = lc.shadowStrength;
        light.shadowSoftness = lc.shadowSoftness;
        light.shadowResolution = lc.shadowResolution;
        light.shadowNear = lc.shadowNear;
        light.shadowFar = lc.shadowFar;
        light.shadowDistance = lc.shadowDistance;
        lights.push_back(light);
    });

    // Prefer directional lights when a scene has more lights than the shader
    // can process, then point lights, then spots.
    std::stable_sort(lights.begin(), lights.end(),
                     [](const GpuLight& a, const GpuLight& b) {
                         return a.type < b.type;
                     });

    if (lights.empty()) {
        GpuLight fallback;
        fallback.type = (int)LightType::Directional;
        fallback.direction = glm::normalize(Vec3(-0.35f, -0.85f, -0.40f));
        lights.push_back(fallback);
    }

    mu.lightCount = (int)std::min(lights.size(), (size_t)kMaxSceneLights);
    for (int i = 0; i < mu.lightCount; ++i) {
        const GpuLight& light = lights[(size_t)i];
        mu.lightType[i] = light.type;
        mu.lightPosition[i] = light.position;
        mu.lightDirection[i] = light.direction;
        mu.lightColor[i] = light.color;
        mu.lightIntensity[i] = light.intensity;
        mu.lightRange[i] = light.range;
        mu.lightSpotInner[i] = light.spotInner;
        mu.lightSpotOuter[i] = light.spotOuter;
        mu.lightCastShadow[i] = light.castShadows ? 1 : 0;
        mu.lightShadowBias[i] = light.shadowBias;
        mu.lightShadowNormalBias[i] = light.shadowNormalBias;
    }
}

void upload_lights(const MaterialUniforms& mu) {
    if (mu.uLightCount >= 0) glUniform1i(mu.uLightCount, mu.lightCount);
    if (mu.lightCount <= 0) return;

    if (mu.uLightType >= 0) glUniform1iv(mu.uLightType, mu.lightCount, mu.lightType);
    if (mu.uLightPosition >= 0)
        glUniform3fv(mu.uLightPosition, mu.lightCount, glm::value_ptr(mu.lightPosition[0]));
    if (mu.uLightDirection >= 0)
        glUniform3fv(mu.uLightDirection, mu.lightCount, glm::value_ptr(mu.lightDirection[0]));
    if (mu.uLightColor >= 0)
        glUniform3fv(mu.uLightColor, mu.lightCount, glm::value_ptr(mu.lightColor[0]));
    if (mu.uLightIntensity >= 0)
        glUniform1fv(mu.uLightIntensity, mu.lightCount, mu.lightIntensity);
    if (mu.uLightRange >= 0)
        glUniform1fv(mu.uLightRange, mu.lightCount, mu.lightRange);
    if (mu.uLightSpotInner >= 0)
        glUniform1fv(mu.uLightSpotInner, mu.lightCount, mu.lightSpotInner);
    if (mu.uLightSpotOuter >= 0)
        glUniform1fv(mu.uLightSpotOuter, mu.lightCount, mu.lightSpotOuter);
    if (mu.uLightCastShadow >= 0)
        glUniform1iv(mu.uLightCastShadow, mu.lightCount, mu.lightCastShadow);
    if (mu.uLightShadowBias >= 0)
        glUniform1fv(mu.uLightShadowBias, mu.lightCount, mu.lightShadowBias);
    if (mu.uLightShadowNormalBias >= 0)
        glUniform1fv(mu.uLightShadowNormalBias, mu.lightCount, mu.lightShadowNormalBias);
}

Mat4 light_look_at(const Vec3& eye, const Vec3& target, const Vec3& upHint) {
    Vec3 direction = target - eye;
    if (glm::length(direction) < 1e-5f) direction = Vec3(0.0f, 0.0f, -1.0f);
    direction = glm::normalize(direction);

    Vec3 up = upHint;
    if (std::abs(glm::dot(up, direction)) > 0.99f) {
        up = std::abs(direction.y) < 0.99f ? Vec3(0.0f, 1.0f, 0.0f)
                                           : Vec3(1.0f, 0.0f, 0.0f);
    }
    return glm::lookAt(eye, target, up);
}

void destroy_shadow_slot(ShadowMapSlot& slot) {
    if (slot.fbo != 0) {
        glDeleteFramebuffers(1, &slot.fbo);
        slot.fbo = 0;
    }
    if (slot.texture != 0) {
        glDeleteTextures(1, &slot.texture);
        slot.texture = 0;
    }
    slot.resolution = 0;
    slot.cube = false;
}

bool create_shadow_slot(ShadowMapSlot& slot, int resolution, bool cube) {
    const int size = std::clamp(resolution, 256, 4096);
    if (slot.texture != 0 && slot.resolution == size && slot.cube == cube) {
        return true;
    }
    destroy_shadow_slot(slot);

    glGenTextures(1, &slot.texture);
    glGenFramebuffers(1, &slot.fbo);

    if (cube) {
        glBindTexture(GL_TEXTURE_CUBE_MAP, slot.texture);
        for (int face = 0; face < 6; ++face) {
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0,
                         GL_DEPTH_COMPONENT24, size, size, 0,
                         GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        }
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_COMPARE_MODE,
                        GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindFramebuffer(GL_FRAMEBUFFER, slot.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                               GL_TEXTURE_CUBE_MAP_POSITIVE_X, slot.texture, 0);
    } else {
        glBindTexture(GL_TEXTURE_2D, slot.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const GLfloat border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE,
                        GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindFramebuffer(GL_FRAMEBUFFER, slot.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                               GL_TEXTURE_2D, slot.texture, 0);
    }

    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        log::error("Shadow map FBO incompleto (0x%x)", (unsigned)status);
        destroy_shadow_slot(slot);
        return false;
    }

    slot.resolution = size;
    slot.cube = cube;
    return true;
}

void draw_shadow_depth(SceneRenderer& renderer, const Scene& scene,
                       const Mat4& lightViewProj) {
    shader_bind(renderer.depthShader);
    glUniformMatrix4fv(renderer.uDepthLightViewProj, 1, GL_FALSE,
                       glm::value_ptr(lightViewProj));

    const auto view =
        scene.registry().view<MeshRenderer, WorldTransform, Visibility>();
    view.each([&](entt::entity, const MeshRenderer& meshRenderer,
                  const WorldTransform& worldTransform,
                  const Visibility& visibility) {
        if (!visibility.visible || !meshRenderer.castShadows) return;
        glUniformMatrix4fv(renderer.uDepthModel, 1, GL_FALSE,
                           glm::value_ptr(worldTransform.matrix));
        const int primitiveIndex = std::clamp(
            (int)meshRenderer.primitive, 0, (int)PrimitiveMesh::Count - 1);
        mesh_draw(renderer.primitiveMeshes[primitiveIndex]);
    });
}

void render_shadow_maps(SceneRenderer& renderer, const Scene& scene,
                        const std::vector<GpuLight>& lights,
                        const Vec3& cameraPos, bool enableShadows) {
    MaterialUniforms& mu = renderer.mu;
    for (int i = 0; i < kMaxSceneLights; ++i) mu.lightShadowSlot[i] = -1;
    for (int s = 0; s < kMaxShadowLights; ++s) {
        mu.shadowType[s] = 0;
        mu.shadowMatrix[s] = Mat4(1.0f);
        mu.shadowParams[s] = Vec4(0.0f);
        mu.shadowLightPos[s] = Vec3(0.0f);
        mu.shadowNearFar[s] = Vec2(0.0f);
        mu.shadowTexel[s] = 0.0f;
    }

    if (!enableShadows || lights.empty() || mu.lightCount <= 0) return;

    GLint previousFbo = 0;
    GLint previousViewport[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFbo);
    glGetIntegerv(GL_VIEWPORT, previousViewport);

    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);

    int usedSlots = 0;
    for (int i = 0; i < mu.lightCount && usedSlots < kMaxShadowLights; ++i) {
        const GpuLight& light = lights[(size_t)i];
        if (!light.castShadows) continue;

        const bool cube = light.type == (int)LightType::Point;
        ShadowMapSlot& slot = renderer.shadowSlots[usedSlots];
        if (!create_shadow_slot(slot, light.shadowResolution, cube)) continue;

        mu.lightShadowSlot[i] = usedSlots;
        mu.shadowType[usedSlots] = cube ? 2 : 1;
        mu.shadowParams[usedSlots] =
            Vec4(light.shadowBias, light.shadowNormalBias,
                 light.shadowStrength, light.shadowSoftness);
        mu.shadowLightPos[usedSlots] = light.position;
        mu.shadowMatrix[usedSlots] = Mat4(1.0f);
        mu.shadowTexel[usedSlots] = 1.0f / (f32)slot.resolution;

        glBindFramebuffer(GL_FRAMEBUFFER, slot.fbo);
        glViewport(0, 0, slot.resolution, slot.resolution);

        if (cube) {
            const f32 nearPlane = std::max(light.shadowNear, 0.01f);
            const f32 farPlane = std::max(light.shadowFar, nearPlane + 0.1f);
            mu.shadowNearFar[usedSlots] = Vec2(nearPlane, farPlane);
            const Mat4 proj = glm::perspective(
                glm::radians(90.0f), 1.0f, nearPlane, farPlane);

            const Vec3 eye = light.position;
            const Vec3 dirs[6] = {
                Vec3(1, 0, 0), Vec3(-1, 0, 0),
                Vec3(0, 1, 0), Vec3(0, -1, 0),
                Vec3(0, 0, 1), Vec3(0, 0, -1),
            };
            const Vec3 ups[6] = {
                Vec3(0, -1, 0), Vec3(0, -1, 0),
                Vec3(0, 0, 1), Vec3(0, 0, -1),
                Vec3(0, -1, 0), Vec3(0, -1, 0),
            };

            for (int face = 0; face < 6; ++face) {
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                       GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                                       slot.texture, 0);
                glClear(GL_DEPTH_BUFFER_BIT);
                const Mat4 view =
                    light_look_at(eye, eye + dirs[face], ups[face]);
                draw_shadow_depth(renderer, scene, proj * view);
            }
        } else {
            const f32 nearPlane = std::max(light.shadowNear, 0.01f);
            f32 farPlane = std::max(light.shadowFar, nearPlane + 0.1f);
            Mat4 viewProj;

            if (light.type == (int)LightType::Directional) {
                const Vec3 direction = glm::normalize(light.direction);
                const f32 distance = std::max(light.shadowDistance, 1.0f);
                farPlane = std::max(farPlane, distance * 2.0f);
                const Vec3 eye = cameraPos - direction * distance;
                const Mat4 view =
                    light_look_at(eye, cameraPos, Vec3(0, 1, 0));
                const Mat4 proj = glm::ortho(-distance, distance, -distance,
                                             distance, nearPlane, farPlane);
                viewProj = proj * view;
            } else {
                const Vec3 direction = glm::normalize(light.direction);
                const Mat4 view = light_look_at(
                    light.position, light.position + direction, Vec3(0, 1, 0));
                const f32 fov = std::min(light.spotOuter * 2.0f,
                                         glm::radians(179.0f));
                const Mat4 proj = glm::perspective(
                    std::max(fov, glm::radians(1.0f)), 1.0f, nearPlane, farPlane);
                viewProj = proj * view;
            }

            mu.shadowNearFar[usedSlots] = Vec2(nearPlane, farPlane);
            mu.shadowMatrix[usedSlots] = viewProj;
            glClear(GL_DEPTH_BUFFER_BIT);
            draw_shadow_depth(renderer, scene, viewProj);
        }

        ++usedSlots;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)previousFbo);
    glViewport(previousViewport[0], previousViewport[1],
               previousViewport[2], previousViewport[3]);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
}

void upload_shadow_uniforms(SceneRenderer& renderer) {
    MaterialUniforms& mu = renderer.mu;
    if (mu.uLightShadowSlot >= 0)
        glUniform1iv(mu.uLightShadowSlot, kMaxSceneLights, mu.lightShadowSlot);
    if (mu.uShadowType >= 0)
        glUniform1iv(mu.uShadowType, kMaxShadowLights, mu.shadowType);
    if (mu.uShadowMatrix >= 0)
        glUniformMatrix4fv(mu.uShadowMatrix, kMaxShadowLights, GL_FALSE,
                           glm::value_ptr(mu.shadowMatrix[0]));
    if (mu.uShadowParams >= 0)
        glUniform4fv(mu.uShadowParams, kMaxShadowLights,
                     glm::value_ptr(mu.shadowParams[0]));
    if (mu.uShadowLightPos >= 0)
        glUniform3fv(mu.uShadowLightPos, kMaxShadowLights,
                     glm::value_ptr(mu.shadowLightPos[0]));
    if (mu.uShadowNearFar >= 0)
        glUniform2fv(mu.uShadowNearFar, kMaxShadowLights,
                     glm::value_ptr(mu.shadowNearFar[0]));
    if (mu.uShadowTexel >= 0)
        glUniform1fv(mu.uShadowTexel, kMaxShadowLights, mu.shadowTexel);
}

void bind_shadow_maps(SceneRenderer& renderer) {
    // 2D and cube depth maps use distinct texture units because a program may
    // not have samplers of different types pointing at the same unit. Every
    // sampler is assigned a fixed unit even when its slot is unused.
    for (int s = 0; s < kMaxShadowLights; ++s) {
        const ShadowMapSlot& slot = renderer.shadowSlots[s];
        const GLuint unit2D = (GLuint)(6 + s);
        const GLuint unitCube = (GLuint)(10 + s);
        if (renderer.mu.uShadowMap[s] >= 0)
            glUniform1i(renderer.mu.uShadowMap[s], (GLint)unit2D);
        if (renderer.mu.uShadowCube[s] >= 0)
            glUniform1i(renderer.mu.uShadowCube[s], (GLint)unitCube);

        if (slot.cube) {
            glActiveTexture(GL_TEXTURE0 + unitCube);
            glBindTexture(GL_TEXTURE_CUBE_MAP, slot.texture);
        } else {
            glActiveTexture(GL_TEXTURE0 + unit2D);
            glBindTexture(GL_TEXTURE_2D, slot.texture);
        }
    }
    glActiveTexture(GL_TEXTURE0);
}

} // namespace

bool scene_renderer_init(SceneRenderer& renderer) {
    const std::string dir = assets_dir() + "shaders/";
    if (!shader_load(renderer.materialShader, dir + "material.vert", dir + "material.frag")) {
        log::error("No se pudo cargar el shader de material");
        return false;
    }
    if (!shader_load(renderer.outlineShader, dir + "outline.vert", dir + "outline.frag")) {
        log::error("No se pudo cargar el shader de contorno");
        shader_destroy(renderer.materialShader); return false;
    }
    if (!shader_load(renderer.debugShader, dir + "debug_line.vert", dir + "debug_line.frag")) {
        log::error("No se pudo cargar el shader de debug");
        shader_destroy(renderer.outlineShader); shader_destroy(renderer.materialShader); return false;
    }
    if (!shader_load(renderer.depthShader, dir + "shadow_depth.vert", dir + "shadow_depth.frag")) {
        log::error("No se pudo cargar el shader de sombras");
        shader_destroy(renderer.debugShader); shader_destroy(renderer.outlineShader); shader_destroy(renderer.materialShader); return false;
    }
    if (!fetch_uniforms(renderer)) {
        log::error("Faltan uniforms en los shaders de la escena");
        shader_destroy(renderer.depthShader); shader_destroy(renderer.debugShader); shader_destroy(renderer.outlineShader); shader_destroy(renderer.materialShader); return false;
    }
    const bool meshesOk =
        mesh_create_cube(renderer.primitiveMeshes[(int)PrimitiveMesh::Cube]) &&
        mesh_create_sphere(renderer.primitiveMeshes[(int)PrimitiveMesh::Sphere]) &&
        mesh_create_plane(renderer.primitiveMeshes[(int)PrimitiveMesh::Plane]) &&
        mesh_create_cylinder(renderer.primitiveMeshes[(int)PrimitiveMesh::Cylinder]) &&
        mesh_create_cone(renderer.primitiveMeshes[(int)PrimitiveMesh::Cone]) &&
        mesh_create_capsule(renderer.primitiveMeshes[(int)PrimitiveMesh::Capsule]) &&
        mesh_create_torus(renderer.primitiveMeshes[(int)PrimitiveMesh::Torus]);
    if (!meshesOk) {
        log::error("No se pudieron crear las mallas primitivas");
        for (Mesh& mesh : renderer.primitiveMeshes) mesh_destroy(mesh);
        shader_destroy(renderer.depthShader); shader_destroy(renderer.debugShader); shader_destroy(renderer.outlineShader); shader_destroy(renderer.materialShader); return false;
    }
    renderer.textures.init();
    renderer.materials.init();
    if (!sprite_pass_init(renderer.sprites)) {
        log::warn("Los sprites 2D quedan desactivados: no se pudo cargar su shader");
    }

    glGenVertexArrays(1, &renderer.debugVao);
    glGenBuffers(1, &renderer.debugVbo);
    glBindVertexArray(renderer.debugVao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer.debugVbo);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(f32), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(f32), (void*)(3 * sizeof(f32)));
    glBindVertexArray(0);

    renderer.ready = true;
    return true;
}

void scene_renderer_destroy(SceneRenderer& renderer) {
    if (renderer.debugVbo != 0) { glDeleteBuffers(1, &renderer.debugVbo); renderer.debugVbo = 0; }
    if (renderer.debugVao != 0) { glDeleteVertexArrays(1, &renderer.debugVao); renderer.debugVao = 0; }
    for (Mesh& mesh : renderer.primitiveMeshes) mesh_destroy(mesh);
    for (ShadowMapSlot& slot : renderer.shadowSlots) destroy_shadow_slot(slot);
    shader_destroy(renderer.depthShader);
    shader_destroy(renderer.debugShader);
    shader_destroy(renderer.outlineShader);
    shader_destroy(renderer.materialShader);
    sprite_pass_destroy(renderer.sprites);
    renderer.textures.shutdown();
    renderer.materials.shutdown();
    renderer.ready = false;
}

void scene_renderer_reload(SceneRenderer& renderer) {
    if (!renderer.ready) return;
    shader_reload(renderer.materialShader);
    shader_reload(renderer.outlineShader);
    shader_reload(renderer.debugShader);
    shader_reload(renderer.depthShader);
    sprite_pass_reload(renderer.sprites);
    fetch_uniforms(renderer);
}

void scene_renderer_draw(SceneRenderer& renderer,
                         const Scene& scene,
                         const Mat4& viewProj,
                         const Vec3& cameraPos,
                         bool drawCameraGizmos,
                         bool enableShadows,
                         bool only2D) {
    if (!renderer.ready) return;

    renderer.materials.reload_if_changed();
    renderer.textures.reload_if_changed();

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0x00);

    // Collect lights and render every shadow-casting light's depth map before
    // the main pass. The depth pass changes the bound FBO/viewport, so it must
    // happen before the material pass uploads its uniforms.
    const auto view =
        scene.registry().view<MeshRenderer, WorldTransform, Visibility>();

    if (!only2D) {
        std::vector<GpuLight> lights;
        collect_lights(scene, renderer.mu, lights);
        render_shadow_maps(renderer, scene, lights, cameraPos, enableShadows);

        shader_bind(renderer.materialShader);
        glUniformMatrix4fv(renderer.mu.uViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));
        glUniform3f(renderer.mu.uCameraPos, cameraPos.x, cameraPos.y, cameraPos.z);

        upload_lights(renderer.mu);
        upload_shadow_uniforms(renderer);
        bind_shadow_maps(renderer);

        std::vector<MeshDrawItem> opaque;
        std::vector<MeshDrawItem> transparent;
        opaque.reserve(64);
        transparent.reserve(64);

        view.each([&](entt::entity e, const MeshRenderer& meshRenderer,
                      const WorldTransform& worldTransform,
                      const Visibility& visibility) {
            if (!visibility.visible) return;
            MeshDrawItem item;
            item.entity = e;
            item.mesh = &meshRenderer;
            item.world = &worldTransform;
            bool useFallback = false;
            item.material = &resolve_material(renderer, scene, e, meshRenderer, useFallback);
            item.useFallback = useFallback;
            item.queue = material_effective_render_queue(*item.material);
            item.transparent =
                item.material->renderMode == MaterialRenderMode::Transparent;
            const Vec3 worldPosition(worldTransform.matrix[3]);
            item.distance = glm::length(worldPosition - cameraPos);
            item.tie = (u32)entt::to_integral(e);
            if (item.transparent) transparent.push_back(item);
            else opaque.push_back(item);
        });

        // Opaque/cutout: queue order (stable for equal queues). Transparent: queue
        // order and then back-to-front by distance to the camera.
        std::stable_sort(opaque.begin(), opaque.end(),
                         [](const MeshDrawItem& a, const MeshDrawItem& b) {
                             if (a.queue != b.queue) return a.queue < b.queue;
                             return a.tie < b.tie;
                         });
        std::stable_sort(transparent.begin(), transparent.end(),
                         [](const MeshDrawItem& a, const MeshDrawItem& b) {
                             if (a.queue != b.queue) return a.queue < b.queue;
                             if (a.distance != b.distance) return a.distance > b.distance;
                             return a.tie < b.tie;
                         });

        auto draw_item = [&](const MeshDrawItem& item) {
            const MaterialData& md = *item.material;
            apply_material(renderer, md,
                           item.useFallback ? item.mesh->baseColor : Vec4(-1.0f));
            if (renderer.mu.uReceiveShadows >= 0)
                glUniform1i(renderer.mu.uReceiveShadows,
                            item.mesh->receiveShadows ? 1 : 0);

            if (item.transparent) {
                glEnable(GL_BLEND);
                apply_blend_mode(md.blend);
            } else {
                glDisable(GL_BLEND);
            }
            if (md.depthTest) glEnable(GL_DEPTH_TEST);
            else glDisable(GL_DEPTH_TEST);
            glDepthMask(md.depthWrite ? GL_TRUE : GL_FALSE);

            const Mat4& model = item.world->matrix;
            const Mat3 linear(model);
            const bool mirrored = glm::determinant(linear) < 0.0f;
            apply_cull_mode(md.cull, mirrored);

            const Mat3 normalMatrix = glm::transpose(glm::inverse(linear));
            glUniformMatrix4fv(renderer.mu.uModel, 1, GL_FALSE,
                               glm::value_ptr(model));
            glUniformMatrix3fv(renderer.mu.uNormalMatrix, 1, GL_FALSE,
                               glm::value_ptr(normalMatrix));
            const int primitiveIndex = std::clamp(
                (int)item.mesh->primitive, 0, (int)PrimitiveMesh::Count - 1);
            mesh_draw(renderer.primitiveMeshes[primitiveIndex]);
        };

        for (const MeshDrawItem& item : opaque) draw_item(item);
        for (const MeshDrawItem& item : transparent) draw_item(item);
    }

    // Restore standard state for the sprite and outline passes.
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    // Transparent 2D sprites, sorted by layer/order, before the selection
    // outline pass so editor outlines stay on top.
    sprite_pass_draw(renderer.sprites, scene, viewProj, renderer.textures);

    if (!only2D) {
        // Outline selection pass
        glEnable(GL_STENCIL_TEST);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        glStencilFunc(GL_ALWAYS, 1, 0xFF);
        glStencilMask(0xFF);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);

        shader_bind(renderer.materialShader);
        glUniformMatrix4fv(renderer.mu.uViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));
        view.each([&](entt::entity entity, const MeshRenderer& mr, const WorldTransform& wt, const Visibility& vis) {
            if (!vis.visible || !scene.is_selected(entity)) return;
            bool useFallback=false; const MaterialData& md = resolve_material(renderer, scene, entity, mr, useFallback);
            apply_material(renderer, md, useFallback ? mr.baseColor : Vec4(-1.0f));
            const Mat4& model = wt.matrix;
            const Mat3 nm = glm::transpose(glm::inverse(Mat3(model)));
            glUniformMatrix4fv(renderer.mu.uModel, 1, GL_FALSE, glm::value_ptr(model));
            glUniformMatrix3fv(renderer.mu.uNormalMatrix, 1, GL_FALSE, glm::value_ptr(nm));
            const int primitiveIndex = std::clamp((int)mr.primitive, 0,
                                                  (int)PrimitiveMesh::Count - 1);
            mesh_draw(renderer.primitiveMeshes[primitiveIndex]);
        });

        glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
        glStencilMask(0x00);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_FALSE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);

        shader_bind(renderer.outlineShader);
        glUniformMatrix4fv(renderer.uOutlineViewProj, 1, GL_FALSE, glm::value_ptr(viewProj));
        glUniform3f(renderer.uOutlineColor, 1.0f, 0.55f, 0.10f);
        view.each([&](entt::entity entity, const MeshRenderer& mr, const WorldTransform& wt, const Visibility& vis) {
            if (!vis.visible || !scene.is_selected(entity)) return;
            const Mat4& model = wt.matrix;
            const Vec3 scale(glm::length(Vec3(model[0])), glm::length(Vec3(model[1])), glm::length(Vec3(model[2])));
            const f32 thickness = 0.02f * std::max(glm::length(scale) / 1.7320508f, 0.5f);
            glUniformMatrix4fv(renderer.uOutlineModel, 1, GL_FALSE, glm::value_ptr(model));
            glUniform1f(renderer.uOutlineThickness, thickness);
            const int primitiveIndex = std::clamp((int)mr.primitive, 0,
                                                  (int)PrimitiveMesh::Count - 1);
            mesh_draw(renderer.primitiveMeshes[primitiveIndex]);
        });
    }

    glCullFace(GL_BACK);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    if (drawCameraGizmos && !only2D) {
        debug_renderer_draw_camera_gizmos(renderer, scene, viewProj);
        debug_renderer_draw_light_gizmos(renderer, scene, viewProj);
    }

    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_CULL_FACE);
}

} // namespace kitsu
