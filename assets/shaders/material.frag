#version 330 core

in vec3 v_worldPos;
in vec3 v_normal;
in vec2 v_uv;
in vec3 v_lightDiffuse;

in vec3 v_lightSpecular;

const int MAX_LIGHTS = 8;

uniform vec3 u_cameraPos;
uniform int u_lightCount;
uniform int u_lightType[MAX_LIGHTS];      // 0 Directional, 1 Point, 2 Spot
uniform vec3 u_lightPosition[MAX_LIGHTS];
uniform vec3 u_lightDirection[MAX_LIGHTS];
uniform vec3 u_lightColor[MAX_LIGHTS];
uniform float u_lightIntensity[MAX_LIGHTS];
uniform float u_lightRange[MAX_LIGHTS];
uniform float u_lightSpotInner[MAX_LIGHTS];
uniform float u_lightSpotOuter[MAX_LIGHTS];
// Per-light shadow data. Directional and Spot use a 2D depth map, Point uses a
// cube depth map; both paths share the same uniforms below.
uniform int u_lightCastShadow[MAX_LIGHTS];
uniform float u_lightShadowBias[MAX_LIGHTS];
uniform float u_lightShadowNormalBias[MAX_LIGHTS];
uniform int u_receiveShadows;

const int MAX_SHADOWS = 4;
// Per-light -> shadow slot mapping (-1 means the light casts no shadow).
uniform int u_lightShadowSlot[MAX_LIGHTS];
// 0 = unused, 1 = 2D depth map (directional/spot), 2 = cube depth map (point).
uniform int u_shadowType[MAX_SHADOWS];
uniform mat4 u_shadowMatrix[MAX_SHADOWS];
uniform vec4 u_shadowParams[MAX_SHADOWS]; // x=bias y=normalBias z=strength w=softness
uniform vec3 u_shadowLightPos[MAX_SHADOWS];
uniform vec2 u_shadowNearFar[MAX_SHADOWS];
uniform float u_shadowTexel[MAX_SHADOWS];

// Sampler arrays must be indexed by constant expressions in GLSL 330, so the
// four slots are declared explicitly and dispatched with small helpers.
uniform sampler2DShadow u_shadowMap0;
uniform sampler2DShadow u_shadowMap1;
uniform sampler2DShadow u_shadowMap2;
uniform sampler2DShadow u_shadowMap3;
uniform samplerCubeShadow u_shadowCube0;
uniform samplerCubeShadow u_shadowCube1;
uniform samplerCubeShadow u_shadowCube2;
uniform samplerCubeShadow u_shadowCube3;

uniform int u_shaderType; // 0 Standard,1 Specular,2 Diffuse,3 Unlit
uniform int u_shadingModel; // 0 per-pixel, 1 per-vertex
uniform int u_twoSided;     // 1 when culling is disabled
uniform vec4 u_albedoColor;
uniform float u_metallic;
uniform float u_smoothness;
uniform float u_normalScale;
uniform float u_occlusionStrength;
uniform vec3 u_emissionColor;
uniform float u_emissionIntensity;
uniform vec4 u_specularColor;
uniform float u_glossiness;
uniform float u_alphaCutoff;
uniform int u_renderMode; // 0 Opaque,1 Cutout,2 Transparent

uniform sampler2D u_albedoMap;
uniform sampler2D u_metallicMap;
uniform sampler2D u_normalMap;
uniform sampler2D u_occlusionMap;
uniform sampler2D u_emissionMap;
uniform sampler2D u_specularMap;

uniform int u_hasAlbedoMap;
uniform int u_hasMetallicMap;
uniform int u_hasNormalMap;
uniform int u_hasOcclusionMap;
uniform int u_hasEmissionMap;
uniform int u_hasSpecularMap;

out vec4 fragColor;

const float PI = 3.14159265359;

float D_GGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.0001);
}
float G_SchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / (NdotV * (1.0 - k) + k);
}
float G_Smith(float NdotV, float NdotL, float roughness) {
    return G_SchlickGGX(NdotV, roughness) * G_SchlickGGX(NdotL, roughness);
}
vec3 F_Schlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 getNormal(vec3 N) {
    if (u_hasNormalMap == 0) return N;
    vec3 mapN = texture(u_normalMap, v_uv).xyz * 2.0 - 1.0;
    mapN.xy *= u_normalScale;
    mapN = normalize(mapN);
    // build TBN from derivatives
    vec3 dp1 = dFdx(v_worldPos);
    vec3 dp2 = dFdy(v_worldPos);
    vec2 duv1 = dFdx(v_uv);
    vec2 duv2 = dFdy(v_uv);
    vec3 T = normalize(dp1 * duv2.y - dp2 * duv1.y);
    vec3 B = -normalize(cross(N, T));
    mat3 TBN = mat3(T, B, N);
    return normalize(TBN * mapN);
}

// Convert a positive view-space distance to the [0,1] window depth produced by
// the perspective projection used for point-light cube maps.
float window_depth_from_distance(float distance, float nearPlane, float farPlane) {
    float ndc = (farPlane + nearPlane) / (farPlane - nearPlane) -
                2.0 * farPlane * nearPlane /
                    ((farPlane - nearPlane) * max(distance, 0.0001));
    return ndc * 0.5 + 0.5;
}

// 3x3 percentage-closer filtering for a 2D depth map. `radius` is in texels and
// comes from the light's softness property.
float pcf_2d(sampler2DShadow map, vec3 uvw, float texel, float radius) {
    float sum = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            vec2 offset = vec2(float(x), float(y)) * texel * radius;
            sum += texture(map, vec3(uvw.xy + offset, uvw.z));
        }
    }
    return sum / 9.0;
}

float shadow_2d(int slot, vec3 uvw, float texel, float radius) {
    if (slot == 0) return pcf_2d(u_shadowMap0, uvw, texel, radius);
    if (slot == 1) return pcf_2d(u_shadowMap1, uvw, texel, radius);
    if (slot == 2) return pcf_2d(u_shadowMap2, uvw, texel, radius);
    return pcf_2d(u_shadowMap3, uvw, texel, radius);
}

// 3x3 percentage-closer filtering for a point-light cube map. The taps are
// spread in the tangent plane around the light direction. `radius` is in texels
// (one cube face covers 90 degrees), so the angular step matches the 2D maps.
float pcf_cube(samplerCubeShadow map, vec3 dir, float currentDepth,
               float texel, float radius) {
    vec3 up = abs(dir.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 right = normalize(cross(up, dir));
    vec3 up2 = cross(dir, right);
    float stepAngle = 1.5707963 * max(texel, 0.0) * max(radius, 0.0);
    float sum = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            vec3 sampleDir = normalize(dir + right * (float(x) * stepAngle) +
                                             up2 * (float(y) * stepAngle));
            sum += texture(map, vec4(sampleDir, currentDepth));
        }
    }
    return sum / 9.0;
}

float shadow_cube(int slot, vec3 dir, float currentDepth, float texel,
                  float radius) {
    if (slot == 0) return pcf_cube(u_shadowCube0, dir, currentDepth, texel, radius);
    if (slot == 1) return pcf_cube(u_shadowCube1, dir, currentDepth, texel, radius);
    if (slot == 2) return pcf_cube(u_shadowCube2, dir, currentDepth, texel, radius);
    return pcf_cube(u_shadowCube3, dir, currentDepth, texel, radius);
}

// Shared shadow lookup for all three light types. Returns a visibility factor
// in [0,1] (1 = fully lit) already modulated by the light's shadow strength.
float sampleShadow(int index, vec3 worldPos, vec3 normal, vec3 L) {
    if (u_receiveShadows == 0) return 1.0;
    if (u_lightCastShadow[index] == 0) return 1.0;
    int slot = u_lightShadowSlot[index];
    if (slot < 0 || u_shadowType[slot] == 0) return 1.0;

    float strength = clamp(u_shadowParams[slot].z, 0.0, 1.0);
    float softness = max(u_shadowParams[slot].w, 0.0);
    float texel = u_shadowTexel[slot];
    float bias = u_lightShadowBias[index];
    // More normal offset at grazing angles, where shadow acne is strongest.
    float normalBias = u_lightShadowNormalBias[index] *
                       (1.0 + (1.0 - max(dot(normal, L), 0.0)));

    // Offset the sample point along the surface normal to fight acne at
    // grazing angles.
    vec3 biasedWorld = worldPos + normal * normalBias;

    float visibility = 1.0;
    if (u_shadowType[slot] == 2) {
        vec3 toFragment = biasedWorld - u_shadowLightPos[slot];
        float distance = length(toFragment);
        vec3 dir = distance > 0.0001 ? toFragment / distance : vec3(0.0, 0.0, 1.0);
        float nearPlane = u_shadowNearFar[slot].x;
        float farPlane = u_shadowNearFar[slot].y;
        // Each cube face is a 90-degree projection looking down one axis, so the
        // stored depth is measured along that face axis, not along the ray.
        vec3 adir = abs(dir);
        float faceDistance = distance * max(adir.x, max(adir.y, adir.z));
        float currentDepth =
            window_depth_from_distance(faceDistance, nearPlane, farPlane) - bias;
        visibility = shadow_cube(slot, dir, currentDepth, texel, softness);
    } else {
        vec4 clip = u_shadowMatrix[slot] * vec4(biasedWorld, 1.0);
        if (clip.w <= 0.0) return 1.0;
        vec3 proj = clip.xyz / clip.w;
        proj = proj * 0.5 + 0.5;
        if (proj.z <= 0.0 || proj.z >= 1.0 ||
            proj.x < 0.0 || proj.x > 1.0 ||
            proj.y < 0.0 || proj.y > 1.0) {
            return 1.0;
        }
        proj.z -= bias;
        visibility = shadow_2d(slot, proj, texel, softness);
    }

    return mix(1.0, visibility, strength);
}

void main() {
    vec4 albedoSample = u_albedoColor;
    if (u_hasAlbedoMap == 1) albedoSample *= texture(u_albedoMap, v_uv);
    if (u_renderMode == 1 && albedoSample.a < u_alphaCutoff) discard;

    vec3 N = normalize(v_normal);
    // Double-sided materials must flip the normal on back faces so both sides
    // receive correct lighting.
    if (u_twoSided == 1 && !gl_FrontFacing) N = -N;
    // Normal maps and screen-space derivatives are per-pixel techniques, so the
    // per-vertex path skips them.
    if (u_shadingModel == 0) N = getNormal(N);
    vec3 V = normalize(u_cameraPos - v_worldPos);
    float NdotV = max(dot(N, V), 0.0);

    float ao = 1.0;
    if (u_hasOcclusionMap == 1) {
        ao = mix(1.0, texture(u_occlusionMap, v_uv).r,
                 clamp(u_occlusionStrength, 0.0, 1.0));
    }

    vec3 result = vec3(0.0);

    if (u_shaderType == 3) { // Unlit
        result = albedoSample.rgb;
    } else if (u_shadingModel == 1) {
        // Per-vertex lighting was evaluated in the vertex shader. Shadows and
        // normal maps are intentionally omitted in this mode.
        if (u_shaderType == 0) {
            result = vec3(0.03 + 0.05 * max(N.y, 0.0)) * albedoSample.rgb * ao;
        } else {
            result = albedoSample.rgb * (0.20 + 0.10 * max(N.y, 0.0));
        }
        result += albedoSample.rgb * v_lightDiffuse + v_lightSpecular;
    } else {
        float metallic = clamp(u_metallic, 0.0, 1.0);
        float smoothness = clamp(u_smoothness, 0.0, 1.0);
        if (u_shaderType == 0 && u_hasMetallicMap == 1) {
            vec4 mm = texture(u_metallicMap, v_uv);
            metallic *= mm.r;
            smoothness *= mm.a;
        }
        float roughness = clamp(1.0 - smoothness, 0.04, 1.0);
        vec3 F0 = mix(vec3(0.04), albedoSample.rgb, metallic);

        // Ambient contribution is independent of the light count.
        if (u_shaderType == 0) {
            result = vec3(0.03 + 0.05 * max(N.y, 0.0)) * albedoSample.rgb * ao;
        } else {
            result = albedoSample.rgb * (0.20 + 0.10 * max(N.y, 0.0));
        }

        for (int i = 0; i < MAX_LIGHTS; ++i) {
            if (i >= u_lightCount) break;

            vec3 L;
            float attenuation = 1.0;

            if (u_lightType[i] == 0) { // Directional
                L = normalize(-u_lightDirection[i]);
            } else {
                vec3 toLight = u_lightPosition[i] - v_worldPos;
                float distance = length(toLight);
                L = toLight / max(distance, 0.0001);

                float range = max(u_lightRange[i], 0.0001);
                float d = clamp(distance / range, 0.0, 1.0);
                attenuation = (1.0 / (1.0 + distance * distance)) * (1.0 - d * d);
                attenuation = max(attenuation, 0.0);

                if (u_lightType[i] == 2) { // Spot
                    float cosAngle = dot(-L, normalize(u_lightDirection[i]));
                    attenuation *= smoothstep(cos(u_lightSpotOuter[i]),
                                              cos(u_lightSpotInner[i]),
                                              cosAngle);
                }
            }

            float NdotL = max(dot(N, L), 0.0);
            if (NdotL <= 0.0 || attenuation <= 0.0) continue;

            vec3 radiance = u_lightColor[i] * u_lightIntensity[i] * attenuation;
            radiance *= sampleShadow(i, v_worldPos, N, L);
            vec3 H = normalize(V + L);
            float NdotH = max(dot(N, H), 0.0);
            float VdotH = max(dot(V, H), 0.0);

            if (u_shaderType == 2) { // Diffuse (Lambert)
                result += albedoSample.rgb * NdotL * 0.9 * radiance;
            } else if (u_shaderType == 1) { // Specular setup
                vec3 specCol = u_specularColor.rgb;
                float gloss = u_glossiness;
                if (u_hasSpecularMap == 1) {
                    vec4 sm = texture(u_specularMap, v_uv);
                    specCol *= sm.rgb;
                    gloss *= sm.a;
                }
                float shininess = mix(8.0, 256.0, clamp(gloss, 0.0, 1.0));
                float spec = pow(NdotH, shininess);
                result += albedoSample.rgb * NdotL * 0.9 * radiance;
                result += specCol * spec * NdotL * radiance;
            } else { // Standard PBR
                float D = D_GGX(NdotH, roughness);
                float G = G_Smith(NdotV, NdotL, roughness);
                vec3 F = F_Schlick(VdotH, F0);
                vec3 spec = (D * G * F) / max(4.0 * NdotV * NdotL, 0.0001);
                vec3 kS = F;
                vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);
                result += (kD * albedoSample.rgb / PI + spec) * radiance * NdotL * ao;
            }
        }
    }

    vec3 emission = u_emissionColor * u_emissionIntensity;
    if (u_hasEmissionMap == 1) emission *= texture(u_emissionMap, v_uv).rgb;
    result += emission;

    fragColor = vec4(result, albedoSample.a);
}
