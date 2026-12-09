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
json vec2_to_json(const Vec2& v) { return json::array({v.x, v.y}); }
json quat_to_json(const Quat& q) { return json::array({q.w, q.x, q.y, q.z}); }

Vec3 vec3_from_json(const json& j, const Vec3& def = Vec3(0.0f)) {
    if (!j.is_array() || j.size() != 3) return def;
    return Vec3(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>());
}

Vec4 vec4_from_json(const json& j, const Vec4& def = Vec4(1.0f)) {
    if (!j.is_array() || j.size() != 4) return def;
    return Vec4(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(), j[3].get<f32>());
}

Vec2 vec2_from_json(const json& j, const Vec2& def = Vec2(0.0f)) {
    if (!j.is_array() || j.size() < 2) return def;
    return Vec2(j[0].get<f32>(), j[1].get<f32>());
}

Quat quat_from_json(const json& j, const Quat& def = Quat(1.0f, 0.0f, 0.0f, 0.0f)) {
    if (!j.is_array() || j.size() != 4) return def;
    return Quat(j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(), j[3].get<f32>());
}

json sprite_to_json(const UISprite& s) {
    return {
        {"texture", s.texturePath},
        {"tint", vec4_to_json(s.tint)},
        {"uvRect", vec4_to_json(s.uvRect)},
        {"filter", (int)s.filter},
        {"wrap", (int)s.wrap},
        {"drawType", (int)s.drawType},
        {"border", json::array({s.borderLeft, s.borderRight, s.borderTop,
                               s.borderBottom})},
        {"fillCenter", s.fillCenter},
        {"fillAmount", s.fillAmount},
        {"fillDirection", (int)s.fillDirection},
        {"preserveAspect", s.preserveAspect},
    };
}

UISprite sprite_from_json(const json& j, UISprite def = UISprite{}) {
    if (!j.is_object()) return def;
    def.texturePath = j.value("texture", def.texturePath);
    def.tint = vec4_from_json(j.value("tint", json()), def.tint);
    def.uvRect = vec4_from_json(j.value("uvRect", json()), def.uvRect);
    def.filter = (TextureFilter)j.value("filter", (int)def.filter);
    def.wrap = (TextureWrap)j.value("wrap", (int)def.wrap);
    def.drawType = (UIDrawType)j.value("drawType", (int)def.drawType);
    if (j.contains("border") && j["border"].is_array() &&
        j["border"].size() >= 4) {
        def.borderLeft = j["border"][0].get<f32>();
        def.borderRight = j["border"][1].get<f32>();
        def.borderTop = j["border"][2].get<f32>();
        def.borderBottom = j["border"][3].get<f32>();
    }
    def.fillCenter = j.value("fillCenter", def.fillCenter);
    def.fillAmount = j.value("fillAmount", def.fillAmount);
    def.fillDirection =
        (UIFillDirection)j.value("fillDirection", (int)def.fillDirection);
    def.preserveAspect = j.value("preserveAspect", def.preserveAspect);
    return def;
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
                {"screenMatchMode", (int)canvas->screenMatchMode},
                {"scaleFactor", canvas->scaleFactor},
                {"referencePixelsPerUnit", canvas->referencePixelsPerUnit},
                {"fallbackScreenDPI", canvas->fallbackScreenDPI},
                {"physicalUnit", (int)canvas->physicalUnit},
                {"planeDistance", canvas->planeDistance},
                {"sortOrder", canvas->sortOrder},
                {"pixelPerfect", canvas->pixelPerfect},
                {"targetCamera", canvas->targetCamera.valid()
                                     ? uuid_to_string(canvas->targetCamera)
                                     : std::string()},
                {"backgroundColor", vec4_to_json(canvas->backgroundColor)},
                {"themePath", canvas->themePath},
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
                // `color` is kept for older scenes; the sprite tint is the
                // authoritative value now.
                {"color", vec4_to_json(panel->background.tint)},
                {"raycastTarget", panel->raycastTarget},
                {"background", sprite_to_json(panel->background)},
                {"cornerRadius", panel->cornerRadius},
                {"borderWidth", panel->borderWidth},
                {"borderColor", vec4_to_json(panel->borderColor)},
                {"shadowOffset", json::array({panel->shadowOffset.x,
                                              panel->shadowOffset.y})},
                {"shadowBlur", panel->shadowBlur},
                {"shadowColor", vec4_to_json(panel->shadowColor)},
            };
        }
        if (const auto* image = reg.try_get<UIImage>(entity)) {
            e["uiImage"] = {
                {"sprite", sprite_to_json(image->sprite)},
                {"raycastTarget", image->raycastTarget},
            };
        }
        if (const auto* label = reg.try_get<UILabel>(entity)) {
            const UITextStyle& t = label->text;
            e["uiLabel"] = {
                {"text", t.text},
                {"font", t.fontPath},
                {"fontSize", t.fontSize},
                {"color", vec4_to_json(t.color)},
                {"align", (int)t.align},
                {"verticalAlign", (int)t.verticalAlign},
                {"wordWrap", t.wordWrap},
                {"lineSpacing", t.lineSpacing},
                {"bestFit", t.bestFit},
                {"minFontSize", t.minFontSize},
                {"maxFontSize", t.maxFontSize},
                {"raycastTarget", label->raycastTarget},
            };
        }
        if (const auto* mask = reg.try_get<UIMask>(entity)) {
            e["uiMask"] = {{"showMaskGraphic", mask->showMaskGraphic}};
        }
        if (const auto* button = reg.try_get<UIButton>(entity)) {
            e["uiButton"] = {
                {"normal", sprite_to_json(button->normal)},
                {"hovered", sprite_to_json(button->hovered)},
                {"pressed", sprite_to_json(button->pressed)},
                {"disabled", sprite_to_json(button->disabled)},
                {"text", button->text},
                {"font", button->fontPath},
                {"fontSize", button->fontSize},
                {"textColor", vec4_to_json(button->textColor)},
                {"interactable", button->interactable},
                {"isToggle", button->isToggle},
                {"isOn", button->isOn},
            };
        }
        if (const auto* checkbox = reg.try_get<UICheckbox>(entity)) {
            e["uiCheckbox"] = {
                {"checked", checkbox->checked},
                {"label", checkbox->label},
                {"fontSize", checkbox->fontSize},
                {"textColor", vec4_to_json(checkbox->textColor)},
                {"boxColor", vec4_to_json(checkbox->boxColor)},
                {"borderColor", vec4_to_json(checkbox->borderColor)},
                {"checkColor", vec4_to_json(checkbox->checkColor)},
                {"boxSize", checkbox->boxSize},
                {"interactable", checkbox->interactable},
            };
        }
        if (const auto* toggle = reg.try_get<UIToggle>(entity)) {
            e["uiToggle"] = {
                {"on", toggle->on},
                {"trackOn", vec4_to_json(toggle->trackOn)},
                {"trackOff", vec4_to_json(toggle->trackOff)},
                {"knobColor", vec4_to_json(toggle->knobColor)},
                {"interactable", toggle->interactable},
            };
        }
        if (const auto* slider = reg.try_get<UISlider>(entity)) {
            e["uiSlider"] = {
                {"value", slider->value},
                {"minValue", slider->minValue},
                {"maxValue", slider->maxValue},
                {"wholeNumbers", slider->wholeNumbers},
                {"vertical", slider->vertical},
                {"trackColor", vec4_to_json(slider->trackColor)},
                {"fillColor", vec4_to_json(slider->fillColor)},
                {"handleColor", vec4_to_json(slider->handleColor)},
                {"interactable", slider->interactable},
            };
        }
        if (const auto* bar = reg.try_get<UIProgressBar>(entity)) {
            e["uiProgressBar"] = {
                {"value", bar->value},
                {"minValue", bar->minValue},
                {"maxValue", bar->maxValue},
                {"vertical", bar->vertical},
                {"background", sprite_to_json(bar->background)},
                {"fill", sprite_to_json(bar->fill)},
                {"backgroundColor", vec4_to_json(bar->backgroundColor)},
                {"fillColor", vec4_to_json(bar->fillColor)},
            };
        }
        if (const auto* group = reg.try_get<UICanvasGroup>(entity)) {
            e["uiCanvasGroup"] = {
                {"alpha", group->alpha},
                {"interactable", group->interactable},
                {"blocksRaycasts", group->blocksRaycasts},
            };
        }
        if (const auto* element = reg.try_get<UILayoutElement>(entity)) {
            e["uiLayoutElement"] = {
                {"minSize", vec2_to_json(element->minSize)},
                {"preferredSize", vec2_to_json(element->preferredSize)},
                {"flexibleWidth", element->flexibleWidth},
                {"flexibleHeight", element->flexibleHeight},
            };
        }
        if (const auto* scroll = reg.try_get<UIScrollView>(entity)) {
            e["uiScrollView"] = {
                {"horizontal", scroll->horizontal},
                {"vertical", scroll->vertical},
                {"wheelSpeed", scroll->wheelSpeed},
                {"dragWithMiddleMouse", scroll->dragWithMiddleMouse},
            };
        }
        if (const auto* bar = reg.try_get<UIScrollbar>(entity)) {
            e["uiScrollbar"] = {
                {"horizontal", bar->horizontal},
                {"size", bar->size},
                {"trackColor", vec4_to_json(bar->trackColor)},
                {"handleColor", vec4_to_json(bar->handleColor)},
                {"handleHoverColor", vec4_to_json(bar->handleHoverColor)},
            };
        }
        if (const auto* field = reg.try_get<UIInputField>(entity)) {
            e["uiInputField"] = {
                {"text", field->text},
                {"placeholder", field->placeholder},
                {"font", field->fontPath},
                {"fontSize", field->fontSize},
                {"textColor", vec4_to_json(field->textColor)},
                {"placeholderColor", vec4_to_json(field->placeholderColor)},
                {"backgroundColor", vec4_to_json(field->backgroundColor)},
                {"borderColor", vec4_to_json(field->borderColor)},
                {"caretColor", vec4_to_json(field->caretColor)},
                {"characterLimit", field->characterLimit},
                {"password", field->password},
                {"multiline", field->multiline},
                {"interactable", field->interactable},
            };
        }
        if (const auto* dropdown = reg.try_get<UIDropdown>(entity)) {
            e["uiDropdown"] = {
                {"options", dropdown->options},
                {"selected", dropdown->selected},
                {"itemHeight", dropdown->itemHeight},
                {"fontSize", dropdown->fontSize},
                {"backgroundColor", vec4_to_json(dropdown->backgroundColor)},
                {"textColor", vec4_to_json(dropdown->textColor)},
                {"highlightColor", vec4_to_json(dropdown->highlightColor)},
                {"interactable", dropdown->interactable},
            };
        }
        if (const auto* tabs = reg.try_get<UITabBar>(entity)) {
            e["uiTabBar"] = {
                {"tabs", tabs->tabs},
                {"selected", tabs->selected},
                {"fontSize", tabs->fontSize},
                {"backgroundColor", vec4_to_json(tabs->backgroundColor)},
                {"selectedColor", vec4_to_json(tabs->selectedColor)},
                {"textColor", vec4_to_json(tabs->textColor)},
            };
        }
        if (const auto* tooltip = reg.try_get<UITooltip>(entity)) {
            e["uiTooltip"] = {
                {"text", tooltip->text},
                {"fontSize", tooltip->fontSize},
                {"backgroundColor", vec4_to_json(tooltip->backgroundColor)},
                {"textColor", vec4_to_json(tooltip->textColor)},
                {"padding", vec2_to_json(tooltip->padding)},
            };
        }
        if (const auto* radio = reg.try_get<UIRadioGroup>(entity)) {
            e["uiRadioGroup"] = {
                {"options", radio->options},
                {"selected", radio->selected},
                {"horizontal", radio->horizontal},
                {"fontSize", radio->fontSize},
                {"optionSpacing", radio->optionSpacing},
                {"textColor", vec4_to_json(radio->textColor)},
                {"markColor", vec4_to_json(radio->markColor)},
                {"interactable", radio->interactable},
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
                c.value("scaleMode", 1), 0, 2);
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
            canvas.screenMatchMode = (CanvasScreenMatchMode)std::clamp(
                c.value("screenMatchMode", (int)canvas.screenMatchMode), 0, 2);
            canvas.scaleFactor =
                std::max(c.value("scaleFactor", canvas.scaleFactor), 0.0001f);
            canvas.referencePixelsPerUnit = std::max(
                c.value("referencePixelsPerUnit", canvas.referencePixelsPerUnit),
                0.0001f);
            canvas.fallbackScreenDPI = std::max(
                c.value("fallbackScreenDPI", canvas.fallbackScreenDPI), 1.0f);
            canvas.physicalUnit = (CanvasPhysicalUnit)std::clamp(
                c.value("physicalUnit", (int)canvas.physicalUnit), 0, 4);
            canvas.planeDistance = std::max(
                0.01f, c.value("planeDistance", canvas.planeDistance));
            canvas.sortOrder = c.value("sortOrder", canvas.sortOrder);
            canvas.pixelPerfect = c.value("pixelPerfect", canvas.pixelPerfect);
            canvas.targetCamera = uuid_from_string(
                c.value("targetCamera", std::string()));
            canvas.backgroundColor = vec4_from_json(
                c.value("backgroundColor", json()), canvas.backgroundColor);
            canvas.themePath = c.value("themePath", canvas.themePath);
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
            // Legacy scenes stored only `color`.
            panel.background.tint =
                vec4_from_json(p.value("color", json()), panel.background.tint);
            panel.raycastTarget = p.value("raycastTarget", panel.raycastTarget);
            if (p.contains("background") && p["background"].is_object()) {
                panel.background =
                    sprite_from_json(p["background"], panel.background);
            }
            panel.cornerRadius = p.value("cornerRadius", panel.cornerRadius);
            panel.borderWidth = p.value("borderWidth", panel.borderWidth);
            panel.borderColor =
                vec4_from_json(p.value("borderColor", json()), panel.borderColor);
            if (p.contains("shadowOffset") && p["shadowOffset"].is_array() &&
                p["shadowOffset"].size() >= 2) {
                panel.shadowOffset = Vec2(p["shadowOffset"][0].get<f32>(),
                                          p["shadowOffset"][1].get<f32>());
            }
            panel.shadowBlur = p.value("shadowBlur", panel.shadowBlur);
            panel.shadowColor =
                vec4_from_json(p.value("shadowColor", json()), panel.shadowColor);
            reg.emplace_or_replace<UIPanel>(entity, panel);
        }

        if (e.contains("uiImage")) {
            const auto& i = e["uiImage"];
            UIImage image;
            image.sprite = sprite_from_json(i.value("sprite", json()),
                                            image.sprite);
            image.raycastTarget = i.value("raycastTarget", image.raycastTarget);
            reg.emplace_or_replace<UIImage>(entity, image);
        }

        if (e.contains("uiLabel")) {
            const auto& l = e["uiLabel"];
            UILabel label;
            UITextStyle& t = label.text;
            t.text = l.value("text", t.text);
            t.fontPath = l.value("font", t.fontPath);
            t.fontSize = l.value("fontSize", t.fontSize);
            t.color = vec4_from_json(l.value("color", json()), t.color);
            t.align = (UITextAlign)std::clamp(l.value("align", (int)t.align), 0, 2);
            t.verticalAlign = (UIVerticalAlign)std::clamp(
                l.value("verticalAlign", (int)t.verticalAlign), 0, 2);
            t.wordWrap = l.value("wordWrap", t.wordWrap);
            t.lineSpacing = l.value("lineSpacing", t.lineSpacing);
            t.bestFit = l.value("bestFit", t.bestFit);
            t.minFontSize = l.value("minFontSize", t.minFontSize);
            t.maxFontSize = l.value("maxFontSize", t.maxFontSize);
            label.raycastTarget = l.value("raycastTarget", label.raycastTarget);
            reg.emplace_or_replace<UILabel>(entity, label);
        }

        if (e.contains("uiMask")) {
            UIMask mask;
            mask.showMaskGraphic =
                e["uiMask"].value("showMaskGraphic", mask.showMaskGraphic);
            reg.emplace_or_replace<UIMask>(entity, mask);
        }

        if (e.contains("uiButton")) {
            const auto& b = e["uiButton"];
            UIButton button;
            button.normal = sprite_from_json(b.value("normal", json()), button.normal);
            button.hovered = sprite_from_json(b.value("hovered", json()), button.hovered);
            button.pressed = sprite_from_json(b.value("pressed", json()), button.pressed);
            button.disabled = sprite_from_json(b.value("disabled", json()), button.disabled);
            button.text = b.value("text", button.text);
            button.fontPath = b.value("font", button.fontPath);
            button.fontSize = b.value("fontSize", button.fontSize);
            button.textColor = vec4_from_json(b.value("textColor", json()), button.textColor);
            button.interactable = b.value("interactable", button.interactable);
            button.isToggle = b.value("isToggle", button.isToggle);
            button.isOn = b.value("isOn", button.isOn);
            reg.emplace_or_replace<UIButton>(entity, button);
        }

        if (e.contains("uiCheckbox")) {
            const auto& c = e["uiCheckbox"];
            UICheckbox checkbox;
            checkbox.checked = c.value("checked", checkbox.checked);
            checkbox.label = c.value("label", checkbox.label);
            checkbox.fontSize = c.value("fontSize", checkbox.fontSize);
            checkbox.textColor = vec4_from_json(c.value("textColor", json()), checkbox.textColor);
            checkbox.boxColor = vec4_from_json(c.value("boxColor", json()), checkbox.boxColor);
            checkbox.borderColor = vec4_from_json(c.value("borderColor", json()), checkbox.borderColor);
            checkbox.checkColor = vec4_from_json(c.value("checkColor", json()), checkbox.checkColor);
            checkbox.boxSize = c.value("boxSize", checkbox.boxSize);
            checkbox.interactable = c.value("interactable", checkbox.interactable);
            reg.emplace_or_replace<UICheckbox>(entity, checkbox);
        }

        if (e.contains("uiToggle")) {
            const auto& t = e["uiToggle"];
            UIToggle toggle;
            toggle.on = t.value("on", toggle.on);
            toggle.trackOn = vec4_from_json(t.value("trackOn", json()), toggle.trackOn);
            toggle.trackOff = vec4_from_json(t.value("trackOff", json()), toggle.trackOff);
            toggle.knobColor = vec4_from_json(t.value("knobColor", json()), toggle.knobColor);
            toggle.interactable = t.value("interactable", toggle.interactable);
            reg.emplace_or_replace<UIToggle>(entity, toggle);
        }

        if (e.contains("uiSlider")) {
            const auto& s = e["uiSlider"];
            UISlider slider;
            slider.value = s.value("value", slider.value);
            slider.minValue = s.value("minValue", slider.minValue);
            slider.maxValue = s.value("maxValue", slider.maxValue);
            slider.wholeNumbers = s.value("wholeNumbers", slider.wholeNumbers);
            slider.vertical = s.value("vertical", slider.vertical);
            slider.trackColor = vec4_from_json(s.value("trackColor", json()), slider.trackColor);
            slider.fillColor = vec4_from_json(s.value("fillColor", json()), slider.fillColor);
            slider.handleColor = vec4_from_json(s.value("handleColor", json()), slider.handleColor);
            slider.interactable = s.value("interactable", slider.interactable);
            reg.emplace_or_replace<UISlider>(entity, slider);
        }

        if (e.contains("uiProgressBar")) {
            const auto& b = e["uiProgressBar"];
            UIProgressBar bar;
            bar.value = b.value("value", bar.value);
            bar.minValue = b.value("minValue", bar.minValue);
            bar.maxValue = b.value("maxValue", bar.maxValue);
            bar.vertical = b.value("vertical", bar.vertical);
            bar.background = sprite_from_json(b.value("background", json()), bar.background);
            bar.fill = sprite_from_json(b.value("fill", json()), bar.fill);
            bar.backgroundColor = vec4_from_json(b.value("backgroundColor", json()), bar.backgroundColor);
            bar.fillColor = vec4_from_json(b.value("fillColor", json()), bar.fillColor);
            reg.emplace_or_replace<UIProgressBar>(entity, bar);
        }

        if (e.contains("uiCanvasGroup")) {
            const auto& g = e["uiCanvasGroup"];
            UICanvasGroup group;
            group.alpha = g.value("alpha", group.alpha);
            group.interactable = g.value("interactable", group.interactable);
            group.blocksRaycasts = g.value("blocksRaycasts", group.blocksRaycasts);
            reg.emplace_or_replace<UICanvasGroup>(entity, group);
        }

        if (e.contains("uiLayoutElement")) {
            const auto& l = e["uiLayoutElement"];
            UILayoutElement element;
            element.minSize = vec2_from_json(l.value("minSize", json()), element.minSize);
            element.preferredSize = vec2_from_json(l.value("preferredSize", json()), element.preferredSize);
            element.flexibleWidth = l.value("flexibleWidth", element.flexibleWidth);
            element.flexibleHeight = l.value("flexibleHeight", element.flexibleHeight);
            reg.emplace_or_replace<UILayoutElement>(entity, element);
        }

        if (e.contains("uiScrollView")) {
            const auto& s = e["uiScrollView"];
            UIScrollView scroll;
            scroll.horizontal = s.value("horizontal", scroll.horizontal);
            scroll.vertical = s.value("vertical", scroll.vertical);
            scroll.wheelSpeed = s.value("wheelSpeed", scroll.wheelSpeed);
            scroll.dragWithMiddleMouse = s.value("dragWithMiddleMouse", scroll.dragWithMiddleMouse);
            reg.emplace_or_replace<UIScrollView>(entity, scroll);
        }

        if (e.contains("uiScrollbar")) {
            const auto& s = e["uiScrollbar"];
            UIScrollbar bar;
            bar.horizontal = s.value("horizontal", bar.horizontal);
            bar.size = s.value("size", bar.size);
            bar.trackColor = vec4_from_json(s.value("trackColor", json()), bar.trackColor);
            bar.handleColor = vec4_from_json(s.value("handleColor", json()), bar.handleColor);
            bar.handleHoverColor = vec4_from_json(s.value("handleHoverColor", json()), bar.handleHoverColor);
            reg.emplace_or_replace<UIScrollbar>(entity, bar);
        }

        if (e.contains("uiInputField")) {
            const auto& f = e["uiInputField"];
            UIInputField field;
            field.text = f.value("text", field.text);
            field.placeholder = f.value("placeholder", field.placeholder);
            field.fontPath = f.value("font", field.fontPath);
            field.fontSize = f.value("fontSize", field.fontSize);
            field.textColor = vec4_from_json(f.value("textColor", json()), field.textColor);
            field.placeholderColor = vec4_from_json(f.value("placeholderColor", json()), field.placeholderColor);
            field.backgroundColor = vec4_from_json(f.value("backgroundColor", json()), field.backgroundColor);
            field.borderColor = vec4_from_json(f.value("borderColor", json()), field.borderColor);
            field.caretColor = vec4_from_json(f.value("caretColor", json()), field.caretColor);
            field.characterLimit = f.value("characterLimit", field.characterLimit);
            field.password = f.value("password", field.password);
            field.multiline = f.value("multiline", field.multiline);
            field.interactable = f.value("interactable", field.interactable);
            reg.emplace_or_replace<UIInputField>(entity, field);
        }

        if (e.contains("uiDropdown")) {
            const auto& d = e["uiDropdown"];
            UIDropdown dropdown;
            if (d.contains("options") && d["options"].is_array()) {
                dropdown.options.clear();
                for (const auto& option : d["options"]) {
                    if (option.is_string()) dropdown.options.push_back(option.get<std::string>());
                }
            }
            dropdown.selected = d.value("selected", dropdown.selected);
            dropdown.itemHeight = d.value("itemHeight", dropdown.itemHeight);
            dropdown.fontSize = d.value("fontSize", dropdown.fontSize);
            dropdown.backgroundColor = vec4_from_json(d.value("backgroundColor", json()), dropdown.backgroundColor);
            dropdown.textColor = vec4_from_json(d.value("textColor", json()), dropdown.textColor);
            dropdown.highlightColor = vec4_from_json(d.value("highlightColor", json()), dropdown.highlightColor);
            dropdown.interactable = d.value("interactable", dropdown.interactable);
            reg.emplace_or_replace<UIDropdown>(entity, dropdown);
        }

        if (e.contains("uiTabBar")) {
            const auto& t = e["uiTabBar"];
            UITabBar tabs;
            if (t.contains("tabs") && t["tabs"].is_array()) {
                tabs.tabs.clear();
                for (const auto& tab : t["tabs"]) {
                    if (tab.is_string()) tabs.tabs.push_back(tab.get<std::string>());
                }
            }
            tabs.selected = t.value("selected", tabs.selected);
            tabs.fontSize = t.value("fontSize", tabs.fontSize);
            tabs.backgroundColor = vec4_from_json(t.value("backgroundColor", json()), tabs.backgroundColor);
            tabs.selectedColor = vec4_from_json(t.value("selectedColor", json()), tabs.selectedColor);
            tabs.textColor = vec4_from_json(t.value("textColor", json()), tabs.textColor);
            reg.emplace_or_replace<UITabBar>(entity, tabs);
        }

        if (e.contains("uiTooltip")) {
            const auto& t = e["uiTooltip"];
            UITooltip tooltip;
            tooltip.text = t.value("text", tooltip.text);
            tooltip.fontSize = t.value("fontSize", tooltip.fontSize);
            tooltip.backgroundColor = vec4_from_json(t.value("backgroundColor", json()), tooltip.backgroundColor);
            tooltip.textColor = vec4_from_json(t.value("textColor", json()), tooltip.textColor);
            tooltip.padding = vec2_from_json(t.value("padding", json()), tooltip.padding);
            reg.emplace_or_replace<UITooltip>(entity, tooltip);
        }

        if (e.contains("uiRadioGroup")) {
            const auto& r = e["uiRadioGroup"];
            UIRadioGroup radio;
            if (r.contains("options") && r["options"].is_array()) {
                radio.options.clear();
                for (const auto& option : r["options"]) {
                    if (option.is_string()) radio.options.push_back(option.get<std::string>());
                }
            }
            radio.selected = r.value("selected", radio.selected);
            radio.horizontal = r.value("horizontal", radio.horizontal);
            radio.fontSize = r.value("fontSize", radio.fontSize);
            radio.optionSpacing = r.value("optionSpacing", radio.optionSpacing);
            radio.textColor = vec4_from_json(r.value("textColor", json()), radio.textColor);
            radio.markColor = vec4_from_json(r.value("markColor", json()), radio.markColor);
            radio.interactable = r.value("interactable", radio.interactable);
            reg.emplace_or_replace<UIRadioGroup>(entity, radio);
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
