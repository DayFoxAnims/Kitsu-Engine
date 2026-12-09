#version 330 core

in vec2 v_uv;
in vec4 v_color;
in vec4 v_params;
in vec4 v_border;

uniform sampler2D u_texture;

out vec4 FragColor;

void main() {
    int mode = int(v_params.x + 0.5);

    if (mode == 2) {
        // Text: the font atlas stores coverage in the red channel.
        float coverage = texture(u_texture, v_uv).r;
        FragColor = vec4(v_color.rgb, v_color.a * coverage);
        return;
    }

    if (mode == 1) {
        // Rounded box SDF with an optional inner border.
        vec2 size = max(v_params.yz, vec2(0.0001));
        float radius = min(v_params.w, min(size.x, size.y) * 0.5);
        vec2 p = (v_uv - 0.5) * size;
        vec2 halfSize = size * 0.5;
        vec2 q = abs(p) - (halfSize - vec2(radius));
        float d = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
        float aa = max(fwidth(d), 0.0001) * 0.75;
        float fill = 1.0 - smoothstep(-aa, aa, d);
        float borderWidth = v_border.a;
        float inner = 1.0 - smoothstep(-aa, aa, d + borderWidth);
        float ring = clamp(fill - inner, 0.0, 1.0);
        vec3 rgb = mix(v_color.rgb, v_border.rgb, ring);
        FragColor = vec4(rgb, v_color.a * fill);
        return;
    }

    vec4 texel = texture(u_texture, v_uv);
    FragColor = texel * v_color;
}
