#include "gfx/sprite_renderer.h"

#include "core/log.h"
#include "gfx/texture.h"
#include "platform/paths.h"
#include "scene/scene.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace kitsu {
namespace {

struct SpriteVertex {
    Vec3 position;
    Vec2 uv;
};

const SpriteVertex kQuadVertices[] = {
    {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f}},
    {{ 0.5f, -0.5f, 0.0f}, {1.0f, 0.0f}},
    {{ 0.5f,  0.5f, 0.0f}, {1.0f, 1.0f}},
    {{-0.5f,  0.5f, 0.0f}, {0.0f, 1.0f}},
};

const u32 kQuadIndices[] = {0, 1, 2, 0, 2, 3};

struct SpriteItem {
    const SpriteRenderer* sprite = nullptr;
    const WorldTransform* world = nullptr;
    int sortingLayer = 0;
    int orderInLayer = 0;
    u32 tie = 0;
};

} // namespace

bool sprite_pass_init(SpritePass& pass) {
    const std::string dir = assets_dir() + "shaders/";
    if (!shader_load(pass.shader, dir + "sprite.vert", dir + "sprite.frag")) {
        log::error("No se pudo cargar el shader de sprites");
        return false;
    }

    pass.uViewProj = shader_uniform(pass.shader, "u_viewProj");
    pass.uModel = shader_uniform(pass.shader, "u_model");
    pass.uColor = shader_uniform(pass.shader, "u_color");
    pass.uTexture = shader_uniform(pass.shader, "u_texture");
    if (pass.uViewProj < 0 || pass.uModel < 0 || pass.uColor < 0 ||
        pass.uTexture < 0) {
        log::error("Faltan uniforms en el shader de sprites");
        shader_destroy(pass.shader);
        return false;
    }

    glGenVertexArrays(1, &pass.vao);
    glGenBuffers(1, &pass.vbo);
    glGenBuffers(1, &pass.ebo);

    glBindVertexArray(pass.vao);
    glBindBuffer(GL_ARRAY_BUFFER, pass.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices,
                 GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, pass.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kQuadIndices), kQuadIndices,
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SpriteVertex),
                          (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SpriteVertex),
                          (void*)(3 * sizeof(f32)));
    glBindVertexArray(0);

    pass.ready = true;
    return true;
}

void sprite_pass_destroy(SpritePass& pass) {
    if (pass.ebo != 0) { glDeleteBuffers(1, &pass.ebo); pass.ebo = 0; }
    if (pass.vbo != 0) { glDeleteBuffers(1, &pass.vbo); pass.vbo = 0; }
    if (pass.vao != 0) { glDeleteVertexArrays(1, &pass.vao); pass.vao = 0; }
    shader_destroy(pass.shader);
    pass.ready = false;
}

void sprite_pass_reload(SpritePass& pass) {
    if (!pass.ready) return;
    shader_reload(pass.shader);
    pass.uViewProj = shader_uniform(pass.shader, "u_viewProj");
    pass.uModel = shader_uniform(pass.shader, "u_model");
    pass.uColor = shader_uniform(pass.shader, "u_color");
    pass.uTexture = shader_uniform(pass.shader, "u_texture");
}

void sprite_pass_draw(SpritePass& pass,
                      const Scene& scene,
                      const Mat4& viewProj,
                      TextureCache& textures) {
    if (!pass.ready) return;

    std::vector<SpriteItem> items;
    auto view =
        scene.registry().view<SpriteRenderer, WorldTransform, Visibility>();
    view.each([&](entt::entity entity,
                  const SpriteRenderer& sprite,
                  const WorldTransform& world,
                  const Visibility& visibility) {
        if (!visibility.visible) return;
        SpriteItem item;
        item.sprite = &sprite;
        item.world = &world;
        item.sortingLayer = sprite.sortingLayer;
        item.orderInLayer = sprite.orderInLayer;
        item.tie = (u32)entt::to_integral(entity);
        items.push_back(item);
    });

    if (items.empty()) return;

    std::stable_sort(items.begin(), items.end(),
                     [](const SpriteItem& left, const SpriteItem& right) {
                         if (left.sortingLayer != right.sortingLayer)
                             return left.sortingLayer < right.sortingLayer;
                         if (left.orderInLayer != right.orderInLayer)
                             return left.orderInLayer < right.orderInLayer;
                         return left.tie < right.tie;
                     });

    shader_bind(pass.shader);
    glUniformMatrix4fv(pass.uViewProj, 1, GL_FALSE,
                       glm::value_ptr(viewProj));
    glUniform1i(pass.uTexture, 0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(pass.vao);

    for (const SpriteItem& item : items) {
        const SpriteRenderer& sprite = *item.sprite;
        TextureRef ref;
        ref.path = sprite.texturePath;
        ref.filter = sprite.filter;
        ref.wrap = sprite.wrap;
        const GLuint texture = textures.get(ref);
        glBindTexture(GL_TEXTURE_2D, texture);

        const Mat4 model = sprite_model_matrix(item.world->matrix, sprite);
        const bool mirrored = glm::determinant(Mat3(model)) < 0.0f;
        glFrontFace(mirrored ? GL_CW : GL_CCW);
        if (sprite.cull == CullMode::None) {
            glDisable(GL_CULL_FACE);
        } else {
            glEnable(GL_CULL_FACE);
            glCullFace(sprite.cull == CullMode::Front ? GL_FRONT : GL_BACK);
        }
        glUniformMatrix4fv(pass.uModel, 1, GL_FALSE,
                           glm::value_ptr(model));
        glUniform4f(pass.uColor, sprite.color.r, sprite.color.g,
                    sprite.color.b, sprite.color.w);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    }

    glBindVertexArray(0);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
}

} // namespace kitsu
