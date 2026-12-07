#include "scene/scene_serializer.h"

#include "core/asset_guid.h"
#include "core/log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <limits>

namespace kitsu {
namespace {

using json = nlohmann::json;

json vec3_to_json(const Vec3& v) { return json::array({v.x, v.y, v.z}); }
json vec4_to_json(const Vec4& v) { return json::array({v.x, v.y, v.z, v.w}); }
json quat_to_json(const Quat& q) { return json::array({q.w, q.x, q.y, q.z}); }

Vec3 vec3_from_json(const json& j, const Vec3& def = Vec3(0.0f)) {
    if (!j.is_array() || j.size() != 3) return def;
    return Vec3(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>());
}

Vec4 vec4_from_json(const json& j, const Vec4& def = Vec4(1.0f)) {
    if (!j.is_array() || j.size() != 4) return def;
    return Vec4(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(), j[3].get<f32>());
}

Quat quat_from_json(const json& j, const Quat& def = Quat(1.0f, 0.0f, 0.0f, 0.0f)) {
    if (!j.is_array() || j.size() != 4) return def;
    return Quat(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(), j[3].get<f32>());
}

} // namespace

std::filesystem::path project_default_scene_path(const ProjectInfo& project) {
    if (!project.defaultScene.empty()) {
        return project.rootDirectory / project.defaultScene;
    }
    return project.rootDirectory / "assets" / "scenes" / "main.kscene";
}

static void scene_build_json(const Scene& scene, json& j) {
    j["sceneVersion"] = 1;
    j["entities"] = json::array();

    const entt::registry& reg = scene.registry();

    // Serialize in stable hierarchy order. EnTT's storage order changes after
    // deletion and is reversed by iteration, so writing it directly made root
    // elements flip every time a scene was saved or restored.
    std::vector<entt::entity> entities;
    auto view = reg.view<ID, Name, Transform>();
    for (auto [entity, id, name, transform] : view.each()) {
        (void)id;
        (void)name;
        (void)transform;
        entities.push_back(entity);
    }
    const auto order_of = [&](entt::entity entity) {
        const Hierarchy* hierarchy = reg.try_get<Hierarchy>(entity);
        return hierarchy != nullptr ? hierarchy->order
                                    : std::numeric_limits<int>::max();
    };
    std::sort(entities.begin(), entities.end(),
              [&](entt::entity left, entt::entity right) {
                  const int leftOrder = order_of(left);
                  const int rightOrder = order_of(right);
                  if (leftOrder != rightOrder) return leftOrder < rightOrder;
                  return entt::to_integral(left) < entt::to_integral(right);
              });

    for (entt::entity entity : entities) {
        const ID* idPtr = reg.try_get<ID>(entity);
        const Name* namePtr = reg.try_get<Name>(entity);
        const Transform* transformPtr = reg.try_get<Transform>(entity);
        if (idPtr == nullptr || namePtr == nullptr || transformPtr == nullptr) {
            continue;
        }
        const ID& id = *idPtr;
        const Name& name = *namePtr;
        const Transform& transform = *transformPtr;

        json e;
        e["id"] = uuid_to_string(id.value);
        e["name"] = name.value;
        e["transform"] = {
            {"position", vec3_to_json(transform.position)},
            {"rotation", quat_to_json(transform.rotation)},
            {"scale", vec3_to_json(transform.scale)},
        };

        if (const auto* vis = reg.try_get<Visibility>(entity)) {
            e["visibility"] = {{"visible", vis->visible}};
        }
        if (const auto* mesh = reg.try_get<MeshRenderer>(entity)) {
            e["meshRenderer"] = {
                {"primitive", (u32)mesh->primitive},
                {"baseColor", vec4_to_json(mesh->baseColor)},
                {"castShadows", mesh->castShadows},
                {"receiveShadows", mesh->receiveShadows},
            };
        }
        if (const auto* mat = reg.try_get<MaterialComponent>(entity)) {
            json slots = json::array();
            for (const auto& s : mat->slots) {
                if (s.local) {
                    json localSlot;
                    localSlot["local"] = true;
                    localSlot["data"] = json::parse(
                        material_to_json_string(s.data), nullptr, false);
                    slots.push_back(std::move(localSlot));
                } else {
                    slots.push_back(asset_reference_to_guid(s.materialPath));
                }
            }
            e["material"] = {{"slots", slots}};
        }
        if (const auto* sprite = reg.try_get<SpriteRenderer>(entity)) {
            e["spriteRenderer"] = {
                {"texture", asset_reference_to_guid(sprite->texturePath)},
                {"color", vec4_to_json(sprite->color)},
                {"size", json::array({sprite->size.x, sprite->size.y})},
                {"pivot", json::array({sprite->pivot.x, sprite->pivot.y})},
                {"flipX", sprite->flipX},
                {"flipY", sprite->flipY},
                {"filter", (int)sprite->filter},
                {"wrap", (int)sprite->wrap},
                {"sortingLayer", sprite->sortingLayer},
                {"orderInLayer", sprite->orderInLayer},
                {"cull", material_cull_mode_name(sprite->cull)},
            };
        }
        if (const auto* cam = reg.try_get<CameraComponent>(entity)) {
            e["camera"] = {
                {"fovY", cam->fovY},
                {"nearPlane", cam->nearPlane},
                {"farPlane", cam->farPlane},
                {"primary", cam->primary},
                {"orthographic", cam->orthographic},
                {"orthoSize", cam->orthoSize},
            };
        }
        if (const auto* light = reg.try_get<LightComponent>(entity)) {
            e["light"] = {
                {"type", (int)light->type},
                {"color", vec3_to_json(light->color)},
                {"intensity", light->intensity},
                {"range", light->range},
                {"spotInner", light->spotInner},
                {"spotOuter", light->spotOuter},
                {"castShadows", light->castShadows},
                {"shadowBias", light->shadowBias},
                {"shadowNormalBias", light->shadowNormalBias},
                {"shadowStrength", light->shadowStrength},
                {"shadowSoftness", light->shadowSoftness},
                {"shadowResolution", light->shadowResolution},
                {"shadowNear", light->shadowNear},
                {"shadowFar", light->shadowFar},
                {"shadowDistance", light->shadowDistance},
            };
        }
        if (const auto* canvas = reg.try_get<CanvasComponent>(entity)) {
            e["canvas"] = {
                {"renderMode", (int)canvas->renderMode},
                {"scaleMode", (int)canvas->scaleMode},
                {"referenceResolution", json::array({canvas->referenceResolution.x,
                                                     canvas->referenceResolution.y})},
                {"matchWidthOrHeight", canvas->matchWidthOrHeight},
                {"planeDistance", canvas->planeDistance},
                {"sortOrder", canvas->sortOrder},
                {"pixelPerfect", canvas->pixelPerfect},
                {"targetCamera", canvas->targetCamera.valid()
                                     ? uuid_to_string(canvas->targetCamera)
                                     : std::string()},
                {"backgroundColor", vec4_to_json(canvas->backgroundColor)},
            };
        }
        if (const auto* rect = reg.try_get<RectTransform>(entity)) {
            e["rectTransform"] = {
                {"anchorMin", json::array({rect->anchorMin.x, rect->anchorMin.y})},
                {"anchorMax", json::array({rect->anchorMax.x, rect->anchorMax.y})},
                {"pivot", json::array({rect->pivot.x, rect->pivot.y})},
                {"anchoredPosition", json::array({rect->anchoredPosition.x,
                                                  rect->anchoredPosition.y})},
                {"sizeDelta", json::array({rect->sizeDelta.x, rect->sizeDelta.y})},
            };
        }
        if (const auto* panel = reg.try_get<UIPanel>(entity)) {
            e["uiPanel"] = {
                {"color", vec4_to_json(panel->color)},
                {"raycastTarget", panel->raycastTarget},
            };
        }
        if (const auto* group = reg.try_get<LayoutGroup>(entity)) {
            e["layoutGroup"] = {
                {"type", (int)group->type},
                {"padding", group->padding},
                {"spacing", group->spacing},
                {"cellSize", json::array({group->cellSize.x, group->cellSize.y})},
                {"columns", group->columns},
                {"align", json::array({group->align.x, group->align.y})},
                {"expandChildren", group->expandChildren},
            };
        }
        if (const auto* sc = reg.try_get<ScriptComponent>(entity)) {
            nlohmann::json ov = nlohmann::json::object();
            for (const auto& [k,v] : sc->overrides) {
                nlohmann::json jv;
                jv["t"] = (int)v.type;
                switch (v.type) {
                    case ScriptFieldType::Bool: jv["v"] = std::get<bool>(v.data); break;
                    case ScriptFieldType::Int: jv["v"] = std::get<i64>(v.data); break;
                    case ScriptFieldType::Float: jv["v"] = std::get<double>(v.data); break;
                    case ScriptFieldType::Asset: jv["v"] = asset_reference_to_guid(std::get<std::string>(v.data)); break;
                    case ScriptFieldType::String: case ScriptFieldType::Entity: jv["v"] = std::get<std::string>(v.data); break;
                    case ScriptFieldType::Enum: jv["v"] = v.enumValue; break;
                    case ScriptFieldType::Vec2: { auto a=std::get<Vec2>(v.data); jv["v"]={a.x,a.y}; } break;
                    case ScriptFieldType::Vec3: { auto a=std::get<Vec3>(v.data); jv["v"]={a.x,a.y,a.z}; } break;
                    case ScriptFieldType::Vec4: case ScriptFieldType::Color: { auto a=std::get<Vec4>(v.data); jv["v"]={a.x,a.y,a.z,a.w}; } break;
                    default: jv["v"] = nullptr; break;
                }
                ov[k] = jv;
            }
            e["script"] = {
                {"language", (int)sc->language},
                {"path", asset_reference_to_guid(sc->scriptPath)},
                {"enabled", sc->enabled},
                {"overrides", ov},
            };
        }
        if (const auto* h = reg.try_get<Hierarchy>(entity)) {
            e["order"] = h->order;
            if (h->parent != entt::null && reg.valid(h->parent)) {
                if (const auto* pid = reg.try_get<ID>(h->parent)) {
                    e["parent"] = uuid_to_string(pid->value);
                }
            }
        }

        j["entities"].push_back(std::move(e));
    }
}

bool scene_save(const Scene& scene,
                const std::filesystem::path& path,
                std::string& outError) {
    json j;
    scene_build_json(scene, j);

    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        outError = "No se pudo crear directorio: " + ec.message();
        return false;
    }

    std::ofstream file(path);
    if (!file.is_open()) {
        outError = "No se pudo escribir la escena: " + path.string();
        return false;
    }
    file << j.dump(2);
    file.close();

    // Scenes are assets too; keep a stable identity next to the file.
    asset_guid_ensure_meta(path, true);
    return true;
}

bool scene_save_to_string(const Scene& scene,
                          std::string& outJson,
                          std::string& outError) {
    (void)outError;
    json j;
    scene_build_json(scene, j);
    outJson = j.dump(2);
    return true;
}

bool scene_load_from_memory(Scene& scene,
                            const std::string& jsonText,
                            const std::string& sourceName,
                            std::string& outError) {
    json j = json::parse(jsonText, nullptr, false);
    if (j.is_discarded()) {
        outError = "Escena JSON inválida: " + sourceName;
        return false;
    }

    scene = Scene{};

    if (!j.contains("entities") || !j["entities"].is_array()) {
        return true; // empty scene
    }

    struct PendingParent {
        entt::entity entity = entt::null;
        UUID parentId;
    };
    std::vector<PendingParent> pendingParents;

    int fallbackOrder = 0;
    for (const auto& e : j["entities"]) {
        const std::string name = e.value("name", std::string("Entidad"));
        int savedOrder = fallbackOrder++;
        if (e.contains("order") && e["order"].is_number_integer()) {
            savedOrder = e["order"].get<int>();
        }
        const entt::entity entity = scene.create_entity(name, savedOrder);
        entt::registry& reg = scene.registry();

        if (e.contains("id")) {
            UUID savedId = uuid_from_string(e["id"].get<std::string>());
            if (savedId.valid()) {
                if (ID* idComp = reg.try_get<ID>(entity)) {
                    idComp->value = savedId;
                }
            }
        }

        if (e.contains("transform")) {
            const auto& t = e["transform"];
            if (Transform* tr = reg.try_get<Transform>(entity)) {
                tr->position = vec3_from_json(t.value("position", json()), tr->position);
                tr->rotation = quat_from_json(t.value("rotation", json()), tr->rotation);
                tr->scale = vec3_from_json(t.value("scale", json()), tr->scale);
            }
        }

        if (e.contains("visibility")) {
            if (Visibility* vis = reg.try_get<Visibility>(entity)) {
                vis->visible = e["visibility"].value("visible", true);
            }
        }

        if (e.contains("meshRenderer")) {
            const auto& m = e["meshRenderer"];
            MeshRenderer mr;
            mr.primitive = (PrimitiveMesh)std::clamp(
                m.value("primitive", (int)PrimitiveMesh::Cube),
                0, (int)PrimitiveMesh::Count - 1);
            mr.baseColor = vec4_from_json(m.value("baseColor", json()), mr.baseColor);
            mr.castShadows = m.value("castShadows", true);
            mr.receiveShadows = m.value("receiveShadows", true);
            reg.emplace_or_replace<MeshRenderer>(entity, mr);
        }

        if (e.contains("material")) {
            const auto& m = e["material"];
            MaterialComponent mc;
            if (m.contains("slots") && m["slots"].is_array()) {
                for (const auto& s : m["slots"]) {
                    MaterialSlot slot;
                    if (s.is_string()) {
                        slot.materialPath = s.get<std::string>();
                    } else if (s.is_object()) {
                        slot.local = s.value("local", false);
                        if (slot.local) {
                            if (s.contains("data")) {
                                std::string parseErr;
                                if (!material_from_json_string(s["data"].dump(), slot.data,
                                                               parseErr)) {
                                    log::warn("Escena: material local inválido: %s",
                                              parseErr.c_str());
                                    slot.data = material_make_default();
                                }
                            } else {
                                slot.data = material_make_default();
                            }
                        } else {
                            slot.materialPath = s.value("path", std::string());
                        }
                    }
                    if (!slot.local) {
                        slot.materialPath = asset_reference_to_path(slot.materialPath);
                    }
                    mc.slots.push_back(std::move(slot));
                }
            }
            reg.emplace_or_replace<MaterialComponent>(entity, mc);
        }

        if (e.contains("spriteRenderer")) {
            const auto& s = e["spriteRenderer"];
            SpriteRenderer sprite;
            sprite.texturePath =
                asset_reference_to_path(s.value("texture", std::string()));
            sprite.color = vec4_from_json(s.value("color", json()), sprite.color);
            if (s.contains("size") && s["size"].is_array() && s["size"].size() >= 2) {
                sprite.size = Vec2(std::max(0.000001f, s["size"][0].get<f32>()),
                                   std::max(0.000001f, s["size"][1].get<f32>()));
            }
            if (s.contains("pivot") && s["pivot"].is_array() && s["pivot"].size() >= 2) {
                sprite.pivot = Vec2(std::clamp(s["pivot"][0].get<f32>(), 0.0f, 1.0f),
                                    std::clamp(s["pivot"][1].get<f32>(), 0.0f, 1.0f));
            }
            sprite.flipX = s.value("flipX", false);
            sprite.flipY = s.value("flipY", false);
            sprite.filter = (TextureFilter)std::clamp(
                s.value("filter", (int)sprite.filter), 0, 2);
            sprite.wrap = (TextureWrap)std::clamp(
                s.value("wrap", (int)sprite.wrap), 0, 2);
            sprite.sortingLayer = s.value("sortingLayer", sprite.sortingLayer);
            sprite.orderInLayer = s.value("orderInLayer", sprite.orderInLayer);
            sprite.cull = material_cull_mode_from_name(
                s.value("cull", std::string(material_cull_mode_name(sprite.cull))));
            reg.emplace_or_replace<SpriteRenderer>(entity, sprite);
        }

        if (e.contains("camera")) {
            const auto& c = e["camera"];
            CameraComponent cam;
            cam.fovY = c.value("fovY", cam.fovY);
            cam.nearPlane = c.value("nearPlane", cam.nearPlane);
            cam.farPlane = c.value("farPlane", cam.farPlane);
            cam.primary = c.value("primary", false);
            cam.orthographic = c.value("orthographic", cam.orthographic);
            cam.orthoSize = std::max(0.001f, c.value("orthoSize", cam.orthoSize));
            reg.emplace_or_replace<CameraComponent>(entity, cam);
        }

        if (e.contains("light")) {
            const auto& l = e["light"];
            LightComponent light;
            light.type = (LightType)std::clamp(l.value("type", 0), 0, 2);
            light.color = vec3_from_json(l.value("color", json()), light.color);
            light.intensity = l.value("intensity", light.intensity);
            light.range = l.value("range", light.range);
            light.spotInner = l.value("spotInner", light.spotInner);
            light.spotOuter = l.value("spotOuter", light.spotOuter);
            light.castShadows = l.value("castShadows", false);
            light.shadowBias = l.value("shadowBias", light.shadowBias);
            light.shadowNormalBias = l.value("shadowNormalBias", light.shadowNormalBias);
            light.shadowStrength = std::clamp(
                l.value("shadowStrength", light.shadowStrength), 0.0f, 1.0f);
            light.shadowSoftness = std::max(
                0.0f, l.value("shadowSoftness", light.shadowSoftness));
            light.shadowResolution = std::clamp(
                l.value("shadowResolution", light.shadowResolution), 256, 4096);
            light.shadowNear = std::max(
                0.01f, l.value("shadowNear", light.shadowNear));
            light.shadowFar = std::max(
                light.shadowNear + 0.1f, l.value("shadowFar", light.shadowFar));
            light.shadowDistance = std::max(
                1.0f, l.value("shadowDistance", light.shadowDistance));
            reg.emplace_or_replace<LightComponent>(entity, light);
        }

        if (e.contains("canvas")) {
            const auto& c = e["canvas"];
            CanvasComponent canvas;
            canvas.renderMode = (CanvasRenderMode)std::clamp(
                c.value("renderMode", 0), 0, 2);
            canvas.scaleMode = (CanvasScaleMode)std::clamp(
                c.value("scaleMode", 1), 0, 1);
            if (c.contains("referenceResolution") &&
                c["referenceResolution"].is_array() &&
                c["referenceResolution"].size() >= 2) {
                canvas.referenceResolution =
                    Vec2(std::max(1.0f, c["referenceResolution"][0].get<f32>()),
                         std::max(1.0f, c["referenceResolution"][1].get<f32>()));
            }
            canvas.matchWidthOrHeight = std::clamp(
                c.value("matchWidthOrHeight", canvas.matchWidthOrHeight),
                0.0f, 1.0f);
            canvas.planeDistance = std::max(
                0.01f, c.value("planeDistance", canvas.planeDistance));
            canvas.sortOrder = c.value("sortOrder", canvas.sortOrder);
            canvas.pixelPerfect = c.value("pixelPerfect", canvas.pixelPerfect);
            canvas.targetCamera = uuid_from_string(
                c.value("targetCamera", std::string()));
            canvas.backgroundColor = vec4_from_json(
                c.value("backgroundColor", json()), canvas.backgroundColor);
            reg.emplace_or_replace<CanvasComponent>(entity, canvas);
        }

        if (e.contains("rectTransform")) {
            const auto& r = e["rectTransform"];
            RectTransform rect;
            if (r.contains("anchorMin") && r["anchorMin"].is_array() &&
                r["anchorMin"].size() >= 2) {
                rect.anchorMin = Vec2(r["anchorMin"][0].get<f32>(),
                                      r["anchorMin"][1].get<f32>());
            }
            if (r.contains("anchorMax") && r["anchorMax"].is_array() &&
                r["anchorMax"].size() >= 2) {
                rect.anchorMax = Vec2(r["anchorMax"][0].get<f32>(),
                                      r["anchorMax"][1].get<f32>());
            }
            if (r.contains("pivot") && r["pivot"].is_array() &&
                r["pivot"].size() >= 2) {
                rect.pivot = Vec2(r["pivot"][0].get<f32>(),
                                  r["pivot"][1].get<f32>());
            }
            if (r.contains("anchoredPosition") &&
                r["anchoredPosition"].is_array() &&
                r["anchoredPosition"].size() >= 2) {
                rect.anchoredPosition = Vec2(
                    r["anchoredPosition"][0].get<f32>(),
                    r["anchoredPosition"][1].get<f32>());
            }
            if (r.contains("sizeDelta") && r["sizeDelta"].is_array() &&
                r["sizeDelta"].size() >= 2) {
                rect.sizeDelta = Vec2(r["sizeDelta"][0].get<f32>(),
                                      r["sizeDelta"][1].get<f32>());
            }
            reg.emplace_or_replace<RectTransform>(entity, rect);
        }

        if (e.contains("uiPanel")) {
            const auto& p = e["uiPanel"];
            UIPanel panel;
            panel.color = vec4_from_json(p.value("color", json()), panel.color);
            panel.raycastTarget = p.value("raycastTarget", panel.raycastTarget);
            reg.emplace_or_replace<UIPanel>(entity, panel);
        }

        if (e.contains("layoutGroup")) {
            const auto& g = e["layoutGroup"];
            LayoutGroup group;
            group.type = (LayoutGroupType)g.value("type", (int)group.type);
            group.padding = g.value("padding", group.padding);
            group.spacing = g.value("spacing", group.spacing);
            if (g.contains("cellSize") && g["cellSize"].is_array() &&
                g["cellSize"].size() >= 2) {
                group.cellSize = Vec2(g["cellSize"][0].get<f32>(),
                                      g["cellSize"][1].get<f32>());
            }
            group.columns = g.value("columns", group.columns);
            if (g.contains("align") && g["align"].is_array() &&
                g["align"].size() >= 2) {
                group.align = Vec2(g["align"][0].get<f32>(),
                                   g["align"][1].get<f32>());
            }
            group.expandChildren =
                g.value("expandChildren", group.expandChildren);
            reg.emplace_or_replace<LayoutGroup>(entity, group);
        }

        if (e.contains("script")) {
            const auto& s = e["script"];
            ScriptComponent sc;
            sc.language = (ScriptLanguage)std::clamp(s.value("language", 0), 0, 1);
            sc.scriptPath = asset_reference_to_path(
                s.value("path", std::string()));
            sc.enabled = s.value("enabled", true);
            if (s.contains("overrides") && s["overrides"].is_object()) {
                for (auto it = s["overrides"].begin(); it != s["overrides"].end(); ++it) {
                    const auto& jv = it.value();
                    if (!jv.is_object()) continue;
                    ScriptFieldValue v;
                    v.type = (ScriptFieldType)jv.value("t", 0);
                    const auto& dv = jv.value("v", nlohmann::json());
                    switch (v.type) {
                        case ScriptFieldType::Bool: v.data = dv.is_boolean() ? dv.get<bool>() : false; break;
                        case ScriptFieldType::Int: v.data = dv.is_number_integer() ? (i64)dv.get<i64>() : (i64)dv.get<double>(); break;
                        case ScriptFieldType::Float: v.data = dv.is_number() ? dv.get<double>() : 0.0; break;
                        case ScriptFieldType::Asset: v.data = dv.is_string() ? asset_reference_to_path(dv.get<std::string>()) : std::string(); break;
                        case ScriptFieldType::String: case ScriptFieldType::Entity: v.data = dv.is_string() ? dv.get<std::string>() : std::string(); break;
                        case ScriptFieldType::Enum: v.enumValue = dv.is_string()?dv.get<std::string>():""; v.data = v.enumValue; break;
                        case ScriptFieldType::Vec2: v.data = Vec2(dv.is_array()&&dv.size()>0?dv[0].get<f32>():0.f, dv.is_array()&&dv.size()>1?dv[1].get<f32>():0.f); break;
                        case ScriptFieldType::Vec3: v.data = Vec3(dv.is_array()&&dv.size()>0?dv[0].get<f32>():0.f, dv.is_array()&&dv.size()>1?dv[1].get<f32>():0.f, dv.is_array()&&dv.size()>2?dv[2].get<f32>():0.f); break;
                        case ScriptFieldType::Vec4: case ScriptFieldType::Color: v.data = Vec4(dv.is_array()&&dv.size()>0?dv[0].get<f32>():1.f, dv.is_array()&&dv.size()>1?dv[1].get<f32>():1.f, dv.is_array()&&dv.size()>2?dv[2].get<f32>():1.f, dv.is_array()&&dv.size()>3?dv[3].get<f32>():1.f); break;
                        default: break;
                    }
                    sc.overrides[it.key()] = v;
                }
            }
            reg.emplace_or_replace<ScriptComponent>(entity, sc);
        }

        if (e.contains("parent")) {
            UUID parentId = uuid_from_string(e["parent"].get<std::string>());
            if (parentId.valid()) {
                pendingParents.push_back({entity, parentId});
            }
        }
    }

    scene.rebuild_uuid_map();

    for (const auto& pp : pendingParents) {
        entt::entity parent = scene.find_by_uuid(pp.parentId);
        if (parent != entt::null) {
            // The saved Transform is already local to the parent; link the
            // hierarchy directly instead of world-preserving reparent().
            scene.set_parent_local(pp.entity, parent);
        }
    }

    scene.clear_selection();
    scene.update_world_transforms();
    return true;
}

bool scene_load(Scene& scene,
                const std::filesystem::path& path,
                std::string& outError) {
    std::ifstream file(path);
    if (!file.is_open()) {
        outError = "No se pudo abrir la escena: " + path.string();
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return scene_load_from_memory(scene, text, path.string(), outError);
}

} // namespace kitsu
