#pragma once

#include "core/types.h"
#include "gfx/gl.h"

#include <string>

namespace kitsu {

struct Shader {
    GLuint program = 0;
    std::string vertexPath;
    std::string fragmentPath;
};

// Compiles a vertex/fragment pair. On failure the previous program is kept.
bool shader_load(Shader& shader, const std::string& vertexPath, const std::string& fragmentPath);
void shader_reload(Shader& shader);
void shader_destroy(Shader& shader);
void shader_bind(const Shader& shader);
GLint shader_uniform(const Shader& shader, const char* name);

} // namespace kitsu
