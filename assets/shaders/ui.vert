#version 330 core

layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in vec4 a_params; // x: mode (0 tex, 1 shape, 2 text), yz: size, w: radius
layout(location = 4) in vec4 a_border; // rgb: border color, a: border width

uniform mat4 u_viewProj;
uniform mat4 u_model;

out vec2 v_uv;
out vec4 v_color;
out vec4 v_params;
out vec4 v_border;

void main() {
    gl_Position = u_viewProj * u_model * vec4(a_position, 0.0, 1.0);
    v_uv = a_uv;
    v_color = a_color;
    v_params = a_params;
    v_border = a_border;
}
