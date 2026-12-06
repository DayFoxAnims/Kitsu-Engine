#version 330 core

in vec2 v_uv;

uniform sampler2D u_texture;
uniform vec4 u_color;

out vec4 FragColor;

void main() {
    vec4 texel = texture(u_texture, v_uv);
    vec4 color = texel * u_color;
    if (color.a < 0.001) {
        discard;
    }
    FragColor = color;
}
