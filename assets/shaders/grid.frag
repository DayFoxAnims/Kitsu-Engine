#version 330 core

in vec3 v_near;
in vec3 v_far;

uniform mat4 u_viewProj;
uniform vec3 u_fadeCenter;
uniform vec2 u_resolution;
uniform vec2 u_fade; // x: fade start, y: fade end (world units)
uniform int u_plane; // 0 = XZ (3D), 1 = XY (2D)
uniform float u_cellSize; // world size of the smallest visible grid cell

out vec4 fragColor;

vec3 background(vec2 uv) {
    const vec3 bottom = vec3(0.070, 0.078, 0.090);
    const vec3 top = vec3(0.150, 0.165, 0.185);
    vec3 color = mix(bottom, top, smoothstep(0.0, 1.0, uv.y));
    vec2 p = uv * 2.0 - 1.0;
    color *= 1.0 - 0.16 * dot(p, p);
    return color;
}

float grid_alpha(vec2 worldPlane, float cellSize, float widthPx) {
    vec2 coord = worldPlane / cellSize;
    vec2 derivative = fwidth(coord);
    vec2 grid = abs(fract(coord - 0.5) - 0.5) / max(derivative, vec2(1e-6));
    float line = min(grid.x, grid.y);
    float alpha = 1.0 - smoothstep(0.0, widthPx, line);

    // Fade out when a cell covers less than a few pixels (kills moire).
    float pixelsPerCell = 1.0 / max(max(derivative.x, derivative.y), 1e-6);
    alpha *= smoothstep(1.0, 5.0, pixelsPerCell);
    return alpha;
}

float axis_alpha(float coordinate, float widthPx) {
    float derivative = max(fwidth(coordinate), 1e-6);
    float pixels = abs(coordinate) / derivative;
    return 1.0 - smoothstep(0.0, widthPx, pixels);
}

void main() {
    vec2 uv = gl_FragCoord.xy / u_resolution;
    vec3 bg = background(uv);

    vec3 ray = v_far - v_near;
    float t = 0.0;
    bool hitsPlane = false;
    if (u_plane == 1) {
        hitsPlane = abs(ray.z) > 1e-7;
        if (hitsPlane) {
            t = -v_near.z / ray.z;
            hitsPlane = t > 0.0;
        }
    } else {
        hitsPlane = abs(ray.y) > 1e-7;
        if (hitsPlane) {
            t = -v_near.y / ray.y;
            hitsPlane = t > 0.0;
        }
    }

    if (!hitsPlane) {
        fragColor = vec4(bg, 1.0);
        gl_FragDepth = 1.0;
        return;
    }

    vec3 world = v_near + t * ray;
    vec2 planeCoord = u_plane == 1 ? world.xy : world.xz;

    vec4 clip = u_viewProj * vec4(world, 1.0);
    float depth = 0.5 * (clip.z / clip.w) + 0.5;
    if (depth >= 1.0) {
        fragColor = vec4(bg, 1.0);
        gl_FragDepth = 1.0;
        return;
    }

    float distanceToCenter = length(world - u_fadeCenter);
    float fade = 1.0 - smoothstep(u_fade.x, u_fade.y, distanceToCenter);

    float minor = grid_alpha(planeCoord, u_cellSize, 1.0);
    float major = grid_alpha(planeCoord, u_cellSize * 10.0, 1.25);

    // The line on the first plane coordinate is always X (red). The other one
    // is Z (blue) on the XZ plane and Y (green) on the XY plane.
    float axisX = axis_alpha(planeCoord.y, 1.35);
    float axisOther = axis_alpha(planeCoord.x, 1.35);
    vec3 otherColor = u_plane == 1 ? vec3(0.30, 0.78, 0.38)
                                   : vec3(0.20, 0.45, 0.95);

    vec3 color = bg;
    color = mix(color, vec3(0.42), minor * 0.20 * fade);
    color = mix(color, vec3(0.62), major * 0.46 * fade);
    color = mix(color, vec3(0.88, 0.22, 0.24), axisX * fade);
    color = mix(color, otherColor, axisOther * fade);

    float coverage = max(max(minor * 0.20, major * 0.46),
                         max(axisX, axisOther)) * fade;

    fragColor = vec4(color, 1.0);
    gl_FragDepth = coverage > 0.004 ? depth : 1.0;
}
