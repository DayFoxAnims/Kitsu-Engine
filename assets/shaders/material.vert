#version 330 core

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;

uniform mat4 u_viewProj;
uniform mat4 u_model;
uniform mat3 u_normalMatrix;
uniform vec2 u_tiling;
uniform vec2 u_offset;

// Lighting is evaluated here when the material uses per-vertex shading. The
// same uniform names are linked with the fragment shader so there is a single
// set of values for both stages.
const int MAX_LIGHTS = 8;
uniform int u_shadingModel; // 0 per-pixel, 1 per-vertex
uniform int u_shaderType;   // 0 Standard,1 Specular,2 Diffuse,3 Unlit
uniform vec3 u_cameraPos;
uniform vec4 u_albedoColor;
uniform float u_metallic;
uniform float u_smoothness;
uniform float u_glossiness;
uniform vec4 u_specularColor;
uniform int u_lightCount;
uniform int u_lightType[MAX_LIGHTS];
uniform vec3 u_lightPosition[MAX_LIGHTS];
uniform vec3 u_lightDirection[MAX_LIGHTS];
uniform vec3 u_lightColor[MAX_LIGHTS];
uniform float u_lightIntensity[MAX_LIGHTS];
uniform float u_lightRange[MAX_LIGHTS];
uniform float u_lightSpotInner[MAX_LIGHTS];
uniform float u_lightSpotOuter[MAX_LIGHTS];

out vec3 v_worldPos;
out vec3 v_normal;
out vec2 v_uv;
out vec3 v_lightDiffuse;
out vec3 v_lightSpecular;

void main() {
    vec4 world = u_model * vec4(a_position, 1.0);
    v_worldPos = world.xyz;
    v_normal = normalize(u_normalMatrix * a_normal);
    v_uv = a_uv * u_tiling + u_offset;
    gl_Position = u_viewProj * world;

    v_lightDiffuse = vec3(0.0);
    v_lightSpecular = vec3(0.0);

    if (u_shadingModel == 1 && u_shaderType != 3) {
        vec3 N = normalize(v_normal);
        vec3 V = normalize(u_cameraPos - world.xyz);
        float metallic = clamp(u_metallic, 0.0, 1.0);
        float gloss = (u_shaderType == 1) ? u_glossiness : u_smoothness;
        float shininess = mix(8.0, 256.0, clamp(gloss, 0.0, 1.0));
        vec3 F0 = (u_shaderType == 1)
                      ? u_specularColor.rgb
                      : mix(vec3(0.04), u_albedoColor.rgb, metallic);

        for (int i = 0; i < MAX_LIGHTS; ++i) {
            if (i >= u_lightCount) break;

            vec3 L;
            float attenuation = 1.0;
            if (u_lightType[i] == 0) {
                L = normalize(-u_lightDirection[i]);
            } else {
                vec3 toLight = u_lightPosition[i] - world.xyz;
                float distance = length(toLight);
                L = toLight / max(distance, 0.0001);

                float range = max(u_lightRange[i], 0.0001);
                float d = clamp(distance / range, 0.0, 1.0);
                attenuation = (1.0 / (1.0 + distance * distance)) * (1.0 - d * d);
                attenuation = max(attenuation, 0.0);

                if (u_lightType[i] == 2) {
                    float cosAngle = dot(-L, normalize(u_lightDirection[i]));
                    attenuation *= smoothstep(cos(u_lightSpotOuter[i]),
                                              cos(u_lightSpotInner[i]),
                                              cosAngle);
                }
            }

            float NdotL = max(dot(N, L), 0.0);
            if (NdotL <= 0.0 || attenuation <= 0.0) continue;

            vec3 radiance = u_lightColor[i] * u_lightIntensity[i] * attenuation;
            v_lightDiffuse += radiance * NdotL;

            if (u_shaderType != 2) {
                vec3 H = normalize(V + L);
                float NdotH = max(dot(N, H), 0.0);
                float spec = pow(NdotH, shininess);
                v_lightSpecular += radiance * NdotL * spec * F0;
            }
        }
    }
}
