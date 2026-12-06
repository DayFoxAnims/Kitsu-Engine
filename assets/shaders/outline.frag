#version 330 core

out vec4 out_color;

uniform vec3 u_outlineColor;

void main() {
    out_color = vec4(u_outlineColor, 1.0);
}
