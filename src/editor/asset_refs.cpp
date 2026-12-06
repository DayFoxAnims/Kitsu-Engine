#include "editor/asset_refs.h"

#include "core/log.h"
#include "scene/scene.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <vector>

namespace kitsu {
namespace {

using json = nlohmann::json;

std::string lower_extension(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    return ext;
}

std::filesystem::path absolute_normal(const std::filesystem::path& p,
                                      const std::filesystem::path& root) {
    std::filesystem::path result = p;
    if (!result.is_absolute()) result = root / result;
    return result.lexically_normal();
}

bool relative_without_parent(const std::filesystem::path& rel) {
    if (rel.empty()) return false;
    for (const std::filesystem::path& part : rel) {
        if (part == "..") return false;
    }
    return true;
}

// Returns `child` relative to `parent` when child is inside parent (or equal).
bool relative_under(const std::filesystem::path& child,
                    const std::filesystem::path& parent,
                    std::filesystem::path& outRel) {
    if (child == parent) {
        outRel = std::filesystem::path(".");
        return true;
    }
    std::filesystem::path rel = child.lexically_relative(parent);
    if (!relative_without_parent(rel)) return false;
    outRel = std::move(rel);
    return true;
}

std::string format_reference(const std::string& original,
                             const std::filesystem::path& mappedAbs,
                             const std::filesystem::path& projectRoot) {
    if (std::filesystem::path(original).is_absolute()) {
        return mappedAbs.generic_string();
    }

    const bool assets_style = original.rfind("assets/", 0) == 0;
    if (assets_style) {
        const std::filesystem::path rel = mappedAbs.lexically_relative(projectRoot);
        if (relative_without_parent(rel)) return rel.generic_string();
    }

    const bool bare_name = original.find('/') == std::string::npos &&
                           original.find('\\') == std::string::npos;
    if (bare_name) {
        const std::filesystem::path scriptsRel =
            mappedAbs.lexically_relative(projectRoot / "assets" / "scripts");
        if (relative_without_parent(scriptsRel)) return scriptsRel.generic_string();

        const std::filesystem::path assetsRel =
            mappedAbs.lexically_relative(projectRoot / "assets");
        if (relative_without_parent(assetsRel)) return assetsRel.generic_string();
    }

    const std::filesystem::path rootRel = mappedAbs.lexically_relative(projectRoot);
    if (relative_without_parent(rootRel)) return rootRel.generic_string();
    return mappedAbs.generic_string();
}

std::optional<std::string> rewrite_reference(const std::string& reference,
                                             const std::filesystem::path& oldAbs,
                                             const std::filesystem::path& newAbs,
                                             const std::filesystem::path& projectRoot) {
    if (reference.empty()) return std::nullopt;

    std::string normalized = reference;
    for (char& c : normalized) {
        if (c == '\\') c = '/';
    }
    const std::filesystem::path given(normalized);

    std::vector<std::filesystem::path> candidates;
    if (given.is_absolute()) {
        candidates.push_back(given.lexically_normal());
    } else {
        candidates.push_back((projectRoot / given).lexically_normal());
        if (projectRoot.has_parent_path()) {
            candidates.push_back((projectRoot.parent_path() / given).lexically_normal());
        }
        candidates.push_back((projectRoot / "assets" / given).lexically_normal());
        candidates.push_back((projectRoot / "assets" / "scripts" / given).lexically_normal());
    }

    for (const std::filesystem::path& candidate : candidates) {
        std::filesystem::path rel;
        if (!relative_under(candidate, oldAbs, rel)) continue;

        std::filesystem::path mapped = newAbs;
        if (rel != std::filesystem::path(".")) mapped /= rel;
        mapped = mapped.lexically_normal();

        std::string formatted = format_reference(normalized, mapped, projectRoot);
        if (formatted == reference) return std::nullopt;
        return formatted;
    }
    return std::nullopt;
}

bool rewrite_json(json& value,
                  const std::filesystem::path& oldAbs,
                  const std::filesystem::path& newAbs,
                  const std::filesystem::path& projectRoot) {
    bool changed = false;
    if (value.is_string()) {
        const std::string text = value.get<std::string>();
        if (const auto rewritten = rewrite_reference(text, oldAbs, newAbs, projectRoot)) {
            value = *rewritten;
            changed = true;
        }
    } else if (value.is_array()) {
        for (json& item : value) {
            changed |= rewrite_json(item, oldAbs, newAbs, projectRoot);
        }
    } else if (value.is_object()) {
        for (auto& item : value.items()) {
            changed |= rewrite_json(item.value(), oldAbs, newAbs, projectRoot);
        }
    }
    return changed;
}

bool remap_json_file(const std::filesystem::path& file,
                     const std::filesystem::path& oldAbs,
                     const std::filesystem::path& newAbs,
                     const std::filesystem::path& projectRoot) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) return false;

    std::ifstream input(file);
    if (!input.is_open()) return false;
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();

    if (!remap_json_text(text, projectRoot, oldAbs, newAbs)) return false;

    std::ofstream output(file);
    if (!output.is_open()) {
        log::warn("Referencias: no se pudo escribir %s", file.string().c_str());
        return false;
    }
    output << text;
    log::info("Referencias: actualizado %s", file.string().c_str());
    return true;
}

} // namespace

std::optional<std::string> remap_asset_reference(
    const std::string& reference,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath) {
    if (reference.empty()) return std::nullopt;
    const std::filesystem::path oldAbs = absolute_normal(oldPath, projectRoot);
    const std::filesystem::path newAbs = absolute_normal(newPath, projectRoot);
    if (oldAbs == newAbs) return std::nullopt;
    return rewrite_reference(reference, oldAbs, newAbs, projectRoot);
}

std::filesystem::path remap_asset_path(
    const std::filesystem::path& path,
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& oldPath,
    const std::filesystem::path& newPath) {
    if (path.empty()) return path;
    const std::filesystem::path oldAbs = absolute_normal(oldPath, projectRoot);
    const std::filesystem::path newAbs = absolute_normal(newPath, projectRoot);
    if (oldAbs == newAbs) return path;

    const std::filesystem::path pathAbs = absolute_normal(path, projectRoot);
    std::filesystem::path rel;
    if (!relative_under(pathAbs, oldAbs, rel)) return path;

    std::filesystem::path mapped = newAbs;
    if (rel != std::filesystem::path(".")) mapped /= rel;
    mapped = mapped.lexically_normal();

    if (path.is_absolute()) return mapped;
    const std::filesystem::path rootRel = mapped.lexically_relative(projectRoot);
    if (relative_without_parent(rootRel)) return rootRel;
    return mapped;
}

bool remap_json_text(std::string& jsonText,
                     const std::filesystem::path& projectRoot,
                     const std::filesystem::path& oldPath,
                     const std::filesystem::path& newPath) {
    if (jsonText.empty()) return false;

    json document = json::parse(jsonText, nullptr, false);
    if (document.is_discarded()) return false;

    const std::filesystem::path oldAbs = absolute_normal(oldPath, projectRoot);
    const std::filesystem::path newAbs = absolute_normal(newPath, projectRoot);
    if (oldAbs == newAbs) return false;

    if (!rewrite_json(document, oldAbs, newAbs, projectRoot)) return false;
    jsonText = document.dump(2);
    return true;
}

void remap_asset_files(const std::filesystem::path& projectRoot,
                       const std::filesystem::path& oldPath,
                       const std::filesystem::path& newPath) {
    if (projectRoot.empty()) return;

    const std::filesystem::path oldAbs = absolute_normal(oldPath, projectRoot);
    const std::filesystem::path newAbs = absolute_normal(newPath, projectRoot);
    if (oldAbs == newAbs) return;

    std::error_code ec;
    const std::filesystem::path assets = projectRoot / "assets";
    if (std::filesystem::is_directory(assets, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(assets, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) { ec.clear(); continue; }
            if (!it->is_regular_file(ec)) continue;
            const std::string ext = lower_extension(it->path());
            if (ext != ".kscene" && ext != ".kmat") continue;
            remap_json_file(it->path(), oldAbs, newAbs, projectRoot);
        }
    }

    remap_json_file(projectRoot / "project_settings.json", oldAbs, newAbs, projectRoot);

    if (std::filesystem::is_directory(projectRoot, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(projectRoot, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            if (lower_extension(entry.path()) != ".kproj") continue;
            remap_json_file(entry.path(), oldAbs, newAbs, projectRoot);
        }
    }
}

bool remap_scene_asset_references(Scene& scene,
                                  const std::filesystem::path& projectRoot,
                                  const std::filesystem::path& oldPath,
                                  const std::filesystem::path& newPath) {
    const std::filesystem::path oldAbs = absolute_normal(oldPath, projectRoot);
    const std::filesystem::path newAbs = absolute_normal(newPath, projectRoot);
    if (oldAbs == newAbs) return false;

    bool changed = false;
    entt::registry& registry = scene.registry();

    auto remap_texture = [&](TextureRef& texture) {
        if (texture.path.empty()) return;
        if (const auto rewritten =
                rewrite_reference(texture.path, oldAbs, newAbs, projectRoot)) {
            texture.path = *rewritten;
            changed = true;
        }
    };

    auto materials = registry.view<MaterialComponent>();
    for (auto [entity, material] : materials.each()) {
        (void)entity;
        for (MaterialSlot& slot : material.slots) {
            if (const auto rewritten =
                    rewrite_reference(slot.materialPath, oldAbs, newAbs, projectRoot)) {
                slot.materialPath = *rewritten;
                changed = true;
            }
            if (slot.local) {
                MaterialData& data = slot.data;
                remap_texture(data.albedoMap);
                remap_texture(data.metallicMap);
                remap_texture(data.normalMap);
                remap_texture(data.occlusionMap);
                remap_texture(data.emissionMap);
                remap_texture(data.specularMap);
            }
        }
    }

    auto sprites = registry.view<SpriteRenderer>();
    for (auto [entity, sprite] : sprites.each()) {
        (void)entity;
        if (const auto rewritten =
                rewrite_reference(sprite.texturePath, oldAbs, newAbs, projectRoot)) {
            sprite.texturePath = *rewritten;
            changed = true;
        }
    }

    auto scripts = registry.view<ScriptComponent>();
    for (auto [entity, script] : scripts.each()) {        (void)entity;
        if (const auto rewritten =
                rewrite_reference(script.scriptPath, oldAbs, newAbs, projectRoot)) {
            script.scriptPath = *rewritten;
            changed = true;
        }
        for (auto& [key, value] : script.overrides) {
            (void)key;
            if (value.type != ScriptFieldType::Asset) continue;
            if (std::string* text = std::get_if<std::string>(&value.data)) {
                if (const auto rewritten =
                        rewrite_reference(*text, oldAbs, newAbs, projectRoot)) {
                    *text = *rewritten;
                    changed = true;
                }
            }
        }
    }

    return changed;
}

} // namespace kitsu
