#include "gfx/mesh.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace kitsu {
namespace {

// 24 vertices (4 per face) so every face has a flat normal and clean UVs.
const Vertex kCubeVertices[] = {
    // +X
    {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    // -X
    {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
    {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
    {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
    // +Y
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
    {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
    {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
    {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
    // -Y
    {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
    {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
    {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
    {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
    // +Z
    {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
    {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
    // -Z
    {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
    {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
    {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
};

const u32 kCubeIndices[] = {
    0,  1,  2,  0,  2,  3,   // +X
    4,  5,  6,  4,  6,  7,   // -X
    8,  9,  10, 8,  10, 11,  // +Y
    12, 13, 14, 12, 14, 15,  // -Y
    16, 17, 18, 16, 18, 19,  // +Z
    20, 21, 22, 20, 22, 23,  // -Z
};

bool create_from_vectors(Mesh& mesh,
                         const std::vector<Vertex>& vertices,
                         const std::vector<u32>& indices) {
    return mesh_create(mesh,
                       vertices.data(),
                       (u32)vertices.size(),
                       indices.data(),
                       (u32)indices.size());
}

void add_cap(std::vector<Vertex>& vertices,
             std::vector<u32>& indices,
             f32 y,
             f32 radius,
             const Vec3& normal,
             int sectors,
             bool flip) {
    const u32 base = (u32)vertices.size();
    vertices.push_back({Vec3(0.0f, y, 0.0f), normal, Vec2(0.5f, 0.5f)});

    for (int j = 0; j <= sectors; ++j) {
        const f32 theta = (2.0f * kPi * (f32)j) / (f32)sectors;
        const f32 c = std::cos(theta);
        const f32 s = std::sin(theta);
        vertices.push_back({Vec3(radius * c, y, radius * s),
                            normal,
                            Vec2(0.5f + 0.5f * c, 0.5f + 0.5f * s)});
    }

    for (int j = 0; j < sectors; ++j) {
        const u32 a = base + 1 + (u32)j;
        const u32 b = a + 1;
        if (flip) {
            indices.push_back(base);
            indices.push_back(a);
            indices.push_back(b);
        } else {
            indices.push_back(base);
            indices.push_back(b);
            indices.push_back(a);
        }
    }
}

} // namespace

bool mesh_create(Mesh& mesh,
                 const Vertex* vertices,
                 u32 vertexCount,
                 const u32* indices,
                 u32 indexCount) {
    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glGenBuffers(1, &mesh.ebo);

    if (mesh.vao == 0 || mesh.vbo == 0 || mesh.ebo == 0) {
        mesh_destroy(mesh);
        return false;
    }

    glBindVertexArray(mesh.vao);

    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 (GLsizeiptr)(vertexCount * sizeof(Vertex)),
                 vertices,
                 GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 (GLsizeiptr)(indexCount * sizeof(u32)),
                 indices,
                 GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,
                          3,
                          GL_FLOAT,
                          GL_FALSE,
                          (GLsizei)sizeof(Vertex),
                          (void*)offsetof(Vertex, position));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,
                          3,
                          GL_FLOAT,
                          GL_FALSE,
                          (GLsizei)sizeof(Vertex),
                          (void*)offsetof(Vertex, normal));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2,
                          2,
                          GL_FLOAT,
                          GL_FALSE,
                          (GLsizei)sizeof(Vertex),
                          (void*)offsetof(Vertex, uv));

    glBindVertexArray(0);
    mesh.indexCount = (GLsizei)indexCount;
    return true;
}

bool mesh_create_cube(Mesh& mesh) {
    return mesh_create(mesh,
                       kCubeVertices,
                       (u32)(sizeof(kCubeVertices) / sizeof(kCubeVertices[0])),
                       kCubeIndices,
                       (u32)(sizeof(kCubeIndices) / sizeof(kCubeIndices[0])));
}

bool mesh_create_sphere(Mesh& mesh) {
    constexpr int stacks = 32;
    constexpr int sectors = 48;

    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    vertices.reserve((size_t)(stacks + 1) * (sectors + 1));
    indices.reserve((size_t)stacks * sectors * 6);

    for (int i = 0; i <= stacks; ++i) {
        const f32 v = (f32)i / (f32)stacks;
        const f32 phi = kPi * v;
        const f32 y = std::cos(phi) * 0.5f;
        const f32 ring = std::sin(phi) * 0.5f;

        for (int j = 0; j <= sectors; ++j) {
            const f32 u = (f32)j / (f32)sectors;
            const f32 theta = 2.0f * kPi * u;
            const Vec3 position(ring * std::cos(theta), y, ring * std::sin(theta));
            const Vec3 normal = glm::normalize(position);
            vertices.push_back({position, normal, Vec2(u, v)});
        }
    }

    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < sectors; ++j) {
            const u32 a = (u32)(i * (sectors + 1) + j);
            const u32 b = a + 1;
            const u32 c = a + (u32)(sectors + 1);
            const u32 d = c + 1;
            indices.push_back(a); indices.push_back(b); indices.push_back(c);
            indices.push_back(b); indices.push_back(d); indices.push_back(c);
        }
    }

    return create_from_vectors(mesh, vertices, indices);
}

bool mesh_create_plane(Mesh& mesh) {
    const Vec3 normal(0.0f, 1.0f, 0.0f);
    const std::vector<Vertex> vertices = {
        {{-0.5f, 0.0f, -0.5f}, normal, {0.0f, 0.0f}},
        {{-0.5f, 0.0f, 0.5f}, normal, {0.0f, 1.0f}},
        {{0.5f, 0.0f, 0.5f}, normal, {1.0f, 1.0f}},
        {{0.5f, 0.0f, -0.5f}, normal, {1.0f, 0.0f}},
    };
    const std::vector<u32> indices = {0, 1, 2, 0, 2, 3};
    return create_from_vectors(mesh, vertices, indices);
}

bool mesh_create_cylinder(Mesh& mesh) {
    constexpr int sectors = 48;
    constexpr f32 radius = 0.5f;

    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    vertices.reserve((size_t)(sectors + 1) * 2 + (size_t)(sectors + 2) * 2);

    // Side wall.
    for (int i = 0; i < 2; ++i) {
        const f32 y = i == 0 ? -0.5f : 0.5f;
        for (int j = 0; j <= sectors; ++j) {
            const f32 u = (f32)j / (f32)sectors;
            const f32 theta = 2.0f * kPi * u;
            const f32 c = std::cos(theta);
            const f32 s = std::sin(theta);
            vertices.push_back({Vec3(radius * c, y, radius * s),
                                Vec3(c, 0.0f, s),
                                Vec2(u, (f32)i)});
        }
    }

    for (int j = 0; j < sectors; ++j) {
        const u32 a = (u32)j;
        const u32 b = a + 1;
        const u32 c = a + (u32)(sectors + 1);
        const u32 d = c + 1;
        indices.push_back(a); indices.push_back(c); indices.push_back(b);
        indices.push_back(b); indices.push_back(c); indices.push_back(d);
    }

    add_cap(vertices, indices, 0.5f, radius, Vec3(0.0f, 1.0f, 0.0f), sectors, false);
    add_cap(vertices, indices, -0.5f, radius, Vec3(0.0f, -1.0f, 0.0f), sectors, true);

    return create_from_vectors(mesh, vertices, indices);
}

bool mesh_create_cone(Mesh& mesh) {
    constexpr int sectors = 48;
    constexpr f32 radius = 0.5f;

    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    vertices.reserve((size_t)(sectors + 1) * 2 + (size_t)(sectors + 2));

    // Side wall: base ring plus a duplicated apex ring so each apex vertex can
    // carry the normal of its side.
    for (int i = 0; i < 2; ++i) {
        const f32 y = i == 0 ? -0.5f : 0.5f;
        const f32 ring = i == 0 ? radius : 0.0f;
        for (int j = 0; j <= sectors; ++j) {
            const f32 u = (f32)j / (f32)sectors;
            const f32 theta = 2.0f * kPi * u;
            const f32 c = std::cos(theta);
            const f32 s = std::sin(theta);
            const Vec3 normal = glm::normalize(Vec3(c, radius, s));
            vertices.push_back({Vec3(ring * c, y, ring * s),
                                normal,
                                Vec2(u, (f32)i)});
        }
    }

    for (int j = 0; j < sectors; ++j) {
        const u32 a = (u32)j;
        const u32 b = a + 1;
        const u32 c = a + (u32)(sectors + 1);
        const u32 d = c + 1;
        indices.push_back(a); indices.push_back(c); indices.push_back(b);
        indices.push_back(b); indices.push_back(c); indices.push_back(d);
    }

    add_cap(vertices, indices, -0.5f, radius, Vec3(0.0f, -1.0f, 0.0f), sectors, true);

    return create_from_vectors(mesh, vertices, indices);
}

bool mesh_create_capsule(Mesh& mesh) {
    constexpr int sectors = 32;
    constexpr int capStacks = 8;
    constexpr int cylinderStacks = 2;
    constexpr f32 radius = 0.35f;
    constexpr f32 halfHeight = 0.15f;

    struct Ring {
        f32 y;
        f32 radius;
        f32 normalY;
        f32 normalR;
    };

    std::vector<Ring> rings;
    rings.reserve((size_t)capStacks * 2 + cylinderStacks + 2);

    // Top hemisphere (pole -> equator).
    for (int k = 0; k <= capStacks; ++k) {
        const f32 a = (kPi * 0.5f) * (f32)k / (f32)capStacks;
        rings.push_back({halfHeight + radius * std::cos(a),
                         radius * std::sin(a),
                         std::cos(a),
                         std::sin(a)});
    }
    // Cylindrical middle (top equator already present).
    for (int k = 1; k <= cylinderStacks; ++k) {
        const f32 t = (f32)k / (f32)cylinderStacks;
        rings.push_back({halfHeight - 2.0f * halfHeight * t,
                         radius,
                         0.0f,
                         1.0f});
    }
    // Bottom hemisphere (equator already present -> pole).
    for (int k = 1; k <= capStacks; ++k) {
        const f32 a = (kPi * 0.5f) * (f32)k / (f32)capStacks;
        rings.push_back({-halfHeight - radius * std::sin(a),
                         radius * std::cos(a),
                         -std::sin(a),
                         std::cos(a)});
    }

    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    vertices.reserve(rings.size() * (size_t)(sectors + 1));
    indices.reserve((rings.size() - 1) * (size_t)sectors * 6);

    for (size_t i = 0; i < rings.size(); ++i) {
        const f32 v = (f32)i / (f32)(rings.size() - 1);
        for (int j = 0; j <= sectors; ++j) {
            const f32 u = (f32)j / (f32)sectors;
            const f32 theta = 2.0f * kPi * u;
            const f32 c = std::cos(theta);
            const f32 s = std::sin(theta);
            vertices.push_back({
                Vec3(rings[i].radius * c, rings[i].y, rings[i].radius * s),
                glm::normalize(Vec3(rings[i].normalR * c,
                                    rings[i].normalY,
                                    rings[i].normalR * s)),
                Vec2(u, v)});
        }
    }

    const int stride = sectors + 1;
    for (size_t i = 0; i + 1 < rings.size(); ++i) {
        for (int j = 0; j < sectors; ++j) {
            const u32 a = (u32)((int)i * stride + j);
            const u32 b = a + 1;
            const u32 c = a + (u32)stride;
            const u32 d = c + 1;
            indices.push_back(a); indices.push_back(b); indices.push_back(c);
            indices.push_back(b); indices.push_back(d); indices.push_back(c);
        }
    }

    return create_from_vectors(mesh, vertices, indices);
}

bool mesh_create_torus(Mesh& mesh) {
    constexpr int ringSegments = 48;
    constexpr int tubeSegments = 24;
    constexpr f32 majorRadius = 0.35f;
    constexpr f32 minorRadius = 0.15f;

    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    vertices.reserve((size_t)(ringSegments + 1) * (tubeSegments + 1));
    indices.reserve((size_t)ringSegments * tubeSegments * 6);

    for (int i = 0; i <= ringSegments; ++i) {
        const f32 v = (f32)i / (f32)ringSegments;
        const f32 phi = 2.0f * kPi * v;
        const f32 cosPhi = std::cos(phi);
        const f32 sinPhi = std::sin(phi);
        const f32 tubeCenter = majorRadius + minorRadius * cosPhi;

        for (int j = 0; j <= tubeSegments; ++j) {
            const f32 u = (f32)j / (f32)tubeSegments;
            const f32 theta = 2.0f * kPi * u;
            const f32 cosTheta = std::cos(theta);
            const f32 sinTheta = std::sin(theta);

            const Vec3 position(tubeCenter * cosTheta,
                                minorRadius * sinPhi,
                                tubeCenter * sinTheta);
            const Vec3 normal(cosPhi * cosTheta,
                              sinPhi,
                              cosPhi * sinTheta);
            vertices.push_back({position, normal, Vec2(u, v)});
        }
    }

    const int stride = tubeSegments + 1;
    for (int i = 0; i < ringSegments; ++i) {
        for (int j = 0; j < tubeSegments; ++j) {
            const u32 a = (u32)(i * stride + j);
            const u32 b = a + 1;
            const u32 c = a + (u32)stride;
            const u32 d = c + 1;
            indices.push_back(a); indices.push_back(c); indices.push_back(b);
            indices.push_back(b); indices.push_back(c); indices.push_back(d);
        }
    }

    return create_from_vectors(mesh, vertices, indices);
}

void mesh_destroy(Mesh& mesh) {
    if (mesh.ebo != 0) {
        glDeleteBuffers(1, &mesh.ebo);
        mesh.ebo = 0;
    }
    if (mesh.vbo != 0) {
        glDeleteBuffers(1, &mesh.vbo);
        mesh.vbo = 0;
    }
    if (mesh.vao != 0) {
        glDeleteVertexArrays(1, &mesh.vao);
        mesh.vao = 0;
    }
    mesh.indexCount = 0;
}

void mesh_draw(const Mesh& mesh) {
    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
}

} // namespace kitsu
