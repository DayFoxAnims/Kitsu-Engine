#pragma once

#include "core/math.h"
#include "core/types.h"
#include "gfx/gl.h"

namespace kitsu {

struct Vertex {
    Vec3 position;
    Vec3 normal;
    Vec2 uv;
};

struct Mesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;
};

bool mesh_create(Mesh& mesh,
                 const Vertex* vertices,
                 u32 vertexCount,
                 const u32* indices,
                 u32 indexCount);

bool mesh_create_cube(Mesh& mesh);
bool mesh_create_sphere(Mesh& mesh);
bool mesh_create_plane(Mesh& mesh);
bool mesh_create_cylinder(Mesh& mesh);
bool mesh_create_cone(Mesh& mesh);
bool mesh_create_capsule(Mesh& mesh);
bool mesh_create_torus(Mesh& mesh);

void mesh_destroy(Mesh& mesh);
void mesh_draw(const Mesh& mesh);

} // namespace kitsu
