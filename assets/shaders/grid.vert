#version 330 core

uniform mat4 u_invViewProj;

out vec3 v_near;
out vec3 v_far;

vec3 unproject(vec2 ndc, float z) {
    vec4 point = u_invViewProj * vec4(ndc, z, 1.0);
    return point.xyz / point.w;
}

void main() {
    // Fullscreen triangle generated from gl_VertexID: (-1,-1), (3,-1), (-1,3).
    vec2 ndc = vec2(
        float((gl_VertexID << 1) & 2),
        float(gl_VertexID & 2)
    ) * 2.0 - 1.0;

    gl_Position = vec4(ndc, 0.0, 1.0);
    v_near = unproject(ndc, -1.0);
    v_far = unproject(ndc, 1.0);
}
