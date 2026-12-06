#version 330 core

layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;

uniform mat4 u_viewProj;
uniform mat4 u_model;
uniform float u_outline;

void main() {
    vec3 worldPosition = (u_model * vec4(a_position, 1.0)).xyz;
    vec3 worldNormal = normalize(mat3(u_model) * a_normal);
    vec3 expanded = worldPosition + worldNormal * u_outline;
    gl_Position = u_viewProj * vec4(expanded, 1.0);
}
