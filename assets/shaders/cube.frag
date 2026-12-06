#version 330 core

in vec3 v_worldPos;
in vec3 v_normal;

uniform vec3 u_cameraPos;
uniform vec3 u_lightDir;
uniform vec3 u_baseColor;

out vec4 fragColor;

void main() {
    vec3 normal = normalize(v_normal);
    vec3 lightDir = normalize(u_lightDir);
    vec3 viewDir = normalize(u_cameraPos - v_worldPos);
    vec3 halfDir = normalize(lightDir + viewDir);

    float diffuse = max(dot(normal, lightDir), 0.0);
    float specular = pow(max(dot(normal, halfDir), 0.0), 48.0) * 0.18;
    float ambient = 0.22 + 0.10 * max(normal.y, 0.0);
    float fresnel = pow(1.0 - max(dot(normal, viewDir), 0.0), 3.0) * 0.08;

    vec3 color = u_baseColor * (ambient + diffuse * 0.85);
    color += vec3(specular + fresnel);

    fragColor = vec4(color, 1.0);
}
