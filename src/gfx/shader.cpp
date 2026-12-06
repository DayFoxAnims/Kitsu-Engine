#include "gfx/shader.h"

#include "core/asset_pack.h"
#include "core/log.h"

#include <cstdio>
#include <vector>

namespace kitsu {
namespace {

bool read_text_file(const std::string& path, std::string& out) {
    if (const AssetPack* pack = assets_embedded()) {
        const std::string key = asset_pack_normalize_key(path);
        if (asset_pack_read_text(*pack, key, out)) return true;
    }

    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) return false;

    if (std::fseek(file, 0, SEEK_END) != 0) {
        std::fclose(file);
        return false;
    }
    const long size = std::ftell(file);
    if (size < 0) {
        std::fclose(file);
        return false;
    }
    std::fseek(file, 0, SEEK_SET);

    out.resize((usize)size);
    const usize read = std::fread(out.data(), 1, (usize)size, file);
    std::fclose(file);
    out.resize(read);
    return true;
}

GLuint compile_stage(GLenum stage, const std::string& source, const std::string& path) {
    const GLuint shader = glCreateShader(stage);
    if (shader == 0) {
        log::error("glCreateShader fallo para %s", path.c_str());
        return 0;
    }

    const char* sourcePtr = source.c_str();
    glShaderSource(shader, 1, &sourcePtr, nullptr);
    glCompileShader(shader);

    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> message((usize)(length > 1 ? length : 1), '\0');
        glGetShaderInfoLog(shader, (GLsizei)message.size(), nullptr, message.data());
        log::error("Error compilando %s:\n%s", path.c_str(), message.data());
        glDeleteShader(shader);
        return 0;
    }

    return shader;
}

} // namespace

bool shader_load(Shader& shader, const std::string& vertexPath, const std::string& fragmentPath) {
    std::string vertexSource;
    std::string fragmentSource;

    if (!read_text_file(vertexPath, vertexSource)) {
        log::error("No se pudo leer el shader: %s", vertexPath.c_str());
        return false;
    }
    if (!read_text_file(fragmentPath, fragmentSource)) {
        log::error("No se pudo leer el shader: %s", fragmentPath.c_str());
        return false;
    }

    const GLuint vertex = compile_stage(GL_VERTEX_SHADER, vertexSource, vertexPath);
    if (vertex == 0) {
        return false;
    }

    const GLuint fragment = compile_stage(GL_FRAGMENT_SHADER, fragmentSource, fragmentPath);
    if (fragment == 0) {
        glDeleteShader(vertex);
        return false;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);

    glDetachShader(program, vertex);
    glDetachShader(program, fragment);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint status = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (status == GL_FALSE) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> message((usize)(length > 1 ? length : 1), '\0');
        glGetProgramInfoLog(program, (GLsizei)message.size(), nullptr, message.data());
        log::error("Error enlazando %s + %s:\n%s",
                   vertexPath.c_str(), fragmentPath.c_str(), message.data());
        glDeleteProgram(program);
        return false;
    }

    if (shader.program != 0) {
        glDeleteProgram(shader.program);
    }

    shader.program = program;
    shader.vertexPath = vertexPath;
    shader.fragmentPath = fragmentPath;
    log::info("Shader listo: %s + %s", vertexPath.c_str(), fragmentPath.c_str());
    return true;
}

void shader_reload(Shader& shader) {
    if (shader.vertexPath.empty() || shader.fragmentPath.empty()) {
        log::warn("shader_reload: el shader no tiene rutas guardadas");
        return;
    }
    shader_load(shader, shader.vertexPath, shader.fragmentPath);
}

void shader_destroy(Shader& shader) {
    if (shader.program != 0) {
        glDeleteProgram(shader.program);
        shader.program = 0;
    }
}

void shader_bind(const Shader& shader) {
    glUseProgram(shader.program);
}

GLint shader_uniform(const Shader& shader, const char* name) {
    return glGetUniformLocation(shader.program, name);
}

} // namespace kitsu
