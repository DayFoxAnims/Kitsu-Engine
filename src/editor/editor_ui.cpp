#include "editor/editor_ui.h"



#include "core/asset_guid.h"

#include "core/log.h"

#include "gfx/material.h"

#include "core/project.h"

#include "core/project_settings.h"

#include "core/engine_settings.h"

#include "editor/camera.h"

#include "editor/picking.h"

#include "editor/view_gizmo.h"

#include "platform/paths.h"

#include "scene/scene.h"
#include "scene/ui_layout.h"

#include "scripting/script_system.h"



#include <backends/imgui_impl_opengl3.h>

#include <backends/imgui_impl_sdl2.h>

#include <imgui.h>

#include <imgui_internal.h>



#include <glm/gtc/matrix_transform.hpp>

#include <glm/gtc/quaternion.hpp>

#include <cstdio>



#include <algorithm>

#include <cfloat>

#include <climits>

#include <cctype>

#include <cmath>

#include <cstdio>

#include <cstring>

#include <filesystem>

#include <fstream>

#include <limits>

#include <string>

#include <vector>



#include <nlohmann/json.hpp>



namespace kitsu {

namespace {



constexpr f32 kHierarchyWidthRatio = 0.22f;

constexpr f32 kPropertiesWidthRatio = 0.28f;

constexpr f32 kAssetBrowserHeightRatio = 0.33f;



// Play-in-Editor corre en un sandbox: mientras está activo no se permite

// modificar la escena ni escribir assets en disco. Stop restaura el snapshot.

bool sandbox_locks_editing(const EditorUI& ui) {

    return ui.runtimeState != RuntimeState::Edit;

}



const char* entity_name(const Scene& scene, entt::entity entity) {

    const Name* name = scene.registry().try_get<Name>(entity);

    return (name != nullptr && !name->value.empty()) ? name->value.c_str()

                                                     : "Entidad";

}



std::string selection_title(const Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    if (selection.size() > 2) {

        char buffer[64];

        std::snprintf(buffer,

                      sizeof(buffer),

                      "%d objetos seleccionados",

                      (int)selection.size());

        return buffer;

    }



    std::string title;

    for (size_t i = 0; i < selection.size(); ++i) {

        if (i > 0) {

            title += ", ";

        }

        title += entity_name(scene, selection[i]);

    }

    return title;

}



void draw_name_input(Name& name) {

    char buffer[256];

    std::snprintf(buffer, sizeof(buffer), "%s", name.value.c_str());

    if (ImGui::InputText("Nombre", buffer, sizeof(buffer))) {

        name.value = buffer;

    }

}



int hierarchy_order(const Scene& scene, entt::entity entity) {

    const Hierarchy* hierarchy = scene.registry().try_get<Hierarchy>(entity);

    return hierarchy != nullptr ? hierarchy->order

                                : std::numeric_limits<int>::max();

}



bool entity_less(const Scene& scene, entt::entity left, entt::entity right) {

    const int leftOrder = hierarchy_order(scene, left);

    const int rightOrder = hierarchy_order(scene, right);

    if (leftOrder != rightOrder) return leftOrder < rightOrder;

    return entt::to_integral(left) < entt::to_integral(right);

}



std::vector<entt::entity> sorted_children(const Scene& scene,

                                          const Hierarchy& hierarchy);



void flatten_hierarchy(const Scene& scene,

                       entt::entity entity,

                       std::vector<entt::entity>& out) {

    out.push_back(entity);



    const Hierarchy* hierarchy = scene.registry().try_get<Hierarchy>(entity);

    if (hierarchy == nullptr) {

        return;

    }



    for (entt::entity child : sorted_children(scene, *hierarchy)) {

        flatten_hierarchy(scene, child, out);

    }

}



std::vector<entt::entity> sorted_children(const Scene& scene,

                                          const Hierarchy& hierarchy) {

    std::vector<entt::entity> children;

    for (entt::entity child : hierarchy.children) {

        if (scene.registry().valid(child)) {

            children.push_back(child);

        }

    }

    std::sort(children.begin(), children.end(),

              [&](entt::entity left, entt::entity right) {

                  return entity_less(scene, left, right);

              });

    return children;

}



std::vector<entt::entity> hierarchy_roots(const Scene& scene) {

    std::vector<entt::entity> roots;



    const entt::registry& registry = scene.registry();

    registry.view<Hierarchy>().each(

        [&](entt::entity entity, const Hierarchy& hierarchy) {

            if (hierarchy.parent == entt::null ||

                !registry.valid(hierarchy.parent)) {

                roots.push_back(entity);

            }

        });



    std::sort(roots.begin(), roots.end(),

              [&](entt::entity left, entt::entity right) {

                  return entity_less(scene, left, right);

              });

    return roots;

}



void begin_rename(EditorUI& ui, entt::entity entity) {

    if (entity == entt::null) {

        return;

    }

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): renombrar entidades está bloqueado. Detén Play para editar.");

        return;

    }

    ui.pendingSelect = entt::null;

    ui.renaming = entity;

    ui.renameFocus = true;

}



bool is_script_path(const std::filesystem::path& p) {

    std::string ext = p.extension().string();

    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return (char)std::tolower(c); });

    return ext == ".lua" || ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".c" || ext == ".h" || ext == ".hpp";

}



bool is_texture_path(const std::filesystem::path& p) {

    std::string ext = p.extension().string();

    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return (char)std::tolower(c); });

    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||

           ext == ".tga" || ext == ".bmp" || ext == ".hdr" ||

           ext == ".psd";

}



// Snap a world position to the 2D grid when the magnet is enabled. In 2D mode

// the object stays on the Z=0 plane.

Vec3 snap_world_position_2d(const EditorUI& ui,

                            const EditorCamera& camera,

                            Vec3 position) {

    if (!camera.twoD || !ui.snapEnabled2D) {

        return position;

    }

    const f32 grid = std::max(ui.snapGridSize2D, 1e-5f);

    position.x = std::round(position.x / grid) * grid;

    position.y = std::round(position.y / grid) * grid;

    position.z = 0.0f;

    return position;

}



void attach_script_to_entities(Scene& scene, const std::vector<entt::entity>& targets, const std::filesystem::path& scriptPath) {

    if (targets.empty()) return;

    entt::registry& reg = scene.registry();

    std::string sp = scriptPath.generic_string();

    std::string ext = scriptPath.extension().string();

    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return (char)std::tolower(c); });

    for (auto e : targets) {

        if (!reg.valid(e)) continue;

        auto& sc = reg.get_or_emplace<ScriptComponent>(e);

        sc.scriptPath = sp;

        sc.enabled = true;

        sc.language = (ext == ".lua") ? ScriptLanguage::Lua : ScriptLanguage::Cpp;

        sc.schema.clear();

        sc.schemaPath.clear();

        sc.schemaMtime = {};

        sc.overrides.clear();

        sc.started = false;

    }

}



void reparent_dragged(Scene& scene, EditorUI& ui, entt::entity dragged, entt::entity newParent) {

    std::vector<entt::entity> entities;



    if (scene.is_selected(dragged)) {

        entities = scene.selection();

    } else if (dragged != entt::null) {

        entities.push_back(dragged);

    }



    for (entt::entity entity : entities) {

        if (entity != newParent) {

            scene.reparent(entity, newParent);

            ui.sceneDirty = true;

        }

    }

}



void draw_hierarchy_node(Scene& scene,

                         EditorUI& ui,

                         entt::entity entity,

                         const std::vector<entt::entity>& flatOrder) {

    if (!scene.registry().valid(entity)) {

        return;

    }



    const bool sandbox = sandbox_locks_editing(ui);

    const Hierarchy* hierarchy = scene.registry().try_get<Hierarchy>(entity);

    const bool hasChildren =

        hierarchy != nullptr && !hierarchy->children.empty();



    if (ui.renaming == entity) {

        Name* name = scene.registry().try_get<Name>(entity);

        char buffer[256];

        std::snprintf(buffer,

                      sizeof(buffer),

                      "%s",

                      name != nullptr ? name->value.c_str() : "");



        ImGui::SetNextItemWidth(-1.0f);

        if (ui.renameFocus) {

            ImGui::SetKeyboardFocusHere();

            ui.renameFocus = false;

        }



        const bool submitted = ImGui::InputText(

            "##renombrar",

            buffer,

            sizeof(buffer),

            ImGuiInputTextFlags_EnterReturnsTrue |

                ImGuiInputTextFlags_AutoSelectAll);

        const bool deactivated = ImGui::IsItemDeactivated();



        if (submitted || deactivated) {

            if (name != nullptr) {

                name->value = buffer;

                ui.sceneDirty = true;

            }

            ui.renaming = entt::null;

            ui.renameFocus = false;

        }



        if (hasChildren) {

            ImGui::Indent();

            const std::vector<entt::entity> children =

                sorted_children(scene, *hierarchy);

            for (entt::entity child : children) {

                draw_hierarchy_node(scene, ui, child, flatOrder);

            }

            ImGui::Unindent();

        }

        return;

    }



    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |

                               ImGuiTreeNodeFlags_SpanAvailWidth |

                               ImGuiTreeNodeFlags_DefaultOpen;

    if (!hasChildren) {

        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    }

    if (scene.is_selected(entity)) {

        flags |= ImGuiTreeNodeFlags_Selected;

    }



    const char* iconKey = "item_object";

    const entt::registry& iconRegistry = scene.registry();

    if (iconRegistry.any_of<CanvasComponent>(entity)) {

        iconKey = "item_canvas";

    } else if (iconRegistry.any_of<CameraComponent>(entity)) {

        iconKey = "item_camera";

    } else if (const LightComponent* light =

                   iconRegistry.try_get<LightComponent>(entity)) {

        switch (light->type) {

        case LightType::Directional: iconKey = "sun"; break;

        case LightType::Point: iconKey = "omni_light"; break;

        case LightType::Spot: iconKey = "lamp"; break;

        }

    } else if (iconRegistry.any_of<UIInputField>(entity)) {

        iconKey = "item_inputbox";

    } else if (iconRegistry.any_of<UIDropdown>(entity)) {

        iconKey = "item_dropdown";

    } else if (iconRegistry.any_of<UICheckbox>(entity)) {

        iconKey = "item_checkbox";

    } else if (iconRegistry.any_of<UIToggle>(entity)) {

        iconKey = "item_toggle";

    } else if (iconRegistry.any_of<UILabel>(entity)) {

        iconKey = "item_label";

    } else if (iconRegistry.any_of<UITabBar>(entity)) {

        iconKey = "item_tabs";

    } else if (iconRegistry.any_of<UIRadioGroup>(entity)) {

        iconKey = "item_radio";

    } else if (const LayoutGroup* layout =

                   iconRegistry.try_get<LayoutGroup>(entity)) {

        switch (layout->type) {

        case LayoutGroupType::HBox: iconKey = "item_hbox"; break;

        case LayoutGroupType::VBox: iconKey = "item_vbox"; break;

        case LayoutGroupType::Grid: iconKey = "item_gridbox"; break;

        case LayoutGroupType::Margin: iconKey = "item_layout"; break;

        }

    } else if (iconRegistry.any_of<RectTransform>(entity)) {

        iconKey = "item_layout";

    }

    const unsigned int iconTex = icon_cache_get(ui.icons, iconKey);

    const f32 iconPx = 14.0f;



    const ImGuiID nodeId = ImGui::GetID((void*)(uintptr_t)entt::to_integral(entity));

    ImGui::PushID((int)entt::to_integral(entity));

    const bool open = ImGui::TreeNodeEx("##node", flags, "%s", "");



    // Reserve the visibility toggle at the left of the row content. The eye

    // button is created later (after drag/drop and context-menu handling so

    // the tree item stays as ImGui's last item), but its screen rectangle is

    // known here and lets us ignore row clicks that land on it.

    ImGui::SameLine();

    const ImVec2 eyePos = ImGui::GetCursorScreenPos();

    const ImVec2 eyeSize(iconPx, iconPx);

    const bool eyeHovered = ImGui::IsMouseHoveringRect(

        eyePos, ImVec2(eyePos.x + eyeSize.x, eyePos.y + eyeSize.y));



    // Interaction uses the TreeNodeEx item as last item.

    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left) &&

                         !ImGui::IsItemToggledOpen() && !eyeHovered;

    if (clicked) {

        ImGuiIO& io = ImGui::GetIO();

        if (io.KeyShift && ui.lastClicked != entt::null) {

            const auto last = std::find(flatOrder.begin(),

                                        flatOrder.end(),

                                        ui.lastClicked);

            const auto current =

                std::find(flatOrder.begin(), flatOrder.end(), entity);



            if (last != flatOrder.end() && current != flatOrder.end()) {

                std::vector<entt::entity> range =

                    last <= current ? std::vector<entt::entity>(last, current + 1)

                                    : std::vector<entt::entity>(current, last + 1);

                scene.set_selection(range);

            } else {

                scene.select_only(entity);

            }

            ui.pendingSelect = entt::null;

        } else if (io.KeyCtrl) {

            scene.toggle_selection(entity);

            ui.pendingSelect = entt::null;

        } else if (scene.is_selected(entity)) {

            ui.pendingSelect = entity;

        } else {

            scene.select_only(entity);

            ui.pendingSelect = entt::null;

        }

        ui.lastClicked = entity;

    }



    if (ui.pendingSelect == entity &&

        ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {

        if (ImGui::IsItemHovered()) {

            scene.select_only(entity);

        }

        ui.pendingSelect = entt::null;

    }



    if (!eyeHovered && ImGui::IsItemHovered() &&

        ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {

        begin_rename(ui, entity);

    }



    if (!sandbox && !eyeHovered && ImGui::BeginDragDropSource()) {

        ui.pendingSelect = entt::null;

        ImGui::SetDragDropPayload("KITSU_ENTITY", &entity, sizeof(entity));



        const bool multiple =

            scene.is_selected(entity) && scene.selection().size() > 1;

        if (multiple) {

            ImGui::Text("%d entidades", (int)scene.selection().size());

        } else {

            ImGui::TextUnformatted(entity_name(scene, entity));

        }

        ImGui::EndDragDropSource();

    }



    if (!sandbox && ImGui::BeginDragDropTarget()) {

        if (const ImGuiPayload* payload =

                ImGui::AcceptDragDropPayload("KITSU_ENTITY")) {

            const entt::entity dragged =

                *(const entt::entity*)payload->Data;

            reparent_dragged(scene, ui, dragged, entity);

        }

        if (const ImGuiPayload* payload =

                ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

            size_t count = payload->DataSize / sizeof(std::filesystem::path);

            auto* paths = (const std::filesystem::path*)payload->Data;

            for (size_t k = 0; k < count; ++k) {

                if (is_script_path(paths[k])) {

                    attach_script_to_entities(scene, {entity}, paths[k]);

                    ui.sceneDirty = true;

                    break;

                }

            }

        }

        ImGui::EndDragDropTarget();

    }



    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) &&

        !scene.is_selected(entity)) {

        scene.select_only(entity);

    }



    // Context menu on the specific tree item (avoid BeginPopupContextItem() ID assertion).

    if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {

        ImGui::OpenPopupEx(nodeId, ImGuiPopupFlags_MouseButtonRight);

    }

    if (ImGui::BeginPopupEx(nodeId, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings)) {

        const bool hasSelection = !scene.selection().empty();

        const bool canEdit = !sandbox;



        if (ImGui::MenuItem("Copiar", "Ctrl+C", false, hasSelection)) {

            scene.copy_selection();

        }

        if (ImGui::MenuItem("Cortar", "Ctrl+X", false, hasSelection && canEdit)) {

            scene.cut_selection();

            ui.sceneDirty = true;

        }

        if (ImGui::MenuItem("Pegar", "Ctrl+V", false, scene.has_clipboard() && canEdit)) {

            scene.paste_clipboard();

            ui.sceneDirty = true;

        }

        if (ImGui::MenuItem("Duplicar", "Ctrl+D", false, hasSelection && canEdit)) {

            scene.duplicate_selection();

            ui.sceneDirty = true;

        }

        if (ImGui::MenuItem("Renombrar", "F2", false, hasSelection && canEdit)) {

            begin_rename(ui, entity);

        }



        ImGui::Separator();



        if (ImGui::MenuItem("Eliminar", "Supr", false, hasSelection && canEdit)) {

            if (ui.scriptSystem && ui.inputState) {

                for (auto e : scene.selection()) {

                    ui.scriptSystem->entity_destroyed(scene, e, *ui.inputState);

                }

            }

            scene.delete_selection();

            ui.sceneDirty = true;

        }



        ImGui::EndPopup();

    }



    // Visibility toggle (eye). Kept before the type icon so the hierarchy rows

    // read: [eye] [type icon] name. Colors come from the SVG assets unchanged.

    const Visibility* visibility =

        scene.registry().try_get<Visibility>(entity);

    const bool visible = visibility == nullptr || visibility->visible;

    ImGui::SameLine();

    ImGui::PushID("visibility");

    ImGui::InvisibleButton("##eye", eyeSize);

    const bool eyeButtonHovered = ImGui::IsItemHovered();

    if (eyeButtonHovered) {

        ImGui::SetTooltip(visible ? "Ocultar en la escena"

                                  : "Mostrar en la escena");

    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !sandbox) {

        if (Visibility* editable = scene.registry().try_get<Visibility>(entity)) {

            editable->visible = !editable->visible;

        } else {

            scene.registry().emplace<Visibility>(entity).visible = false;

        }

        ui.sceneDirty = true;

    }

    const unsigned int eyeTex =

        icon_cache_get(ui.icons, visible ? "eye" : "eye-closed");

    if (eyeTex != 0) {

        const ImVec2 eyeMin = ImGui::GetItemRectMin();

        const ImVec2 eyeMax = ImGui::GetItemRectMax();

        const ImU32 eyeColor =

            visible ? IM_COL32(255, 255, 255, eyeButtonHovered ? 255 : 205)

                    : IM_COL32(255, 255, 255, eyeButtonHovered ? 190 : 120);

        ImGui::GetWindowDrawList()->AddImage(

            (ImTextureID)(intptr_t)eyeTex, eyeMin, eyeMax, ImVec2(0, 0),

            ImVec2(1, 1), eyeColor);

    }

    ImGui::PopID();



    // Draw icon + name on top of the tree row.

    ImGui::SameLine();

    if (iconTex != 0) {

        ImGui::Image((ImTextureID)(intptr_t)iconTex, ImVec2(iconPx, iconPx));

        ImGui::SameLine();

    }

    ImGui::TextUnformatted(entity_name(scene, entity));

    ImGui::PopID();



    // A context action may have destroyed the entity.

    if (!scene.registry().valid(entity)) {

        if (open && hasChildren) {

            ImGui::TreePop();

        }

        return;

    }



    if (open && hasChildren) {

        const std::vector<entt::entity> children =

            sorted_children(scene, *hierarchy);

        for (entt::entity child : children) {

            draw_hierarchy_node(scene, ui, child, flatOrder);

        }

        ImGui::TreePop();

    }

}



void draw_hierarchy(Scene& scene, EditorUI& ui) {

    if (ImGui::Begin("Jerarquía")) {

        const bool sandbox = sandbox_locks_editing(ui);

        const std::vector<entt::entity> roots = hierarchy_roots(scene);



        std::vector<entt::entity> flatOrder;

        for (entt::entity root : roots) {

            flatten_hierarchy(scene, root, flatOrder);

        }



        for (entt::entity root : roots) {

            draw_hierarchy_node(scene, ui, root, flatOrder);

        }



        // If the press that started a potential multi-drag was released on

        // empty space (or the node was destroyed), drop the pending collapse.

        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {

            ui.pendingSelect = entt::null;

        }



        // Empty area: clicking it clears the selection, dropping here detaches

        // the dragged entities.

        const ImVec2 available = ImGui::GetContentRegionAvail();

        if (available.y > 0.0f) {
            ImGui::InvisibleButton("##jerarquia_raiz",
                                   ImVec2(available.x,
                                          std::max(available.y, 24.0f)));

            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                scene.clear_selection();
                ui.pendingSelect = entt::null;
                ui.lastClicked = entt::null;
            }

            if (!sandbox && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload =
                        ImGui::AcceptDragDropPayload("KITSU_ENTITY")) {
                    const entt::entity dragged =
                        *(const entt::entity*)payload->Data;
                    reparent_dragged(scene, ui, dragged, entt::null);
                }
                ImGui::EndDragDropTarget();
            }
        }
    }
    ImGui::End();
}




std::string selection_context_key(const Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    std::string key;

    for (entt::entity entity : selection) {

        key += std::to_string((u32)entt::to_integral(entity));

        key += ",";

    }

    return key;

}



std::vector<std::string> available_components(const Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    std::vector<std::string> components;



    if (selection.empty()) {

        return components;

    }



    const entt::registry& registry = scene.registry();



    bool allTransform = true;

    bool allMesh = true;

    bool allMaterial = true;

    bool allSprite = true;

    bool allCamera = true;

    bool allLight = true;

    bool allScript = true;

    bool allCanvas = true;

    bool allRect = true;

    bool allPanel = true;

    bool allLayoutGroup = true;

    bool allImage = true;

    bool allLabel = true;

    bool allMask = true;

    bool allButton = true;

    bool allCheckbox = true;

    bool allToggle = true;

    bool allSlider = true;

    bool allProgress = true;

    bool allCanvasGroup = true;

    bool allLayoutElement = true;

    bool allScrollView = true;

    bool allScrollbar = true;

    bool allInputField = true;

    bool allDropdown = true;

    bool allTabBar = true;

    bool allTooltip = true;

    bool allRadio = true;



    for (entt::entity entity : selection) {

        allTransform = allTransform && registry.any_of<Transform>(entity);

        allMesh = allMesh && registry.any_of<MeshRenderer>(entity);

        allMaterial = allMaterial && registry.any_of<MaterialComponent>(entity);

        allSprite = allSprite && registry.any_of<SpriteRenderer>(entity);

        allCamera = allCamera && registry.any_of<CameraComponent>(entity);

        allLight = allLight && registry.any_of<LightComponent>(entity);

        allScript = allScript && registry.any_of<ScriptComponent>(entity);

        allCanvas = allCanvas && registry.any_of<CanvasComponent>(entity);

        allRect = allRect && registry.any_of<RectTransform>(entity);

        allPanel = allPanel && registry.any_of<UIPanel>(entity);

        allLayoutGroup = allLayoutGroup && registry.any_of<LayoutGroup>(entity);

        allImage = allImage && registry.any_of<UIImage>(entity);

        allLabel = allLabel && registry.any_of<UILabel>(entity);

        allMask = allMask && registry.any_of<UIMask>(entity);

        allButton = allButton && registry.any_of<UIButton>(entity);

        allCheckbox = allCheckbox && registry.any_of<UICheckbox>(entity);

        allToggle = allToggle && registry.any_of<UIToggle>(entity);

        allSlider = allSlider && registry.any_of<UISlider>(entity);

        allProgress = allProgress && registry.any_of<UIProgressBar>(entity);

        allCanvasGroup = allCanvasGroup && registry.any_of<UICanvasGroup>(entity);

        allLayoutElement = allLayoutElement && registry.any_of<UILayoutElement>(entity);

        allScrollView = allScrollView && registry.any_of<UIScrollView>(entity);

        allScrollbar = allScrollbar && registry.any_of<UIScrollbar>(entity);

        allInputField = allInputField && registry.any_of<UIInputField>(entity);

        allDropdown = allDropdown && registry.any_of<UIDropdown>(entity);

        allTabBar = allTabBar && registry.any_of<UITabBar>(entity);

        allTooltip = allTooltip && registry.any_of<UITooltip>(entity);

        allRadio = allRadio && registry.any_of<UIRadioGroup>(entity);

    }



    // Default order; user may reorder in the UI.

    if (allTransform) components.push_back("Transform");

    if (allCanvas) components.push_back("Canvas");

    if (allRect) components.push_back("RectTransform");

    if (allPanel) components.push_back("UIPanel");

    if (allImage) components.push_back("UIImage");

    if (allLabel) components.push_back("UILabel");

    if (allMask) components.push_back("UIMask");

    if (allButton) components.push_back("UIButton");

    if (allCheckbox) components.push_back("UICheckbox");

    if (allToggle) components.push_back("UIToggle");

    if (allSlider) components.push_back("UISlider");

    if (allProgress) components.push_back("UIProgressBar");

    if (allCanvasGroup) components.push_back("UICanvasGroup");

    if (allLayoutElement) components.push_back("UILayoutElement");

    if (allScrollView) components.push_back("UIScrollView");

    if (allScrollbar) components.push_back("UIScrollbar");

    if (allInputField) components.push_back("UIInputField");

    if (allDropdown) components.push_back("UIDropdown");

    if (allTabBar) components.push_back("UITabBar");

    if (allTooltip) components.push_back("UITooltip");

    if (allRadio) components.push_back("UIRadioGroup");

    if (allLayoutGroup) components.push_back("LayoutGroup");

    if (allMesh) components.push_back("MeshRenderer");

    if (allMaterial) components.push_back("Material");

    if (allSprite) components.push_back("SpriteRenderer");

    if (allCamera) components.push_back("Camera");

    if (allLight) components.push_back("Light");

    if (allScript) components.push_back("Script");



    return components;

}



void sync_component_order(EditorUI& ui, const std::vector<std::string>& available) {

    std::vector<std::string> ordered;

    ordered.reserve(available.size());



    for (const std::string& id : ui.componentOrder) {

        if (std::find(available.begin(), available.end(), id) != available.end()) {

            ordered.push_back(id);

        }

    }

    for (const std::string& id : available) {

        if (std::find(ordered.begin(), ordered.end(), id) == ordered.end()) {

            ordered.push_back(id);

        }

    }



    ui.componentOrder = ordered;

}



enum class ComponentMenuAction { None, MoveUp, MoveDown, Remove, Copy, Paste };



bool component_header(EditorUI& ui, const char* label, const char* id, ComponentMenuAction& outAction) {

    ImGui::PushID(id);

    outAction = ComponentMenuAction::None;



    const bool open = ImGui::CollapsingHeader(label,

                                              ImGuiTreeNodeFlags_DefaultOpen |

                                                  ImGuiTreeNodeFlags_AllowOverlap);



    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {

        ui.draggingComponent = id;

        ImGui::SetDragDropPayload("KITSU_COMPONENT", id, std::strlen(id) + 1);

        ImGui::TextUnformatted(label);

        ImGui::EndDragDropSource();

    }



    if (ImGui::BeginDragDropTarget()) {

        if (const ImGuiPayload* payload =

                ImGui::AcceptDragDropPayload("KITSU_COMPONENT")) {

            const char* dragged = (const char*)payload->Data;

            if (dragged != nullptr && std::strcmp(dragged, id) != 0) {

                auto& order = ui.componentOrder;

                const auto from = std::find(order.begin(), order.end(), dragged);

                const auto to = std::find(order.begin(), order.end(), id);

                if (from != order.end() && to != order.end()) {

                    std::string draggedId = *from;

                    order.erase(from);

                    const auto insertAt =

                        std::find(order.begin(), order.end(), id);

                    order.insert(insertAt, draggedId);

                }

            }

        }

        ImGui::EndDragDropTarget();

    }



    const float btnSize = ImGui::GetFrameHeight();

    ImGui::SameLine(ImGui::GetContentRegionMax().x - btnSize - 4.0f);

    if (ImGui::SmallButton("...")) ImGui::OpenPopup("##comp_menu");

    if (ImGui::BeginPopup("##comp_menu")) {

        if (ImGui::MenuItem("Mover arriba")) outAction = ComponentMenuAction::MoveUp;

        if (ImGui::MenuItem("Mover abajo")) outAction = ComponentMenuAction::MoveDown;

        ImGui::Separator();

        if (ImGui::MenuItem("Copiar propiedades")) outAction = ComponentMenuAction::Copy;

        const bool canPaste = ui.componentClipboardType == id;

        if (ImGui::MenuItem("Pegar propiedades", nullptr, false, canPaste)) outAction = ComponentMenuAction::Paste;

        ImGui::Separator();

        const bool canRemove = std::strcmp(id, "Transform") != 0;

        if (ImGui::MenuItem("Eliminar componente", nullptr, false, canRemove)) outAction = ComponentMenuAction::Remove;

        ImGui::EndPopup();

    }



    ImGui::PopID();

    return open;

}



void draw_transform_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    bool allCameras = !selection.empty();

    for (entt::entity entity : selection) {

        allCameras = allCameras && registry.any_of<CameraComponent>(entity);

    }



    Vec3 positionSum(0.0f);

    Vec3 eulerSum(0.0f);

    Vec3 scaleSum(0.0f);

    int transformCount = 0;



    for (entt::entity entity : selection) {

        if (const Transform* transform = registry.try_get<Transform>(entity)) {

            positionSum += transform->position;

            eulerSum += glm::degrees(glm::eulerAngles(transform->rotation));

            scaleSum += transform->scale;

            ++transformCount;

        }

    }



    if (transformCount <= 0) {

        return;

    }



    const f32 inverseCount = 1.0f / (f32)transformCount;

    const Vec3 positionAverage = positionSum * inverseCount;

    const Vec3 eulerAverage = eulerSum * inverseCount;

    const Vec3 scaleAverage = scaleSum * inverseCount;



    Vec3 position = positionAverage;

    if (ImGui::DragFloat3("Posición", &position.x, 0.01f)) {

        const Vec3 delta = position - positionAverage;

        for (entt::entity entity : selection) {

            if (Transform* transform = registry.try_get<Transform>(entity)) {

                transform->position += delta;

            }

        }

    }



    Vec3 eulerDegrees = eulerAverage;

    if (ImGui::DragFloat3("Rotación", &eulerDegrees.x, 0.5f)) {

        const Vec3 delta = glm::radians(eulerDegrees - eulerAverage);

        for (entt::entity entity : selection) {

            if (Transform* transform = registry.try_get<Transform>(entity)) {

                transform->rotation =

                    glm::quat(glm::eulerAngles(transform->rotation) + delta);

            }

        }

    }



    if (allCameras) {

        ImGui::BeginDisabled();

    }

    Vec3 scale = scaleAverage;

    if (ImGui::DragFloat3("Escala", &scale.x, 0.01f, 0.001f, 1000.0f)) {

        Vec3 ratio(1.0f);

        for (int axis = 0; axis < 3; ++axis) {

            if (std::abs(scaleAverage[axis]) > 0.00001f) {

                ratio[axis] = scale[axis] / scaleAverage[axis];

            }

        }

        for (entt::entity entity : selection) {

            if (registry.any_of<CameraComponent>(entity)) {

                continue;

            }

            if (Transform* transform = registry.try_get<Transform>(entity)) {

                transform->scale *= ratio;

            }

        }

    }

    if (allCameras) {

        ImGui::EndDisabled();

        ImGui::TextDisabled("La escala no afecta a las cámaras.");

    }

}



std::filesystem::path unique_asset_path(const std::filesystem::path& dst) {

    std::error_code ec;

    if (!std::filesystem::exists(dst, ec)) return dst;

    const auto stem = dst.stem().string();

    const auto ext = dst.extension().string();

    const auto parent = dst.parent_path();

    for (int i=1;i<10000;++i) {

        auto cand = parent / (stem + " " + std::to_string(i) + ext);

        if (!std::filesystem::exists(cand, ec)) return cand;

    }

    return dst;

}



static std::string shell_quote(const std::string& s) {

    std::string out = "'";

    for (char c : s) {

        if (c == '\'') out += "'\\''";

        else out += c;

    }

    out += "'";

    return out;

}



void open_path_default(const std::filesystem::path& path) {

    if (path.empty()) return;

    std::error_code ec;

    std::filesystem::path p = path;

    if (!p.is_absolute()) p = std::filesystem::absolute(p, ec);

    if (ec || !std::filesystem::exists(p, ec)) return;

    const std::string cmd = "xdg-open " + shell_quote(p.string()) + " >/dev/null 2>&1 &";

    std::system(cmd.c_str());

}



void reveal_in_file_manager(const std::filesystem::path& path) {

    if (path.empty()) return;

    std::error_code ec;

    std::filesystem::path p = path;

    if (!p.is_absolute()) p = std::filesystem::absolute(p, ec);

    if (ec || !std::filesystem::exists(p, ec)) return;

    std::filesystem::path dir = std::filesystem::is_directory(p, ec) ? p : p.parent_path();

    const std::string cmd = "xdg-open " + shell_quote(dir.string()) + " >/dev/null 2>&1 &";

    std::system(cmd.c_str());

}

std::string pick_system_file(const char* title, const char* filterName, const char* pattern) {

    std::string cmd = "zenity --file-selection --title=" + shell_quote(title ? title : "Seleccionar archivo");

    if (filterName && pattern) {

        cmd += " --file-filter=" + shell_quote(std::string(filterName) + "|" + pattern);

    }

    cmd += " 2>/dev/null";

    FILE* pipe = popen(cmd.c_str(), "r");

    if (!pipe) return {};

    char buffer[4096];

    std::string out;

    while (fgets(buffer, sizeof(buffer), pipe)) out += buffer;

    pclose(pipe);

    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();

    return out;

}



std::string make_project_relative_asset_path(const std::filesystem::path& absPath, const std::filesystem::path& projectRoot) {

    std::error_code ec;

    std::filesystem::path abs = absPath;

    if (!abs.is_absolute()) abs = std::filesystem::absolute(abs, ec);

    if (!projectRoot.empty()) {

        std::filesystem::path rel = std::filesystem::relative(abs, projectRoot, ec);

        if (!ec && !rel.empty()) {

            std::string s = rel.generic_string();

            if (s.rfind("..", 0) != 0) return s;

        }

    }

    return abs.generic_string();

}



void draw_material_component(Scene& scene, EditorUI& ui); // fwd

void draw_mesh_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    Vec4 colorSum(0.0f);

    int count = 0;

    for (entt::entity entity : selection) {

        if (const MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

            colorSum += mesh->baseColor;

            ++count;

        }

    }

    if (count <= 0) return;



    static const char* kPrimitiveNames[] = {

        "Cubo", "Esfera", "Plano", "Cilindro", "Cono", "Cápsula", "Toro",

    };

    int commonPrimitive = -1;

    bool mixedPrimitive = false;

    for (entt::entity entity : selection) {

        if (const MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

            const int primitive = (int)mesh->primitive;

            if (commonPrimitive < 0) commonPrimitive = primitive;

            else if (commonPrimitive != primitive) mixedPrimitive = true;

        }

    }

    const int primitiveCount = (int)PrimitiveMesh::Count;

    const int safePrimitive = std::clamp(commonPrimitive < 0 ? 0 : commonPrimitive,

                                         0, primitiveCount - 1);

    const char* primitiveLabel = mixedPrimitive

                                     ? "Mixta"

                                     : kPrimitiveNames[safePrimitive];

    if (ImGui::BeginCombo("Primitiva", primitiveLabel)) {

        for (int i = 0; i < primitiveCount; ++i) {

            const bool selected = !mixedPrimitive && commonPrimitive == i;

            if (ImGui::Selectable(kPrimitiveNames[i], selected)) {

                for (entt::entity entity : selection) {

                    if (MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

                        mesh->primitive = (PrimitiveMesh)i;

                    }

                }

            }

            if (selected) ImGui::SetItemDefaultFocus();

        }

        ImGui::EndCombo();

    }



    Vec4 color = colorSum / (f32)count;

    if (ImGui::ColorEdit3("Color base (legacy)", &color.x)) {

        const Vec4 delta = color - (colorSum / (f32)count);

        for (entt::entity entity : selection) {

            if (MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

                mesh->baseColor += delta;

                mesh->baseColor.a = 1.0f;

            }

        }

    }



    // Quick material slots summary

    bool hasMat = false;

    for (entt::entity entity : selection) if (registry.any_of<MaterialComponent>(entity)) hasMat = true;

    if (hasMat) {

        ImGui::TextDisabled("MaterialComponent presente (ver abajo)");

    } else {

        ImGui::TextDisabled("Sin MaterialComponent: usa color base/Standard default");

    }



    bool castShadows = true;

    bool receiveShadows = true;

    for (entt::entity entity : selection) {

        if (const MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

            castShadows = castShadows && mesh->castShadows;

            receiveShadows = receiveShadows && mesh->receiveShadows;

        }

    }

    if (ImGui::Checkbox("Cast Shadows", &castShadows)) {

        for (entt::entity entity : selection) {

            if (MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

                mesh->castShadows = castShadows;

            }

        }

    }

    ImGui::SetItemTooltip("Include this object in the lights' shadow depth maps.");

    if (ImGui::Checkbox("Receive Shadows", &receiveShadows)) {

        for (entt::entity entity : selection) {

            if (MeshRenderer* mesh = registry.try_get<MeshRenderer>(entity)) {

                mesh->receiveShadows = receiveShadows;

            }

        }

    }

    ImGui::SetItemTooltip("Darken this object when another object occludes a light.");

}



void draw_sprite_component(Scene& scene, EditorUI& ui) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();

    if (selection.empty()) return;



    const bool sandbox = sandbox_locks_editing(ui);

    entt::entity primary = entt::null;

    const SpriteRenderer* primarySprite = nullptr;

    for (entt::entity entity : selection) {

        if (const auto* sprite = registry.try_get<SpriteRenderer>(entity)) {

            if (primarySprite == nullptr) {

                primary = entity;

                primarySprite = sprite;

            }

        }

    }

    if (primarySprite == nullptr || !registry.valid(primary)) return;



    Vec4 colorSum(0.0f);

    Vec2 sizeSum(0.0f);

    Vec2 pivotSum(0.0f);

    int count = 0;

    bool allFlipX = true;

    bool allFlipY = true;

    bool sameTexture = true;

    bool sameFilter = true;

    bool sameWrap = true;

    bool sameSortingLayer = true;

    bool sameOrder = true;

    bool sameCull = true;

    std::string texturePath = primarySprite->texturePath;

    TextureFilter filter = primarySprite->filter;

    TextureWrap wrap = primarySprite->wrap;

    CullMode cull = primarySprite->cull;

    int sortingLayer = primarySprite->sortingLayer;

    int orderInLayer = primarySprite->orderInLayer;



    for (entt::entity entity : selection) {

        const auto* sprite = registry.try_get<SpriteRenderer>(entity);

        if (sprite == nullptr) continue;

        colorSum += sprite->color;

        sizeSum += sprite->size;

        pivotSum += sprite->pivot;

        allFlipX = allFlipX && sprite->flipX;

        allFlipY = allFlipY && sprite->flipY;

        sameTexture = sameTexture && sprite->texturePath == texturePath;

        sameFilter = sameFilter && sprite->filter == filter;

        sameWrap = sameWrap && sprite->wrap == wrap;

        sameSortingLayer = sameSortingLayer && sprite->sortingLayer == sortingLayer;

        sameOrder = sameOrder && sprite->orderInLayer == orderInLayer;

        sameCull = sameCull && sprite->cull == cull;

        ++count;

    }

    if (count <= 0) return;



    const Vec4 colorAverage = colorSum / (f32)count;

    const Vec2 sizeAverage = sizeSum / (f32)count;

    const Vec2 pivotAverage = pivotSum / (f32)count;



    // Texture path, with drag & drop and file picker.

    char pathBuf[512];

    std::snprintf(pathBuf, sizeof(pathBuf), "%s",

                  sameTexture ? texturePath.c_str() : "(varios)");

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 30.0f);

    bool pathEdited = ImGui::InputText("##sprite_texture", pathBuf, sizeof(pathBuf));

    bool pathDropped = false;

    if (!sandbox && ImGui::BeginDragDropTarget()) {

        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {

            std::string dropped((const char*)payload->Data,

                                payload->DataSize ? payload->DataSize - 1 : 0);

            if (is_texture_path(dropped)) {

                texturePath = dropped;

                pathDropped = true;

            }

        }

        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

            const size_t pathCount = payload->DataSize / sizeof(std::filesystem::path);

            const auto* paths = (const std::filesystem::path*)payload->Data;

            for (size_t k = 0; k < pathCount; ++k) {

                if (is_texture_path(paths[k])) {

                    texturePath = make_project_relative_asset_path(paths[k], ui.assetRoot);

                    pathDropped = true;

                    break;

                }

            }

        }

        ImGui::EndDragDropTarget();

    }

    ImGui::SameLine();

    if (ImGui::Button("...##sprite_texture_pick")) {

        const std::string picked = pick_system_file(

            "Seleccionar textura de sprite", "Imagenes",

            "*.png *.jpg *.jpeg *.tga *.bmp *.hdr *.psd");

        if (!picked.empty()) {

            texturePath = make_project_relative_asset_path(

                std::filesystem::path(picked), ui.assetRoot);

            pathDropped = true;

        }

    }

    ImGui::SameLine();

    ImGui::TextUnformatted("Textura");

    if (pathDropped || pathEdited) {

        for (entt::entity entity : selection) {

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity)) {

                sprite->texturePath = texturePath;

            }

        }

    }

    if (texturePath.empty()) {

        ImGui::TextDisabled("Sin textura: se dibuja un cuadro blanco tintado.");

    }



    Vec4 color = colorAverage;

    if (ImGui::ColorEdit4("Color", &color.x)) {

        const Vec4 delta = color - colorAverage;

        for (entt::entity entity : selection) {

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity)) {

                sprite->color += delta;

                sprite->color = glm::clamp(sprite->color, Vec4(0.0f), Vec4(1.0f));

            }

        }

    }



    Vec2 size = sizeAverage;

    if (ImGui::DragFloat2("Tamaño", &size.x, 0.01f, 0.000001f, 10000.0f)) {

        const Vec2 delta = size - sizeAverage;

        for (entt::entity entity : selection) {

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity)) {

                sprite->size = glm::max(sprite->size + delta, Vec2(0.000001f));

            }

        }

    }

    ImGui::SetItemTooltip("Tamaño del sprite en unidades de mundo.");



    Vec2 pivot = pivotAverage;

    if (ImGui::DragFloat2("Pivote", &pivot.x, 0.005f, 0.0f, 1.0f)) {

        const Vec2 delta = pivot - pivotAverage;

        for (entt::entity entity : selection) {

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity)) {

                sprite->pivot = glm::clamp(sprite->pivot + delta, Vec2(0.0f), Vec2(1.0f));

            }

        }

    }

    ImGui::SetItemTooltip("Punto de anclaje normalizado. (0,0) = esquina inferior izquierda, (0.5,0.5) = centro.");



    bool flipX = allFlipX;

    bool flipY = allFlipY;

    if (ImGui::Checkbox("Voltear X", &flipX)) {

        for (entt::entity entity : selection)

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                sprite->flipX = flipX;

    }

    ImGui::SameLine();

    if (ImGui::Checkbox("Voltear Y", &flipY)) {

        for (entt::entity entity : selection)

            if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                sprite->flipY = flipY;

    }



    const char* filterNames[] = {"Point", "Bilinear", "Trilinear"};

    int filterIndex = sameFilter ? (int)filter : -1;

    const char* filterLabel = filterIndex >= 0 ? filterNames[filterIndex] : "Mixto";

    if (ImGui::BeginCombo("Filtro", filterLabel)) {

        for (int i = 0; i < 3; ++i) {

            if (ImGui::Selectable(filterNames[i], filterIndex == i)) {

                for (entt::entity entity : selection)

                    if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                        sprite->filter = (TextureFilter)i;

            }

        }

        ImGui::EndCombo();

    }

    ImGui::SetItemTooltip("Usa Point para pixel art; Bilinear/Trilinear para imágenes suaves.");



    const char* wrapNames[] = {"Repeat", "Clamp", "Mirror"};

    int wrapIndex = sameWrap ? (int)wrap : -1;

    const char* wrapLabel = wrapIndex >= 0 ? wrapNames[wrapIndex] : "Mixto";

    if (ImGui::BeginCombo("Wrap", wrapLabel)) {

        for (int i = 0; i < 3; ++i) {

            if (ImGui::Selectable(wrapNames[i], wrapIndex == i)) {

                for (entt::entity entity : selection)

                    if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                        sprite->wrap = (TextureWrap)i;

            }

        }

        ImGui::EndCombo();

    }



    const char* cullNames[] = {"Back", "Front", "None"};

    int cullIndex = sameCull ? (int)cull : -1;

    const char* cullLabel = cullIndex >= 0 ? cullNames[cullIndex] : "Mixto";

    if (ImGui::BeginCombo("Culling", cullLabel)) {

        for (int i = 0; i < 3; ++i) {

            if (ImGui::Selectable(cullNames[i], cullIndex == i)) {

                for (entt::entity entity : selection)

                    if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                        sprite->cull = (CullMode)i;

            }

        }

        ImGui::EndCombo();

    }

    ImGui::SetItemTooltip("Back descarta caras traseras (por defecto). None muestra ambos lados.");



    int layer = sameSortingLayer ? sortingLayer : primarySprite->sortingLayer;

    if (ImGui::DragInt("Sorting Layer", &layer, 0.1f)) {

        if (sameSortingLayer) {

            const int delta = layer - sortingLayer;

            for (entt::entity entity : selection)

                if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                    sprite->sortingLayer += delta;

        } else {

            for (entt::entity entity : selection)

                if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                    sprite->sortingLayer = layer;

        }

    }

    int order = sameOrder ? orderInLayer : primarySprite->orderInLayer;

    if (ImGui::DragInt("Order In Layer", &order, 0.1f)) {

        if (sameOrder) {

            const int delta = order - orderInLayer;

            for (entt::entity entity : selection)

                if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                    sprite->orderInLayer += delta;

        } else {

            for (entt::entity entity : selection)

                if (auto* sprite = registry.try_get<SpriteRenderer>(entity))

                    sprite->orderInLayer = order;

        }

    }    ImGui::SetItemTooltip("Menor se dibuja antes (detrás). El orden dentro de la capa también importa.");

}



void draw_material_component(Scene& scene, EditorUI& ui) {    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();

    if (selection.empty()) return;



    // Play (sandbox): el drag & drop de assets no debe tocar materiales ni

    // escribir .kmat reales. BeginDisabled no bloquea drag-drop targets.

    const bool sandbox = sandbox_locks_editing(ui);



    entt::entity primary = selection.front();

    auto* pmc = registry.try_get<MaterialComponent>(primary);

    if (!pmc) {

        if (ImGui::Button("Añadir MaterialComponent")) {

            for (auto e : selection) {

                if (!registry.any_of<MaterialComponent>(e)) {

                    auto& mc = registry.emplace<MaterialComponent>(e);

                    mc.slots.push_back(MaterialSlot{});

                }

            }

        }

        ImGui::SameLine();

        if (ImGui::Button("Añadir material local")) {

            for (auto e : selection) {

                if (!registry.any_of<MaterialComponent>(e)) {

                    auto& mc = registry.emplace<MaterialComponent>(e);

                    MaterialSlot slot;

                    slot.local = true;

                    slot.data = material_make_default();

                    slot.data.name = "Material local";

                    mc.slots.push_back(std::move(slot));

                }

            }

            ui.sceneDirty = true;

        }

        return;

    }



    if (pmc->slots.empty()) pmc->slots.push_back(MaterialSlot{});

    if (ui.materialSelectedSlot < 0) ui.materialSelectedSlot = 0;

    if (ui.materialSelectedSlot >= (int)pmc->slots.size()) ui.materialSelectedSlot = (int)pmc->slots.size() - 1;



    auto applyToSelectionSlots = [&](auto fn) {

        for (auto e : selection) {

            auto* mc = registry.try_get<MaterialComponent>(e);

            if (mc) fn(*mc);

        }

    };



    ImGui::TextDisabled("Slots");

    if (ImGui::BeginListBox("##material_slots", ImVec2(-FLT_MIN, ImGui::GetTextLineHeightWithSpacing() * 4.5f))) {

        for (int i = 0; i < (int)pmc->slots.size(); ++i) {

            const MaterialSlot& slotRef = pmc->slots[(size_t)i];

            std::string label = std::string("Slot ") + std::to_string(i) + "  ";

            if (slotRef.local) {

                label += "[Local] ";

                label += slotRef.data.name.empty() ? "Material" : slotRef.data.name;

            } else if (slotRef.materialPath.empty()) {

                label += "[Vacío]";

            } else {

                label += std::filesystem::path(slotRef.materialPath).filename().string();

            }

            const bool sel = ui.materialSelectedSlot == i;

            if (ImGui::Selectable(label.c_str(), sel)) ui.materialSelectedSlot = i;

            if (!sandbox && ImGui::BeginDragDropTarget()) {

                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {

                    std::string dropped((const char*)payload->Data, payload->DataSize ? payload->DataSize - 1 : 0);

                    if (dropped.size() >= 5 && dropped.substr(dropped.size() - 5) == ".kmat") {

                        applyToSelectionSlots([&](MaterialComponent& mc) {

                            if ((int)mc.slots.size() <= i) mc.slots.resize((size_t)i + 1);

                            mc.slots[(size_t)i].materialPath = dropped;

                            mc.slots[(size_t)i].local = false;

                        });

                    }

                }

                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

                    size_t count = payload->DataSize / sizeof(std::filesystem::path);

                    auto* paths = (const std::filesystem::path*)payload->Data;

                    for (size_t k = 0; k < count; ++k) {

                        std::string dropped = paths[k].string();

                        if (dropped.size() >= 5 && dropped.substr(dropped.size() - 5) == ".kmat") {

                            applyToSelectionSlots([&](MaterialComponent& mc) {

                                if ((int)mc.slots.size() <= i) mc.slots.resize((size_t)i + 1);

                                mc.slots[(size_t)i].materialPath = dropped;

                                mc.slots[(size_t)i].local = false;

                            });

                            break;

                        }

                    }

                }

                ImGui::EndDragDropTarget();

            }

        }

        ImGui::EndListBox();

    }



    const std::filesystem::path projectRoot =

        project_root_dir().empty() ? ui.assetRoot : std::filesystem::path(project_root_dir());

    const std::filesystem::path materialAssetDir = projectRoot / "assets" / "materials";



    if (!sandbox) {

        if (ImGui::Button("Nuevo local")) {

            const int slot = ui.materialSelectedSlot;

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if ((int)mc.slots.size() <= slot) mc.slots.resize((size_t)slot + 1);

                MaterialSlot& s = mc.slots[(size_t)slot];

                s.local = true;

                s.materialPath.clear();

                s.data = material_make_default();

                s.data.name = "Material local";

            });

            ui.sceneDirty = true;

        }

        ImGui::SameLine();

        if (ImGui::Button("Nuevo asset")) {

            std::error_code ec;

            std::filesystem::create_directories(materialAssetDir, ec);

            const std::filesystem::path dst =

                unique_asset_path(materialAssetDir / "NuevoMaterial.kmat");

            MaterialData md = material_make_default();

            md.name = dst.stem().string();

            std::string merr;

            if (MaterialCache::save_to_file(dst, md, merr)) {

                const std::string rel =

                    make_project_relative_asset_path(dst, projectRoot);

                const int slot = ui.materialSelectedSlot;

                applyToSelectionSlots([&](MaterialComponent& mc) {

                    if ((int)mc.slots.size() <= slot) mc.slots.resize((size_t)slot + 1);

                    mc.slots[(size_t)slot].materialPath = rel;

                    mc.slots[(size_t)slot].local = false;

                });

                asset_guid_ensure_meta(dst, true);

                ui.sceneDirty = true;

            } else {

                log::error("No se pudo crear material: %s", merr.c_str());

            }

        }

        ImGui::SameLine();

        if (ImGui::Button("+")) {

            applyToSelectionSlots([&](MaterialComponent& mc) { mc.slots.push_back(MaterialSlot{}); });

            ui.materialSelectedSlot = (int)pmc->slots.size(); // clamp below

        }

        ImGui::SameLine();

        const bool canRemove = pmc->slots.size() > 1;

        if (!canRemove) ImGui::BeginDisabled();

        if (ImGui::Button("-")) {

            const int slot = ui.materialSelectedSlot;

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if ((int)mc.slots.size() > 1 && slot >= 0 && slot < (int)mc.slots.size()) {

                    mc.slots.erase(mc.slots.begin() + slot);

                }

            });

            if (ui.materialSelectedSlot >= (int)pmc->slots.size() - 1) ui.materialSelectedSlot = std::max(0, (int)pmc->slots.size() - 2);

        }

        if (!canRemove) ImGui::EndDisabled();

        ImGui::SameLine();

        if (ImGui::Button("Limpiar")) {

            const int slot = ui.materialSelectedSlot;

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if (slot >= 0 && slot < (int)mc.slots.size()) {

                    mc.slots[(size_t)slot].materialPath.clear();

                    mc.slots[(size_t)slot].local = false;

                    mc.slots[(size_t)slot].data = MaterialData{};

                }

            });

            ui.sceneDirty = true;

        }

    }



    if (ui.materialSelectedSlot >= (int)pmc->slots.size()) ui.materialSelectedSlot = std::max(0, (int)pmc->slots.size() - 1);

    const int slot = ui.materialSelectedSlot;

    MaterialSlot& slotRef = pmc->slots[(size_t)slot];

    bool local = slotRef.local;

    std::string matPath = slotRef.materialPath;



    if (!local && !matPath.empty() && asset_reference_is_guid(matPath)) {

        // Self-heal old scenes that still contain a GUID: rebuild the index and

        // replace the slot with the resolved project-relative path.

        std::string resolved = asset_reference_to_path(matPath);

        if (asset_reference_is_guid(resolved)) {

            // Only rescan once per unresolved reference; otherwise a genuinely

            // missing .meta would rebuild the whole project every frame.

            static std::string lastUnresolvedGuid;

            if (lastUnresolvedGuid != resolved) {

                lastUnresolvedGuid = resolved;

                asset_guid_rebuild();

                resolved = asset_reference_to_path(matPath);

            }

        }

        if (!asset_reference_is_guid(resolved)) {

            const std::filesystem::path resolvedPath(resolved);

            const std::string healed =

                resolvedPath.is_absolute()

                    ? make_project_relative_asset_path(resolvedPath, projectRoot)

                    : resolved;

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if (slot < (int)mc.slots.size()) mc.slots[(size_t)slot].materialPath = healed;

            });

            slotRef.materialPath = healed;

            matPath = healed;

            ui.sceneDirty = true;

        }

    }



    if (local) {

        ImGui::TextDisabled("Material local (embebido en la escena)");

        char localName[128];

        std::snprintf(localName, sizeof(localName), "%s", slotRef.data.name.c_str());

        if (ImGui::InputText("Nombre##local_mat", localName, sizeof(localName))) {

            slotRef.data.name = localName;

            ui.sceneDirty = true;

        }

    } else {

        char buf[512];

        std::snprintf(buf, sizeof(buf), "%s", matPath.c_str());

        if (ImGui::InputText("Material", buf, sizeof(buf))) {

            const std::string np = buf;

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if ((int)mc.slots.size() <= slot) mc.slots.resize((size_t)slot + 1);

                mc.slots[(size_t)slot].materialPath = np;

                mc.slots[(size_t)slot].local = false;

            });

            ui.sceneDirty = true;

        }

        if (!sandbox && ImGui::BeginDragDropTarget()) {

            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {

                std::string dropped((const char*)payload->Data, payload->DataSize ? payload->DataSize - 1 : 0);

                if (dropped.size() >= 5 && dropped.substr(dropped.size() - 5) == ".kmat") {

                    applyToSelectionSlots([&](MaterialComponent& mc) {

                        if ((int)mc.slots.size() <= slot) mc.slots.resize((size_t)slot + 1);

                        mc.slots[(size_t)slot].materialPath = dropped;

                        mc.slots[(size_t)slot].local = false;

                    });

                    ui.sceneDirty = true;

                }

            }

            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

                size_t count = payload->DataSize / sizeof(std::filesystem::path);

                auto* paths = (const std::filesystem::path*)payload->Data;

                for (size_t k = 0; k < count; ++k) {

                    std::string dropped = paths[k].string();

                    if (dropped.size() >= 5 && dropped.substr(dropped.size() - 5) == ".kmat") {

                        applyToSelectionSlots([&](MaterialComponent& mc) {

                            if ((int)mc.slots.size() <= slot) mc.slots.resize((size_t)slot + 1);

                            mc.slots[(size_t)slot].materialPath = dropped;

                            mc.slots[(size_t)slot].local = false;

                        });

                        ui.sceneDirty = true;

                        break;

                    }

                }

            }

            ImGui::EndDragDropTarget();

        }

    }



    ImGui::Separator();

    if (!local && matPath.empty()) {

        ImGui::TextDisabled("Selecciona o crea un material para editar sus propiedades.");

        return;

    }



    MaterialData mdStorage;

    std::filesystem::path fp;

    if (local) {

        mdStorage = slotRef.data;

    } else {

        const std::string resolved = resolve_asset_path(matPath);

        if (asset_reference_is_guid(resolved)) {

            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1),

                               "Referencia GUID no resuelta: %s", resolved.c_str());

            ImGui::TextDisabled("El .meta del material no está en el proyecto o se perdió.");

            return;

        }

        fp = resolved;

        std::string err;

        if (!MaterialCache::load_from_file(fp, mdStorage, err)) {

            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "No se pudo cargar: %s", err.c_str());

            return;

        }

    }



    MaterialData& md = local ? slotRef.data : mdStorage;



    if (!sandbox) {

        if (!local && ImGui::Button("Hacer local")) {

            MaterialData localCopy = md;

            if (localCopy.name.empty())

                localCopy.name = std::filesystem::path(matPath).stem().string();

            applyToSelectionSlots([&](MaterialComponent& mc) {

                if (slot < (int)mc.slots.size()) {

                    mc.slots[(size_t)slot].local = true;

                    mc.slots[(size_t)slot].materialPath.clear();

                    mc.slots[(size_t)slot].data = localCopy;

                }

            });

            ui.sceneDirty = true;

            return;

        }

        if (!local) ImGui::SameLine();

        if (ImGui::Button("Guardar como...")) {

            ui.materialSaveAsData = md;

            if (ui.materialSaveAsData.name.empty()) {

                ui.materialSaveAsData.name = local

                    ? std::string("Material local")

                    : std::filesystem::path(matPath).stem().string();

            }

            std::snprintf(ui.materialSaveAsName, sizeof(ui.materialSaveAsName), "%s",

                          ui.materialSaveAsData.name.c_str());

            ui.materialSaveAsEntity = primary;

            ui.materialSaveAsSlot = slot;

            ui.materialSaveAsLink = true;

            ui.materialSaveAsRequest = true;

        }

        ImGui::Separator();

    }



    bool changed = false;

    auto isTextureExt = [](const std::string& p) {

        std::string ext = std::filesystem::path(p).extension().string();

        for (char& c : ext) c = (char)std::tolower((unsigned char)c);

        return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".hdr" || ext == ".psd";

    };

    auto textureProjectRoot = ui.assetRoot;

    auto sectionHeader = [&](const char* label) {

        ImGui::Spacing();

        ImGui::SeparatorText(label);

    };

    auto textureSlot = [&](const char* label, TextureRef& tex) {

        ImGui::PushID(label);

        char buf[512]; std::snprintf(buf, sizeof(buf), "%s", tex.path.c_str());

        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 34.0f);

        bool edited = ImGui::InputText("##path", buf, sizeof(buf));

        bool dropped = false;

        if (!sandbox && ImGui::BeginDragDropTarget()) {

            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {

                std::string d((const char*)payload->Data, payload->DataSize ? payload->DataSize - 1 : 0);

                if (isTextureExt(d)) { tex.path = d; changed = true; dropped = true; }

            }

            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

                size_t count = payload->DataSize / sizeof(std::filesystem::path);

                auto* paths = (const std::filesystem::path*)payload->Data;

                for (size_t k = 0; k < count; ++k) {

                    std::string d = make_project_relative_asset_path(paths[k], textureProjectRoot);

                    if (isTextureExt(d)) { tex.path = d; changed = true; dropped = true; break; }

                }

            }

            ImGui::EndDragDropTarget();

        }

        if (edited && !dropped) { tex.path = buf; changed = true; }

        ImGui::SameLine();

        if (ImGui::Button("...")) {

            std::string picked = pick_system_file("Seleccionar textura", "Imagenes", "*.png *.jpg *.jpeg *.tga *.bmp *.hdr *.psd");

            if (!picked.empty()) {

                tex.path = make_project_relative_asset_path(std::filesystem::path(picked), textureProjectRoot);

                changed = true;

            }

        }

        ImGui::SameLine();

        ImGui::TextUnformatted(label);



        if (!tex.path.empty()) {

            ImGui::SameLine();

            ImGui::TextDisabled("[ajustes]");

            ImGui::Indent(18.0f);

            if (ImGui::TreeNodeEx("Opciones de textura", ImGuiTreeNodeFlags_SpanAvailWidth)) {

                changed |= ImGui::DragFloat2("Tiling##tex", &tex.tiling.x, 0.01f);

                changed |= ImGui::DragFloat2("Offset##tex", &tex.offset.x, 0.01f);



                const char* filterNames[] = {"Point", "Bilinear", "Trilinear"};

                int filter = (int)tex.filter;

                if (ImGui::Combo("Filtro##tex", &filter, filterNames, 3)) { tex.filter = (TextureFilter)filter; changed = true; }



                const char* wrapNames[] = {"Repeat", "Clamp", "Mirror"};

                int wrap = (int)tex.wrap;

                if (ImGui::Combo("Wrap##tex", &wrap, wrapNames, 3)) { tex.wrap = (TextureWrap)wrap; changed = true; }



                const char* compNames[] = {"None", "Default"};

                int comp = (int)tex.compression;

                if (ImGui::Combo("Compresión##tex", &comp, compNames, 2)) { tex.compression = (TextureCompression)comp; changed = true; }



                ImGui::TextDisabled("Nota: compresión se guarda en el .kmat (aplicación GPU pendiente).");

                if (ImGui::SmallButton("Limpiar textura")) { tex.path.clear(); changed = true; }

                ImGui::TreePop();

            }

            ImGui::Unindent(18.0f);

        }



        ImGui::PopID();

    };



    sectionHeader("Material");

    char nameBuf[128];

    std::snprintf(nameBuf, sizeof(nameBuf), "%s", md.name.c_str());

    if (ImGui::InputText("Nombre##material", nameBuf, sizeof(nameBuf))) { md.name = nameBuf; changed = true; }



    const char* shaders[] = {"Standard", "Specular", "Diffuse", "Unlit"};

    int sh = (int)md.shader;

    if (ImGui::Combo("Shader", &sh, shaders, 4)) { md.shader = (MaterialShader)sh; changed = true; }

    const char* modes[] = {"Opaque", "Cutout", "Transparent"};

    int rm = (int)md.renderMode;

    if (ImGui::Combo("Render Mode", &rm, modes, 3)) { md.renderMode = (MaterialRenderMode)rm; changed = true; }

    if (md.renderMode == MaterialRenderMode::Cutout)

        changed |= ImGui::SliderFloat("Alpha Cutoff", &md.alphaCutoff, 0.0f, 1.0f);



    sectionHeader("Opciones avanzadas");

    const char* cullNames[] = {"Back", "Front", "None"};

    int cull = (int)md.cull;

    if (ImGui::Combo("Culling", &cull, cullNames, 3)) { md.cull = (CullMode)cull; changed = true; }

    ImGui::SetItemTooltip("Back = descarta caras traseras (por defecto). None = material a doble cara.");



    const char* shadingNames[] = {"Per Pixel", "Per Vertex"};

    int shading = (int)md.shading;

    if (ImGui::Combo("Sombreado", &shading, shadingNames, 2)) { md.shading = (ShadingModel)shading; changed = true; }

    if (md.shading == ShadingModel::PerVertex) {

        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f),

                           "Per Vertex: sin sombras ni normal maps.");

    }



    if (md.renderMode == MaterialRenderMode::Transparent) {

        const char* blendNames[] = {"Alpha", "Additive", "Multiply", "Premultiplied"};

        int blend = (int)md.blend;

        if (ImGui::Combo("Blending", &blend, blendNames, 4)) { md.blend = (BlendMode)blend; changed = true; }

    }



    changed |= ImGui::Checkbox("Depth Test", &md.depthTest);

    ImGui::SameLine();

    changed |= ImGui::Checkbox("Depth Write", &md.depthWrite);

    ImGui::SetItemTooltip("Los materiales transparentes suelen desactivar Depth Write.");



    bool autoQueue = md.renderQueue < 0;

    if (ImGui::Checkbox("Render Queue automática", &autoQueue)) {

        md.renderQueue = autoQueue ? -1 : material_effective_render_queue(md);

        changed = true;

    }

    if (autoQueue) {

        ImGui::TextDisabled("Render Queue efectiva: %d",

                            material_effective_render_queue(md));

    } else {

        changed |= ImGui::DragInt("Render Queue", &md.renderQueue, 1.0f, 0, 6000);

    }



    if (md.shader == MaterialShader::Standard) {

        sectionHeader("Albedo");

        changed |= ImGui::ColorEdit4("Color##albedo", &md.albedoColor.x);

        textureSlot("Albedo Map", md.albedoMap);



        sectionHeader("Superficie");

        changed |= ImGui::SliderFloat("Metallic", &md.metallic, 0.0f, 1.0f);

        changed |= ImGui::SliderFloat("Smoothness", &md.smoothness, 0.0f, 1.0f);

        textureSlot("Metallic Map", md.metallicMap);



        sectionHeader("Normal");

        textureSlot("Normal Map", md.normalMap);

        changed |= ImGui::SliderFloat("Normal Scale", &md.normalScale, 0.0f, 2.0f);



        sectionHeader("Oclusión");

        textureSlot("Occlusion Map", md.occlusionMap);

        changed |= ImGui::SliderFloat("Occlusion Strength", &md.occlusionStrength, 0.0f, 1.0f);



        sectionHeader("Emisión");

        changed |= ImGui::ColorEdit3("Color##emission", &md.emissionColor.x);

        changed |= ImGui::DragFloat("Intensidad##emission", &md.emissionIntensity, 0.01f, 0.0f, 100.0f);

        textureSlot("Emission Map", md.emissionMap);

    } else if (md.shader == MaterialShader::Specular) {

        sectionHeader("Diffuse");

        changed |= ImGui::ColorEdit4("Color##diffuse", &md.albedoColor.x);

        textureSlot("Diffuse Map", md.albedoMap);



        sectionHeader("Specular");

        changed |= ImGui::ColorEdit4("Color##specular", &md.specularColor.x);

        changed |= ImGui::SliderFloat("Glossiness", &md.glossiness, 0.0f, 1.0f);

        textureSlot("Specular Map", md.specularMap);



        sectionHeader("Normal");

        textureSlot("Normal Map", md.normalMap);



        sectionHeader("Emisión");

        changed |= ImGui::ColorEdit3("Color##emission", &md.emissionColor.x);

        changed |= ImGui::DragFloat("Intensidad##emission", &md.emissionIntensity, 0.01f, 0.0f, 100.0f);

        textureSlot("Emission Map", md.emissionMap);

    } else if (md.shader == MaterialShader::Diffuse) {

        sectionHeader("Albedo");

        changed |= ImGui::ColorEdit4("Color##albedo", &md.albedoColor.x);

        textureSlot("Albedo Map", md.albedoMap);



        sectionHeader("Normal");

        textureSlot("Normal Map", md.normalMap);

    } else {

        sectionHeader("Color");

        changed |= ImGui::ColorEdit4("Color##unlit", &md.albedoColor.x);

        textureSlot("Map", md.albedoMap);

    }



    sectionHeader("UV (legacy)");

    changed |= ImGui::DragFloat2("Tiling##mat", &md.tiling.x, 0.01f);

    changed |= ImGui::DragFloat2("Offset##mat", &md.offset.x, 0.01f);

    ImGui::TextDisabled("Las texturas usan su propio tiling/offset; estos quedan como fallback.");



    if (changed) {

        if (local) {

            // The slot already points at slotRef.data; the scene snapshot is

            // what persists it.

            ui.sceneDirty = true;

        } else {

            std::string serr;

            if (!MaterialCache::save_to_file(fp, md, serr)) {

                log::warn("No se pudo guardar material: %s", serr.c_str());

            }

        }

    }

}



void draw_material_save_as_popup(EditorUI& ui, Scene& scene) {

    if (ui.materialSaveAsRequest) {

        ImGui::OpenPopup("Guardar material como");

        ui.materialSaveAsRequest = false;

    }



    if (!ImGui::BeginPopupModal("Guardar material como", nullptr,

                                ImGuiWindowFlags_AlwaysAutoResize)) {

        return;

    }



    const std::filesystem::path projectRoot =

        project_root_dir().empty() ? ui.assetRoot : std::filesystem::path(project_root_dir());

    const std::filesystem::path materialDir = projectRoot / "assets" / "materials";



    ImGui::TextDisabled("Carpeta: %s", materialDir.string().c_str());

    ImGui::SetNextItemWidth(360.0f);

    const bool submit = ImGui::InputText(

        "##save_as_name", ui.materialSaveAsName, sizeof(ui.materialSaveAsName),

        ImGuiInputTextFlags_EnterReturnsTrue);

    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);

    ImGui::Checkbox("Vincular al slot seleccionado", &ui.materialSaveAsLink);

    ImGui::TextDisabled("Si no se vincula, solo se crea una copia .kmat.");



    if (ImGui::Button("Guardar", ImVec2(120.0f, 0.0f)) || submit) {

        std::string name = ui.materialSaveAsName;

        while (!name.empty() && (name.back() == ' ' || name.back() == '/')) name.pop_back();

        if (name.empty()) name = "Material";

        if (std::filesystem::path(name).extension() != ".kmat") name += ".kmat";



        std::error_code ec;

        std::filesystem::create_directories(materialDir, ec);

        const std::filesystem::path dst = unique_asset_path(materialDir / name);

        MaterialData data = ui.materialSaveAsData;

        if (data.name.empty()) data.name = dst.stem().string();



        std::string err;

        if (!MaterialCache::save_to_file(dst, data, err)) {

            log::error("Guardar material como: %s", err.c_str());

        } else {

            asset_guid_ensure_meta(dst, true);

            log::info("Material guardado: %s", dst.string().c_str());

            if (ui.materialSaveAsLink && ui.materialSaveAsEntity != entt::null &&

                scene.registry().valid(ui.materialSaveAsEntity)) {

                if (auto* mc = scene.registry().try_get<MaterialComponent>(

                        ui.materialSaveAsEntity)) {

                    const int slot = ui.materialSaveAsSlot;

                    if (slot >= 0) {

                        if ((int)mc->slots.size() <= slot) {

                            mc->slots.resize((size_t)slot + 1);

                        }

                        MaterialSlot& s = mc->slots[(size_t)slot];

                        s.materialPath = make_project_relative_asset_path(dst, projectRoot);

                        s.local = false;

                        s.data = MaterialData{};

                        ui.sceneDirty = true;

                    }

                }

            }

            ImGui::CloseCurrentPopup();

        }

    }

    ImGui::SameLine();

    if (ImGui::Button("Cancelar", ImVec2(120.0f, 0.0f)) ||

        ImGui::IsKeyPressed(ImGuiKey_Escape)) {

        ImGui::CloseCurrentPopup();

    }

    ImGui::EndPopup();

}



void draw_light_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    int count = 0;

    Vec3 colorSum(0.0f);

    f32 intensitySum = 0.0f, rangeSum = 0.0f, innerSum = 0.0f, outerSum = 0.0f;

    f32 biasSum = 0.0f, normalBiasSum = 0.0f, strengthSum = 0.0f;

    f32 softnessSum = 0.0f, nearSum = 0.0f, farSum = 0.0f, distanceSum = 0.0f;

    int resolutionSum = 0;

    bool allShadows = true;

    int commonType = -1;

    for (entt::entity entity : selection) {

        if (const LightComponent* l = registry.try_get<LightComponent>(entity)) {

            colorSum += l->color; intensitySum += l->intensity; rangeSum += l->range;

            innerSum += l->spotInner; outerSum += l->spotOuter; allShadows = allShadows && l->castShadows;

            biasSum += l->shadowBias; normalBiasSum += l->shadowNormalBias;

            strengthSum += l->shadowStrength; softnessSum += l->shadowSoftness;

            nearSum += l->shadowNear; farSum += l->shadowFar;

            distanceSum += l->shadowDistance; resolutionSum += l->shadowResolution;

            int t = (int)l->type; if (commonType == -1) commonType = t; else if (commonType != t) commonType = -2;

            ++count;

        }

    }

    if (count <= 0) return;



    auto tip = [](const char* text) { ImGui::SetItemTooltip("%s", text); };

    const f32 invCount = 1.0f / (f32)count;



    Vec3 color = colorSum * invCount;

    f32 intensity = intensitySum * invCount;

    f32 range = rangeSum * invCount;

    f32 innerDeg = glm::degrees(innerSum * invCount);

    f32 outerDeg = glm::degrees(outerSum * invCount);

    f32 shadowBias = biasSum * invCount;

    f32 shadowNormalBias = normalBiasSum * invCount;

    f32 shadowStrength = strengthSum * invCount;

    f32 shadowSoftness = softnessSum * invCount;

    f32 shadowNear = nearSum * invCount;

    f32 shadowFar = farSum * invCount;

    f32 shadowDistance = distanceSum * invCount;

    int shadowResolution = resolutionSum / count;

    bool shadows = allShadows;



    const char* types[] = {"Directional", "Point", "Spot"};

    int typeIdx = commonType >= 0 ? commonType : 0;

    const char* typeLabel = commonType >= 0 ? types[typeIdx] : "Mixed";

    if (ImGui::BeginCombo("Type", typeLabel)) {

        for (int i = 0; i < 3; ++i) {

            bool sel = (commonType == i);

            if (ImGui::Selectable(types[i], sel)) {

                for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->type = (LightType)i;

            }

            if (sel) ImGui::SetItemDefaultFocus();

        }

        ImGui::EndCombo();

    }

    tip("Light type: Directional (sun), Point (omni) or Spot.");



    if (ImGui::ColorEdit3("Color", &color.x)) {

        Vec3 delta = color - colorSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->color = glm::clamp(l->color + delta, Vec3(0.0f), Vec3(10.0f));

    }

    tip("Light color (HDR values above 1 are allowed).");



    if (ImGui::DragFloat("Intensity", &intensity, 0.01f, 0.0f, 100.0f)) {

        f32 delta = intensity - intensitySum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->intensity = std::max(0.0f, l->intensity + delta);

    }

    tip("Brightness multiplier of the light.");



    bool showRange = commonType != (int)LightType::Directional;

    if (showRange && ImGui::DragFloat("Range", &range, 0.1f, 0.01f, 1000.0f)) {

        f32 delta = range - rangeSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->range = std::max(0.01f, l->range + delta);

    }

    if (showRange) tip("Maximum influence distance for Point and Spot lights.");



    if (commonType == (int)LightType::Spot) {

        if (ImGui::DragFloat("Inner Angle", &innerDeg, 0.1f, 0.1f, 89.0f, "%.1f deg")) {

            f32 delta = glm::radians(innerDeg) - innerSum * invCount;

            for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->spotInner = glm::clamp(l->spotInner + delta, 0.001f, l->spotOuter - 0.001f);

        }

        tip("Full-brightness cone angle (inside this angle the spot is unattenuated).");

        if (ImGui::DragFloat("Outer Angle", &outerDeg, 0.1f, 0.1f, 89.0f, "%.1f deg")) {

            f32 delta = glm::radians(outerDeg) - outerSum * invCount;

            for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->spotOuter = glm::clamp(l->spotOuter + delta, l->spotInner + 0.001f, glm::radians(89.0f));

        }

        tip("Cone edge angle. Light fades from Inner Angle to Outer Angle.");

    }



    ImGui::SeparatorText("Shadows");

    if (ImGui::Checkbox("Cast Shadows", &shadows)) {

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) l->castShadows = shadows;

    }

    tip("Render a depth map from this light and darken occluded surfaces.");



    ImGui::BeginDisabled(!shadows);

    if (ImGui::SliderFloat("Strength", &shadowStrength, 0.0f, 1.0f, "%.2f")) {

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowStrength = std::clamp(shadowStrength, 0.0f, 1.0f);

    }

    tip("How dark shadows are: 0 = no shadow, 1 = fully dark.");



    if (ImGui::DragFloat("Softness", &shadowSoftness, 0.1f, 0.0f, 16.0f, "%.2f")) {

        const f32 delta = shadowSoftness - softnessSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowSoftness = std::max(0.0f, l->shadowSoftness + delta);

    }

    tip("PCF filter radius in texels. Higher values blur the shadow edges.");



    if (ImGui::DragFloat("Bias", &shadowBias, 0.0001f, 0.0f, 0.05f, "%.4f")) {

        const f32 delta = shadowBias - biasSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowBias = std::clamp(l->shadowBias + delta, 0.0f, 0.05f);

    }

    tip("Depth offset used to remove self-shadowing (acne). Increase if artifacts appear.");



    if (ImGui::DragFloat("Normal Bias", &shadowNormalBias, 0.001f, 0.0f, 1.0f, "%.3f")) {

        const f32 delta = shadowNormalBias - normalBiasSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowNormalBias = std::clamp(l->shadowNormalBias + delta, 0.0f, 1.0f);

    }

    tip("Moves the shadow sample along the surface normal to reduce acne on slopes.");



    const int resolutions[] = {256, 512, 1024, 2048, 4096};

    const char* resolutionLabels[] = {"256", "512", "1024", "2048", "4096"};

    int resolutionIndex = 2;

    int bestDelta = INT_MAX;

    for (int i = 0; i < 5; ++i) {

        const int delta = std::abs(resolutions[i] - shadowResolution);

        if (delta < bestDelta) {

            bestDelta = delta;

            resolutionIndex = i;

        }

    }

    if (ImGui::Combo("Resolution", &resolutionIndex, resolutionLabels, 5)) {

        const int value = resolutions[resolutionIndex];

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowResolution = value;

    }

    tip("Shadow map resolution per light. Higher values are sharper but cost more memory.");



    if (ImGui::DragFloat("Near Plane", &shadowNear, 0.01f, 0.01f, 100.0f, "%.3f")) {

        const f32 delta = shadowNear - nearSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity)) {

            l->shadowNear = std::max(0.01f, l->shadowNear + delta);

            l->shadowFar = std::max(l->shadowFar, l->shadowNear + 0.1f);

        }

    }

    tip("Near clipping plane of the light's shadow camera. Increase to improve depth precision.");



    if (ImGui::DragFloat("Far Plane", &shadowFar, 0.1f, 0.1f, 1000.0f, "%.2f")) {

        const f32 delta = shadowFar - farSum * invCount;

        for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

            l->shadowFar = std::max(l->shadowNear + 0.1f, l->shadowFar + delta);

    }

    tip("Far clipping plane of the light's shadow camera. Keep it as tight as possible.");



    if (commonType == (int)LightType::Directional) {

        if (ImGui::DragFloat("Distance", &shadowDistance, 0.1f, 1.0f, 500.0f, "%.1f")) {

            const f32 delta = shadowDistance - distanceSum * invCount;

            for (entt::entity entity : selection) if (auto* l = registry.try_get<LightComponent>(entity))

                l->shadowDistance = std::max(1.0f, l->shadowDistance + delta);

        }

        tip("Orthographic coverage radius around the camera for the directional shadow map.");

    }

    ImGui::EndDisabled();

}



void draw_camera_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    f32 fovSum = 0.0f;

    f32 nearSum = 0.0f;

    f32 farSum = 0.0f;

    f32 orthoSizeSum = 0.0f;

    int count = 0;

    bool allPrimary = true;

    bool allOrthographic = true;



    for (entt::entity entity : selection) {

        if (const CameraComponent* camera =

                registry.try_get<CameraComponent>(entity)) {

            fovSum += glm::degrees(camera->fovY);

            nearSum += camera->nearPlane;

            farSum += camera->farPlane;

            orthoSizeSum += camera->orthoSize;

            allPrimary = allPrimary && camera->primary;

            allOrthographic = allOrthographic && camera->orthographic;

            ++count;

        }

    }



    if (count <= 0) {

        return;

    }



    f32 fov = fovSum / (f32)count;

    f32 nearPlane = nearSum / (f32)count;

    f32 farPlane = farSum / (f32)count;

    f32 orthoSize = orthoSizeSum / (f32)count;

    bool primary = allPrimary;

    bool orthographic = allOrthographic;

    if (orthographic) {

        if (ImGui::DragFloat("Size", &orthoSize, 0.1f, 0.001f, 10000.0f,

                             "%.2f")) {

            const f32 delta = orthoSize - (orthoSizeSum / (f32)count);

            for (entt::entity entity : selection) {

                if (CameraComponent* camera =

                        registry.try_get<CameraComponent>(entity)) {

                    camera->orthoSize =

                        std::clamp(camera->orthoSize + delta, 0.001f, 10000.0f);

                }

            }

        }

        ImGui::SetItemTooltip("Vertical half-height of the orthographic view in "

                              "world units.");

    } else {

        if (ImGui::DragFloat("FOV", &fov, 0.1f, 1.0f, 179.0f, "%.1f°")) {

            const f32 delta = glm::radians(fov - (fovSum / (f32)count));

            for (entt::entity entity : selection) {

                if (CameraComponent* camera =

                        registry.try_get<CameraComponent>(entity)) {

                    camera->fovY =

                        glm::clamp(camera->fovY + delta, 0.01f, 3.12f);

                }

            }

        }

        ImGui::SetItemTooltip("Vertical field of view in degrees.");

    }

    if (ImGui::DragFloat("Near", &nearPlane, 0.01f, 0.001f, 1000.0f)) {

        const f32 delta = nearPlane - (nearSum / (f32)count);

        for (entt::entity entity : selection) {

            if (CameraComponent* camera =

                    registry.try_get<CameraComponent>(entity)) {

                camera->nearPlane = std::max(0.001f, camera->nearPlane + delta);

            }

        }

    }

    if (ImGui::DragFloat("Far", &farPlane, 0.1f, 0.01f, 100000.0f)) {

        const f32 delta = farPlane - (farSum / (f32)count);

        for (entt::entity entity : selection) {

            if (CameraComponent* camera =

                    registry.try_get<CameraComponent>(entity)) {

                camera->farPlane = std::max(camera->nearPlane + 0.01f,

                                            camera->farPlane + delta);

            }

        }

    }

    if (ImGui::Checkbox("Primary", &primary)) {

        if (primary) {

            // Solo una cámara primaria por escena: usar la primera de la selección.

            entt::entity primaryEntity = selection.empty() ? entt::null : selection.front();

            for (entt::entity entity : selection) {

                if (registry.any_of<CameraComponent>(entity)) { primaryEntity = entity; break; }

            }

            scene.set_primary_camera(primaryEntity);

        } else {

            for (entt::entity entity : selection) {

                if (CameraComponent* camera =

                        registry.try_get<CameraComponent>(entity)) {

                    camera->primary = false;

                }

            }

        }

    }

}



// Recursively applies theme tokens to the UI widgets of a hierarchy.
void apply_theme_to_ui_tree(entt::registry& registry, entt::entity entity,
                            const UITheme& theme) {
    if (!registry.valid(entity)) return;
    if (UIPanel* panel = registry.try_get<UIPanel>(entity)) {
        panel->background.tint = theme.surface;
        panel->borderColor = theme.border;
        panel->cornerRadius = theme.cornerRadius;
        panel->borderWidth = theme.borderWidth;
    }
    if (UILabel* label = registry.try_get<UILabel>(entity)) {
        label->text.color = theme.text;
    }
    if (UIButton* button = registry.try_get<UIButton>(entity)) {
        button->normal.tint = theme.surfaceRaised;
        button->hovered.tint = Vec4(
            std::min(theme.surfaceRaised.x + 0.055f, 1.0f),
            std::min(theme.surfaceRaised.y + 0.063f, 1.0f),
            std::min(theme.surfaceRaised.z + 0.075f, 1.0f), 1.0f);
        button->pressed.tint = theme.accentPressed;
        button->disabled.tint =
            Vec4(theme.surface.x, theme.surface.y, theme.surface.z, 0.7f);
        button->textColor = theme.text;
    }
    if (UICheckbox* checkbox = registry.try_get<UICheckbox>(entity)) {
        checkbox->textColor = theme.text;
        checkbox->boxColor = theme.surfaceRaised;
        checkbox->borderColor = theme.border;
        checkbox->checkColor = theme.accent;
    }
    if (UIToggle* toggle = registry.try_get<UIToggle>(entity)) {
        toggle->trackOn = theme.accent;
        toggle->trackOff = theme.surfaceRaised;
    }
    if (UISlider* slider = registry.try_get<UISlider>(entity)) {
        slider->fillColor = theme.accent;
        slider->trackColor = theme.surfaceRaised;
    }
    if (UIProgressBar* bar = registry.try_get<UIProgressBar>(entity)) {
        bar->fillColor = theme.accent;
        bar->backgroundColor = theme.surfaceRaised;
    }
    if (UIInputField* field = registry.try_get<UIInputField>(entity)) {
        field->backgroundColor = theme.surfaceRaised;
        field->borderColor = theme.border;
        field->textColor = theme.text;
        field->placeholderColor = theme.textMuted;
        field->caretColor = theme.accent;
    }
    if (UIDropdown* dropdown = registry.try_get<UIDropdown>(entity)) {
        dropdown->backgroundColor = theme.surfaceRaised;
        dropdown->textColor = theme.text;
        dropdown->highlightColor = theme.accent;
    }
    if (UITabBar* tabs = registry.try_get<UITabBar>(entity)) {
        tabs->backgroundColor = theme.surface;
        tabs->selectedColor = theme.accent;
        tabs->textColor = theme.textMuted;
    }
    if (UIRadioGroup* radio = registry.try_get<UIRadioGroup>(entity)) {
        radio->markColor = theme.accent;
        radio->textColor = theme.text;
    }
    if (UITooltip* tooltip = registry.try_get<UITooltip>(entity)) {
        tooltip->backgroundColor = theme.surfaceRaised;
        tooltip->textColor = theme.text;
    }
    if (const Hierarchy* hierarchy = registry.try_get<Hierarchy>(entity)) {
        for (entt::entity child : hierarchy->children) {
            apply_theme_to_ui_tree(registry, child, theme);
        }
    }
}

void draw_canvas_component(Scene& scene, EditorUI& ui) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    CanvasComponent* primary = nullptr;

    entt::entity primaryEntity = entt::null;

    for (entt::entity entity : selection) {

        if (auto* canvas = registry.try_get<CanvasComponent>(entity)) {

            primary = canvas;

            primaryEntity = entity;

            break;

        }

    }

    if (primary == nullptr) return;



    const char* modes[] = {"Screen Space - Overlay", "Screen Space - Camera",

                           "World Space"};

    int renderMode = (int)primary->renderMode;

    if (ImGui::Combo("Render Mode", &renderMode, modes, 3)) {

        for (entt::entity entity : selection) {

            if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                canvas->renderMode = (CanvasRenderMode)renderMode;

        }

        primary->renderMode = (CanvasRenderMode)renderMode;

    }



    const char* scaleModes[] = {"Constant Pixel Size", "Scale With Screen Size",

                                "Constant Physical Size"};

    int scaleMode = (int)primary->scaleMode;

    if (ImGui::Combo("UI Scale Mode", &scaleMode, scaleModes, 3)) {

        for (entt::entity entity : selection) {

            if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                canvas->scaleMode = (CanvasScaleMode)scaleMode;

        }

        primary->scaleMode = (CanvasScaleMode)scaleMode;

    }

    const auto apply_canvas = [&](auto&& setter) {
        for (entt::entity entity : selection) {
            if (auto* canvas = registry.try_get<CanvasComponent>(entity)) {
                setter(*canvas);
            }
        }
        setter(*primary);
    };

    ImGui::SeparatorText("Escalado de pantalla");

    if (primary->scaleMode == CanvasScaleMode::ConstantPixelSize) {

        f32 scaleFactor = primary->scaleFactor;

        if (ImGui::DragFloat("Scale Factor", &scaleFactor, 0.01f, 0.01f, 100.0f)) {
            apply_canvas([&](CanvasComponent& c) { c.scaleFactor = scaleFactor; });
        }

        ImGui::TextDisabled("El canvas mantiene su tamano en pixeles sea cual sea la pantalla.");

    } else if (primary->scaleMode == CanvasScaleMode::ScaleWithScreenSize) {

        Vec2 reference = primary->referenceResolution;

        if (ImGui::DragFloat2("Reference Resolution", &reference.x, 1.0f,

                              1.0f, 16384.0f)) {

            reference = glm::max(reference, Vec2(1.0f));

            apply_canvas([&](CanvasComponent& c) { c.referenceResolution = reference; });

        }

        const char* matchModes[] = {"Match Width Or Height", "Expand", "Shrink"};

        int matchMode = (int)primary->screenMatchMode;

        if (ImGui::Combo("Screen Match Mode", &matchMode, matchModes, 3)) {
            apply_canvas([&](CanvasComponent& c) { c.screenMatchMode = (CanvasScreenMatchMode)matchMode; });
        }

        if (primary->screenMatchMode == CanvasScreenMatchMode::MatchWidthOrHeight) {

            f32 match = primary->matchWidthOrHeight;

            if (ImGui::SliderFloat("Match Width/Height", &match, 0.0f, 1.0f)) {
                apply_canvas([&](CanvasComponent& c) { c.matchWidthOrHeight = match; });
            }

        } else if (primary->screenMatchMode == CanvasScreenMatchMode::Expand) {

            ImGui::TextDisabled("El canvas nunca es menor que la resolucion de referencia.");

        } else {

            ImGui::TextDisabled("El canvas nunca es mayor que la resolucion de referencia.");

        }

    } else {

        f32 dpi = primary->fallbackScreenDPI;

        if (ImGui::DragFloat("Fallback Screen DPI", &dpi, 0.5f, 1.0f, 1000.0f)) {
            apply_canvas([&](CanvasComponent& c) { c.fallbackScreenDPI = dpi; });
        }

        const char* units[] = {"Centimetros", "Milimetros", "Pulgadas",

                               "Puntos", "Picas"};

        int unit = (int)primary->physicalUnit;

        if (ImGui::Combo("Physical Unit", &unit, units, 5)) {
            apply_canvas([&](CanvasComponent& c) { c.physicalUnit = (CanvasPhysicalUnit)unit; });
        }

        ImGui::TextDisabled("El canvas se mide en unidades fisicas (1 unidad = 1 unidad fisica).");

    }

    if (primary->scaleMode != CanvasScaleMode::ConstantPixelSize) {

        f32 refPPU = primary->referencePixelsPerUnit;

        if (ImGui::DragFloat("Reference Pixels Per Unit", &refPPU, 1.0f, 1.0f, 1000.0f)) {
            apply_canvas([&](CanvasComponent& c) { c.referencePixelsPerUnit = refPPU; });
        }

    }



    if (primary->renderMode == CanvasRenderMode::ScreenSpaceCamera) {

        entt::entity target = scene.find_by_uuid(primary->targetCamera);

        const char* targetLabel = "None (Primary Camera)";

        if (target != entt::null) {

            if (const Name* name = registry.try_get<Name>(target))

                targetLabel = name->value.c_str();

        }

        if (ImGui::BeginCombo("Target Camera", targetLabel)) {

            if (ImGui::Selectable("None (Primary Camera)",

                                  !primary->targetCamera.valid())) {

                for (entt::entity entity : selection) {

                    if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                        canvas->targetCamera = UUID{};

                }

                primary->targetCamera = UUID{};

            }

            auto cameraView = registry.view<CameraComponent, Name>();

            cameraView.each([&](entt::entity cameraEntity, const CameraComponent&,

                                const Name& name) {

                const bool selected = target == cameraEntity;

                if (ImGui::Selectable(name.value.c_str(), selected)) {

                    UUID id{};

                    if (const ID* eid = registry.try_get<ID>(cameraEntity))

                        id = eid->value;

                    for (entt::entity entity : selection) {

                        if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                            canvas->targetCamera = id;

                    }

                    primary->targetCamera = id;

                }

            });

            ImGui::EndCombo();

        }

    }



    if (primary->renderMode != CanvasRenderMode::ScreenSpaceOverlay) {

        f32 distance = primary->planeDistance;

        if (ImGui::DragFloat("Plane Distance", &distance, 0.01f, 0.01f, 1000.0f)) {

            for (entt::entity entity : selection) {

                if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                    canvas->planeDistance = distance;

            }

            primary->planeDistance = distance;

        }

    }



    int sortOrder = primary->sortOrder;

    if (ImGui::DragInt("Sort Order", &sortOrder, 0.1f)) {

        for (entt::entity entity : selection) {

            if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                canvas->sortOrder = sortOrder;

        }

        primary->sortOrder = sortOrder;

    }



    bool pixelPerfect = primary->pixelPerfect;

    if (ImGui::Checkbox("Pixel Perfect", &pixelPerfect)) {

        for (entt::entity entity : selection) {

            if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                canvas->pixelPerfect = pixelPerfect;

        }

        primary->pixelPerfect = pixelPerfect;

    }



    Vec4 background = primary->backgroundColor;

    if (ImGui::ColorEdit4("Background", &background.x)) {

        for (entt::entity entity : selection) {

            if (auto* canvas = registry.try_get<CanvasComponent>(entity))

                canvas->backgroundColor = background;

        }

        primary->backgroundColor = background;

    }

    char themePath[512];
    std::snprintf(themePath, sizeof(themePath), "%s", primary->themePath.c_str());
    if (ImGui::InputTextWithHint("Tema UI", ".ktheme (vacio = Dark Fox)",
                                themePath, sizeof(themePath))) {
        for (entt::entity entity : selection) {
            if (auto* canvas = registry.try_get<CanvasComponent>(entity))
                canvas->themePath = themePath;
        }
        primary->themePath = themePath;
    }

    if (ImGui::Button("Editar tema...")) {
        ui.themeEditor = ui_theme_dark_fox();
        if (!primary->themePath.empty()) {
            ui_theme_load(primary->themePath, ui.themeEditor);
        }
        ui.themeEditorPath = primary->themePath.empty()
                                 ? std::string("assets/themes/darkfox.ktheme")
                                 : primary->themePath;
        ImGui::OpenPopup("##theme_editor");
    }
    if (ImGui::BeginPopup("##theme_editor")) {
        ImGui::TextUnformatted("Tema UI");
        ImGui::Separator();
        if (ImGui::TreeNode("Paleta")) {
            ImGui::ColorEdit4("Fondo", &ui.themeEditor.background.x);
            ImGui::ColorEdit4("Superficie", &ui.themeEditor.surface.x);
            ImGui::ColorEdit4("Superficie elevada", &ui.themeEditor.surfaceRaised.x);
            ImGui::ColorEdit4("Borde", &ui.themeEditor.border.x);
            ImGui::ColorEdit4("Texto", &ui.themeEditor.text.x);
            ImGui::ColorEdit4("Texto suave", &ui.themeEditor.textMuted.x);
            ImGui::ColorEdit4("Acento", &ui.themeEditor.accent.x);
            ImGui::ColorEdit4("Acento hover", &ui.themeEditor.accentHover.x);
            ImGui::ColorEdit4("Acento pressed", &ui.themeEditor.accentPressed.x);
            ImGui::ColorEdit4("Peligro", &ui.themeEditor.danger.x);
            ImGui::ColorEdit4("Exito", &ui.themeEditor.success.x);
            ImGui::TreePop();
        }
        if (ImGui::TreeNode("Metricas")) {
            ImGui::DragFloat("Radio", &ui.themeEditor.cornerRadius, 0.1f, 0.0f, 64.0f);
            ImGui::DragFloat("Radio boton", &ui.themeEditor.buttonRadius, 0.1f, 0.0f, 64.0f);
            ImGui::DragFloat("Borde", &ui.themeEditor.borderWidth, 0.05f, 0.0f, 16.0f);
            ImGui::DragFloat("Alto control", &ui.themeEditor.controlHeight, 0.2f, 8.0f, 256.0f);
            ImGui::DragFloat("Fuente", &ui.themeEditor.fontSize, 0.1f, 6.0f, 200.0f);
            ImGui::DragFloat("Espaciado", &ui.themeEditor.spacing, 0.1f, 0.0f, 128.0f);
            ImGui::DragFloat("Padding", &ui.themeEditor.padding, 0.1f, 0.0f, 128.0f);
            ImGui::TreePop();
        }
        char fontPath[512];
        std::snprintf(fontPath, sizeof(fontPath), "%s", ui.themeEditor.fontPath.c_str());
        if (ImGui::InputText("Fuente", fontPath, sizeof(fontPath))) {
            ui.themeEditor.fontPath = fontPath;
        }
        char themeFilePath[512];
        std::snprintf(themeFilePath, sizeof(themeFilePath), "%s", ui.themeEditorPath.c_str());
        if (ImGui::InputText("Archivo .ktheme", themeFilePath, sizeof(themeFilePath))) {
            ui.themeEditorPath = themeFilePath;
        }

        if (ImGui::Button("Crear archivo")) {
            if (ui.themeEditorPath.empty()) {
                ui.themeEditorPath = "assets/themes/darkfox.ktheme";
            }
            if (ui_theme_save(ui.themeEditorPath, ui.themeEditor)) {
                for (entt::entity entity : selection) {
                    if (auto* canvas =
                            registry.try_get<CanvasComponent>(entity)) {
                        canvas->themePath = ui.themeEditorPath;
                    }
                }
                primary->themePath = ui.themeEditorPath;
            }
        }
        ImGui::SameLine();

        if (ImGui::Button("Guardar")) {
            if (!ui.themeEditorPath.empty() &&
                ui_theme_save(ui.themeEditorPath, ui.themeEditor)) {
                for (entt::entity entity : selection) {
                    if (auto* canvas = registry.try_get<CanvasComponent>(entity)) {
                        canvas->themePath = ui.themeEditorPath;
                    }
                }
                primary->themePath = ui.themeEditorPath;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cargar")) {
            ui_theme_load(ui.themeEditorPath, ui.themeEditor);
        }
        ImGui::SameLine();
        if (ImGui::Button("Dark Fox")) {
            ui.themeEditor = ui_theme_dark_fox();
        }
        if (ImGui::Button("Aplicar a esta jerarquia")) {
            apply_theme_to_ui_tree(registry, primaryEntity, ui.themeEditor);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cerrar")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::TextDisabled("Overlay/Camera se dibujan en la vista de Juego y runtime.");

}



void draw_rect_transform_component(Scene& scene) {
    const std::vector<entt::entity>& selection = scene.selection();
    entt::registry& registry = scene.registry();

    entt::entity primaryEntity = entt::null;
    RectTransform* primary = nullptr;
    for (entt::entity entity : selection) {
        if (auto* rect = registry.try_get<RectTransform>(entity)) {
            primary = rect;
            primaryEntity = entity;
            break;
        }
    }
    if (primary == nullptr) return;

    // Space the widget is laid out in: its UI parent rect, or the Canvas.
    const auto canvas_size_for = [&](entt::entity entity) {
        const entt::entity canvas = ui_canvas(registry, entity);
        if (canvas != entt::null) {
            if (const CanvasComponent* c =
                    registry.try_get<CanvasComponent>(canvas)) {
                return c->referenceResolution;
            }
        }
        return Vec2(1920.0f, 1080.0f);
    };
    const Vec2 canvasSize = canvas_size_for(primaryEntity);
    const Vec2 parentSize = ui_parent_size(registry, primaryEntity, canvasSize);
    const UIRect resolved = ui_resolve_rect(registry, primaryEntity, canvasSize);

    Vec2 anchorMin = primary->anchorMin;
    Vec2 anchorMax = primary->anchorMax;
    Vec2 pivot = primary->pivot;
    Vec2 anchoredPosition = primary->anchoredPosition;
    Vec2 sizeDelta = primary->sizeDelta;

    const bool stretch = anchorMin.x != anchorMax.x || anchorMin.y != anchorMax.y;
    UIOffsets offsets = ui_offsets_from_rect(*primary, parentSize);

    bool anchorsChanged = false;
    bool pivotChanged = false;
    bool offsetsChanged = false;
    bool posSizeChanged = false;

    if (ImGui::TreeNodeEx("Anclas", ImGuiTreeNodeFlags_DefaultOpen)) {
        anchorsChanged |=
            ImGui::DragFloat2("Min", &anchorMin.x, 0.001f, 0.0f, 1.0f);
        anchorsChanged |=
            ImGui::DragFloat2("Max", &anchorMax.x, 0.001f, 0.0f, 1.0f);
        pivotChanged |=
            ImGui::DragFloat2("Pivote", &pivot.x, 0.005f, 0.0f, 1.0f);
        ImGui::TreePop();
    }

    if (stretch) {
        ImGui::TextDisabled("Offsets (anclas estiradas)");
        offsetsChanged |= ImGui::DragFloat("Izquierda", &offsets.left, 1.0f);
        offsetsChanged |= ImGui::DragFloat("Abajo", &offsets.bottom, 1.0f);
        offsetsChanged |= ImGui::DragFloat("Derecha", &offsets.right, 1.0f);
        offsetsChanged |= ImGui::DragFloat("Arriba", &offsets.top, 1.0f);
    } else {
        ImGui::TextDisabled("Posicion relativa al pivote");
        posSizeChanged |=
            ImGui::DragFloat2("Posicion", &anchoredPosition.x, 1.0f);
        posSizeChanged |= ImGui::DragFloat2("Tamano", &sizeDelta.x, 1.0f);
    }

    ImGui::TextDisabled("Rect: %.0f, %.0f  %.0f x %.0f px",
                        resolved.min.x, resolved.min.y,
                        resolved.size().x, resolved.size().y);
    const entt::entity parentEntity = ui_parent(registry, primaryEntity);
    if (parentEntity != entt::null && registry.valid(parentEntity)) {
        if (const Name* parentName = registry.try_get<Name>(parentEntity)) {
            ImGui::TextDisabled("Padre: %s", parentName->value.c_str());
        }
    }

    if (ImGui::Button("Restablecer")) {
        for (entt::entity entity : selection) {
            if (RectTransform* rect = registry.try_get<RectTransform>(entity)) {
                rect->anchorMin = Vec2(0.5f);
                rect->anchorMax = Vec2(0.5f);
                rect->pivot = Vec2(0.5f);
                rect->anchoredPosition = Vec2(0.0f);
            }
        }
    }

    if (anchorsChanged || pivotChanged) {
        anchorMin = glm::clamp(anchorMin, Vec2(0.0f), Vec2(1.0f));
        anchorMax = glm::clamp(anchorMax, Vec2(0.0f), Vec2(1.0f));
        pivot = glm::clamp(pivot, Vec2(0.0f), Vec2(1.0f));
        for (entt::entity entity : selection) {
            RectTransform* rect = registry.try_get<RectTransform>(entity);
            if (rect == nullptr) continue;
            const Vec2 parent =
                ui_parent_size(registry, entity, canvas_size_for(entity));
            if (anchorsChanged) {
                ui_set_anchors_keeping_rect(*rect, anchorMin, anchorMax, parent);
            }
            if (pivotChanged) {
                ui_set_pivot_keeping_rect(*rect, pivot, parent);
            }
        }
    }

    if (offsetsChanged) {
        for (entt::entity entity : selection) {
            RectTransform* rect = registry.try_get<RectTransform>(entity);
            if (rect == nullptr) continue;
            const Vec2 parent =
                ui_parent_size(registry, entity, canvas_size_for(entity));
            ui_apply_offsets(*rect, parent, offsets);
        }
    }

    if (posSizeChanged) {
        for (entt::entity entity : selection) {
            if (RectTransform* rect = registry.try_get<RectTransform>(entity)) {
                rect->anchoredPosition = anchoredPosition;
                rect->sizeDelta = sizeDelta;
            }
        }
    }
}

void draw_layout_group_component(Scene& scene) {
    const std::vector<entt::entity>& selection = scene.selection();
    entt::registry& registry = scene.registry();

    LayoutGroup* primary = nullptr;
    for (entt::entity entity : selection) {
        if (auto* group = registry.try_get<LayoutGroup>(entity)) {
            primary = group;
            break;
        }
    }
    if (primary == nullptr) return;

    int type = (int)primary->type;
    const char* types[] = {"HBox (horizontal)", "VBox (vertical)",
                           "Grid (cuadricula)", "Margin (margen)"};
    bool changed = false;
    changed |= ImGui::Combo("Tipo", &type, types, 4);
    changed |= ImGui::DragFloat("Padding", &primary->padding, 1.0f, 0.0f, 4096.0f);
    changed |= ImGui::DragFloat("Espaciado", &primary->spacing, 1.0f, 0.0f, 4096.0f);
    changed |= ImGui::Checkbox("Expandir hijos", &primary->expandChildren);
    changed |= ImGui::DragFloat2("Alineacion", &primary->align.x, 0.01f, 0.0f, 1.0f);
    if (primary->type == LayoutGroupType::Grid) {
        changed |= ImGui::DragInt("Columnas", &primary->columns, 0.2f, 1, 32);
        changed |= ImGui::DragFloat2("Tamano celda", &primary->cellSize.x, 1.0f,
                                     1.0f, 4096.0f);
    }
    ImGui::TextDisabled("Los hijos con RectTransform se colocan solos.");

    if (changed || type != (int)primary->type) {
        for (entt::entity entity : selection) {
            if (auto* group = registry.try_get<LayoutGroup>(entity)) {
                group->type = (LayoutGroupType)type;
                group->padding = primary->padding;
                group->spacing = primary->spacing;
                group->expandChildren = primary->expandChildren;
                group->align = primary->align;
                group->columns = primary->columns;
                group->cellSize = primary->cellSize;
            }
        }
    }
}

// Shared sprite/background editor used by panels, images and buttons.
bool draw_ui_sprite_editor(EditorUI& ui, const char* id, UISprite& sprite,
                           bool sandbox, const char* title = nullptr) {

    bool changed = false;

    ImGui::PushID(id);



    ImGui::SeparatorText(title != nullptr ? title : "Imagen");

    const std::string fileName =
        sprite.texturePath.empty()
            ? std::string("(sin textura)")
            : std::filesystem::path(sprite.texturePath).filename().string();

    char display[512];

    std::snprintf(display, sizeof(display), "%s", fileName.c_str());

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 62.0f);

    ImGui::InputText("##texture", display, sizeof(display),
                     ImGuiInputTextFlags_ReadOnly);

    if (!sandbox && ImGui::BeginDragDropTarget()) {

        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload("ASSET_PATH")) {

            std::string dropped(
                (const char*)payload->Data,
                payload->DataSize ? payload->DataSize - 1 : 0);

            if (is_texture_path(dropped)) {
                sprite.texturePath = dropped;
                changed = true;
            }

        }

        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

            const size_t count = payload->DataSize / sizeof(std::filesystem::path);

            const auto* paths = (const std::filesystem::path*)payload->Data;

            for (size_t k = 0; k < count; ++k) {

                if (is_texture_path(paths[k])) {

                    sprite.texturePath = make_project_relative_asset_path(
                        paths[k], ui.assetRoot);

                    changed = true;

                    break;

                }

            }

        }

        ImGui::EndDragDropTarget();

    }

    ImGui::SameLine();

    if (ImGui::Button("...##pick")) {

        const std::string picked = pick_system_file(
            "Seleccionar textura de UI", "Imagenes",
            "*.png *.jpg *.jpeg *.tga *.bmp *.psd");

        if (!picked.empty()) {

            sprite.texturePath = make_project_relative_asset_path(
                std::filesystem::path(picked), ui.assetRoot);

            changed = true;

        }

    }

    ImGui::SameLine();

    if (ImGui::Button("X##clear")) {
        sprite.texturePath.clear();
        changed = true;
    }

    ImGui::SameLine();

    ImGui::TextUnformatted("Textura");

    if (!sprite.texturePath.empty()) {

        ImGui::TextDisabled("%s", sprite.texturePath.c_str());

    } else {

        ImGui::TextDisabled(
            "Sin textura: se dibuja un rectangulo con el tinte.");

    }

    changed |= ImGui::ColorEdit4("Tinte", &sprite.tint.x);

    if (!sprite.has_texture()) {
        ImGui::PopID();
        return changed;
    }

    ImGui::SeparatorText("Mapeo");

    const char* drawTypes[] = {"Simple", "Sliced (9)", "Tiled", "Filled"};

    int drawType = (int)sprite.drawType;

    if (ImGui::Combo("Tipo de dibujo", &drawType, drawTypes, 4)) {
        sprite.drawType = (UIDrawType)drawType;
        changed = true;
    }

    const char* filters[] = {"Point", "Bilinear", "Trilinear"};

    int filter = (int)sprite.filter;

    if (ImGui::Combo("Filtro", &filter, filters, 3)) {
        sprite.filter = (TextureFilter)filter;
        changed = true;
    }

    const char* wraps[] = {"Repeat", "Clamp", "Mirror"};

    int wrap = (int)sprite.wrap;

    if (ImGui::Combo("Wrap", &wrap, wraps, 3)) {
        sprite.wrap = (TextureWrap)wrap;
        changed = true;
    }

    changed |= ImGui::Checkbox("Mantener aspecto", &sprite.preserveAspect);

    if (sprite.drawType == UIDrawType::Sliced) {

        ImGui::SeparatorText("9-slice");

        changed |= ImGui::DragFloat4("Bordes L,R,T,B", &sprite.borderLeft,
                                     0.5f, 0.0f, 4096.0f);

        changed |= ImGui::Checkbox("Rellenar centro", &sprite.fillCenter);

    }

    if (sprite.drawType == UIDrawType::Filled) {

        ImGui::SeparatorText("Relleno");

        changed |= ImGui::SliderFloat("Cantidad", &sprite.fillAmount, 0.0f,
                                      1.0f);

        const char* dirs[] = {"Horizontal", "Vertical", "Radial 90",
                              "Radial 180", "Radial 360"};

        int direction = (int)sprite.fillDirection;

        if (ImGui::Combo("Direccion", &direction, dirs, 5)) {
            sprite.fillDirection = (UIFillDirection)direction;
            changed = true;
        }

    }

    if (sprite.drawType == UIDrawType::Tiled) {

        ImGui::TextDisabled(
            "Se repite a su tamano original, recortando los bordes.");

    }

    ImGui::SeparatorText("Region UV");

    changed |= ImGui::DragFloat4("UV x,y,w,h", &sprite.uvRect.x, 0.001f,
                                 0.0f, 1.0f);

    ImGui::PopID();

    return changed;
}

void draw_ui_image_component(Scene& scene, EditorUI& ui, bool sandbox) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();

    UIImage* primary = nullptr;

    for (entt::entity entity : selection) {
        if (auto* image = registry.try_get<UIImage>(entity)) {
            primary = image;
            break;
        }
    }

    if (primary == nullptr) return;

    UISprite sprite = primary->sprite;

    if (draw_ui_sprite_editor(ui, "uiimage", sprite, sandbox)) {
        for (entt::entity entity : selection) {
            if (auto* image = registry.try_get<UIImage>(entity)) {
                image->sprite = sprite;
            }
        }
        primary->sprite = sprite;
    }

    bool raycast = primary->raycastTarget;

    if (ImGui::Checkbox("Raycast Target", &raycast)) {
        for (entt::entity entity : selection) {
            if (auto* image = registry.try_get<UIImage>(entity)) {
                image->raycastTarget = raycast;
            }
        }
        primary->raycastTarget = raycast;
    }
}

void draw_ui_label_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();

    UILabel* primary = nullptr;

    for (entt::entity entity : selection) {
        if (auto* label = registry.try_get<UILabel>(entity)) {
            primary = label;
            break;
        }
    }

    if (primary == nullptr) return;

    UITextStyle style = primary->text;

    char buffer[1024];

    std::snprintf(buffer, sizeof(buffer), "%s", style.text.c_str());

    bool changed = false;

    if (ImGui::InputTextMultiline("Texto", buffer, sizeof(buffer),
                                 ImVec2(-1.0f, 60.0f))) {
        style.text = buffer;
        changed = true;
    }

    char fontPath[512];

    std::snprintf(fontPath, sizeof(fontPath), "%s", style.fontPath.c_str());

    if (ImGui::InputTextWithHint("Fuente", "vacio = fuente del tema", fontPath,
                                sizeof(fontPath))) {
        style.fontPath = fontPath;
        changed = true;
    }

    changed |= ImGui::DragFloat("Tamano", &style.fontSize, 0.25f, 1.0f,
                               512.0f);

    changed |= ImGui::ColorEdit4("Color", &style.color.x);

    const char* aligns[] = {"Izquierda", "Centro", "Derecha"};

    int align = (int)style.align;

    if (ImGui::Combo("Alineacion", &align, aligns, 3)) {
        style.align = (UITextAlign)align;
        changed = true;
    }

    const char* valigns[] = {"Arriba", "Medio", "Abajo"};

    int valign = (int)style.verticalAlign;

    if (ImGui::Combo("Alineacion V", &valign, valigns, 3)) {
        style.verticalAlign = (UIVerticalAlign)valign;
        changed = true;
    }

    changed |= ImGui::Checkbox("Ajustar linea", &style.wordWrap);

    changed |= ImGui::DragFloat("Interlineado", &style.lineSpacing, 0.01f,
                               0.1f, 4.0f);

    changed |= ImGui::Checkbox("Ajustar tamano (best fit)", &style.bestFit);

    if (style.bestFit) {

        changed |= ImGui::DragFloat("Tamano minimo", &style.minFontSize, 0.1f,
                                   1.0f, 512.0f);

        changed |= ImGui::DragFloat("Tamano maximo", &style.maxFontSize, 0.1f,
                                   1.0f, 512.0f);

    }

    if (changed) {
        for (entt::entity entity : selection) {
            if (auto* label = registry.try_get<UILabel>(entity)) {
                label->text = style;
            }
        }
        primary->text = style;
    }

    bool raycast = primary->raycastTarget;

    if (ImGui::Checkbox("Raycast Target", &raycast)) {
        for (entt::entity entity : selection) {
            if (auto* label = registry.try_get<UILabel>(entity)) {
                label->raycastTarget = raycast;
            }
        }
        primary->raycastTarget = raycast;
    }
}

void draw_ui_mask_component(Scene& scene) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();

    UIMask* primary = nullptr;

    for (entt::entity entity : selection) {
        if (auto* mask = registry.try_get<UIMask>(entity)) {
            primary = mask;
            break;
        }
    }

    if (primary == nullptr) return;

    bool show = primary->showMaskGraphic;

    if (ImGui::Checkbox("Mostrar grafico de mascara", &show)) {
        for (entt::entity entity : selection) {
            if (auto* mask = registry.try_get<UIMask>(entity)) {
                mask->showMaskGraphic = show;
            }
        }
        primary->showMaskGraphic = show;
    }

    ImGui::TextDisabled("Recorta a los hijos al rect de esta entidad.");
}

// Runs `edit` on a copy of the first selected component of type T and, when it
// reports a change, writes the copy back to every selected entity that has T.
template <typename T, typename Fn>
void edit_selected_component(Scene& scene, Fn&& edit) {
    const std::vector<entt::entity>& selection = scene.selection();
    entt::registry& registry = scene.registry();
    T* primary = nullptr;
    for (entt::entity entity : selection) {
        if (auto* component = registry.try_get<T>(entity)) {
            primary = component;
            break;
        }
    }
    if (primary == nullptr) return;
    T value = *primary;
    if (!edit(value)) return;
    for (entt::entity entity : selection) {
        if (auto* component = registry.try_get<T>(entity)) *component = value;
    }
    *primary = value;
}

void draw_ui_button_component(Scene& scene, EditorUI& ui, bool sandbox) {
    edit_selected_component<UIButton>(scene, [&](UIButton& button) {
        bool changed = false;
        changed |= draw_ui_sprite_editor(ui, "btn_normal", button.normal, sandbox, "Fondo normal");
        changed |= draw_ui_sprite_editor(ui, "btn_hover", button.hovered, sandbox, "Fondo hover");
        changed |= draw_ui_sprite_editor(ui, "btn_pressed", button.pressed, sandbox, "Fondo presionado");
        changed |= draw_ui_sprite_editor(ui, "btn_disabled", button.disabled, sandbox, "Fondo deshabilitado");
        ImGui::SeparatorText("Texto");
        char text[256];
        std::snprintf(text, sizeof(text), "%s", button.text.c_str());
        if (ImGui::InputText("Texto", text, sizeof(text))) {
            button.text = text;
            changed = true;
        }
        changed |= ImGui::DragFloat("Tamano texto", &button.fontSize, 0.1f,
                                   1.0f, 512.0f);
        changed |= ImGui::ColorEdit4("Color texto", &button.textColor.x);
        changed |= ImGui::Checkbox("Interactable", &button.interactable);
        changed |= ImGui::Checkbox("Es toggle", &button.isToggle);
        if (button.isToggle) {
            changed |= ImGui::Checkbox("Activado", &button.isOn);
        }
        return changed;
    });
}

void draw_ui_checkbox_component(Scene& scene) {
    edit_selected_component<UICheckbox>(scene, [](UICheckbox& checkbox) {
        bool changed = false;
        changed |= ImGui::Checkbox("Marcado", &checkbox.checked);
        char label[256];
        std::snprintf(label, sizeof(label), "%s", checkbox.label.c_str());
        if (ImGui::InputText("Etiqueta", label, sizeof(label))) {
            checkbox.label = label;
            changed = true;
        }
        changed |= ImGui::DragFloat("Tamano texto", &checkbox.fontSize, 0.1f,
                                   1.0f, 512.0f);
        changed |= ImGui::DragFloat("Tamano caja", &checkbox.boxSize, 0.1f,
                                   4.0f, 128.0f);
        changed |= ImGui::ColorEdit4("Color texto", &checkbox.textColor.x);
        changed |= ImGui::ColorEdit4("Fondo caja", &checkbox.boxColor.x);
        changed |= ImGui::ColorEdit4("Borde caja", &checkbox.borderColor.x);
        changed |= ImGui::ColorEdit4("Marca", &checkbox.checkColor.x);
        changed |= ImGui::Checkbox("Interactable", &checkbox.interactable);
        return changed;
    });
}

void draw_ui_toggle_component(Scene& scene) {
    edit_selected_component<UIToggle>(scene, [](UIToggle& toggle) {
        bool changed = false;
        changed |= ImGui::Checkbox("Activado", &toggle.on);
        changed |= ImGui::ColorEdit4("Pista ON", &toggle.trackOn.x);
        changed |= ImGui::ColorEdit4("Pista OFF", &toggle.trackOff.x);
        changed |= ImGui::ColorEdit4("Bolita", &toggle.knobColor.x);
        changed |= ImGui::Checkbox("Interactable", &toggle.interactable);
        return changed;
    });
}

void draw_ui_slider_component(Scene& scene) {
    edit_selected_component<UISlider>(scene, [](UISlider& slider) {
        bool changed = false;
        changed |= ImGui::DragFloat("Valor", &slider.value, 0.01f,
                                    slider.minValue, slider.maxValue);
        changed |= ImGui::DragFloat("Minimo", &slider.minValue, 0.01f);
        changed |= ImGui::DragFloat("Maximo", &slider.maxValue, 0.01f);
        changed |= ImGui::Checkbox("Numeros enteros", &slider.wholeNumbers);
        changed |= ImGui::Checkbox("Vertical", &slider.vertical);
        changed |= ImGui::ColorEdit4("Pista", &slider.trackColor.x);
        changed |= ImGui::ColorEdit4("Relleno", &slider.fillColor.x);
        changed |= ImGui::ColorEdit4("Handle", &slider.handleColor.x);
        changed |= ImGui::Checkbox("Interactable", &slider.interactable);
        return changed;
    });
}

void draw_ui_progress_component(Scene& scene, EditorUI& ui, bool sandbox) {
    edit_selected_component<UIProgressBar>(scene, [&](UIProgressBar& bar) {
        bool changed = false;
        ImGui::SeparatorText("Valor");
        changed |= ImGui::DragFloat("Valor", &bar.value, 0.01f, bar.minValue,
                                    bar.maxValue);
        changed |= ImGui::DragFloat("Minimo", &bar.minValue, 0.01f);
        changed |= ImGui::DragFloat("Maximo", &bar.maxValue, 0.01f);
        changed |= ImGui::Checkbox("Vertical", &bar.vertical);
        changed |= ImGui::ColorEdit4("Fondo color", &bar.backgroundColor.x);
        changed |= ImGui::ColorEdit4("Relleno color", &bar.fillColor.x);
        changed |= draw_ui_sprite_editor(ui, "bar_bg", bar.background, sandbox, "Fondo");
        changed |= draw_ui_sprite_editor(ui, "bar_fill", bar.fill, sandbox, "Relleno");
        return changed;
    });
}

void draw_ui_canvas_group_component(Scene& scene) {
    edit_selected_component<UICanvasGroup>(scene, [](UICanvasGroup& group) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Alpha", &group.alpha, 0.0f, 1.0f);
        changed |= ImGui::Checkbox("Interactable", &group.interactable);
        changed |= ImGui::Checkbox("Blocks Raycasts", &group.blocksRaycasts);
        return changed;
    });
}

void draw_ui_layout_element_component(Scene& scene) {
    edit_selected_component<UILayoutElement>(scene, [](UILayoutElement& element) {
        bool changed = false;
        changed |= ImGui::DragFloat2("Tamano minimo", &element.minSize.x, 0.5f,
                                     0.0f, 8192.0f);
        changed |= ImGui::DragFloat2("Tamano preferido", &element.preferredSize.x,
                                     0.5f, -1.0f, 8192.0f);
        changed |= ImGui::DragFloat("Flexible ancho", &element.flexibleWidth,
                                    0.05f, -1.0f, 64.0f);
        changed |= ImGui::DragFloat("Flexible alto", &element.flexibleHeight,
                                    0.05f, -1.0f, 64.0f);
        return changed;
    });
}

bool draw_string_list_editor(const char* id,
                             std::vector<std::string>& items,
                             const char* addLabel) {
    bool changed = false;
    ImGui::PushID(id);
    int removeIndex = -1;
    for (size_t i = 0; i < items.size(); ++i) {
        ImGui::PushID((int)i);
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer), "%s", items[i].c_str());
        ImGui::SetNextItemWidth(-52.0f);
        if (ImGui::InputText("##item", buffer, sizeof(buffer))) {
            items[i] = buffer;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("X")) {
            removeIndex = (int)i;
            changed = true;
        }
        ImGui::PopID();
    }
    if (removeIndex >= 0) {
        items.erase(items.begin() + removeIndex);
    }
    if (ImGui::SmallButton(addLabel)) {
        items.push_back("Nuevo");
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

void draw_ui_scroll_view_component(Scene& scene) {
    edit_selected_component<UIScrollView>(scene, [](UIScrollView& scroll) {
        bool changed = false;
        changed |= ImGui::Checkbox("Vertical", &scroll.vertical);
        changed |= ImGui::Checkbox("Horizontal", &scroll.horizontal);
        changed |= ImGui::DragFloat("Velocidad rueda", &scroll.wheelSpeed, 0.1f,
                                    0.0f, 1024.0f);
        changed |= ImGui::Checkbox("Arrastrar con boton central",
                                  &scroll.dragWithMiddleMouse);
        ImGui::TextDisabled("Los hijos se recortan con UI Mask en esta entidad.");
        return changed;
    });
}

void draw_ui_scrollbar_component(Scene& scene) {
    edit_selected_component<UIScrollbar>(scene, [](UIScrollbar& bar) {
        bool changed = false;
        changed |= ImGui::Checkbox("Horizontal", &bar.horizontal);
        changed |= ImGui::SliderFloat("Tamano handle", &bar.size, 0.05f, 1.0f);
        changed |= ImGui::ColorEdit4("Fondo pista", &bar.trackColor.x);
        changed |= ImGui::ColorEdit4("Handle", &bar.handleColor.x);
        changed |= ImGui::ColorEdit4("Handle hover", &bar.handleHoverColor.x);
        ImGui::TextDisabled("Se sincroniza con el ScrollView padre.");
        return changed;
    });
}

void draw_ui_input_field_component(Scene& scene) {
    edit_selected_component<UIInputField>(scene, [](UIInputField& field) {
        bool changed = false;
        char text[1024];
        std::snprintf(text, sizeof(text), "%s", field.text.c_str());
        if (ImGui::InputText("Texto", text, sizeof(text))) {
            field.text = text;
            changed = true;
        }
        char placeholder[256];
        std::snprintf(placeholder, sizeof(placeholder), "%s",
                      field.placeholder.c_str());
        if (ImGui::InputText("Placeholder", placeholder, sizeof(placeholder))) {
            field.placeholder = placeholder;
            changed = true;
        }
        changed |= ImGui::DragFloat("Tamano texto", &field.fontSize, 0.1f,
                                    1.0f, 512.0f);
        changed |= ImGui::DragInt("Limite caracteres", &field.characterLimit,
                                  0.1f, 0, 4096);
        changed |= ImGui::Checkbox("Password", &field.password);
        changed |= ImGui::Checkbox("Multilinea", &field.multiline);
        changed |= ImGui::Checkbox("Interactable", &field.interactable);
        changed |= ImGui::ColorEdit4("Color texto", &field.textColor.x);
        changed |= ImGui::ColorEdit4("Color placeholder", &field.placeholderColor.x);
        changed |= ImGui::ColorEdit4("Fondo", &field.backgroundColor.x);
        changed |= ImGui::ColorEdit4("Borde", &field.borderColor.x);
        changed |= ImGui::ColorEdit4("Caret", &field.caretColor.x);
        return changed;
    });
}

void draw_ui_dropdown_component(Scene& scene) {
    edit_selected_component<UIDropdown>(scene, [](UIDropdown& dropdown) {
        bool changed = false;
        changed |= draw_string_list_editor("opciones", dropdown.options,
                                            "Anadir opcion");
        changed |= ImGui::DragInt("Seleccionado", &dropdown.selected, 0.1f, 0,
                                  std::max((int)dropdown.options.size() - 1, 0));
        changed |= ImGui::DragFloat("Alto item", &dropdown.itemHeight, 0.2f,
                                    8.0f, 128.0f);
        changed |= ImGui::DragFloat("Tamano texto", &dropdown.fontSize, 0.1f,
                                    1.0f, 512.0f);
        changed |= ImGui::ColorEdit4("Fondo", &dropdown.backgroundColor.x);
        changed |= ImGui::ColorEdit4("Texto", &dropdown.textColor.x);
        changed |= ImGui::ColorEdit4("Resaltado", &dropdown.highlightColor.x);
        changed |= ImGui::Checkbox("Interactable", &dropdown.interactable);
        return changed;
    });
}

void draw_ui_tab_bar_component(Scene& scene) {
    edit_selected_component<UITabBar>(scene, [](UITabBar& bar) {
        bool changed = false;
        changed |= draw_string_list_editor("tabs", bar.tabs, "Anadir pestaña");
        changed |= ImGui::DragInt("Seleccionada", &bar.selected, 0.1f, 0,
                                  std::max((int)bar.tabs.size() - 1, 0));
        changed |= ImGui::DragFloat("Tamano texto", &bar.fontSize, 0.1f, 1.0f,
                                    512.0f);
        changed |= ImGui::ColorEdit4("Fondo", &bar.backgroundColor.x);
        changed |= ImGui::ColorEdit4("Seleccionada", &bar.selectedColor.x);
        changed |= ImGui::ColorEdit4("Texto", &bar.textColor.x);
        return changed;
    });
}

void draw_ui_tooltip_component(Scene& scene) {
    edit_selected_component<UITooltip>(scene, [](UITooltip& tooltip) {
        bool changed = false;
        char text[512];
        std::snprintf(text, sizeof(text), "%s", tooltip.text.c_str());
        if (ImGui::InputText("Texto", text, sizeof(text))) {
            tooltip.text = text;
            changed = true;
        }
        changed |= ImGui::DragFloat("Tamano texto", &tooltip.fontSize, 0.1f,
                                    1.0f, 512.0f);
        changed |= ImGui::DragFloat2("Padding", &tooltip.padding.x, 0.1f, 0.0f,
                                    64.0f);
        changed |= ImGui::ColorEdit4("Fondo", &tooltip.backgroundColor.x);
        changed |= ImGui::ColorEdit4("Texto color", &tooltip.textColor.x);
        return changed;
    });
}

void draw_ui_radio_group_component(Scene& scene) {
    edit_selected_component<UIRadioGroup>(scene, [](UIRadioGroup& group) {
        bool changed = false;
        changed |= draw_string_list_editor("options", group.options,
                                            "Anadir opcion");
        changed |= ImGui::DragInt("Seleccionada", &group.selected, 0.1f, 0,
                                  std::max((int)group.options.size() - 1, 0));
        changed |= ImGui::Checkbox("Horizontal", &group.horizontal);
        changed |= ImGui::DragFloat("Tamano texto", &group.fontSize, 0.1f, 1.0f,
                                    512.0f);
        changed |= ImGui::DragFloat("Espaciado", &group.optionSpacing, 0.2f,
                                    0.0f, 256.0f);
        changed |= ImGui::ColorEdit4("Texto", &group.textColor.x);
        changed |= ImGui::ColorEdit4("Marca", &group.markColor.x);
        changed |= ImGui::Checkbox("Interactable", &group.interactable);
        return changed;
    });
}

void draw_ui_panel_component(Scene& scene, EditorUI& ui, bool sandbox) {

    const std::vector<entt::entity>& selection = scene.selection();

    entt::registry& registry = scene.registry();



    UIPanel* primary = nullptr;

    for (entt::entity entity : selection) {

        if (auto* panel = registry.try_get<UIPanel>(entity)) {

            primary = panel;

            break;

        }

    }

    if (primary == nullptr) return;



    UIPanel panel = *primary;

    bool changed = draw_ui_sprite_editor(ui, "uipanel", panel.background, sandbox, "Fondo");

    ImGui::SeparatorText("Forma");

    changed |= ImGui::DragFloat("Radio esquinas", &panel.cornerRadius, 0.25f,

                                0.0f, 512.0f);

    changed |= ImGui::DragFloat("Grosor borde", &panel.borderWidth, 0.1f,

                                0.0f, 64.0f);

    if (panel.borderWidth > 0.0f) {

        changed |= ImGui::ColorEdit4("Color borde", &panel.borderColor.x);

    }

    ImGui::SeparatorText("Sombra");

    changed |= ImGui::DragFloat2("Offset sombra", &panel.shadowOffset.x, 0.1f,

                                -256.0f, 256.0f);

    changed |= ImGui::DragFloat("Difuminar sombra", &panel.shadowBlur, 0.25f,

                                0.0f, 128.0f);

    changed |= ImGui::ColorEdit4("Color sombra", &panel.shadowColor.x);

    if (changed) {

        for (entt::entity entity : selection) {

            if (auto* other = registry.try_get<UIPanel>(entity)) *other = panel;

        }

        *primary = panel;

    }

    bool raycast = primary->raycastTarget;

    if (ImGui::Checkbox("Raycast Target", &raycast)) {

        for (entt::entity entity : selection) {

            if (auto* panel = registry.try_get<UIPanel>(entity))

                panel->raycastTarget = raycast;

        }

        primary->raycastTarget = raycast;

    }

}



namespace {



struct AssetEntry {

    std::filesystem::path path;

    std::string name;

    bool isDirectory = false;

    u64 fileSize = 0;

};



std::vector<AssetEntry> list_assets(const std::filesystem::path& dir) {

    std::vector<AssetEntry> entries;

    std::error_code ec;

    if (dir.empty() || !std::filesystem::exists(dir, ec)) return entries;



    for (const auto& it : std::filesystem::directory_iterator(dir, ec)) {

        if (ec) break;

        AssetEntry e;

        e.path = it.path();

        e.name = e.path.filename().string();

        if (e.name.empty() || e.name[0] == '.') continue;

        // .meta files are internal identity sidecars; hide them from the browser.

        if (!it.is_directory(ec) && asset_guid_is_meta_file(e.path)) continue;

        e.isDirectory = it.is_directory(ec);

        if (!e.isDirectory && it.is_regular_file(ec)) {

            e.fileSize = (u64)it.file_size(ec);

        }

        entries.push_back(std::move(e));

    }



    std::sort(entries.begin(), entries.end(), [](const AssetEntry& a, const AssetEntry& b) {

        if (a.isDirectory != b.isDirectory) return a.isDirectory > b.isDirectory;

        std::string la = a.name, lb = b.name;

        std::transform(la.begin(), la.end(), la.begin(), [](unsigned char c) { return (char)std::tolower(c); });

        std::transform(lb.begin(), lb.end(), lb.begin(), [](unsigned char c) { return (char)std::tolower(c); });

        return la < lb;

    });

    return entries;

}



std::string format_size(u64 bytes) {

    if (bytes < 1024) return std::to_string(bytes) + " B";

    if (bytes < 1024 * 1024) return std::to_string(bytes / 1024) + " KB";

    char buf[32];

    std::snprintf(buf, sizeof(buf), "%.1f MB", (double)bytes / (1024.0 * 1024.0));

    return buf;

}



const char* asset_type_label(const AssetEntry& e) {

    if (e.isDirectory) return "Carpeta";

    std::string ext = e.path.extension().string();

    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });

    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".svg" || ext == ".bmp") return "Imagen";

    if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb") return "Modelo";

    if (ext == ".kscene") return "Escena";

    if (ext == ".ktheme") return "Tema UI";

    if (ext == ".kproj") return "Proyecto";

    if (ext == ".json") return "JSON";

    if (ext == ".lua") return "Lua";

    if (ext == ".cpp" || ext == ".h" || ext == ".c" || ext == ".hpp") return "Código";

    if (ext == ".vert" || ext == ".frag" || ext == ".glsl") return "Shader";

    return "Archivo";

}



void draw_asset_icon(unsigned int tex, const ImVec2& size) {

    const ImVec2 cursor = ImGui::GetCursorScreenPos();

    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (tex != 0) {

        dl->AddImage((ImTextureID)(intptr_t)tex, cursor,

                     ImVec2(cursor.x + size.x, cursor.y + size.y),

                     ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));

    } else {

        dl->AddRectFilled(cursor, ImVec2(cursor.x + size.x, cursor.y + size.y),

                          IM_COL32(60, 64, 72, 255), 4.0f);

    }

    ImGui::Dummy(size);

}



} // namespace



namespace {

std::string console_line_text(const EditorUI& ui, const ConsoleLine& line) {

    const char* prefix = "[info ] ";

    if (line.level == log::Level::Warn) prefix = "[warn ] ";

    else if (line.level == log::Level::Error) prefix = "[error] ";

    if (ui.consoleViewMode == ConsoleViewMode::Compact && line.count > 1)

        return std::string(prefix) + line.text + " (x" + std::to_string(line.count) + ")";

    return std::string(prefix) + line.text;

}



void draw_console(EditorUI& ui) {

    if (!ImGui::Begin("Consola")) {

        ImGui::End();

        return;

    }



    ::kitsu::editor_ui_flush_console(ui);



    ImGui::SetNextItemWidth(120.0f);

    int mode = ui.consoleViewMode == ConsoleViewMode::Compact ? 0 : 1;

    const char* modes[] = {"Compacto", "Verboso"};

    if (ImGui::Combo("Modo", &mode, modes, 2)) {

        ui.consoleViewMode = mode == 0 ? ConsoleViewMode::Compact : ConsoleViewMode::Verbose;

    }

    ImGui::SameLine();

    ImGui::SetNextItemWidth(140.0f);

    ImGui::SliderFloat("Fuente", &ui.consoleFontSize, 10.0f, 24.0f, "%.0f");

    ImGui::SameLine();

    if (ImGui::Button("Limpiar")) {

        ui.consoleLines.clear();

        ui.consoleSelStart = ui.consoleSelEnd = -1;

        ui.consoleErrorCount = 0;

        ui.consoleWarnCount = 0;

        ui.infoBarMessage.clear();

        ui.infoBarLevel = log::Level::Info;

    }

    ImGui::SameLine();

    ImGui::Checkbox("Auto-scroll", &ui.consoleAutoScroll);



    ImGui::Separator();

    ImGui::BeginChild("##console_scroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 1));

    ImGui::SetWindowFontScale(ui.consoleFontSize / ImGui::GetFontSize());



    const int lineCount = (int)ui.consoleLines.size();

    ui.consoleSelStart = std::clamp(ui.consoleSelStart, -1, lineCount - 1);

    ui.consoleSelEnd = std::clamp(ui.consoleSelEnd, -1, lineCount - 1);



    auto selection_range = [&]() {

        int a = ui.consoleSelStart, b = ui.consoleSelEnd;

        if (a < 0 || b < 0) return std::pair<int,int>{-1,-1};

        if (a > b) std::swap(a,b);

        return std::pair<int,int>{a,b};

    };

    auto copy_selection = [&]() {

        auto [a,b] = selection_range();

        if (a < 0) return;

        std::string out;

        for (int i = a; i <= b; ++i) {

            out += console_line_text(ui, ui.consoleLines[i]);

            if (i != b) out += "\n";

        }

        ImGui::SetClipboardText(out.c_str());

    };

    for (int i = 0; i < lineCount; ++i) {

        const ConsoleLine& line = ui.consoleLines[i];

        ImVec4 color(0.85f, 0.85f, 0.85f, 1.0f);

        if (line.level == log::Level::Warn) color = ImVec4(0.95f, 0.80f, 0.25f, 1.0f);

        else if (line.level == log::Level::Error) color = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);



        const std::string text = console_line_text(ui, line);

        auto [sa, sb] = selection_range();

        const bool selected = sa >= 0 && i >= sa && i <= sb;

        ImGui::PushID(i);

        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.25f, 0.40f, 0.65f, 0.45f));

        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.25f, 0.40f, 0.65f, 0.35f));

        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.25f, 0.40f, 0.65f, 0.55f));

        ImGui::PushStyleColor(ImGuiCol_Text, color);

        if (ImGui::Selectable(text.c_str(), selected, ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_SpanAllColumns)) {

            if (ImGui::GetIO().KeyShift && ui.consoleSelStart >= 0) ui.consoleSelEnd = i;

            else { ui.consoleSelStart = ui.consoleSelEnd = i; }

        }

        if (ImGui::BeginPopupContextItem("##console_ctx")) {

            if (ui.consoleSelStart < 0 || ui.consoleSelEnd < 0 || i < std::min(ui.consoleSelStart, ui.consoleSelEnd) || i > std::max(ui.consoleSelStart, ui.consoleSelEnd))

                ui.consoleSelStart = ui.consoleSelEnd = i;

            if (ImGui::MenuItem("Copiar", nullptr, false, selection_range().first >= 0)) copy_selection();

            if (ImGui::MenuItem("Seleccionar todo", nullptr, false, lineCount > 0)) { ui.consoleSelStart = 0; ui.consoleSelEnd = lineCount - 1; }

            ImGui::EndPopup();

        }

        ImGui::PopStyleColor(4);

        ImGui::PopID();

    }



    if (ImGui::BeginPopupContextWindow("##console_bg_ctx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {

        auto [sa, sb] = selection_range();

        if (ImGui::MenuItem("Copiar", nullptr, false, sa >= 0)) copy_selection();

        if (ImGui::MenuItem("Seleccionar todo", nullptr, false, lineCount > 0)) { ui.consoleSelStart = 0; ui.consoleSelEnd = lineCount - 1; }

        ImGui::EndPopup();

    }



    // Keyboard shortcuts when console window is focused/hovered.

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetIO().KeyCtrl) {

        if (ImGui::IsKeyPressed(ImGuiKey_C) && selection_range().first >= 0) copy_selection();

        if (ImGui::IsKeyPressed(ImGuiKey_A) && lineCount > 0) { ui.consoleSelStart = 0; ui.consoleSelEnd = lineCount - 1; }

    }



    if (ui.consoleAutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20.0f) {

        ImGui::SetScrollHereY(1.0f);

    }

    ImGui::SetWindowFontScale(1.0f);

    ImGui::PopStyleVar();

    ImGui::EndChild();

    ImGui::End();

}



bool asset_is_selected(const EditorUI& ui, const std::filesystem::path& p) {

    for (const auto& s : ui.assetSelection) if (s == p) return true;

    return false;

}

[[maybe_unused]] void asset_clear_selection(EditorUI& ui) { ui.assetSelection.clear(); ui.assetAnchor.clear(); }

void asset_select(EditorUI& ui, const std::vector<AssetEntry>& entries, int idx, bool ctrl, bool shift) {

    if (idx < 0 || idx >= (int)entries.size()) return;

    const auto& p = entries[idx].path;

    if (shift && !ui.assetAnchor.empty()) {

        int a = -1, b = idx;

        for (int i=0;i<(int)entries.size();++i) if (entries[i].path == ui.assetAnchor) { a=i; break; }

        if (a >= 0) {

            int lo = std::min(a,b), hi = std::max(a,b);

            if (!ctrl) ui.assetSelection.clear();

            for (int i=lo;i<=hi;++i) {

                if (!asset_is_selected(ui, entries[i].path)) ui.assetSelection.push_back(entries[i].path);

            }

        } else {

            ui.assetSelection.clear(); ui.assetSelection.push_back(p); ui.assetAnchor = p;

        }

    } else if (ctrl) {

        auto it = std::find(ui.assetSelection.begin(), ui.assetSelection.end(), p);

        if (it != ui.assetSelection.end()) ui.assetSelection.erase(it);

        else ui.assetSelection.push_back(p);

        ui.assetAnchor = p;

    } else {

        ui.assetSelection.clear(); ui.assetSelection.push_back(p); ui.assetAnchor = p;

    }

}



bool asset_move_to(EditorUI& ui,

                   const std::filesystem::path& src,

                   const std::filesystem::path& destDir);



void asset_do_copy(EditorUI& ui, bool cut) {

    ui.assetClipboard = ui.assetSelection;

    ui.assetClipboardCut = cut;

}

void asset_do_paste(EditorUI& ui) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): pegar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    for (const auto& src : ui.assetClipboard) {

        std::error_code ec;

        if (!std::filesystem::exists(src, ec)) continue;



        if (ui.assetClipboardCut) {

            asset_move_to(ui, src, ui.assetCurrent);

            continue;

        }



        const auto dst = unique_asset_path(ui.assetCurrent / src.filename());

        if (std::filesystem::is_directory(src, ec))

            std::filesystem::copy(src, dst, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);

        else

            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);

        if (!ec) asset_guid_on_file_copied(src, dst);

    }

    if (ui.assetClipboardCut) ui.assetClipboard.clear();

}

void asset_do_duplicate(EditorUI& ui) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): duplicar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    std::error_code ec;

    auto sel = ui.assetSelection;

    ui.assetSelection.clear();

    for (const auto& src : sel) {

        if (!std::filesystem::exists(src, ec)) continue;

        auto dst = unique_asset_path(src.parent_path() / src.filename());

        if (std::filesystem::is_directory(src, ec))

            std::filesystem::copy(src, dst, std::filesystem::copy_options::recursive, ec);

        else

            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);

        if (!ec) {

            asset_guid_on_file_copied(src, dst);

            ui.assetSelection.push_back(dst);

        }

        ec.clear();

    }

}

void asset_do_delete(EditorUI& ui) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): eliminar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    std::error_code ec;

    for (const auto& p : ui.assetSelection) {

        asset_guid_on_file_deleted(p);

        std::filesystem::remove_all(p, ec);

        ec.clear();

    }

    ui.assetSelection.clear();

}

void asset_open_name_dialog(EditorUI& ui, int mode, const char* suggested, const std::filesystem::path& target = {}) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): crear/renombrar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    ui.assetNameMode = mode;

    ui.assetNameTarget = target;

    std::snprintf(ui.assetNameBuf, sizeof(ui.assetNameBuf), "%s", suggested ? suggested : "");

    ui.assetNamePopupRequest = true;

}



void asset_do_rename(EditorUI& ui, const std::filesystem::path& src, const std::string& newName) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): renombrar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    if (newName.empty()) return;

    std::error_code ec;

    std::filesystem::path dst = src.parent_path() / newName;

    if (src == dst) return;

    if (std::filesystem::exists(dst, ec)) {

        log::warn("Renombrar: ya existe %s", dst.string().c_str());

        return;

    }

    std::filesystem::rename(src, dst, ec);

    if (ec) {

        log::error("Renombrar falló: %s", ec.message().c_str());

        return;

    }

    asset_guid_on_file_moved(src, dst);

    for (auto& s : ui.assetSelection) if (s == src) s = dst;

    if (ui.assetAnchor == src) ui.assetAnchor = dst;

    if (ui.assetCurrent == src) {

        ui.assetCurrent = dst;

    } else {

        const std::filesystem::path rel = ui.assetCurrent.lexically_relative(src);

        bool inside = !rel.empty() && !rel.is_absolute();

        for (const auto& part : rel) {

            if (part == "..") { inside = false; break; }

        }

        if (inside) ui.assetCurrent = (dst / rel).lexically_normal();

    }

    ui.assetRemapPending.emplace_back(src, dst);

}

void asset_do_import(EditorUI& ui) {

    if (sandbox_locks_editing(ui)) {

        log::warn("Play (sandbox): importar assets está bloqueado. Detén Play para modificar archivos.");

        return;

    }

    // Use zenity/kdialog if present; no download, just system tool. Fallback: log hint.

    std::string cmd;

    if (std::filesystem::exists("/usr/bin/zenity")) cmd = "zenity --file-selection --multiple --separator='\\n'";

    else if (std::filesystem::exists("/usr/bin/kdialog")) cmd = "kdialog --getopenfilename .";

    if (cmd.empty()) { log::warn("Importar: instala zenity/kdialog o copia archivos manualmente en %s", ui.assetCurrent.string().c_str()); return; }

    FILE* pipe = popen(cmd.c_str(), "r");

    if (!pipe) return;

    char buf[4096]; std::string out;

    while (fgets(buf, sizeof(buf), pipe)) out += buf;

    pclose(pipe);

    std::stringstream ss(out); std::string line;

    while (std::getline(ss, line)) {

        if (!line.empty() && line.back()=='\r') line.pop_back();

        if (line.empty()) continue;

        std::filesystem::path src(line);

        std::error_code ec;

        if (!std::filesystem::exists(src, ec)) continue;

        auto dst = unique_asset_path(ui.assetCurrent / src.filename());

        if (std::filesystem::is_directory(src, ec)) std::filesystem::copy(src, dst, std::filesystem::copy_options::recursive, ec);

        else std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);

        if (!ec) asset_guid_on_file_copied(src, dst);

    }

}



bool asset_move_to(EditorUI& ui,

                   const std::filesystem::path& src,

                   const std::filesystem::path& destDir) {

    if (sandbox_locks_editing(ui)) return false;

    if (src.empty() || destDir.empty()) return false;

    std::error_code ec;

    if (!std::filesystem::exists(src, ec)) return false;

    if (src.parent_path() == destDir) return false;



    // No mover una carpeta dentro de sí misma o de un descendiente.

    if (std::filesystem::is_directory(src, ec)) {

        const std::filesystem::path rel = destDir.lexically_relative(src);

        bool inside = !rel.empty() && !rel.is_absolute();

        for (const auto& part : rel) {

            if (part == "..") { inside = false; break; }

        }

        if (inside) return false;

    }



    ec.clear();

    const std::filesystem::path dst =

        unique_asset_path(destDir / src.filename());



    bool moved = false;

    bool guidMoved = false;

    std::filesystem::rename(src, dst, ec);

    if (!ec) {

        moved = true;

    } else {

        ec.clear();

        if (std::filesystem::is_directory(src, ec)) {

            std::filesystem::copy(src, dst,

                std::filesystem::copy_options::recursive |

                std::filesystem::copy_options::overwrite_existing, ec);

        } else {

            std::filesystem::copy_file(src, dst,

                std::filesystem::copy_options::overwrite_existing, ec);

        }

        if (!ec) {

            // The .meta sidecar must move before the source is deleted, because

            // remove_all() would take a file's sibling .meta with it.

            asset_guid_on_file_moved(src, dst);

            guidMoved = true;

            std::error_code removeEc;

            std::filesystem::remove_all(src, removeEc);

            if (removeEc) ec = removeEc;

            else moved = true;

        }

    }

    if (!moved) {

        log::warn("Mover asset falló: %s", ec.message().c_str());

        return false;

    }



    if (!guidMoved) asset_guid_on_file_moved(src, dst);



    for (auto& s : ui.assetSelection) if (s == src) s = dst;

    if (ui.assetAnchor == src) ui.assetAnchor = dst;

    if (ui.assetCurrent == src) {

        ui.assetCurrent = dst;

    } else {

        const std::filesystem::path rel = ui.assetCurrent.lexically_relative(src);

        bool inside = !rel.empty() && !rel.is_absolute();

        for (const auto& part : rel) {

            if (part == "..") { inside = false; break; }

        }

        if (inside) ui.assetCurrent = (dst / rel).lexically_normal();

    }

    ui.assetRemapPending.emplace_back(src, dst);

    return true;

}



void asset_context_menu(EditorUI& ui, bool onItem) {

    const bool hasSel = !ui.assetSelection.empty();

    const bool hasClip = !ui.assetClipboard.empty();

    const bool single = ui.assetSelection.size() == 1;

    const std::filesystem::path target = single ? ui.assetSelection.front() : std::filesystem::path{};

    const bool canEdit = !sandbox_locks_editing(ui);



    if (ImGui::MenuItem("Nueva carpeta", nullptr, false, canEdit)) asset_open_name_dialog(ui, 1, "NuevaCarpeta");

    if (ImGui::BeginMenu("Nuevo script", canEdit)) {

        if (ImGui::MenuItem("Lua (.lua)")) asset_open_name_dialog(ui, 2, "NuevoScript.lua");

        if (ImGui::MenuItem("C++ (.cpp)")) asset_open_name_dialog(ui, 3, "NuevoScript.cpp");

        ImGui::EndMenu();

    }

    if (ImGui::MenuItem("Nuevo material (.kmat)", nullptr, false, canEdit)) asset_open_name_dialog(ui, 5, "NuevoMaterial.kmat");

    if (single && is_texture_path(target)) {

        if (ImGui::MenuItem("Crear sprite en la escena", nullptr, false, canEdit)) {

            ui.createSpriteFromAssetPath =

                make_project_relative_asset_path(target, ui.assetRoot);

        }

    }

    ImGui::Separator();

    if (ImGui::MenuItem("Importar...", nullptr, false, canEdit)) asset_do_import(ui);

    ImGui::Separator();

    if (ImGui::MenuItem("Abrir", nullptr, false, single)) open_path_default(target);

    if (ImGui::MenuItem("Mostrar en el explorador", nullptr, false, single)) reveal_in_file_manager(target);

    ImGui::Separator();

    if (ImGui::MenuItem("Copiar", "Ctrl+C", false, hasSel)) asset_do_copy(ui, false);

    if (ImGui::MenuItem("Cortar", "Ctrl+X", false, hasSel && canEdit)) asset_do_copy(ui, true);

    if (ImGui::MenuItem("Pegar", "Ctrl+V", false, hasClip && canEdit)) asset_do_paste(ui);

    if (ImGui::MenuItem("Duplicar", "Ctrl+D", false, hasSel && canEdit)) asset_do_duplicate(ui);

    if (ImGui::MenuItem("Renombrar", "F2", false, single && canEdit)) {

        asset_open_name_dialog(ui, 4, target.filename().string().c_str(), target);

    }

    ImGui::Separator();

    if (ImGui::MenuItem("Eliminar", "Supr", false, hasSel && canEdit)) ui.assetRequestDeleteConfirm = true;

    if (!onItem) { (void)0; }

}



void draw_asset_browser(EditorUI& ui) {

    if (!ImGui::Begin("Explorador")) { ImGui::End(); return; }



    const ImGuiIO& io = ImGui::GetIO();

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) && io.KeyCtrl && io.MouseWheel != 0.0f) {

        ui.assetIconSize = std::clamp(ui.assetIconSize + io.MouseWheel * 8.0f, 32.0f, 160.0f);

    }



    std::error_code ec;

    if (ui.assetCurrent.empty() || !std::filesystem::exists(ui.assetCurrent, ec)) ui.assetCurrent = ui.assetRoot;

    if (ui.assetCurrent.empty() || !std::filesystem::exists(ui.assetCurrent, ec)) ui.assetCurrent = std::filesystem::current_path(ec);



    const unsigned int gridIcon = icon_cache_get(ui.icons, "explorer_view_grid");

    const unsigned int listIcon = icon_cache_get(ui.icons, "explorer_view_list");

    const ImVec2 toolIconSize(18.0f, 18.0f);

    if (gridIcon != 0) { if (ImGui::ImageButton("##grid_view", (ImTextureID)(intptr_t)gridIcon, toolIconSize)) ui.assetViewMode = AssetViewMode::Grid; }

    else { if (ImGui::Button("Cuadrícula")) ui.assetViewMode = AssetViewMode::Grid; }

    ImGui::SameLine();

    if (listIcon != 0) { if (ImGui::ImageButton("##list_view", (ImTextureID)(intptr_t)listIcon, toolIconSize)) ui.assetViewMode = AssetViewMode::List; }

    else { if (ImGui::Button("Lista")) ui.assetViewMode = AssetViewMode::List; }

    ImGui::SameLine();

    ImGui::SetNextItemWidth(140.0f);

    ImGui::SliderFloat("##asset_size", &ui.assetIconSize, 32.0f, 160.0f, "%.0f");

    ImGui::SameLine();

    const bool canUp = ui.assetCurrent.has_parent_path() && ui.assetCurrent != ui.assetRoot.parent_path();

    if (!canUp) ImGui::BeginDisabled();

    if (ImGui::Button("Subir")) ui.assetCurrent = ui.assetCurrent.parent_path();

    if (!canUp) ImGui::EndDisabled();

    ImGui::SameLine();

    ImGui::TextDisabled("%s", ui.assetCurrent.string().c_str());

    ImGui::Separator();



    const std::vector<AssetEntry> entries = list_assets(ui.assetCurrent);

    const bool canEdit = !sandbox_locks_editing(ui);



    // keyboard shortcuts in explorer

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) && !io.WantTextInput) {

        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C)) asset_do_copy(ui, false);

        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X)) asset_do_copy(ui, true);

        if (canEdit && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V)) asset_do_paste(ui);

        if (canEdit && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) asset_do_duplicate(ui);

        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A)) { ui.assetSelection.clear(); for (auto& e: entries) ui.assetSelection.push_back(e.path); }

        if (canEdit && ImGui::IsKeyPressed(ImGuiKey_F2) && ui.assetSelection.size() == 1) {

            const auto& t = ui.assetSelection.front();

            asset_open_name_dialog(ui, 4, t.filename().string().c_str(), t);

        }

        if (canEdit && ImGui::IsKeyPressed(ImGuiKey_Delete)) ui.assetRequestDeleteConfirm = !ui.assetSelection.empty();

    }



    if (ui.assetRequestDeleteConfirm) {

        ImGui::OpenPopup("Eliminar assets");

        ui.assetRequestDeleteConfirm = false;

    }

    if (ImGui::BeginPopupModal("Eliminar assets", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {

        ImGui::Text("Eliminar %zu elemento(s)?", ui.assetSelection.size());

        ImGui::TextDisabled("Esta acción no se puede deshacer.");

        if (!canEdit) ImGui::BeginDisabled();

        if (ImGui::Button("Eliminar", ImVec2(120,0))) { asset_do_delete(ui); ImGui::CloseCurrentPopup(); }

        if (!canEdit) ImGui::EndDisabled();

        ImGui::SameLine();

        if (ImGui::Button("Cancelar", ImVec2(120,0))) ImGui::CloseCurrentPopup();

        ImGui::EndPopup();

    }



    if (ui.assetNamePopupRequest) {

        ImGui::OpenPopup("Nombrar asset");

        ui.assetNamePopupRequest = false;

    }

    if (ImGui::BeginPopupModal("Nombrar asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {

        const char* title = "Nombre";

        if (ui.assetNameMode == 1) title = "Nueva carpeta";

        else if (ui.assetNameMode == 2) title = "Nuevo script Lua";

        else if (ui.assetNameMode == 3) title = "Nuevo script C++";

        else if (ui.assetNameMode == 4) title = "Renombrar";

        else if (ui.assetNameMode == 5) title = "Nuevo material";

        ImGui::TextUnformatted(title);

        ImGui::SetNextItemWidth(360.0f);

        bool submit = ImGui::InputText("##asset_name", ui.assetNameBuf, sizeof(ui.assetNameBuf), ImGuiInputTextFlags_EnterReturnsTrue);

        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);

        if (!canEdit) ImGui::BeginDisabled();

        if (ImGui::Button("Aceptar", ImVec2(120,0)) || (canEdit && submit)) {

            std::string name = ui.assetNameBuf;

            while (!name.empty() && (name.back()==' '||name.back()=='/')) name.pop_back();

            if (!name.empty()) {

                std::error_code ec2;

                if (ui.assetNameMode == 1) {

                    auto dst = ui.assetCurrent / name;

                    if (!std::filesystem::exists(dst, ec2)) std::filesystem::create_directories(dst, ec2);

                } else if (ui.assetNameMode == 2) {

                    if (std::filesystem::path(name).extension() != ".lua") name += ".lua";

                    auto dst = unique_asset_path(ui.assetCurrent / name);

                    std::ofstream f(dst, std::ios::binary);

                    f << "-- KitsuEngine Lua script\n\nfunction on_create()\n    -- llamado una vez al iniciar\nend\n\nfunction on_update(dt)\n    -- llamado cada frame\nend\n";

                    f.close();

                    asset_guid_ensure_meta(dst, true);

                } else if (ui.assetNameMode == 3) {

                    if (std::filesystem::path(name).extension() != ".cpp") name += ".cpp";

                    auto dst = unique_asset_path(ui.assetCurrent / name);

                    std::ofstream f(dst, std::ios::binary);

                    f << "// KitsuEngine C++ script (módulo nativo)\n// Compila como shared library y expórtalo como .so/.dll\n#include <cstdio>\n\nextern \"C\" void kitsu_script_on_load() {}\nextern \"C\" void kitsu_script_on_create() {}\nextern \"C\" void kitsu_script_on_update(float dt) { (void)dt; }\n";

                    f.close();

                    asset_guid_ensure_meta(dst, true);

                } else if (ui.assetNameMode == 4) {

                    asset_do_rename(ui, ui.assetNameTarget, name);

                } else if (ui.assetNameMode == 5) {

                    if (std::filesystem::path(name).extension() != ".kmat") name += ".kmat";

                    std::filesystem::path targetDir = ui.assetCurrent;

                    const std::filesystem::path projectRoot =

                        project_root_dir().empty()

                            ? ui.assetRoot

                            : std::filesystem::path(project_root_dir());

                    if (targetDir.empty() || targetDir == projectRoot) {

                        targetDir = projectRoot / "assets" / "materials";

                    }

                    std::filesystem::create_directories(targetDir, ec2);

                    auto dst = unique_asset_path(targetDir / name);

                    MaterialData md = MaterialCache::make_default();

                    md.name = dst.stem().string();

                    std::string merr;

                    if (!MaterialCache::save_to_file(dst, md, merr)) {

                        log::error("No se pudo crear material: %s", merr.c_str());

                    }

                }

            }

            ui.assetNameMode = 0;

            ImGui::CloseCurrentPopup();

        }

        if (!canEdit) ImGui::EndDisabled();

        ImGui::SameLine();

        if (ImGui::Button("Cancelar", ImVec2(120,0))) { ui.assetNameMode = 0; ImGui::CloseCurrentPopup(); }

        ImGui::EndPopup();

    }



    ImGui::BeginChild("##asset_content", ImVec2(0, 0), false);

    if (ui.assetViewMode == AssetViewMode::Grid) {

        const f32 cellSize = ui.assetIconSize + 32.0f;

        const f32 panelWidth = ImGui::GetContentRegionAvail().x;

        int columns = (int)(panelWidth / cellSize);

        if (columns < 1) columns = 1;



        if (ImGui::BeginTable("##asset_grid", columns, ImGuiTableFlags_SizingFixedFit)) {

            for (int i = 0; i < (int)entries.size(); ++i) {

                const AssetEntry& e = entries[i];

                ImGui::TableNextColumn();

                ImGui::PushID(i);

                const bool selected = asset_is_selected(ui, e.path);

                ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.25f,0.45f,0.70f,0.45f));

                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.25f,0.45f,0.70f,0.30f));

                ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.25f,0.45f,0.70f,0.55f));

                ImGui::BeginGroup();

                ImVec2 cursor = ImGui::GetCursorScreenPos();

                ImGui::Selectable("##sel", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(ui.assetIconSize, ui.assetIconSize + ImGui::GetTextLineHeightWithSpacing()));

                bool itemClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

                bool itemHovered = ImGui::IsItemHovered();

                if (itemClicked) asset_select(ui, entries, i, io.KeyCtrl, io.KeyShift);

                if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {

                    if (!selected) asset_select(ui, entries, i, false, false);

                    ImGui::SetDragDropPayload("KITSU_ASSET_PATHS", ui.assetSelection.data(), ui.assetSelection.size() * sizeof(std::filesystem::path));

                    ImGui::Text("%zu asset(s)", ui.assetSelection.size());

                    ImGui::EndDragDropSource();

                }

                if (canEdit && e.isDirectory && ImGui::BeginDragDropTarget()) {

                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

                        const size_t count = payload->DataSize / sizeof(std::filesystem::path);

                        const auto* paths = (const std::filesystem::path*)payload->Data;

                        for (size_t k=0;k<count;++k) {

                            const std::filesystem::path src = paths[k];

                            if (src == e.path) continue;

                            asset_move_to(ui, src, e.path);

                        }

                    }

                    ImGui::EndDragDropTarget();

                }

                if (ImGui::BeginPopupContextItem("##asset_ctx")) { if (!selected) asset_select(ui, entries, i, false, false); asset_context_menu(ui, true); ImGui::EndPopup(); }

                ImGui::SetCursorScreenPos(cursor);

                const unsigned int tex = icon_cache_get_file_icon(ui.icons, e.path, e.isDirectory);

                draw_asset_icon(tex, ImVec2(ui.assetIconSize, ui.assetIconSize));

                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui.assetIconSize);

                ImGui::TextUnformatted(e.name.c_str());

                ImGui::PopTextWrapPos();

                ImGui::EndGroup();

                if (itemHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {

                    if (e.isDirectory) ui.assetCurrent = e.path;

                    else open_path_default(e.path);

                }

                ImGui::PopStyleColor(3);

                ImGui::PopID();

            }

            ImGui::EndTable();

        }

    } else {

        if (ImGui::BeginTable("##asset_list", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY)) {

            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch);

            ImGui::TableSetupColumn("Tipo", ImGuiTableColumnFlags_WidthFixed, 120.0f);

            ImGui::TableSetupColumn("Tamaño", ImGuiTableColumnFlags_WidthFixed, 90.0f);

            ImGui::TableHeadersRow();

            for (int i = 0; i < (int)entries.size(); ++i) {

                const AssetEntry& e = entries[i];

                ImGui::TableNextRow();

                ImGui::TableNextColumn();

                ImGui::PushID(i);

                const f32 iconPx = std::clamp(ui.assetIconSize * 0.45f, 16.0f, 32.0f);

                const unsigned int tex = icon_cache_get_file_icon(ui.icons, e.path, e.isDirectory);

                draw_asset_icon(tex, ImVec2(iconPx, iconPx));

                ImGui::SameLine();

                const bool selected = asset_is_selected(ui, e.path);

                if (ImGui::Selectable(e.name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {

                    asset_select(ui, entries, i, io.KeyCtrl, io.KeyShift);

                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {

                        if (e.isDirectory) ui.assetCurrent = e.path;

                        else open_path_default(e.path);

                    }

                }

                if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {

                    if (!selected) asset_select(ui, entries, i, false, false);

                    ImGui::SetDragDropPayload("KITSU_ASSET_PATHS", ui.assetSelection.data(), ui.assetSelection.size() * sizeof(std::filesystem::path));

                    ImGui::Text("%zu asset(s)", ui.assetSelection.size());

                    ImGui::EndDragDropSource();

                }

                if (canEdit && e.isDirectory && ImGui::BeginDragDropTarget()) {

                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

                        const size_t count = payload->DataSize / sizeof(std::filesystem::path);

                        const auto* paths = (const std::filesystem::path*)payload->Data;

                        for (size_t k=0;k<count;++k) {

                            const std::filesystem::path src = paths[k];

                            if (src == e.path) continue;

                            asset_move_to(ui, src, e.path);

                        }

                    }

                    ImGui::EndDragDropTarget();

                }

                if (ImGui::BeginPopupContextItem("##asset_ctx")) { if (!selected) asset_select(ui, entries, i, false, false); asset_context_menu(ui, true); ImGui::EndPopup(); }

                ImGui::TableNextColumn();

                ImGui::TextUnformatted(asset_type_label(e));

                ImGui::TableNextColumn();

                if (!e.isDirectory) ImGui::TextUnformatted(format_size(e.fileSize).c_str());

                else ImGui::TextDisabled("--");

                ImGui::PopID();

            }

            ImGui::EndTable();

        }

    }



    if (ImGui::BeginPopupContextWindow("##asset_bg_ctx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {

        asset_context_menu(ui, false);

        ImGui::EndPopup();

    }



    if (entries.empty()) ImGui::TextDisabled("Carpeta vacía.");

    ImGui::EndChild();

    ImGui::End();

}



void refresh_script_schema(EditorUI& ui, ScriptComponent& sc) {

    if (sc.scriptPath.empty() || sc.language != ScriptLanguage::Lua) {

        sc.schema.clear();

        sc.schemaPath.clear();

        return;

    }



    std::filesystem::path path(sc.scriptPath);

    if (!path.is_absolute()) {

        std::string rel = sc.scriptPath;

        for (char& c : rel) {

            if (c == '\\') c = '/';

        }

        if (rel.rfind("assets/", 0) == 0) {

            path = ui.assetRoot / rel;

        } else {

            path = ui.assetRoot / "assets" / "scripts" / rel;

        }

    }



    std::error_code ec;

    const auto mtime = std::filesystem::last_write_time(path, ec);

    const std::string key = path.generic_string();

    if (ec) {

        sc.schema.clear();

        sc.schemaPath = key;

        return;

    }

    if (sc.schemaPath == key && sc.schemaMtime == mtime) {

        return;

    }



    std::vector<ScriptLogEntry> logs;

    sc.schema = ScriptSystem::parse_lua_properties(path, logs);

    sc.schemaPath = key;

    sc.schemaMtime = mtime;



    for (const ScriptLogEntry& entry : logs) {

        if (entry.level == log::Level::Error) {

            log::error("%s", entry.message.c_str());

        } else if (entry.level == log::Level::Warn) {

            log::warn("%s", entry.message.c_str());

        } else {

            log::info("%s", entry.message.c_str());

        }

    }

}



static bool ui_get_visibility(entt::entity entity, entt::registry& registry) {

    const Visibility* visibility = registry.try_get<Visibility>(entity);

    return visibility == nullptr || visibility->visible;

}



static void ui_toggle_visibility(entt::entity entity, entt::registry& registry) {

    if (Visibility* visible = registry.try_get<Visibility>(entity)) {

        visible->visible = !visible->visible;

    } else {

        registry.emplace<Visibility>(entity).visible = false;

    }

}



void draw_properties(Scene& scene, EditorUI& ui) {

    if (!ImGui::Begin("Propiedades")) {

        ImGui::End();

        return;

    }



    const std::vector<entt::entity>& selection = scene.selection();

    if (selection.empty()) {

        ImGui::TextDisabled("Nada seleccionado");

        ImGui::End();

        return;

    }



    // Sandbox Play: el inspector es de solo lectura para no tocar la escena ni

    // los assets (.kmat) reales mientras corre el runtime.

    const bool sandbox = sandbox_locks_editing(ui);

    if (sandbox) {

        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.35f, 1.0f),

                           "Play (sandbox): inspector de solo lectura.");

        ImGui::BeginDisabled();

    }



    const std::string title = selection_title(scene);

    ImGui::TextUnformatted(title.c_str());



    entt::registry& registry = scene.registry();



    if (selection.size() == 1) {

        if (Name* name = registry.try_get<Name>(selection.front())) {

            draw_name_input(*name);

        }

        // Visibility toggle under the object name in inspector

        if (const ID* id = registry.try_get<ID>(selection.front())) {

            ImGui::SameLine();

            const bool currentlyVisible = ui_get_visibility(selection.front(), registry);

            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);

            if (ImGui::Button(currentlyVisible ? "Ocultar" : "Mostrar")) {

                ui_toggle_visibility(selection.front(), registry);

            }

            ImGui::SameLine();

            ImGui::TextDisabled("UUID: %s", uuid_to_string(id->value).c_str());

        }

    }



    const std::string context = selection_context_key(scene);

    if (context != ui.componentOrderContext) {

        ui.componentOrderContext = context;

        ui.componentOrder.clear();

    }



    const std::vector<std::string> available = available_components(scene);

    sync_component_order(ui, available);



    ImGui::Spacing();

    if (ImGui::Button("Añadir componente", ImVec2(-1.0f, 0.0f))) ImGui::OpenPopup("AddComponentPopup");

    if (ImGui::BeginPopup("AddComponentPopup")) {

        const auto& sel = scene.selection();

        if (ImGui::MenuItem("Mesh Renderer", nullptr, false, !sel.empty())) {

            for (auto e : sel) if (!scene.registry().any_of<MeshRenderer>(e)) scene.registry().emplace<MeshRenderer>(e);

        }

        if (ImGui::MenuItem("Material", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<MaterialComponent>(e)) {

                    auto& mc = scene.registry().emplace<MaterialComponent>(e);

                    mc.slots.push_back(MaterialSlot{});

                }

            }

        }

        if (ImGui::MenuItem("Sprite Renderer", nullptr, false, !sel.empty())) {

            for (auto e : sel) if (!scene.registry().any_of<SpriteRenderer>(e)) scene.registry().emplace<SpriteRenderer>(e);

        }

        if (ImGui::MenuItem("Camera", nullptr, false, !sel.empty())) {

            for (auto e : sel) if (!scene.registry().any_of<CameraComponent>(e)) scene.registry().emplace<CameraComponent>(e);

        }

        if (ImGui::MenuItem("Canvas", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<CanvasComponent>(e)) scene.registry().emplace<CanvasComponent>(e);

                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

            }

        }

        if (ImGui::MenuItem("Rect Transform", nullptr, false, !sel.empty())) {

            for (auto e : sel) if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

        }

        if (ImGui::MenuItem("UI Panel", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<UIPanel>(e)) scene.registry().emplace<UIPanel>(e);

                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

            }

        }

        if (ImGui::MenuItem("UI Image", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<UIImage>(e)) scene.registry().emplace<UIImage>(e);

                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

            }

        }

        if (ImGui::MenuItem("UI Label", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<UILabel>(e)) scene.registry().emplace<UILabel>(e);

                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

            }

        }

        if (ImGui::MenuItem("UI Mask", nullptr, false, !sel.empty())) {

            for (auto e : sel) {

                if (!scene.registry().any_of<UIMask>(e)) scene.registry().emplace<UIMask>(e);

                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

            }

        }

        if (ImGui::BeginMenu("UI Control")) {

            const auto ensure_rect = [&](entt::entity e) {
                if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);
            };

            if (ImGui::MenuItem("Button", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIButton>(e)) scene.registry().emplace<UIButton>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Checkbox", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UICheckbox>(e)) scene.registry().emplace<UICheckbox>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Toggle", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIToggle>(e)) scene.registry().emplace<UIToggle>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Slider", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UISlider>(e)) scene.registry().emplace<UISlider>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Progress Bar", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIProgressBar>(e)) scene.registry().emplace<UIProgressBar>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Canvas Group", nullptr, false, !sel.empty())) {
                for (auto e : sel) if (!scene.registry().any_of<UICanvasGroup>(e)) scene.registry().emplace<UICanvasGroup>(e);
            }

            if (ImGui::MenuItem("Layout Element", nullptr, false, !sel.empty())) {
                for (auto e : sel) if (!scene.registry().any_of<UILayoutElement>(e)) scene.registry().emplace<UILayoutElement>(e);
            }

            if (ImGui::MenuItem("Scroll View", nullptr, false, !sel.empty())) {
                for (auto e : sel) {
                    if (!scene.registry().any_of<UIScrollView>(e)) scene.registry().emplace<UIScrollView>(e);
                    if (!scene.registry().any_of<UIMask>(e)) scene.registry().emplace<UIMask>(e);
                    ensure_rect(e);
                }
            }

            if (ImGui::MenuItem("Scrollbar", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIScrollbar>(e)) scene.registry().emplace<UIScrollbar>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Input Field", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIInputField>(e)) scene.registry().emplace<UIInputField>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Dropdown", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIDropdown>(e)) scene.registry().emplace<UIDropdown>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Tab Bar", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UITabBar>(e)) scene.registry().emplace<UITabBar>(e); ensure_rect(e); }
            }

            if (ImGui::MenuItem("Tooltip", nullptr, false, !sel.empty())) {
                for (auto e : sel) if (!scene.registry().any_of<UITooltip>(e)) scene.registry().emplace<UITooltip>(e);
            }

            if (ImGui::MenuItem("Radio Group", nullptr, false, !sel.empty())) {
                for (auto e : sel) { if (!scene.registry().any_of<UIRadioGroup>(e)) scene.registry().emplace<UIRadioGroup>(e); ensure_rect(e); }
            }

            ImGui::EndMenu();

        }

        if (ImGui::BeginMenu("Layout Group")) {

            const char* labels[] = {"HBox (horizontal)", "VBox (vertical)",
                                    "Grid (cuadricula)", "Margin (margen)"};

            for (int i = 0; i < 4; ++i) {

                if (ImGui::MenuItem(labels[i], nullptr, false, !sel.empty())) {

                    for (auto e : sel) {

                        if (!scene.registry().any_of<RectTransform>(e)) scene.registry().emplace<RectTransform>(e);

                        auto& group = scene.registry().any_of<LayoutGroup>(e)
                                          ? scene.registry().get<LayoutGroup>(e)
                                          : scene.registry().emplace<LayoutGroup>(e);

                        group.type = (LayoutGroupType)i;

                    }

                }

            }

            ImGui::EndMenu();

        }

        if (ImGui::BeginMenu("Light")) {

            if (ImGui::MenuItem("Directional")) for (auto e : sel) if (!scene.registry().any_of<LightComponent>(e)) { auto& l=scene.registry().emplace<LightComponent>(e); l.type=LightType::Directional; }

            if (ImGui::MenuItem("Point")) for (auto e : sel) if (!scene.registry().any_of<LightComponent>(e)) { auto& l=scene.registry().emplace<LightComponent>(e); l.type=LightType::Point; l.range=10.f; }

            if (ImGui::MenuItem("Spot")) for (auto e : sel) if (!scene.registry().any_of<LightComponent>(e)) { auto& l=scene.registry().emplace<LightComponent>(e); l.type=LightType::Spot; l.range=15.f; l.spotInner=glm::radians(25.f); l.spotOuter=glm::radians(35.f); }

            ImGui::EndMenu();

        }

        if (ImGui::MenuItem("Script (Lua/C++)", nullptr, false, !sel.empty())) {

            for (auto e : sel) if (!scene.registry().any_of<ScriptComponent>(e)) scene.registry().emplace<ScriptComponent>(e);

        }

        ImGui::EndPopup();

    }

    ImGui::Spacing();

    auto apply_component_action = [&](const std::string& componentId, ComponentMenuAction action) {

        if (action == ComponentMenuAction::None) return;

        auto& order = ui.componentOrder;

        auto it = std::find(order.begin(), order.end(), componentId);

        if (action == ComponentMenuAction::MoveUp && it != order.end() && it != order.begin()) {

            std::iter_swap(it, it - 1);

        }

        if (action == ComponentMenuAction::MoveDown && it != order.end() && (it + 1) != order.end()) {

            std::iter_swap(it, it + 1);

        }

        if (action == ComponentMenuAction::Remove) {

            for (auto e : scene.selection()) {

                if (componentId == "MeshRenderer") scene.registry().remove<MeshRenderer>(e);

                else if (componentId == "Material") scene.registry().remove<MaterialComponent>(e);

                else if (componentId == "SpriteRenderer") scene.registry().remove<SpriteRenderer>(e);

                else if (componentId == "Camera") scene.registry().remove<CameraComponent>(e);

                else if (componentId == "Light") scene.registry().remove<LightComponent>(e);

                else if (componentId == "Canvas") scene.registry().remove<CanvasComponent>(e);

                else if (componentId == "RectTransform") scene.registry().remove<RectTransform>(e);

                else if (componentId == "UIPanel") scene.registry().remove<UIPanel>(e);

                else if (componentId == "UIImage") scene.registry().remove<UIImage>(e);

                else if (componentId == "UILabel") scene.registry().remove<UILabel>(e);

                else if (componentId == "UIMask") scene.registry().remove<UIMask>(e);

                else if (componentId == "UIButton") scene.registry().remove<UIButton>(e);

                else if (componentId == "UICheckbox") scene.registry().remove<UICheckbox>(e);

                else if (componentId == "UIToggle") scene.registry().remove<UIToggle>(e);

                else if (componentId == "UISlider") scene.registry().remove<UISlider>(e);

                else if (componentId == "UIProgressBar") scene.registry().remove<UIProgressBar>(e);

                else if (componentId == "UICanvasGroup") scene.registry().remove<UICanvasGroup>(e);

                else if (componentId == "UILayoutElement") scene.registry().remove<UILayoutElement>(e);

                else if (componentId == "UIScrollView") scene.registry().remove<UIScrollView>(e);

                else if (componentId == "UIScrollbar") scene.registry().remove<UIScrollbar>(e);

                else if (componentId == "UIInputField") scene.registry().remove<UIInputField>(e);

                else if (componentId == "UIDropdown") scene.registry().remove<UIDropdown>(e);

                else if (componentId == "UITabBar") scene.registry().remove<UITabBar>(e);

                else if (componentId == "UITooltip") scene.registry().remove<UITooltip>(e);

                else if (componentId == "UIRadioGroup") scene.registry().remove<UIRadioGroup>(e);

                else if (componentId == "LayoutGroup") scene.registry().remove<LayoutGroup>(e);

                else if (componentId == "Script") {

                    if (ui.scriptSystem && ui.inputState) {

                        ui.scriptSystem->entity_destroyed(scene, e, *ui.inputState);

                    }

                    scene.registry().remove<ScriptComponent>(e);

                }

            }

        }

        if (action == ComponentMenuAction::Copy) {

            ui.componentClipboardType = componentId;

            ui.componentClipboardData.clear();

            if (!scene.selection().empty()) {

                entt::entity src = scene.selection().front();

                nlohmann::json j = nlohmann::json::object();

                if (componentId == "Transform") {

                    if (auto* c = scene.registry().try_get<Transform>(src)) {

                        j["p"] = {c->position.x, c->position.y, c->position.z};

                        j["r"] = {c->rotation.w, c->rotation.x, c->rotation.y, c->rotation.z};

                        j["s"] = {c->scale.x, c->scale.y, c->scale.z};

                    }

                } else if (componentId == "MeshRenderer") {

                    if (auto* c = scene.registry().try_get<MeshRenderer>(src)) {

                        j["color"] = {c->baseColor.x, c->baseColor.y, c->baseColor.z, c->baseColor.w};

                        j["cast"] = c->castShadows;

                        j["recv"] = c->receiveShadows;

                    }

                } else if (componentId == "Material") {

                    if (auto* c = scene.registry().try_get<MaterialComponent>(src)) {

                        nlohmann::json slots = nlohmann::json::array();

                        for (const auto& s : c->slots) {

                            if (s.local) {

                                nlohmann::json slot;

                                slot["local"] = true;

                                slot["data"] = nlohmann::json::parse(

                                    material_to_json_string(s.data), nullptr, false);

                                slots.push_back(std::move(slot));

                            } else {

                                slots.push_back(s.materialPath);

                            }

                        }

                        j["slots"] = slots;

                    }

                } else if (componentId == "SpriteRenderer") {

                    if (auto* c = scene.registry().try_get<SpriteRenderer>(src)) {

                        j["texture"] = c->texturePath;

                        j["color"] = {c->color.x, c->color.y, c->color.z, c->color.w};

                        j["size"] = {c->size.x, c->size.y};

                        j["pivot"] = {c->pivot.x, c->pivot.y};

                        j["flipX"] = c->flipX;

                        j["flipY"] = c->flipY;

                        j["filter"] = (int)c->filter;

                        j["wrap"] = (int)c->wrap;

                        j["sortingLayer"] = c->sortingLayer;

                        j["orderInLayer"] = c->orderInLayer;

                    }

                } else if (componentId == "Camera") {

                    if (auto* c = scene.registry().try_get<CameraComponent>(src)) {

                        j["fovY"] = c->fovY;

                        j["near"] = c->nearPlane;

                        j["far"] = c->farPlane;

                        j["primary"] = c->primary;

                        j["orthographic"] = c->orthographic;

                        j["orthoSize"] = c->orthoSize;

                    }

                } else if (componentId == "Canvas") {

                    if (auto* c = scene.registry().try_get<CanvasComponent>(src)) {

                        j["renderMode"] = (int)c->renderMode;

                        j["scaleMode"] = (int)c->scaleMode;

                        j["referenceResolution"] = {c->referenceResolution.x, c->referenceResolution.y};

                        j["matchWidthOrHeight"] = c->matchWidthOrHeight;

                        j["planeDistance"] = c->planeDistance;

                        j["sortOrder"] = c->sortOrder;

                        j["pixelPerfect"] = c->pixelPerfect;

                        j["targetCamera"] = c->targetCamera.valid() ? uuid_to_string(c->targetCamera) : std::string();

                        j["backgroundColor"] = {c->backgroundColor.x, c->backgroundColor.y, c->backgroundColor.z, c->backgroundColor.w};

                    }

                } else if (componentId == "RectTransform") {

                    if (auto* c = scene.registry().try_get<RectTransform>(src)) {

                        j["anchorMin"] = {c->anchorMin.x, c->anchorMin.y};

                        j["anchorMax"] = {c->anchorMax.x, c->anchorMax.y};

                        j["pivot"] = {c->pivot.x, c->pivot.y};

                        j["anchoredPosition"] = {c->anchoredPosition.x, c->anchoredPosition.y};

                        j["sizeDelta"] = {c->sizeDelta.x, c->sizeDelta.y};

                    }

                } else if (componentId == "UIPanel") {

                    if (auto* c = scene.registry().try_get<UIPanel>(src)) {

                        j["color"] = {c->background.tint.x, c->background.tint.y, c->background.tint.z, c->background.tint.w};

                        j["raycastTarget"] = c->raycastTarget;

                    }

                } else if (componentId == "Light") {

                    if (auto* c = scene.registry().try_get<LightComponent>(src)) {

                        j["type"] = (int)c->type;

                        j["color"] = {c->color.x, c->color.y, c->color.z};

                        j["intensity"] = c->intensity;

                        j["range"] = c->range;

                        j["spotInner"] = c->spotInner;

                        j["spotOuter"] = c->spotOuter;

                        j["castShadows"] = c->castShadows;

                        j["shadowBias"] = c->shadowBias;

                        j["shadowNormalBias"] = c->shadowNormalBias;

                        j["shadowStrength"] = c->shadowStrength;

                        j["shadowSoftness"] = c->shadowSoftness;

                        j["shadowResolution"] = c->shadowResolution;

                        j["shadowNear"] = c->shadowNear;

                        j["shadowFar"] = c->shadowFar;

                        j["shadowDistance"] = c->shadowDistance;

                    }

                } else if (componentId == "Script") {

                    if (auto* c = scene.registry().try_get<ScriptComponent>(src)) {

                        j["path"] = c->scriptPath;

                        j["enabled"] = c->enabled;

                        j["lang"] = (int)c->language;

                        nlohmann::json ov = nlohmann::json::object();

                        for (const auto& [k, v] : c->overrides) {

                            nlohmann::json jv;

                            jv["t"] = (int)v.type;

                            switch (v.type) {

                            case ScriptFieldType::Bool:

                                jv["v"] = std::holds_alternative<bool>(v.data) ? std::get<bool>(v.data) : false;

                                break;

                            case ScriptFieldType::Int:

                                jv["v"] = std::holds_alternative<i64>(v.data) ? std::get<i64>(v.data) : (i64)0;

                                break;

                            case ScriptFieldType::Float:

                                jv["v"] = std::holds_alternative<double>(v.data) ? std::get<double>(v.data) : 0.0;

                                break;

                            case ScriptFieldType::String:

                            case ScriptFieldType::Asset:

                            case ScriptFieldType::Entity:

                                jv["v"] = std::holds_alternative<std::string>(v.data) ? std::get<std::string>(v.data) : std::string();

                                break;

                            case ScriptFieldType::Enum:

                                jv["v"] = v.enumValue;

                                break;

                            case ScriptFieldType::Vec3: {

                                Vec3 a = std::holds_alternative<Vec3>(v.data) ? std::get<Vec3>(v.data) : Vec3(0.0f);

                                jv["v"] = {a.x, a.y, a.z};

                                break;

                            }

                            case ScriptFieldType::Vec4:

                            case ScriptFieldType::Color: {

                                Vec4 a = std::holds_alternative<Vec4>(v.data) ? std::get<Vec4>(v.data) : Vec4(1.0f);

                                jv["v"] = {a.x, a.y, a.z, a.w};

                                break;

                            }

                            default:

                                break;

                            }

                            ov[k] = jv;

                        }

                        j["overrides"] = ov;

                    }

                }

                const auto s = j.dump();

                ui.componentClipboardData.assign(s.begin(), s.end());

            }

        }

        if (action == ComponentMenuAction::Paste && ui.componentClipboardType == componentId &&

            !ui.componentClipboardData.empty()) {

            nlohmann::json j = nlohmann::json::parse(

                std::string(ui.componentClipboardData.begin(), ui.componentClipboardData.end()), nullptr, false);

            if (!j.is_discarded()) {

                for (auto e : scene.selection()) {

                    if (componentId == "Transform") {

                        if (auto* c = scene.registry().try_get<Transform>(e)) {

                            if (j.contains("p") && j["p"].is_array() && j["p"].size() >= 3) {

                                double a=0,b=0,c0=0; j["p"][0].get_to(a); j["p"][1].get_to(b); j["p"][2].get_to(c0);

                                c->position = Vec3((f32)a,(f32)b,(f32)c0);

                            }

                            if (j.contains("r") && j["r"].is_array() && j["r"].size() >= 4) {

                                double a=0,b=0,c0=0,d=1; j["r"][0].get_to(a); j["r"][1].get_to(b); j["r"][2].get_to(c0); j["r"][3].get_to(d);

                                c->rotation = Quat((f32)a,(f32)b,(f32)c0,(f32)d);

                            }

                            if (j.contains("s") && j["s"].is_array() && j["s"].size() >= 3) {

                                double a=1,b=1,c0=1; j["s"][0].get_to(a); j["s"][1].get_to(b); j["s"][2].get_to(c0);

                                c->scale = Vec3((f32)a,(f32)b,(f32)c0);

                            }

                        }

                    } else if (componentId == "MeshRenderer") {

                        if (auto* c = scene.registry().try_get<MeshRenderer>(e)) {

                            if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 4) {

                                double a=1,b=1,c0=1,d=1; j["color"][0].get_to(a); j["color"][1].get_to(b); j["color"][2].get_to(c0); j["color"][3].get_to(d);

                                c->baseColor = Vec4((f32)a,(f32)b,(f32)c0,(f32)d);

                            }

                            c->castShadows = j.value("cast", c->castShadows);

                            c->receiveShadows = j.value("recv", c->receiveShadows);

                        }

                    } else if (componentId == "Material") {

                        auto& c = scene.registry().get_or_emplace<MaterialComponent>(e);

                        c.slots.clear();

                        if (j.contains("slots") && j["slots"].is_array()) {

                            for (const auto& s : j["slots"]) {

                                MaterialSlot slot;

                                if (s.is_string()) {

                                    slot.materialPath = s.get<std::string>();

                                } else if (s.is_object()) {

                                    slot.local = s.value("local", false);

                                    if (slot.local && s.contains("data")) {

                                        std::string parseErr;

                                        material_from_json_string(s["data"].dump(),

                                                                  slot.data, parseErr);

                                    } else {

                                        slot.materialPath = s.value("path", std::string());

                                    }

                                }

                                c.slots.push_back(std::move(slot));

                            }

                        }

                    } else if (componentId == "SpriteRenderer") {

                        if (auto* c = scene.registry().try_get<SpriteRenderer>(e)) {

                            c->texturePath = j.value("texture", c->texturePath);

                            if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 4) {

                                c->color = Vec4(j["color"][0].get<f32>(), j["color"][1].get<f32>(),

                                                j["color"][2].get<f32>(), j["color"][3].get<f32>());

                            }

                            if (j.contains("size") && j["size"].is_array() && j["size"].size() >= 2) {

                                c->size = Vec2(std::max(0.000001f, j["size"][0].get<f32>()),

                                               std::max(0.000001f, j["size"][1].get<f32>()));

                            }

                            if (j.contains("pivot") && j["pivot"].is_array() && j["pivot"].size() >= 2) {

                                c->pivot = Vec2(std::clamp(j["pivot"][0].get<f32>(), 0.0f, 1.0f),

                                                std::clamp(j["pivot"][1].get<f32>(), 0.0f, 1.0f));

                            }

                            c->flipX = j.value("flipX", c->flipX);

                            c->flipY = j.value("flipY", c->flipY);

                            c->filter = (TextureFilter)std::clamp(j.value("filter", (int)c->filter), 0, 2);

                            c->wrap = (TextureWrap)std::clamp(j.value("wrap", (int)c->wrap), 0, 2);

                            c->sortingLayer = j.value("sortingLayer", c->sortingLayer);

                            c->orderInLayer = j.value("orderInLayer", c->orderInLayer);

                        }

                    } else if (componentId == "Camera") {

                        if (auto* c = scene.registry().try_get<CameraComponent>(e)) {

                            c->fovY = j.value("fovY", c->fovY);

                            c->nearPlane = j.value("near", c->nearPlane);

                            c->farPlane = j.value("far", c->farPlane);

                            c->primary = j.value("primary", c->primary);

                            c->orthographic = j.value("orthographic", c->orthographic);

                            c->orthoSize = std::clamp(j.value("orthoSize", c->orthoSize), 0.001f, 10000.0f);

                        }

                    } else if (componentId == "Canvas") {

                        if (auto* c = scene.registry().try_get<CanvasComponent>(e)) {

                            c->renderMode = (CanvasRenderMode)std::clamp(j.value("renderMode", (int)c->renderMode), 0, 2);

                            c->scaleMode = (CanvasScaleMode)std::clamp(j.value("scaleMode", (int)c->scaleMode), 0, 1);

                            if (j.contains("referenceResolution") && j["referenceResolution"].is_array() && j["referenceResolution"].size() >= 2) {

                                c->referenceResolution = Vec2(std::max(1.0f, j["referenceResolution"][0].get<f32>()),

                                                              std::max(1.0f, j["referenceResolution"][1].get<f32>()));

                            }

                            c->matchWidthOrHeight = std::clamp(j.value("matchWidthOrHeight", c->matchWidthOrHeight), 0.0f, 1.0f);

                            c->planeDistance = std::max(0.01f, j.value("planeDistance", c->planeDistance));

                            c->sortOrder = j.value("sortOrder", c->sortOrder);

                            c->pixelPerfect = j.value("pixelPerfect", c->pixelPerfect);

                            c->targetCamera = uuid_from_string(j.value("targetCamera", std::string()));

                            if (j.contains("backgroundColor") && j["backgroundColor"].is_array() && j["backgroundColor"].size() >= 4) {

                                c->backgroundColor = Vec4(j["backgroundColor"][0].get<f32>(), j["backgroundColor"][1].get<f32>(),

                                                          j["backgroundColor"][2].get<f32>(), j["backgroundColor"][3].get<f32>());

                            }

                        }

                    } else if (componentId == "RectTransform") {

                        if (auto* c = scene.registry().try_get<RectTransform>(e)) {

                            if (j.contains("anchorMin") && j["anchorMin"].is_array() && j["anchorMin"].size() >= 2)

                                c->anchorMin = Vec2(j["anchorMin"][0].get<f32>(), j["anchorMin"][1].get<f32>());

                            if (j.contains("anchorMax") && j["anchorMax"].is_array() && j["anchorMax"].size() >= 2)

                                c->anchorMax = Vec2(j["anchorMax"][0].get<f32>(), j["anchorMax"][1].get<f32>());

                            if (j.contains("pivot") && j["pivot"].is_array() && j["pivot"].size() >= 2)

                                c->pivot = Vec2(j["pivot"][0].get<f32>(), j["pivot"][1].get<f32>());

                            if (j.contains("anchoredPosition") && j["anchoredPosition"].is_array() && j["anchoredPosition"].size() >= 2)

                                c->anchoredPosition = Vec2(j["anchoredPosition"][0].get<f32>(), j["anchoredPosition"][1].get<f32>());

                            if (j.contains("sizeDelta") && j["sizeDelta"].is_array() && j["sizeDelta"].size() >= 2)

                                c->sizeDelta = Vec2(j["sizeDelta"][0].get<f32>(), j["sizeDelta"][1].get<f32>());

                        }

                    } else if (componentId == "UIPanel") {

                        if (auto* c = scene.registry().try_get<UIPanel>(e)) {

                            if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 4)

                                c->background.tint = Vec4(j["color"][0].get<f32>(), j["color"][1].get<f32>(),

                                                j["color"][2].get<f32>(), j["color"][3].get<f32>());

                            c->raycastTarget = j.value("raycastTarget", c->raycastTarget);

                        }

                    } else if (componentId == "Light") {

                        if (auto* c = scene.registry().try_get<LightComponent>(e)) {

                            c->type = (LightType)j.value("type", (int)c->type);

                            if (j.contains("color") && j["color"].is_array() && j["color"].size()>=3)

                                c->color = Vec3(j["color"][0].get<f32>(), j["color"][1].get<f32>(), j["color"][2].get<f32>());

                            c->intensity = j.value("intensity", c->intensity);

                            c->range = j.value("range", c->range);

                            c->spotInner = j.value("spotInner", c->spotInner);

                            c->spotOuter = j.value("spotOuter", c->spotOuter);

                            c->castShadows = j.value("castShadows", c->castShadows);

                            c->shadowBias = j.value("shadowBias", c->shadowBias);

                            c->shadowNormalBias = j.value("shadowNormalBias", c->shadowNormalBias);

                            c->shadowStrength = j.value("shadowStrength", c->shadowStrength);

                            c->shadowSoftness = j.value("shadowSoftness", c->shadowSoftness);

                            c->shadowResolution = j.value("shadowResolution", c->shadowResolution);

                            c->shadowNear = j.value("shadowNear", c->shadowNear);

                            c->shadowFar = j.value("shadowFar", c->shadowFar);

                            c->shadowDistance = j.value("shadowDistance", c->shadowDistance);

                        }

                    } else if (componentId == "Script") {

                        if (auto* c = scene.registry().try_get<ScriptComponent>(e)) {

                            c->scriptPath = j.value("path", c->scriptPath);

                            c->enabled = j.value("enabled", c->enabled);

                            c->language = (ScriptLanguage)j.value("lang", (int)c->language);

                            c->overrides.clear();

                            if (j.contains("overrides") && j["overrides"].is_object()) {

                                for (auto oit = j["overrides"].begin(); oit != j["overrides"].end(); ++oit) {

                                    const auto& jv = oit.value();

                                    if (!jv.is_object()) continue;

                                    ScriptFieldValue v;

                                    v.type = (ScriptFieldType)jv.value("t", 0);

                                    nlohmann::json dv = jv.contains("v") ? jv["v"] : nlohmann::json();

                                    switch (v.type) {

                                    case ScriptFieldType::Bool: {

                                        bool bv = false;

                                        if (dv.is_boolean()) dv.get_to(bv);

                                        v.data = bv;

                                        break;

                                    }

                                    case ScriptFieldType::Int: {

                                        i64 iv = 0;

                                        if (dv.is_number_integer()) dv.get_to(iv);

                                        v.data = iv;

                                        break;

                                    }

                                    case ScriptFieldType::Float: {

                                        double d = 0.0;

                                        if (dv.is_number()) dv.get_to(d);

                                        v.data = d;

                                        break;

                                    }

                                    case ScriptFieldType::String:

                                    case ScriptFieldType::Asset:

                                    case ScriptFieldType::Entity: {

                                        std::string sv;

                                        if (dv.is_string()) dv.get_to(sv);

                                        v.data = sv;

                                        break;

                                    }

                                    case ScriptFieldType::Enum: {

                                        std::string sv;

                                        if (dv.is_string()) dv.get_to(sv);

                                        v.enumValue = sv;

                                        v.data = sv;

                                        break;

                                    }

                                    case ScriptFieldType::Vec3: {

                                        Vec3 vv(0.0f);

                                        if (dv.is_array()) {

                                            double d = 0.0;

                                            if (dv.size() > 0 && dv[0].is_number()) { dv[0].get_to(d); vv.x = static_cast<float>(d); }

                                            if (dv.size() > 1 && dv[1].is_number()) { dv[1].get_to(d); vv.y = static_cast<float>(d); }

                                            if (dv.size() > 2 && dv[2].is_number()) { dv[2].get_to(d); vv.z = static_cast<float>(d); }

                                        }

                                        v.data = vv;

                                        break;

                                    }

                                    case ScriptFieldType::Vec4:

                                    case ScriptFieldType::Color: {

                                        Vec4 vv(1.0f);

                                        if (dv.is_array()) {

                                            double d = 0.0;

                                            if (dv.size() > 0 && dv[0].is_number()) { dv[0].get_to(d); vv.x = static_cast<float>(d); }

                                            if (dv.size() > 1 && dv[1].is_number()) { dv[1].get_to(d); vv.y = static_cast<float>(d); }

                                            if (dv.size() > 2 && dv[2].is_number()) { dv[2].get_to(d); vv.z = static_cast<float>(d); }

                                            if (dv.size() > 3 && dv[3].is_number()) { dv[3].get_to(d); vv.w = static_cast<float>(d); }

                                        }

                                        v.data = vv;

                                        break;

                                    }

                                    default:

                                        break;

                                    }

                                    c->overrides[oit.key()] = v;

                                }

                            }

                        }

                    }

                }

            }

        }

    };



    for (size_t ci = 0; ci < ui.componentOrder.size(); ++ci) {

        const std::string componentId = ui.componentOrder[ci];

        ComponentMenuAction action = ComponentMenuAction::None;

        if (componentId == "Transform") {

            bool open = component_header(ui, "Transform", "Transform", action);

            if (open) draw_transform_component(scene);

        } else if (componentId == "Canvas") {

            bool open = component_header(ui, "Canvas", "Canvas", action);

            if (open) draw_canvas_component(scene, ui);

        } else if (componentId == "RectTransform") {

            bool open = component_header(ui, "Rect Transform", "RectTransform", action);

            if (open) draw_rect_transform_component(scene);

        } else if (componentId == "UIPanel") {

            bool open = component_header(ui, "UI Panel", "UIPanel", action);

            if (open) draw_ui_panel_component(scene, ui, sandbox);

        } else if (componentId == "UIImage") {

            bool open = component_header(ui, "UI Image", "UIImage", action);

            if (open) draw_ui_image_component(scene, ui, sandbox);

        } else if (componentId == "UILabel") {

            bool open = component_header(ui, "UI Label", "UILabel", action);

            if (open) draw_ui_label_component(scene);

        } else if (componentId == "UIMask") {

            bool open = component_header(ui, "UI Mask", "UIMask", action);

            if (open) draw_ui_mask_component(scene);

        } else if (componentId == "UIButton") {

            bool open = component_header(ui, "UI Button", "UIButton", action);

            if (open) draw_ui_button_component(scene, ui, sandbox);

        } else if (componentId == "UICheckbox") {

            bool open = component_header(ui, "UI Checkbox", "UICheckbox", action);

            if (open) draw_ui_checkbox_component(scene);

        } else if (componentId == "UIToggle") {

            bool open = component_header(ui, "UI Toggle", "UIToggle", action);

            if (open) draw_ui_toggle_component(scene);

        } else if (componentId == "UISlider") {

            bool open = component_header(ui, "UI Slider", "UISlider", action);

            if (open) draw_ui_slider_component(scene);

        } else if (componentId == "UIProgressBar") {

            bool open = component_header(ui, "UI Progress Bar", "UIProgressBar", action);

            if (open) draw_ui_progress_component(scene, ui, sandbox);

        } else if (componentId == "UICanvasGroup") {

            bool open = component_header(ui, "Canvas Group", "UICanvasGroup", action);

            if (open) draw_ui_canvas_group_component(scene);

        } else if (componentId == "UILayoutElement") {

            bool open = component_header(ui, "Layout Element", "UILayoutElement", action);

            if (open) draw_ui_layout_element_component(scene);

        } else if (componentId == "UIScrollView") {

            bool open = component_header(ui, "Scroll View", "UIScrollView", action);

            if (open) draw_ui_scroll_view_component(scene);

        } else if (componentId == "UIScrollbar") {

            bool open = component_header(ui, "Scrollbar", "UIScrollbar", action);

            if (open) draw_ui_scrollbar_component(scene);

        } else if (componentId == "UIInputField") {

            bool open = component_header(ui, "Input Field", "UIInputField", action);

            if (open) draw_ui_input_field_component(scene);

        } else if (componentId == "UIDropdown") {

            bool open = component_header(ui, "Dropdown", "UIDropdown", action);

            if (open) draw_ui_dropdown_component(scene);

        } else if (componentId == "UITabBar") {

            bool open = component_header(ui, "Tab Bar", "UITabBar", action);

            if (open) draw_ui_tab_bar_component(scene);

        } else if (componentId == "UITooltip") {

            bool open = component_header(ui, "Tooltip", "UITooltip", action);

            if (open) draw_ui_tooltip_component(scene);

        } else if (componentId == "UIRadioGroup") {

            bool open = component_header(ui, "Radio Group", "UIRadioGroup", action);

            if (open) draw_ui_radio_group_component(scene);

        } else if (componentId == "LayoutGroup") {

            bool open = component_header(ui, "Layout Group", "LayoutGroup", action);

            if (open) draw_layout_group_component(scene);

        } else if (componentId == "MeshRenderer") {

            bool open = component_header(ui, "Mesh Renderer", "MeshRenderer", action);

            if (open) draw_mesh_component(scene);

        } else if (componentId == "Material") {

            bool open = component_header(ui, "Material", "Material", action);

            if (open) draw_material_component(scene, ui);

        } else if (componentId == "SpriteRenderer") {

            bool open = component_header(ui, "Sprite Renderer", "SpriteRenderer", action);

            if (open) draw_sprite_component(scene, ui);

        } else if (componentId == "Camera") {

            bool open = component_header(ui, "Camera", "Camera", action);

            if (open) draw_camera_component(scene);

        } else if (componentId == "Light") {

            bool open = component_header(ui, "Light", "Light", action);

            if (open) draw_light_component(scene);

        } else if (componentId == "Script") {

            bool open = component_header(ui, "Script", "Script", action);

            if (open) {

                entt::registry& reg = scene.registry();

                const auto& sel = scene.selection();

                for (auto e : sel) {

                    auto* sc = reg.try_get<ScriptComponent>(e);

                    if (!sc) continue;

                    refresh_script_schema(ui, *sc);

                    ImGui::PushID((int)entt::to_integral(e));

                    char buf[512]; std::snprintf(buf, sizeof(buf), "%s", sc->scriptPath.c_str());

                    if (ImGui::InputText("Script", buf, sizeof(buf))) {

                        sc->scriptPath = buf;

                        const std::string ext = std::filesystem::path(sc->scriptPath).extension().string();

                        if (ext == ".lua") sc->language = ScriptLanguage::Lua;

                        else if (ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".so" || ext == ".dll" || ext == ".dylib") sc->language = ScriptLanguage::Cpp;

                    }

                    ImGui::Checkbox("Habilitado", &sc->enabled);

                    const char* langName = sc->language == ScriptLanguage::Lua ? "Lua" : "C++";

                    ImGui::TextDisabled("Lenguaje: %s (detectado por extensión)", langName);



                    if (!sc->schema.empty()) {

                        ImGui::Separator();

                        ImGui::TextDisabled("Propiedades del script");

                        for (const auto& def : sc->schema) {

                            if (def.isGroup || def.type == ScriptFieldType::Group) continue;

                            auto it = sc->overrides.find(def.key);

                            bool overridden = it != sc->overrides.end();

                            ScriptFieldValue val = overridden ? it->second : def.defaultValue;

                            ImGui::PushID(def.key.c_str());

                            bool changed = false;

                            const std::string label = def.name.empty() ? def.key : def.name;

                            if (def.type == ScriptFieldType::Bool) {

                                bool b = std::holds_alternative<bool>(val.data) ? std::get<bool>(val.data) : false;

                                if (ImGui::Checkbox(label.c_str(), &b)) { val.type=ScriptFieldType::Bool; val.data=b; changed=true; }

                            } else if (def.type == ScriptFieldType::Int) {

                                int iv = (int)(std::holds_alternative<i64>(val.data)?std::get<i64>(val.data):0);

                                if (ImGui::DragInt(label.c_str(), &iv, def.hasStep?def.step:1.f, def.hasMin?(int)def.min:INT_MIN, def.hasMax?(int)def.max:INT_MAX)) { val.type=ScriptFieldType::Int; val.data=(i64)iv; changed=true; }

                            } else if (def.type == ScriptFieldType::Float) {

                                float fv = (float)(std::holds_alternative<double>(val.data)?std::get<double>(val.data):0.0);

                                float spd = def.hasStep?def.step:0.1f;

                                if (ImGui::DragFloat(label.c_str(), &fv, spd, def.hasMin?def.min:-FLT_MAX, def.hasMax?def.max:FLT_MAX)) { val.type=ScriptFieldType::Float; val.data=(double)fv; changed=true; }

                            } else if (def.type == ScriptFieldType::String || def.type==ScriptFieldType::Asset || def.type==ScriptFieldType::Entity) {

                                std::string sv = std::holds_alternative<std::string>(val.data)?std::get<std::string>(val.data):std::string();

                                char sbuf[512]; std::snprintf(sbuf,sizeof(sbuf),"%s",sv.c_str());

                                if (ImGui::InputText(label.c_str(), sbuf, sizeof(sbuf))) { val.type=def.type; val.data=std::string(sbuf); changed=true; }

                            } else if (def.type == ScriptFieldType::Vec3) {

                                Vec3 vv = std::holds_alternative<Vec3>(val.data)?std::get<Vec3>(val.data):Vec3(0);

                                if (ImGui::DragFloat3(label.c_str(), &vv.x, 0.1f)) { val.type=ScriptFieldType::Vec3; val.data=vv; changed=true; }

                            } else if (def.type == ScriptFieldType::Color || def.type==ScriptFieldType::Vec4) {

                                Vec4 vv = std::holds_alternative<Vec4>(val.data)?std::get<Vec4>(val.data):Vec4(1);

                                if (ImGui::ColorEdit4(label.c_str(), &vv.x)) { val.type=def.type; val.data=vv; changed=true; }

                            } else if (def.type == ScriptFieldType::Enum) {

                                std::string cur = val.enumValue.empty() && std::holds_alternative<std::string>(val.data)?std::get<std::string>(val.data):val.enumValue;

                                if (ImGui::BeginCombo(label.c_str(), cur.c_str())) {

                                    for (const auto& opt : def.enumOptions) {

                                        bool selectedOpt = opt==cur;

                                        if (ImGui::Selectable(opt.c_str(), selectedOpt)) { val.type=ScriptFieldType::Enum; val.enumValue=opt; val.data=opt; changed=true; }

                                        if (selectedOpt) ImGui::SetItemDefaultFocus();

                                    }

                                    ImGui::EndCombo();

                                }

                            } else {

                                ImGui::TextDisabled("%s: (tipo no editable aún)", label.c_str());

                            }

                            ImGui::SameLine();

                            if (ImGui::SmallButton("R")) { sc->overrides.erase(def.key); }

                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset a valor por defecto del script");

                            if (changed) {

                                if (val == def.defaultValue) sc->overrides.erase(def.key);

                                else sc->overrides[def.key] = val;

                            }

                            ImGui::PopID();

                        }

                    }

                    ImGui::PopID();

                }

            }

        }

        if (action != ComponentMenuAction::None) {

            apply_component_action(componentId, action);

            break;

        }

    }



    // Drop script on empty inspector space

    ImVec2 avail = ImGui::GetContentRegionAvail();

    if (avail.y < 50.0f) avail.y = 50.0f;

    ImGui::InvisibleButton("##inspector_drop", avail);

    if (!sandbox && ImGui::BeginDragDropTarget()) {

        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("KITSU_ASSET_PATHS")) {

            size_t count = payload->DataSize / sizeof(std::filesystem::path);

            auto* paths = (const std::filesystem::path*)payload->Data;

            for (size_t k = 0; k < count; ++k) {

                if (is_script_path(paths[k])) {

                    attach_script_to_entities(scene, scene.selection(), paths[k]);

                    ui.sceneDirty = true;

                    break;

                }

            }

        }

        ImGui::EndDragDropTarget();

    }



    if (sandbox) ImGui::EndDisabled();



    ImGui::End();

}



constexpr f32 kToolButtonSize = 28.0f;

constexpr f32 kToolButtonSpacing = 3.0f;

constexpr f32 kToolbarPadding = 5.0f;

constexpr f32 kViewportMargin = 8.0f;



ImVec2 toolbar_panel_size() {

    // Transform tools + snap. The 2D-only layout tools live in their own
    // floating panel at the bottom-right of the viewport.
    constexpr int toolCount = 5;

    return ImVec2(kToolButtonSize * (f32)toolCount +

                      kToolButtonSpacing * (f32)(toolCount - 1) +

                      kToolbarPadding * 2.0f,

                  kToolButtonSize + kToolbarPadding * 2.0f);

}



void draw_tool_icon(ImDrawList* drawList,

                     unsigned int tex,

                     const ImVec2& center,

                     ImU32 color) {

    const f32 s = 8.0f;

    if (tex != 0) {

        drawList->AddImage((ImTextureID)(intptr_t)tex,

                           ImVec2(center.x - s, center.y - s),

                           ImVec2(center.x + s, center.y + s),

                           ImVec2(0, 0), ImVec2(1, 1), color);

    }

}




bool tool_button(const char* id,

                  bool active,

                  unsigned int iconTex,

                  const char* tooltip) {

    ImGui::InvisibleButton(id, ImVec2(kToolButtonSize, kToolButtonSize));



    const bool hovered = ImGui::IsItemHovered();

    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    if (hovered) {

        ImGui::SetTooltip("%s", tooltip);

    }



    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const ImVec2 min = ImGui::GetItemRectMin();

    const ImVec2 max = ImGui::GetItemRectMax();



    const ImU32 background =

        active ? IM_COL32(57, 110, 190, 240)

               : (hovered ? IM_COL32(78, 84, 96, 230)

                          : IM_COL32(32, 35, 41, 205));

    drawList->AddRectFilled(min, max, background, 4.0f);

    if (active) {

        drawList->AddRect(min, max, IM_COL32(120, 176, 255, 255), 4.0f);

    }



    draw_tool_icon(drawList,

                   iconTex,

                   ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f),

                   active || hovered ? IM_COL32(255, 255, 255, 255)

                                     : IM_COL32(214, 219, 228, 255));



    return clicked;

}



bool project_world_to_screen(const Mat4& viewProj,

                             const Vec3& point,

                             const Vec2& viewportMin,

                             const Vec2& viewportSize,

                             Vec2& out) {

    const Vec4 clip = viewProj * Vec4(point, 1.0f);

    if (clip.w <= 1e-6f) return false;



    const Vec3 ndc = Vec3(clip) / clip.w;

    out.x = viewportMin.x + (ndc.x * 0.5f + 0.5f) * viewportSize.x;

    out.y = viewportMin.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * viewportSize.y;

    return true;

}



const char* light_icon_key(LightType type) {

    switch (type) {

    case LightType::Directional: return "sun";

    case LightType::Point: return "omni_light";

    case LightType::Spot: return "lamp";

    }

    return "item_light";

}



// Billboard icon drawn on top of the viewport for every visible light. The 3D

// lines/arrows come from the debug renderer; this adds the type icon so lights

// are identifiable even when their gizmo is tiny or hidden behind geometry.

void draw_light_gizmo_icons(EditorUI& ui,

                            const Scene& scene,

                            const Mat4& viewProj,

                            const Vec2& viewportMin,

                            const Vec2& viewportSize) {

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    if (drawList == nullptr) return;



    const auto view =

        scene.registry().view<LightComponent, WorldTransform, Visibility>();

    view.each([&](entt::entity entity,

                  const LightComponent& light,

                  const WorldTransform& worldTransform,

                  const Visibility& visibility) {

        if (!visibility.visible) return;



        Vec2 screen;

        const Vec3 position(worldTransform.matrix[3]);

        if (!project_world_to_screen(viewProj, position, viewportMin, viewportSize,

                                     screen)) {

            return;

        }

        if (screen.x < viewportMin.x || screen.x > viewportMin.x + viewportSize.x ||

            screen.y < viewportMin.y || screen.y > viewportMin.y + viewportSize.y) {

            return;

        }



        const unsigned int texture =

            icon_cache_get(ui.icons, light_icon_key(light.type));

        if (texture == 0) return;



        const bool selected = scene.is_selected(entity);

        const f32 size = selected ? 26.0f : 20.0f;

        const ImVec2 center(screen.x, screen.y);

        const f32 half = size * 0.5f;



        drawList->AddCircleFilled(center, half + 3.0f,

                                  IM_COL32(0, 0, 0, selected ? 150 : 105));

        drawList->AddImage((ImTextureID)(intptr_t)texture,

                           ImVec2(center.x - half, center.y - half),

                           ImVec2(center.x + half, center.y + half),

                           ImVec2(0, 0), ImVec2(1, 1),

                           selected ? IM_COL32(255, 255, 255, 255)

                                    : IM_COL32(225, 230, 240, 235));

    });

}



struct PresetCell {

    const char* label;

    Vec2 value;

};



// Row order is top-to-bottom on screen; column order is left-to-right.

const PresetCell kPresetCells[9] = {

    {"Arriba izquierda", Vec2(0.0f, 1.0f)},

    {"Arriba", Vec2(0.5f, 1.0f)},

    {"Arriba derecha", Vec2(1.0f, 1.0f)},

    {"Izquierda", Vec2(0.0f, 0.5f)},

    {"Centro", Vec2(0.5f, 0.5f)},

    {"Derecha", Vec2(1.0f, 0.5f)},

    {"Abajo izquierda", Vec2(0.0f, 0.0f)},

    {"Abajo", Vec2(0.5f, 0.0f)},

    {"Abajo derecha", Vec2(1.0f, 0.0f)},

};



bool vec2_near(const Vec2& a, const Vec2& b) {

    return std::abs(a.x - b.x) < 1e-4f && std::abs(a.y - b.y) < 1e-4f;

}



// Aligns the selected rects inside their anchor box. `align` is a preset grid
// value: 0 = left/bottom, 0.5 = center, 1 = right/top.
void apply_alignment(Scene& scene, const Vec2& align) {

    for (entt::entity entity : scene.selection()) {

        RectTransform* rect = scene.registry().try_get<RectTransform>(entity);

        if (rect == nullptr) continue;

        const entt::entity canvas = ui_canvas(scene.registry(), entity);

        Vec2 canvasSize(1920.0f, 1080.0f);

        if (canvas != entt::null) {

            if (const CanvasComponent* c =
                    scene.registry().try_get<CanvasComponent>(canvas)) {

                canvasSize = c->referenceResolution;

            }

        }

        const Vec2 parent =
            ui_parent_size(scene.registry(), entity, canvasSize);

        const UIRect current = ui_rect_from_transform(*rect, parent);

        const Vec2 anchorMin(rect->anchorMin.x * parent.x,
                             rect->anchorMin.y * parent.y);

        const Vec2 anchorMax(rect->anchorMax.x * parent.x,
                             rect->anchorMax.y * parent.y);

        const Vec2 size = current.size();

        Vec2 minPos = current.min;

        minPos.x = align.x <= 0.0f
                       ? anchorMin.x
                       : (align.x >= 1.0f
                              ? anchorMax.x - size.x
                              : (anchorMin.x + anchorMax.x - size.x) * 0.5f);

        minPos.y = align.y <= 0.0f
                       ? anchorMin.y
                       : (align.y >= 1.0f
                              ? anchorMax.y - size.y
                              : (anchorMin.y + anchorMax.y - size.y) * 0.5f);

        rect->anchoredPosition =
            minPos - anchorMin - (anchorMax - anchorMin) * rect->pivot +
            rect->pivot * size;

    }

}

bool draw_preset_grid(const char* id, const Vec2& current, Vec2& picked) {

    bool chose = false;

    ImGui::PushID(id);

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    for (int row = 0; row < 3; ++row) {

        for (int col = 0; col < 3; ++col) {

            const int index = row * 3 + col;

            ImGui::PushID(index);

            ImGui::InvisibleButton("##preset", ImVec2(22.0f, 22.0f));

            const bool hovered = ImGui::IsItemHovered();

            if (hovered) {

                ImGui::SetTooltip("%s", kPresetCells[index].label);

            }

            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {

                picked = kPresetCells[index].value;

                chose = true;

            }



            const ImVec2 min = ImGui::GetItemRectMin();

            const ImVec2 max = ImGui::GetItemRectMax();

            const bool selected = vec2_near(current, kPresetCells[index].value);

            const ImU32 background =

                selected ? IM_COL32(57, 110, 190, 235)

                         : (hovered ? IM_COL32(78, 84, 96, 235)

                                    : IM_COL32(28, 31, 37, 235));

            drawList->AddRectFilled(min, max, background, 3.0f);

            drawList->AddRect(min, max,

                              selected ? IM_COL32(120, 176, 255, 255)

                                       : IM_COL32(255, 255, 255, 26),

                              3.0f);

            const ImVec2 center((min.x + max.x) * 0.5f,

                                (min.y + max.y) * 0.5f);

            drawList->AddCircleFilled(

                center, selected ? 3.2f : 2.4f,

                selected ? IM_COL32(255, 255, 255, 255)

                         : IM_COL32(205, 212, 224, 220));

            ImGui::PopID();

            if (col < 2) {

                ImGui::SameLine(0.0f, 2.0f);

            }

        }

    }

    ImGui::PopID();

    return chose;

}



Vec2 ui_canvas_size_for(const entt::registry& registry, entt::entity entity) {

    const entt::entity canvas = ui_canvas(registry, entity);

    if (canvas != entt::null) {

        if (const CanvasComponent* c = registry.try_get<CanvasComponent>(canvas)) {

            return c->referenceResolution;

        }

    }

    return Vec2(1920.0f, 1080.0f);

}



void apply_anchor_preset(Scene& scene, const Vec2& min, const Vec2& max) {

    for (entt::entity entity : scene.selection()) {

        if (RectTransform* rect = scene.registry().try_get<RectTransform>(entity)) {

            rect->anchorMin = min;

            rect->anchorMax = max;

        }

    }

}



void apply_anchor_preset_by_index(Scene& scene, int index) {

    // 9-grid anchor presets (Godot-style), index 0-8:

    // 0=TL 1=TC 2=TR 3=ML 4=MR 5=BL 6=BC 7=BR

    // The combo actually has 9 items but we use 0-8 mapping:

    // 0=Izquierda Superior, 1=Centro Superior, 2=Derecha Superior

    // 3=Izquierda Media, 4=Centro (skip, handled separately), 5=Derecha Media

    // 6=Izquierda Inferior, 7=Centro Inferior, 8=Derecha Inferior

    // Simplified: map index to anchor min/max

    Vec2 anchorMin(0.5f, 0.5f);

    Vec2 anchorMax(0.5f, 0.5f);

    switch (index) {

        case 0: // Izquierda Superior

            anchorMin = Vec2(0.0f, 1.0f);

            anchorMax = Vec2(0.0f, 1.0f);

            break;

        case 1: // Centro Superior

            anchorMin = Vec2(0.5f, 1.0f);

            anchorMax = Vec2(0.5f, 1.0f);

            break;

        case 2: // Derecha Superior

            anchorMin = Vec2(1.0f, 1.0f);

            anchorMax = Vec2(1.0f, 1.0f);

            break;

        case 3: // Izquierda Media

            anchorMin = Vec2(0.0f, 0.5f);

            anchorMax = Vec2(0.0f, 0.5f);

            break;

        case 5: // Derecha Media

            anchorMin = Vec2(1.0f, 0.5f);

            anchorMax = Vec2(1.0f, 0.5f);

            break;

        case 6: // Izquierda Inferior

            anchorMin = Vec2(0.0f, 0.0f);

            anchorMax = Vec2(0.0f, 0.0f);

            break;

        case 7: // Centro Inferior

            anchorMin = Vec2(0.5f, 0.0f);

            anchorMax = Vec2(0.5f, 0.0f);

            break;

        case 8: // Derecha Inferior

            anchorMin = Vec2(1.0f, 0.0f);

            anchorMax = Vec2(1.0f, 0.0f);

            break;

        default:

            // Centro (index 4)

            anchorMin = Vec2(0.5f, 0.5f);

            anchorMax = Vec2(0.5f, 0.5f);

            break;

    }

    apply_anchor_preset(scene, anchorMin, anchorMax);

}



void apply_fill_preset_by_index(Scene& scene, int index) {

    // 0=Llenar abajo 1=Llenar arriba 2=Llenar izquierda 3=Llenar derecha

    // 4=Todo el canvas.

    Vec2 min(0.5f);

    Vec2 max(0.5f);

    switch (index) {

        case 0: min = Vec2(0.0f, 0.0f); max = Vec2(1.0f, 0.0f); break;

        case 1: min = Vec2(0.0f, 1.0f); max = Vec2(1.0f, 1.0f); break;

        case 2: min = Vec2(0.0f, 0.0f); max = Vec2(0.0f, 1.0f); break;

        case 3: min = Vec2(1.0f, 0.0f); max = Vec2(1.0f, 1.0f); break;

        case 4: min = Vec2(0.0f, 0.0f); max = Vec2(1.0f, 1.0f); break;

        default: return;

    }

    for (entt::entity entity : scene.selection()) {

        RectTransform* rect = scene.registry().try_get<RectTransform>(entity);

        if (rect == nullptr) continue;

        rect->anchorMin = min;

        rect->anchorMax = max;

        const Vec2 parent = ui_parent_size(
            scene.registry(), entity, ui_canvas_size_for(scene.registry(), entity));

        ui_apply_offsets(*rect, parent, UIOffsets{});

    }

}

void apply_pivot_preset(Scene& scene, const Vec2& pivot) {

    for (entt::entity entity : scene.selection()) {

        if (SpriteRenderer* sprite =

                scene.registry().try_get<SpriteRenderer>(entity)) {

            sprite->pivot = pivot;

        }

        if (RectTransform* rect = scene.registry().try_get<RectTransform>(entity)) {

            rect->pivot = pivot;

        }

    }

}



struct CustomToolButton {

    bool clicked = false;

    bool hovered = false;

    ImVec2 min{};

    ImVec2 max{};

};



CustomToolButton custom_tool_button(const char* id,

                                     bool active,

                                     const char* tooltip) {

    CustomToolButton button;

    ImGui::InvisibleButton(id, ImVec2(kToolButtonSize, kToolButtonSize));

    button.hovered = ImGui::IsItemHovered();

    button.clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    button.min = ImGui::GetItemRectMin();

    button.max = ImGui::GetItemRectMax();

    if (button.hovered) {

        ImGui::SetTooltip("%s", tooltip);

    }



    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const ImU32 background =

        active ? IM_COL32(57, 110, 190, 240)

               : (button.hovered ? IM_COL32(78, 84, 96, 230)

                                 : IM_COL32(32, 35, 41, 205));

    drawList->AddRectFilled(button.min, button.max, background, 4.0f);

    if (active) {

        drawList->AddRect(button.min, button.max,

                          IM_COL32(120, 176, 255, 255), 4.0f);

    }

    return button;

}



ImU32 tool_icon_color(const CustomToolButton& button) {

    return (button.hovered ? IM_COL32(255, 255, 255, 255)

                           : IM_COL32(214, 219, 228, 255));

}



ImVec2 button_center(const CustomToolButton& button) {

    return ImVec2((button.min.x + button.max.x) * 0.5f,

                  (button.min.y + button.max.y) * 0.5f);

}



void draw_anchor_preset_icon(ImDrawList* drawList,

                             const ImVec2& center,

                             ImU32 color) {

    for (int row = 0; row < 3; ++row) {

        for (int col = 0; col < 3; ++col) {

            drawList->AddCircleFilled(

                ImVec2(center.x + (f32)(col - 1) * 4.0f,

                       center.y + (f32)(row - 1) * 4.0f),

                1.35f, color);

        }

    }

}



void draw_pivot_preset_icon(ImDrawList* drawList,

                            const ImVec2& center,

                            ImU32 color) {

    const f32 half = 5.0f;

    drawList->AddRect(ImVec2(center.x - half, center.y - half),

                      ImVec2(center.x + half, center.y + half),

                      color, 0.0f, 0, 1.3f);

    drawList->AddLine(ImVec2(center.x - 7.0f, center.y),

                      ImVec2(center.x - half, center.y), color, 1.2f);

    drawList->AddLine(ImVec2(center.x + half, center.y),

                      ImVec2(center.x + 7.0f, center.y), color, 1.2f);

    drawList->AddLine(ImVec2(center.x, center.y - 7.0f),

                      ImVec2(center.x, center.y - half), color, 1.2f);

    drawList->AddLine(ImVec2(center.x, center.y + half),

                      ImVec2(center.x, center.y + 7.0f), color, 1.2f);

    drawList->AddCircleFilled(center, 2.0f, color);

}



void draw_extra_options_icon(ImDrawList* drawList,

                             const ImVec2& center,

                             ImU32 color) {

    drawList->AddCircleFilled(ImVec2(center.x - 4.5f, center.y), 1.7f, color);

    drawList->AddCircleFilled(ImVec2(center.x, center.y), 1.7f, color);

    drawList->AddCircleFilled(ImVec2(center.x + 4.5f, center.y), 1.7f, color);

}

void draw_align_icon(ImDrawList* drawList,

                     const ImVec2& center,

                     ImU32 color) {

    drawList->AddLine(ImVec2(center.x - 6.0f, center.y - 6.0f),

                      ImVec2(center.x - 6.0f, center.y + 6.0f), color, 1.5f);

    drawList->AddRectFilled(ImVec2(center.x - 5.0f, center.y - 3.5f),

                            ImVec2(center.x + 4.0f, center.y - 1.0f), color,

                            1.0f);

    drawList->AddRectFilled(ImVec2(center.x - 5.0f, center.y + 1.0f),

                            ImVec2(center.x + 1.0f, center.y + 3.5f), color,

                            1.0f);

}

void draw_reset_layout_icon(ImDrawList* drawList,

                            const ImVec2& center,

                            ImU32 color) {

    drawList->AddRect(ImVec2(center.x - 5.0f, center.y - 5.0f),

                      ImVec2(center.x + 5.0f, center.y + 5.0f), color, 0.0f,

                      0, 1.3f);

    drawList->AddCircleFilled(center, 1.6f, color);

}



void draw_viewport_toolbar(EditorUI& ui,

                           Scene& scene,

                           const EditorCamera& camera,

                           const ImVec2& imageMin) {

    const ImVec2 panelSize = toolbar_panel_size();

    const ImVec2 panelMin(imageMin.x + kViewportMargin,

                          imageMin.y + kViewportMargin);

    const ImVec2 panelMax(panelMin.x + panelSize.x, panelMin.y + panelSize.y);



    ImDrawList* drawList = ImGui::GetWindowDrawList();

    drawList->AddRectFilled(panelMin, panelMax, IM_COL32(16, 18, 22, 205), 6.0f);

    drawList->AddRect(panelMin, panelMax, IM_COL32(255, 255, 255, 26), 6.0f);



    ImGui::SetCursorScreenPos(ImVec2(panelMin.x + kToolbarPadding,

                                     panelMin.y + kToolbarPadding));



    const unsigned int selIcon = icon_cache_get(ui.icons, "tool_selection");

    const unsigned int moveIcon = icon_cache_get(ui.icons, "tool_move");

    const unsigned int rotIcon = icon_cache_get(ui.icons, "tool_rotate");

    const unsigned int scaleIcon = icon_cache_get(ui.icons, "tool_scale");

    const unsigned int snapIcon = icon_cache_get(ui.icons, "snap");



    if (tool_button("##tool_select",

                    ui.gizmo.tool == EditorTool::Select,

                    selIcon,

                    "Seleccionar (Q)")) {

        ui.gizmo.tool = EditorTool::Select;

    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    if (tool_button("##tool_move",

                    ui.gizmo.tool == EditorTool::Move,

                    moveIcon,

                    "Mover (W)")) {

        ui.gizmo.tool = EditorTool::Move;

    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    if (tool_button("##tool_rotate",

                    ui.gizmo.tool == EditorTool::Rotate,

                    rotIcon,

                    "Rotar (E)")) {

        ui.gizmo.tool = EditorTool::Rotate;

    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    if (tool_button("##tool_scale",

                    ui.gizmo.tool == EditorTool::Scale,

                    scaleIcon,

                    "Escalar (R)")) {

        ui.gizmo.tool = EditorTool::Scale;

    }



    // 2D snapping (magnet). Left click toggles it, right click opens the

    // grid-size and rotation-step options.

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    ImGui::InvisibleButton("##tool_snap", ImVec2(kToolButtonSize, kToolButtonSize));

    const bool snapHovered = ImGui::IsItemHovered();

    if (snapHovered) {

        ImGui::SetTooltip("Imán 2D: ajustar a cuadrícula (Shift+S)\nClic derecho: opciones");

    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {

        ui.snapEnabled2D = !ui.snapEnabled2D;

    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {

        ImGui::OpenPopup("##snap_2d_options");

    }

    {

        ImDrawList* toolbarDrawList = ImGui::GetWindowDrawList();

        const ImVec2 min = ImGui::GetItemRectMin();

        const ImVec2 max = ImGui::GetItemRectMax();

        const bool active = ui.snapEnabled2D && camera.twoD;

        const ImU32 background =

            active ? IM_COL32(57, 110, 190, 240)

                   : (snapHovered ? IM_COL32(78, 84, 96, 230)

                                  : IM_COL32(32, 35, 41, 205));

        toolbarDrawList->AddRectFilled(min, max, background, 4.0f);

        if (active) {

            toolbarDrawList->AddRect(min, max, IM_COL32(120, 176, 255, 255), 4.0f);

        }

        const ImU32 iconColor =

            active ? IM_COL32(255, 255, 255, 255)

                   : (snapHovered ? IM_COL32(235, 235, 235, 255)

                                  : IM_COL32(150, 155, 165, 255));

        draw_tool_icon(toolbarDrawList,

                       snapIcon,

                       ImVec2((min.x + max.x) * 0.5f,

                              (min.y + max.y) * 0.5f),

                       iconColor);

    }



    if (ImGui::BeginPopup("##snap_2d_options")) {

        ImGui::TextDisabled("Ajuste 2D");

        ImGui::Separator();

        bool enabled = ui.snapEnabled2D;

        if (ImGui::MenuItem("Activar imán", "Shift+S", &enabled, camera.twoD)) {

            ui.snapEnabled2D = enabled;

        }

        ImGui::Separator();

        ImGui::TextDisabled("Tamaño de cuadrícula");

        const f32 options[] = {0.01f, 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f};

        const char* labels[] = {"Píxel (0.01)", "0.1", "0.25", "0.5",

                                "1", "2", "5", "10"};

        for (int i = 0; i < 8; ++i) {

            const bool selected =

                std::abs(ui.snapGridSize2D - options[i]) < 1e-4f;

            if (ImGui::MenuItem(labels[i], nullptr, selected)) {

                ui.snapGridSize2D = options[i];

            }

        }

        ImGui::Separator();

        bool rotation = ui.snapRotation2D;

        if (ImGui::MenuItem("Ajustar rotación", nullptr, &rotation)) {

            ui.snapRotation2D = rotation;

        }

        if (ui.snapRotation2D) {

            const f32 steps[] = {5.0f, 10.0f, 15.0f, 30.0f, 45.0f, 90.0f};

            const char* stepLabels[] = {"5°", "10°", "15°", "30°", "45°", "90°"};

            for (int i = 0; i < 6; ++i) {

                const bool selected =

                    std::abs(ui.snapRotationDegrees2D - steps[i]) < 1e-4f;

                if (ImGui::MenuItem(stepLabels[i], nullptr, selected)) {

                    ui.snapRotationDegrees2D = steps[i];

                }

            }

        }

        ImGui::EndPopup();

    }



}



ImVec2 layout_toolbar_panel_size(bool collapsed) {

    // Chevron + anchor, pivot, extra, fill, align and reset.
    const int buttonCount = collapsed ? 1 : 7;

    return ImVec2(kToolButtonSize * (f32)buttonCount +
                      kToolButtonSpacing * (f32)(buttonCount - 1) +
                      kToolbarPadding * 2.0f,
                  kToolButtonSize + kToolbarPadding * 2.0f);

}

// Floating layout tools for the 2D viewport, anchored to its bottom-right.
void draw_layout_toolbar(EditorUI& ui,
                         Scene& scene,
                         const EditorCamera& camera,
                         const ImVec2& imageMin,
                         const ImVec2& imageSize) {
    if (!camera.twoD) {
        return;
    }

    const ImVec2 panelSize = layout_toolbar_panel_size(ui.layoutPanelCollapsed);
    const ImVec2 panelMin(
        imageMin.x + imageSize.x - kViewportMargin - panelSize.x,
        imageMin.y + imageSize.y - kViewportMargin - panelSize.y);
    const ImVec2 panelMax(panelMin.x + panelSize.x, panelMin.y + panelSize.y);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(panelMin, panelMax, IM_COL32(16, 18, 22, 205), 6.0f);
    drawList->AddRect(panelMin, panelMax, IM_COL32(255, 255, 255, 26), 6.0f);

    ImGui::SetCursorScreenPos(
        ImVec2(panelMin.x + kToolbarPadding, panelMin.y + kToolbarPadding));

    CustomToolButton collapseButton = custom_tool_button(
        "##layout_collapse", false,
        ui.layoutPanelCollapsed ? "Mostrar herramientas de layout"
                                : "Ocultar herramientas de layout");
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 c = button_center(collapseButton);
        const ImU32 col = tool_icon_color(collapseButton);
        const f32 s = 4.0f;
        if (ui.layoutPanelCollapsed) {
            dl->AddTriangleFilled(ImVec2(c.x - s, c.y - s),
                                  ImVec2(c.x - s, c.y + s),
                                  ImVec2(c.x + s, c.y), col);
        } else {
            dl->AddTriangleFilled(ImVec2(c.x + s, c.y - s),
                                  ImVec2(c.x + s, c.y + s),
                                  ImVec2(c.x - s, c.y), col);
        }
    }
    if (collapseButton.clicked) {
        ui.layoutPanelCollapsed = !ui.layoutPanelCollapsed;
    }

    if (ui.layoutPanelCollapsed) {
        return;
    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    // Anchors and pivots are 3x3 presets, available for any selection that has

    // a RectTransform and/or SpriteRenderer.

    bool hasRect = false;

    bool hasSprite = false;

    bool hasTransform = false;

    bool firstPivot = false;

    bool allFlipX = true;

    bool allFlipY = true;

    Vec2 anchorMin(0.5f);

    Vec2 anchorMax(0.5f);

    Vec2 pivotValue(0.5f);



    for (entt::entity entity : scene.selection()) {

        if (const RectTransform* rect =

                scene.registry().try_get<RectTransform>(entity)) {

            if (!hasRect) {

                anchorMin = rect->anchorMin;

                anchorMax = rect->anchorMax;

            }

            hasRect = true;

            if (!firstPivot) {

                pivotValue = rect->pivot;

                firstPivot = true;

            }

        }

        if (const SpriteRenderer* sprite =

                scene.registry().try_get<SpriteRenderer>(entity)) {

            hasSprite = true;

            allFlipX = allFlipX && sprite->flipX;

            allFlipY = allFlipY && sprite->flipY;

            if (!firstPivot) {

                pivotValue = sprite->pivot;

                firstPivot = true;

            }

        }

        if (scene.registry().any_of<Transform>(entity)) {

            hasTransform = true;

        }

    }

    const bool hasPivot = hasRect || hasSprite;




    CustomToolButton anchorButton = custom_tool_button(

        "##tool_anchor", false, "Puntos de anclaje del canvas (RectTransform)");

    draw_anchor_preset_icon(ImGui::GetWindowDrawList(),

                            button_center(anchorButton),

                            tool_icon_color(anchorButton));

    if (anchorButton.clicked) {

        ImGui::OpenPopup("##anchor_preset");

    }

    if (ImGui::BeginPopup("##anchor_preset")) {

        ImGui::TextDisabled("Puntos de anclaje");

        ImGui::Separator();

        if (hasRect) {

            // 9-grid anchor presets (Godot-style)

            static int anchorPresetSel = -1;

            if (ImGui::Combo("##anchor_preset_combo", &anchorPresetSel,

                             "Izquierda Superior\0Centro Superior\0Derecha Superior\0"

                             "Izquierda Media\0Centro\0Derecha Media\0"

                             "Izquierda Inferior\0Centro Inferior\0Derecha Inferior\0")) {

                apply_anchor_preset_by_index(scene, anchorPresetSel);

                ui.sceneDirty = true;

            }

            ImGui::Separator();

            // Quick individual presets

            if (ImGui::MenuItem("Estirar a todo el canvas")) {

                apply_anchor_preset(scene, Vec2(0.0f), Vec2(1.0f));

                ui.sceneDirty = true;

            }

            if (ImGui::MenuItem("Restablecer anclas")) {

                apply_anchor_preset(scene, Vec2(0.5f), Vec2(0.5f));

                ui.sceneDirty = true;

            }

        } else {

            ImGui::TextDisabled("Selecciona un objeto con RectTransform");

        }

        ImGui::EndPopup();

    }



    ImGui::SameLine(0.0f, kToolButtonSpacing);

    CustomToolButton pivotButton = custom_tool_button(

        "##tool_pivot", false, "Pivote de sprites y RectTransform");

    draw_pivot_preset_icon(ImGui::GetWindowDrawList(),

                           button_center(pivotButton),

                           tool_icon_color(pivotButton));

    if (pivotButton.clicked) {

        ImGui::OpenPopup("##pivot_preset");

    }

    if (ImGui::BeginPopup("##pivot_preset")) {

        ImGui::TextDisabled("Pivote");

        ImGui::Separator();

        if (hasPivot) {

            Vec2 picked(0.0f);

            const Vec2 current =

                firstPivot ? pivotValue : Vec2(-1.0f);

            if (draw_preset_grid("##pivot_grid", current, picked)) {

                apply_pivot_preset(scene, picked);

                ui.sceneDirty = true;

            }

        } else {

            ImGui::TextDisabled("Selecciona un sprite o un objeto UI");

        }

        ImGui::EndPopup();

    }



    ImGui::SameLine(0.0f, kToolButtonSpacing);

    CustomToolButton extraButton = custom_tool_button(

        "##tool_extra", false, "Más opciones 2D (voltear y restablecer)");

    draw_extra_options_icon(ImGui::GetWindowDrawList(),

                            button_center(extraButton),

                            tool_icon_color(extraButton));

    if (extraButton.clicked) {

        ImGui::OpenPopup("##extra_2d_options");

    }

    if (ImGui::BeginPopup("##extra_2d_options")) {

        ImGui::TextDisabled("Opciones 2D");

        ImGui::Separator();

        if (ImGui::MenuItem("Voltear sprites en X", nullptr, allFlipX,

                            hasSprite)) {

            for (entt::entity entity : scene.selection()) {

                if (SpriteRenderer* sprite =

                        scene.registry().try_get<SpriteRenderer>(entity)) {

                    sprite->flipX = !allFlipX;

                }

            }

            ui.sceneDirty = true;

        }

        if (ImGui::MenuItem("Voltear sprites en Y", nullptr, allFlipY,

                            hasSprite)) {

            for (entt::entity entity : scene.selection()) {

                if (SpriteRenderer* sprite =

                        scene.registry().try_get<SpriteRenderer>(entity)) {

                    sprite->flipY = !allFlipY;

                }

            }

            ui.sceneDirty = true;

        }

        ImGui::Separator();

        if (ImGui::MenuItem("Restablecer rotación", nullptr, false,

                            hasTransform)) {

            for (entt::entity entity : scene.selection()) {

                if (Transform* transform =

                        scene.registry().try_get<Transform>(entity)) {

                    transform->rotation = Quat(1.0f, 0.0f, 0.0f, 0.0f);

                }

            }

            ui.sceneDirty = true;

        }

        if (ImGui::MenuItem("Restablecer escala", nullptr, false,

                            hasTransform)) {

            for (entt::entity entity : scene.selection()) {

                if (Transform* transform =

                        scene.registry().try_get<Transform>(entity)) {

                    transform->scale = Vec3(1.0f);

                }

            }

            ui.sceneDirty = true;

        }

        ImGui::EndPopup();

    }



    // ---- Fill presets for RectTransform -------------------------------------------------------------------

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    CustomToolButton fillButton = custom_tool_button(

        "##tool_fill", false, "Relleno del RectTransform");

    // Draw a small framed rect with cross lines to indicate fill.

    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImVec2 fc = button_center(fillButton);

    const f32 sz = 6.0f;

    const ImVec2 p_min(fc.x - sz, fc.y - sz);

    const ImVec2 p_max(fc.x + sz, fc.y + sz);

    dl->AddRect(p_min, p_max, IM_COL32(180, 180, 180, 200), 0.0f, 0, 1.0f);

    dl->AddLine(ImVec2(fc.x - sz, fc.y), ImVec2(fc.x + sz, fc.y), IM_COL32(180, 180, 180, 255));

    dl->AddLine(ImVec2(fc.x, fc.y - sz), ImVec2(fc.x, fc.y + sz), IM_COL32(180, 180, 180, 255));

    dl->AddLine(ImVec2(fc.x - sz, fc.y - sz), ImVec2(fc.x + sz, fc.y + sz), IM_COL32(180, 180, 180, 255));

    dl->AddLine(ImVec2(fc.x - sz, fc.y + sz), ImVec2(fc.x + sz, fc.y - sz), IM_COL32(180, 180, 180, 255));

    if (fillButton.clicked) {

        ImGui::OpenPopup("##fill_preset");

    }

    if (ImGui::BeginPopup("##fill_preset")) {

        ImGui::TextDisabled("Llenar");

        ImGui::Separator();

        if (hasRect) {

            if (ImGui::MenuItem("Llenar abajo")) {

                apply_fill_preset_by_index(scene, 0);

                ui.sceneDirty = true;

            }

            if (ImGui::MenuItem("Llenar arriba")) {

                apply_fill_preset_by_index(scene, 1);

                ui.sceneDirty = true;

            }

            if (ImGui::MenuItem("Llenar izquierda")) {

                apply_fill_preset_by_index(scene, 2);

                ui.sceneDirty = true;

            }

            if (ImGui::MenuItem("Llenar derecha")) {

                apply_fill_preset_by_index(scene, 3);

                ui.sceneDirty = true;

            }

            if (ImGui::MenuItem("Todo el canvas")) {

                apply_fill_preset_by_index(scene, 4);

                ui.sceneDirty = true;

            }

        } else {

            ImGui::TextDisabled("Selecciona un objeto con RectTransform");

        }

        ImGui::EndPopup();

    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    CustomToolButton alignButton = custom_tool_button(
        "##tool_align", false, "Alinear dentro del padre");

    draw_align_icon(ImGui::GetWindowDrawList(),

                    button_center(alignButton),

                    tool_icon_color(alignButton));

    if (alignButton.clicked) {

        ImGui::OpenPopup("##align_preset");

    }

    if (ImGui::BeginPopup("##align_preset")) {

        ImGui::TextDisabled("Alinear");

        ImGui::Separator();

        Vec2 picked(0.0f);

        if (draw_preset_grid("##align_grid", Vec2(-1.0f), picked)) {

            apply_alignment(scene, picked);

            ui.sceneDirty = true;

        }

        ImGui::EndPopup();

    }

    ImGui::SameLine(0.0f, kToolButtonSpacing);

    CustomToolButton resetLayoutButton = custom_tool_button(

        "##tool_reset_layout", false, "Restablecer layout (ancla y pivote al centro)");

    draw_reset_layout_icon(ImGui::GetWindowDrawList(),

                           button_center(resetLayoutButton),

                           tool_icon_color(resetLayoutButton));

    if (resetLayoutButton.clicked) {

        for (entt::entity entity : scene.selection()) {

            if (RectTransform* rect = scene.registry().try_get<RectTransform>(entity)) {

                rect->anchorMin = Vec2(0.5f);

                rect->anchorMax = Vec2(0.5f);

                rect->pivot = Vec2(0.5f);

                rect->anchoredPosition = Vec2(0.0f);

            }

        }

        ui.sceneDirty = true;

    }

}

// Editor-only representation of the game resolution over the 2D viewport.

// Screen-space canvases do not have geometry in the scene, so this frame is

// drawn with ImGui in world units (100 px/unit, matching world-space UI). It is

// skipped in the Game view and runtime because it lives only in the editor UI.

void draw_canvas_guide(const EditorUI& ui,

                       const Scene& scene,

                       const EditorCamera& camera,

                       const Mat4& viewProj,

                       const Vec2& viewportMin,

                       const Vec2& viewportSize) {

    if (!ui.showCanvasGuide || !camera.twoD ||

        ui.runtimeState != RuntimeState::Edit || ui.previewCamera) {

        return;

    }



    // The guide is anchored to the Canvas object: the Canvas is the box that
    // holds the UI, so its frame follows the Canvas transform (and its size
    // comes from the Canvas reference resolution), not the viewport camera.
    entt::entity canvasEntity = entt::null;
    const CanvasComponent* canvasComponent = nullptr;
    scene.registry().view<CanvasComponent>().each(
        [&](entt::entity entity, const CanvasComponent& canvas) {
            if (canvasEntity == entt::null) {
                canvasEntity = entity;
                canvasComponent = &canvas;
            }
        });
    if (canvasEntity == entt::null || canvasComponent == nullptr) {
        return;
    }

    constexpr f32 kCanvasWorldScale = 0.01f; // 100 px = 1 world unit

    const f32 frameWidth =
        canvasComponent->referenceResolution.x * kCanvasWorldScale;
    const f32 frameHeight =
        canvasComponent->referenceResolution.y * kCanvasWorldScale;

    Vec3 canvasOrigin(0.0f);
    if (const WorldTransform* world =
            scene.registry().try_get<WorldTransform>(canvasEntity)) {
        canvasOrigin = Vec3(world->matrix[3]);
    }

    // The canvas rect spans (0,0)-(W,H) in canvas pixels relative to the
    // Canvas object origin, exactly the space the UI widgets are laid out in.
    const Vec3 corners[4] = {
        canvasOrigin + Vec3(0.0f, 0.0f, 0.0f),
        canvasOrigin + Vec3(frameWidth, 0.0f, 0.0f),
        canvasOrigin + Vec3(frameWidth, frameHeight, 0.0f),
        canvasOrigin + Vec3(0.0f, frameHeight, 0.0f),
    };



    Vec2 screen[4];

    for (int i = 0; i < 4; ++i) {

        if (!project_world_to_screen(viewProj, corners[i], viewportMin,

                                     viewportSize, screen[i])) {

            return;

        }

    }



    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const ImVec2 p0(screen[0].x, screen[0].y);

    const ImVec2 p1(screen[1].x, screen[1].y);

    const ImVec2 p2(screen[2].x, screen[2].y);

    const ImVec2 p3(screen[3].x, screen[3].y);



    drawList->AddQuad(p0, p1, p2, p3, IM_COL32(255, 255, 255, 200), 2.0f);



    // Corner brackets make the frame readable over busy scenes.

    const auto draw_tick = [&](const ImVec2& corner, const ImVec2& toward) {

        ImVec2 delta(toward.x - corner.x, toward.y - corner.y);

        const f32 length = std::sqrt(delta.x * delta.x + delta.y * delta.y);

        if (length < 1e-4f) {

            return;

        }

        const f32 tick = std::min(18.0f, length * 0.18f);

        delta.x = delta.x / length * tick;

        delta.y = delta.y / length * tick;

        drawList->AddLine(corner, ImVec2(corner.x + delta.x,

                                         corner.y + delta.y),

                          IM_COL32(150, 200, 255, 235), 2.2f);

    };

    draw_tick(p0, p1);

    draw_tick(p0, p3);

    draw_tick(p1, p0);

    draw_tick(p1, p2);

    draw_tick(p2, p1);

    draw_tick(p2, p3);

    draw_tick(p3, p0);

    draw_tick(p3, p2);



    char label[64];

    std::snprintf(label, sizeof(label), "Canvas %d x %d",

                  (int)canvasComponent->referenceResolution.x,

                  (int)canvasComponent->referenceResolution.y);

    const ImVec2 textSize = ImGui::CalcTextSize(label);

    ImVec2 labelMin(p0.x + 8.0f, p0.y - textSize.y - 9.0f);

    labelMin.x = std::clamp(labelMin.x, viewportMin.x + 4.0f,

                            viewportMin.x + viewportSize.x - textSize.x - 10.0f);

    labelMin.y = std::clamp(labelMin.y, viewportMin.y + 4.0f,

                            viewportMin.y + viewportSize.y - textSize.y - 6.0f);

    const ImVec2 labelMax(labelMin.x + textSize.x + 10.0f,

                          labelMin.y + textSize.y + 4.0f);

    drawList->AddRectFilled(labelMin, labelMax, IM_COL32(16, 20, 28, 210), 4.0f);

    drawList->AddRect(labelMin, labelMax, IM_COL32(104, 170, 255, 120), 4.0f);

    drawList->AddText(ImVec2(labelMin.x + 5.0f, labelMin.y + 2.0f),

                      IM_COL32(205, 225, 255, 240), label);

}



}

static void render_viewport_frame(EditorUI& ui,
                                  Scene& scene,
                                  unsigned int texture,
                                  EditorCamera camera) {
    const ImVec2 available = ImGui::GetContentRegionAvail();
    ui.viewportWidth = std::max(available.x, 0.0f);
    ui.viewportHeight = std::max(available.y, 0.0f);
    ui.viewportHovered = false;

    if (texture == 0 || ui.viewportWidth <= 0.0f || ui.viewportHeight <= 0.0f) {
        ImGui::EndTabItem();
        ImGui::EndTabBar();
        ImGui::End();
        ImGui::PopStyleVar();
        return;
    }

    ImGui::Image((ImTextureID)(uintptr_t)texture,
                 available,
                 ImVec2(0.0f, 1.0f),
                 ImVec2(1.0f, 0.0f));

    const ImVec2 imageMin = ImGui::GetItemRectMin();
    const ImVec2 imageSize = ImGui::GetItemRectSize();
    const Vec2 viewportMin(imageMin.x, imageMin.y);
    const Vec2 viewportSize(imageSize.x, imageSize.y);
    const bool imageHovered = ImGui::IsItemHovered();

    const f32 aspect = viewportSize.x / std::max(viewportSize.y, 1.0f);
    const Mat4 viewProj =
        editor_camera_projection(camera, aspect) * editor_camera_view(camera);

    const ImVec2 panelMin(imageMin.x + kViewportMargin, imageMin.y + kViewportMargin);
    const ImVec2 panelSize = toolbar_panel_size();
    const ImVec2 mousePosition = ImGui::GetIO().MousePos;
    const bool toolbarHovered = imageHovered && mousePosition.x >= panelMin.x &&
        mousePosition.x <= panelMin.x + panelSize.x &&
        mousePosition.y >= panelMin.y &&
        mousePosition.y <= panelMin.y + panelSize.y;

    bool layoutToolbarHovered = false;
    if (camera.twoD) {
        const ImVec2 layoutPanelSize =
            layout_toolbar_panel_size(ui.layoutPanelCollapsed);
        const ImVec2 layoutPanelMin(
            imageMin.x + imageSize.x - kViewportMargin - layoutPanelSize.x,
            imageMin.y + imageSize.y - kViewportMargin - layoutPanelSize.y);
        layoutToolbarHovered =
            imageHovered && mousePosition.x >= layoutPanelMin.x &&
            mousePosition.x <= layoutPanelMin.x + layoutPanelSize.x &&
            mousePosition.y >= layoutPanelMin.y &&
            mousePosition.y <= layoutPanelMin.y + layoutPanelSize.y;
    }

    // Editor-only game/canvas frame. Drawn before the gizmos so handles stay
    // on top; it is never part of the Game view or the exported runtime.
    draw_canvas_guide(ui, scene, camera, viewProj, viewportMin, viewportSize);

    // Play (sandbox): el gizmo no puede mover nada de la escena de edición.
    const bool sandbox = sandbox_locks_editing(ui);
    if (sandbox) ui.gizmo.drag.active = false;

    ui.gizmo.snapEnabled = ui.snapEnabled2D;
    ui.gizmo.snapGrid = ui.snapGridSize2D;
    ui.gizmo.snapRotation = ui.snapRotation2D;
    ui.gizmo.snapRotationDegrees = ui.snapRotationDegrees2D;

    const bool gizmoUsed = gizmo_draw(ui.gizmo,
                                      scene,
                                      camera,
                                      viewProj,
                                      viewportMin,
                                      viewportSize,
                                      imageHovered && !sandbox,
                                      toolbarHovered || sandbox,
                                      camera.twoD);

    draw_viewport_toolbar(ui, scene, camera, imageMin);
    draw_layout_toolbar(ui, scene, camera, imageMin, imageSize);
    // The 2D viewport has no axis compass; navigation is free in 2D.
    const bool compassHovered =
        !camera.twoD
            ? view_gizmo_draw(ui,
                              camera,
                              viewportMin,
                              viewportSize,
                              imageHovered && !sandbox)
            : false;

    if (ui.runtimeState != RuntimeState::Playing && !camera.twoD) {
        draw_light_gizmo_icons(ui, scene, viewProj, viewportMin, viewportSize);
    }

    // Camera preview toggle: visible when a camera is selected, or when preview
    // is active (so the user can turn it off after deselecting).
    bool selectedIsCamera = false;
    for (entt::entity entity : scene.selection()) {
        if (scene.registry().any_of<CameraComponent>(entity)) {
            selectedIsCamera = true;
            break;
        }
    }

    if (selectedIsCamera || ui.previewCamera) {
        ImGui::SetCursorScreenPos(
            ImVec2(imageMin.x + kViewportMargin, imageMin.y + kViewportMargin + toolbar_panel_size().y + 4.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(32, 35, 41, 205));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(78, 84, 96, 230));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(57, 110, 190, 240));
        if (ImGui::Checkbox("##viewport_preview", &ui.previewCamera)) {
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Alternar camara de previsualizacion");
            }
        }
        ImGui::PopStyleColor(3);
    }

    if (ui.previewCamera && !scene.registry().valid(ui.previewCameraEntity)) {
        ui.previewCamera = false;
        ui.previewCameraEntity = entt::null;
    }

    // Previsualizar state: disable if camera is not in 2D mode.
    if (!camera.twoD && ui.previewCamera) {
        ui.previewCamera = false;
    }

    const bool uiOverlayHovered =
        toolbarHovered || layoutToolbarHovered || compassHovered;

    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 mouse(io.MousePos.x, io.MousePos.y);
    const bool navigationModifier = io.KeyAlt || io.KeyCtrl;

    if (imageHovered && !uiOverlayHovered && !gizmoUsed &&
        !navigationModifier) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ui.viewportSelectArmed = true;
            ui.viewportSelectStart = mouse;
        }
    }

    if (ui.viewportSelectArmed &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        const bool click =
            glm::length(mouse - ui.viewportSelectStart) <= 4.0f;
        ui.viewportSelectArmed = false;

        if (click && !uiOverlayHovered && !gizmoUsed && !navigationModifier) {
            const Mat4 inverseViewProjection = glm::inverse(viewProj);
            const Ray ray = screen_ray(inverseViewProjection, mouse, viewportMin, viewportSize);
            const entt::entity hit = pick_entity(scene, ray, camera.twoD);

            if (hit == entt::null) {
                if (!io.KeyShift) {
                    scene.clear_selection();
                }
            } else if (io.KeyShift) {
                scene.toggle_selection(hit);
            } else {
                scene.select_only(hit);
            }
        }
    }

    ui.viewportHovered = imageHovered && !uiOverlayHovered;
}

void draw_viewport(EditorUI& ui,
                   Scene& scene,
                   unsigned int texture,
                   const EditorCamera& camera) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("3D",
                 nullptr,
                 ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse);

    if (ImGui::BeginTabBar("##viewport_tabs")) {
        if (ImGui::BeginTabItem("3D")) {
            ui.viewport2D = false;
            render_viewport_frame(ui, scene, texture, camera);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("2D")) {
            EditorCamera& cam2D = ui.viewportCamera2D;
            cam2D.twoD = true;
            cam2D.orthographic = true;
            cam2D.projectionBlend = 1.0f;
            cam2D.transitioning = false;
            cam2D.transitionTargetBlend = 1.0f;
            cam2D.transitionElapsed = 0.0f;
            ui.viewport2D = true;
            render_viewport_frame(ui, scene, texture, cam2D);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}




struct GameViewPreset {

    const char* label;

    int w;

    int h; // 0,0 = free aspect

};



static const GameViewPreset kGameViewPresets[] = {

    {"Free Aspect", 0, 0},

    {"16:9", 16, 9},

    {"16:10", 16, 10},

    {"4:3", 4, 3},

    {"21:9", 21, 9},

    {"9:16", 9, 16},

    {"Personalizado", -1, -1},

};



void draw_game_view(EditorUI& ui, Scene& scene, unsigned int texture) {

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    ImGui::Begin("Juego", nullptr,

                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);



    // Barra superior: selector de resolución/aspecto

    {

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 4.0f));

        ImGui::BeginChild("##GameViewBar", ImVec2(0, 28.0f), false, ImGuiWindowFlags_NoScrollbar);

        ImGui::SetNextItemWidth(160.0f);

        const char* current = kGameViewPresets[std::clamp(ui.gameViewPreset, 0, 6)].label;

        if (ImGui::BeginCombo("##GameRes", current)) {

            for (int i = 0; i < 7; ++i) {

                bool sel = (ui.gameViewPreset == i);

                if (ImGui::Selectable(kGameViewPresets[i].label, sel)) ui.gameViewPreset = i;

                if (sel) ImGui::SetItemDefaultFocus();

            }

            ImGui::EndCombo();

        }

        if (ui.gameViewPreset == 6) { // Personalizado

            ImGui::SameLine();

            ImGui::SetNextItemWidth(70.0f);

            ImGui::DragInt("##gw", &ui.gameViewWidth, 1.0f, 1, 7680);

            ImGui::SameLine(); ImGui::TextUnformatted("x"); ImGui::SameLine();

            ImGui::SetNextItemWidth(70.0f);

            ImGui::DragInt("##gh", &ui.gameViewHeight, 1.0f, 1, 4320);

        }

        ImGui::SameLine();

        ImGui::Checkbox("Probar UI", &ui.playUI);

        ImGui::EndChild();

        ImGui::PopStyleVar();

    }



    const ImVec2 avail = ImGui::GetContentRegionAvail();

    ui.gameViewportWidth = std::max(avail.x, 0.0f);

    ui.gameViewportHeight = std::max(avail.y, 0.0f);



    if (texture != 0 && ui.gameViewportWidth > 0.0f && ui.gameViewportHeight > 0.0f) {

        // Calcular área letterbox/pillarbox según preset

        f32 targetAspect = 0.0f;

        if (ui.gameViewPreset >= 1 && ui.gameViewPreset <= 5) {

            const auto& p = kGameViewPresets[ui.gameViewPreset];

            targetAspect = (f32)p.w / (f32)p.h;

        } else if (ui.gameViewPreset == 6 && ui.gameViewHeight > 0) {

            targetAspect = (f32)ui.gameViewWidth / (f32)ui.gameViewHeight;

        }



        ImVec2 drawSize = avail;

        ImVec2 cursor = ImGui::GetCursorScreenPos();

        ImVec2 drawPos = cursor;



        if (targetAspect > 0.0f) {

            const f32 availAspect = avail.x / std::max(avail.y, 1.0f);

            if (availAspect > targetAspect) {

                drawSize.x = avail.y * targetAspect;

                drawPos.x += (avail.x - drawSize.x) * 0.5f;

            } else {

                drawSize.y = avail.x / targetAspect;

                drawPos.y += (avail.y - drawSize.y) * 0.5f;

            }

            // Fondo negro para las bandas

            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilled(cursor,

                              ImVec2(cursor.x + avail.x, cursor.y + avail.y),

                              IM_COL32(0, 0, 0, 255));

        }



        ImGui::SetCursorScreenPos(drawPos);

        ImGui::Image((ImTextureID)(uintptr_t)texture,

                     drawSize,

                     ImVec2(0.0f, 1.0f),

                     ImVec2(1.0f, 0.0f));

        const bool imageHovered = ImGui::IsItemHovered();

        if (ui.playUI && drawSize.x > 0.0f && drawSize.y > 0.0f) {

            ImGuiIO& io = ImGui::GetIO();

            UIInputState input;

            input.deltaTime = io.DeltaTime;

            const f32 relX = (io.MousePos.x - drawPos.x) / drawSize.x;

            const f32 relY = (io.MousePos.y - drawPos.y) / drawSize.y;

            const f32 surfaceW = std::max((f32)(int)ui.gameViewportWidth, 1.0f);

            const f32 surfaceH = std::max((f32)(int)ui.gameViewportHeight, 1.0f);

            input.mouse = Vec2(relX * surfaceW, (1.0f - relY) * surfaceH);

            input.mouseInside = imageHovered || ui.gameUIInteraction.mouseCaptured;

            input.mouseDown = ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                (imageHovered || ui.gameUIInteraction.mouseCaptured);

            input.mousePressed =
                ImGui::IsMouseClicked(ImGuiMouseButton_Left) && imageHovered;

            input.mouseReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

            if (imageHovered) input.wheel = io.MouseWheel;

            const bool keyboard = imageHovered ||
                ui.gameUIInteraction.focused != entt::null;

            input.confirm = keyboard &&
                (ImGui::IsKeyPressed(ImGuiKey_Enter) ||
                 ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));

            input.cancel = keyboard && ImGui::IsKeyPressed(ImGuiKey_Escape);

            input.navigateUp = keyboard && ImGui::IsKeyPressed(ImGuiKey_UpArrow);

            input.navigateDown = keyboard && ImGui::IsKeyPressed(ImGuiKey_DownArrow);

            input.navigateLeft = keyboard && ImGui::IsKeyPressed(ImGuiKey_LeftArrow);

            input.navigateRight = keyboard && ImGui::IsKeyPressed(ImGuiKey_RightArrow);

            input.shift = io.KeyShift;

            input.focusNext = keyboard && !io.KeyShift &&
                              ImGui::IsKeyPressed(ImGuiKey_Tab);

            input.focusPrev = keyboard && io.KeyShift &&
                              ImGui::IsKeyPressed(ImGuiKey_Tab);

            // Text editing while a UI input field owns the focus.
            if (ui.gameUIInteraction.focused != entt::null &&
                scene.registry().any_of<UIInputField>(
                    ui.gameUIInteraction.focused)) {
                const auto append_utf8 = [](std::string& out, unsigned int code) {
                    if (code < 0x80) {
                        out += (char)code;
                    } else if (code < 0x800) {
                        out += (char)(0xC0 | (code >> 6));
                        out += (char)(0x80 | (code & 0x3F));
                    } else if (code < 0x10000) {
                        out += (char)(0xE0 | (code >> 12));
                        out += (char)(0x80 | ((code >> 6) & 0x3F));
                        out += (char)(0x80 | (code & 0x3F));
                    } else {
                        out += (char)(0xF0 | (code >> 18));
                        out += (char)(0x80 | ((code >> 12) & 0x3F));
                        out += (char)(0x80 | ((code >> 6) & 0x3F));
                        out += (char)(0x80 | (code & 0x3F));
                    }
                };
                for (ImWchar character : io.InputQueueCharacters) {
                    append_utf8(input.textInput, (unsigned int)character);
                }
                input.backspace = ImGui::IsKeyPressed(ImGuiKey_Backspace);
                input.deleteForward = ImGui::IsKeyPressed(ImGuiKey_Delete);
                input.caretLeft = ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
                input.caretRight = ImGui::IsKeyPressed(ImGuiKey_RightArrow);
                input.caretHome = ImGui::IsKeyPressed(ImGuiKey_Home);
                input.caretEnd = ImGui::IsKeyPressed(ImGuiKey_End);
                input.selectAll =
                    io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A);
                input.copy = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C);
                input.cut = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X);
                input.paste = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V);
                if (input.paste) {
                    if (const char* clipboard = ImGui::GetClipboardText()) {
                        input.clipboard = clipboard;
                    }
                }
            }

            ui_input_update(scene, input, ui.gameUIInteraction,
                            ui.gameViewProjection, (int)surfaceW, (int)surfaceH,
                            false);

            if (ui.gameUIInteraction.clipboardOutSet) {
                ImGui::SetClipboardText(
                    ui.gameUIInteraction.clipboardOut.c_str());
                ui.gameUIInteraction.clipboardOutSet = false;
            }

        }

    }



    ImGui::End();

    ImGui::PopStyleVar();

}



void build_default_layout(ImGuiID dockspaceId, const ImVec2& size) {

    ImGui::DockBuilderRemoveNode(dockspaceId);

    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);

    ImGui::DockBuilderSetNodeSize(dockspaceId, size);



    ImGuiID root = dockspaceId;



    // Bottom panel: full width, ~1/3 height.

    ImGuiID bottom = 0;

    ImGui::DockBuilderSplitNode(root,

                                ImGuiDir_Down,

                                kAssetBrowserHeightRatio,

                                &bottom,

                                &root);



    ImGuiID left = 0;

    ImGui::DockBuilderSplitNode(root,

                                ImGuiDir_Left,

                                kHierarchyWidthRatio,

                                &left,

                                &root);



    ImGuiID right = 0;

    ImGui::DockBuilderSplitNode(root,

                                ImGuiDir_Right,

                                kPropertiesWidthRatio,

                                &right,

                                &root);



    ImGui::DockBuilderDockWindow("Jerarquía", left);

    ImGui::DockBuilderDockWindow("Propiedades", right);

    ImGui::DockBuilderDockWindow("3D", root);

    ImGui::DockBuilderDockWindow("Juego", root); // misma zona que Viewport, como pestaña hermana

    ImGui::DockBuilderDockWindow("Explorador", bottom);

    ImGui::DockBuilderDockWindow("Consola", bottom);



    ImGui::DockBuilderFinish(dockspaceId);

}





void draw_build_settings(EditorUI& ui, const std::filesystem::path& projectRoot) {

    if (!ui.showBuildSettings) return;

    if (!ui.buildSettingsLoaded) {

        ui.buildSettings = build_settings_load(projectRoot);

        ui.buildSettingsLoaded = true;

        ui.buildPresetSelected = ui.buildSettings.selectedPreset;

    }



    ImGui::SetNextWindowSize(ImVec2(900, 560), ImGuiCond_FirstUseEver);

    if (!ImGui::Begin("Build Settings", &ui.showBuildSettings)) {

        ImGui::End();

        return;

    }



    auto& settings = ui.buildSettings;

    if (settings.presets.empty()) settings = BuildSettings::defaults();

    if (ui.buildPresetSelected < 0 || ui.buildPresetSelected >= (int)settings.presets.size())

        ui.buildPresetSelected = 0;



    // Left: presets

    ImGui::BeginChild("##presets", ImVec2(220, -40), true);

    ImGui::TextUnformatted("Presets");

    ImGui::Separator();

    for (int i = 0; i < (int)settings.presets.size(); ++i) {

        bool sel = (i == ui.buildPresetSelected);

        if (ImGui::Selectable(settings.presets[i].name.c_str(), sel)) {

            ui.buildPresetSelected = i;

            settings.selectedPreset = i;

        }

    }

    if (ImGui::Button("+")) {

        BuildPreset p = settings.presets[ui.buildPresetSelected];

        p.name += " Copy";

        settings.presets.push_back(p);

        ui.buildPresetSelected = (int)settings.presets.size() - 1;

        settings.selectedPreset = ui.buildPresetSelected;

    }

    ImGui::SameLine();

    if (ImGui::Button("-") && settings.presets.size() > 1) {

        settings.presets.erase(settings.presets.begin() + ui.buildPresetSelected);

        if (ui.buildPresetSelected >= (int)settings.presets.size()) ui.buildPresetSelected = (int)settings.presets.size() - 1;

        settings.selectedPreset = ui.buildPresetSelected;

    }

    ImGui::EndChild();



    ImGui::SameLine();



    // Right: options

    ImGui::BeginChild("##options", ImVec2(0, -40), true);

    BuildPreset& p = settings.presets[ui.buildPresetSelected];

    char nameBuf[128]; std::snprintf(nameBuf, sizeof(nameBuf), "%s", p.name.c_str());

    if (ImGui::InputText("Nombre", nameBuf, sizeof(nameBuf))) p.name = nameBuf;



    const char* archs[] = {"x64"};

    int archIdx = 0;

    ImGui::Combo("Arquitectura", &archIdx, archs, 1);

    p.arch = archs[archIdx];



    const char* gens[] = {"Ninja", "Unix Makefiles"};

    int genIdx = p.generator == "Unix Makefiles" ? 1 : 0;

    if (ImGui::Combo("Herramienta de compilación", &genIdx, gens, 2)) p.generator = gens[genIdx];



    char outBuf[512]; std::snprintf(outBuf, sizeof(outBuf), "%s", p.outputDir.c_str());

    if (ImGui::InputText("Ruta de salida", outBuf, sizeof(outBuf))) p.outputDir = outBuf;



    ImGui::Checkbox("Empaquetar todo dentro del ejecutable", &p.packageAssets);



    ImGui::Separator();

    ImGui::TextUnformatted("Herramientas");

    auto tools = build_settings_check_tools(p);

    for (auto& t : tools) {

        ImVec4 col = t.found ? ImVec4(0.4f, 0.9f, 0.4f, 1.0f) : ImVec4(0.95f, 0.3f, 0.3f, 1.0f);

        std::string line = (t.found ? "[OK] " : "[FALTA] ") + t.name;

        if (!t.found && !t.required) { col = ImVec4(0.9f, 0.8f, 0.3f, 1.0f); line = "[OPCIONAL] " + t.name; }

        ImGui::TextColored(col, "%s", line.c_str());

        if (t.found && !t.path.empty()) {

            ImGui::SameLine(); ImGui::TextDisabled("%s", t.path.c_str());

        }

    }

    ImGui::EndChild();



    if (ImGui::Button("Guardar")) {

        build_settings_save(projectRoot, settings);

        kitsu::log::info("Build settings guardadas");

    }

    ImGui::SameLine();

    if (ImGui::Button("Build / Export")) {

        ui.buildExportRequested = true;

        build_settings_save(projectRoot, settings);

    }

    ImGui::SameLine();

    if (ImGui::Button("Cerrar")) ui.showBuildSettings = false;



    ImGui::End();

}



bool settings_search_match(const char* search, const char* text) {

    if (!search || !*search) return true;

    std::string s = search, t = text;

    std::transform(s.begin(), s.end(), s.begin(), ::tolower);

    std::transform(t.begin(), t.end(), t.begin(), ::tolower);

    return t.find(s) != std::string::npos;

}



void draw_engine_settings(EditorUI& ui) {

    if (!ui.showEngineSettings) return;

    ImGui::SetNextWindowSize(ImVec2(860, 620), ImGuiCond_FirstUseEver);

    std::string title = std::string("Preferencias del Motor") + (ui.engineSettingsDirty ? " *" : "") + "###EngineSettings";

    if (!ImGui::Begin(title.c_str(), &ui.showEngineSettings)) { ImGui::End(); return; }



    auto& s = ui.engineSettings;

    auto dirty = [&]() { ui.engineSettingsDirty = true; };

    const char* search = ui.engineSettingsSearch;



    ImGui::InputTextWithHint("##esearch", "Buscar opción...", ui.engineSettingsSearch, sizeof(ui.engineSettingsSearch));

    ImGui::SameLine();

    ImGui::TextDisabled("%s", engine_settings_path().string().c_str());



    const char* cats[] = {"Apariencia","Editor","Herramientas externas","Scripting","Build","Diagnóstico"};

    ImGui::BeginChild("##ecats", ImVec2(180, -40), true);

    for (int i=0;i<6;++i) if (ImGui::Selectable(cats[i], ui.engineSettingsCategory==i)) ui.engineSettingsCategory=i;

    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##econtent", ImVec2(0, -40), true);



    auto section = [&](const char* label){ return settings_search_match(search,label); };

    if (ui.engineSettingsCategory == 0) {

        const char* themes[] = {"Oscuro","Claro","Clásico"};

        int t = (int)s.appearance.theme;

        if (section("tema") && ImGui::Combo("Tema", &t, themes, 3)) { s.appearance.theme = (EngineTheme)t; dirty(); }

        if (section("escala ui") && ImGui::SliderFloat("Escala UI", &s.appearance.uiScale, 0.75f, 2.0f, "%.2f")) dirty();

        if (section("tamano fuente") && ImGui::SliderFloat("Tamaño fuente", &s.appearance.fontSize, 10.f, 28.f, "%.0f")) dirty();

        if (section("fuente consola") && ImGui::SliderFloat("Fuente consola", &s.appearance.consoleFontSize, 10.f, 28.f, "%.0f")) dirty();

        ImGui::TextDisabled("La escala/fuente se aplica al guardar/cargar; algunos cambios pueden requerir reiniciar el editor.");

    } else if (ui.engineSettingsCategory == 1) {

        if (section("cargar ultimo proyecto") && ImGui::Checkbox("Cargar último proyecto al iniciar", &s.editor.loadLastProjectOnStartup)) dirty();

        if (section("autosave") && ImGui::Checkbox("Auto-guardar escena", &s.editor.autoSaveScene)) dirty();

        if (section("intervalo autosave") && ImGui::InputInt("Intervalo auto-guardado (s)", &s.editor.autoSaveIntervalSeconds)) dirty();

        if (section("grid") && ImGui::Checkbox("Mostrar grid por defecto", &s.editor.showGrid)) dirty();

        if (section("stats") && ImGui::Checkbox("Mostrar stats por defecto", &s.editor.showStats)) dirty();

        if (section("consola autoscroll") && ImGui::Checkbox("Auto-scroll consola por defecto", &s.editor.consoleAutoScroll)) dirty();

        if (section("asset browser grid") && ImGui::Checkbox("Explorador en cuadrícula por defecto", &s.editor.assetBrowserGridDefault)) dirty();

        if (section("icon size") && ImGui::SliderFloat("Tamaño iconos assets", &s.editor.assetIconSize, 32.f, 160.f, "%.0f")) dirty();

    } else if (ui.engineSettingsCategory == 2) {

        auto toolField = [&](const char* label, std::string& value, const char* hint) {

            char buf[512]; std::snprintf(buf, sizeof(buf), "%s", value.c_str());

            if (ImGui::InputTextWithHint(label, hint, buf, sizeof(buf))) { value = buf; dirty(); }

        };

        if (section("editor codigo")) toolField("Editor de código", s.externalTools.codeEditorCommand, "code \"{file}:{line}\"");

        if (section("editor lua")) toolField("Editor Lua/scripts", s.externalTools.luaEditorCommand, "code \"{file}\"");

        if (section("editor imagen")) toolField("Editor de imagen", s.externalTools.imageEditorCommand, "gimp \"{file}\"");

        if (section("diff")) toolField("Herramienta diff", s.externalTools.diffToolCommand, "meld \"{file}\"");

        if (section("terminal")) toolField("Terminal", s.externalTools.terminalCommand, "x-terminal-emulator");

        ImGui::TextDisabled("Variables: {file} {line} {project} {path}. El motor no descarga herramientas externas.");

    } else if (ui.engineSettingsCategory == 3) {

        if (section("lua") && ImGui::Checkbox("Habilitar Lua", &s.scripting.enableLua)) dirty();

        if (section("cpp") && ImGui::Checkbox("Habilitar C++ scripts", &s.scripting.enableCpp)) dirty();

        if (section("hot reload") && ImGui::Checkbox("Hot reload", &s.scripting.hotReloadEnabled)) dirty();

        if (section("auto reload") && ImGui::Checkbox("Recargar al guardar", &s.scripting.autoReloadOnSave)) dirty();

        if (section("sandbox lua") && ImGui::Checkbox("Sandbox Lua", &s.scripting.sandboxLua)) dirty();

        ImGui::Separator();

        ImGui::TextWrapped("Lua: ideal para gameplay rápido e iteración. C++: ideal para lógica de alto rendimiento y sistemas nativos. Los scripts C++ se compilan como módulos del proyecto; los Lua se cargan como assets.");

    } else if (ui.engineSettingsCategory == 4) {

        char buf[512]; std::snprintf(buf, sizeof(buf), "%s", s.build.defaultExportDir.c_str());

        if (section("directorio export") && ImGui::InputText("Directorio export por defecto", buf, sizeof(buf))) { s.build.defaultExportDir = buf; dirty(); }

        if (section("ninja") && ImGui::Checkbox("Preferir Ninja", &s.build.preferNinja)) dirty();

        if (section("ccache") && ImGui::Checkbox("Usar ccache si existe", &s.build.useCcache)) dirty();

        if (section("strip") && ImGui::Checkbox("Strip en export por defecto", &s.build.stripOnExport)) dirty();

    } else if (ui.engineSettingsCategory == 5) {

        const char* lvls[] = {"Error","Warn","Info","Debug"};

        if (section("nivel log") && ImGui::Combo("Nivel de log", &s.diagnostics.logLevel, lvls, 4)) dirty();

        if (section("log archivo") && ImGui::Checkbox("Log a archivo", &s.diagnostics.logToFile)) dirty();

        char buf[256]; std::snprintf(buf, sizeof(buf), "%s", s.diagnostics.logFile.c_str());

        if (section("archivo log") && ImGui::InputText("Archivo log", buf, sizeof(buf))) { s.diagnostics.logFile = buf; dirty(); }

    }



    ImGui::EndChild();



    if (ImGui::Button("Guardar")) {

        engine_settings_sanitize(s);

        std::string err;

        if (engine_settings_save(s, err)) { ui.engineSettingsDirty = false; log::info("Preferencias del motor guardadas"); }

        else log::error("Engine settings: %s", err.c_str());

    }

    ImGui::SameLine();

    if (ImGui::Button("Revertir")) {

        std::string err; engine_settings_load(s, err); ui.engineSettingsDirty = false;

    }

    ImGui::SameLine();

    if (ImGui::Button("Cerrar")) ui.showEngineSettings = false;

    ImGui::End();

}



void draw_project_settings(EditorUI& ui, const std::filesystem::path& projectRoot) {

    if (ui.projectSettingsRequested) {

        ui.projectSettingsRequested = false;

        ui.showProjectSettings = true;

        if (!ui.projectSettingsLoaded) {

            std::string err;

            if (!project_settings_load(projectRoot, ui.projectSettings, err)) {

                log::warn("Project settings: %s", err.c_str());

                ui.projectSettings = project_settings_defaults(projectRoot.filename().string());

            }

            ui.projectSettingsLoaded = true;

            ui.projectSettingsDirty = false;

        }

    }

    if (!ui.showProjectSettings) return;



    ImGui::SetNextWindowSize(ImVec2(980, 680), ImGuiCond_FirstUseEver);

    std::string title = std::string("Configuración del Proyecto") + (ui.projectSettingsDirty ? " *" : "") + "###ProjectSettings";

    if (!ImGui::Begin(title.c_str(), &ui.showProjectSettings)) { ImGui::End(); return; }



    auto& s = ui.projectSettings;

    auto dirty = [&]() { ui.projectSettingsDirty = true; };



    ImGui::InputTextWithHint("##search", "Buscar opción...", ui.projectSettingsSearch, sizeof(ui.projectSettingsSearch));

    ImGui::SameLine();

    ImGui::TextDisabled("project_settings.json");



    const char* cats[] = {"General", "Ventana", "Calidad", "Render", "Audio", "Input", "Física", "Runtime", "Debug", "Assets"};

    ImGui::BeginChild("##cats", ImVec2(180, -40), true);

    for (int i = 0; i < 10; ++i) if (ImGui::Selectable(cats[i], ui.projectSettingsCategory == i)) ui.projectSettingsCategory = i;

    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##content", ImVec2(0, -40), true);



    const char* search = ui.projectSettingsSearch;

    auto section = [&](const char* label) { return settings_search_match(search, label); };



    if (ui.projectSettingsCategory == 0) { // General

        if (section("nombre producto")) { char b[256]; std::snprintf(b,sizeof(b),"%s",s.general.productName.c_str()); if (ImGui::InputText("Nombre del producto", b, sizeof(b))) { s.general.productName=b; dirty(); } }

        if (section("version")) { char b[64]; std::snprintf(b,sizeof(b),"%s",s.general.version.c_str()); if (ImGui::InputText("Versión", b, sizeof(b))) { s.general.version=b; dirty(); } }

        if (section("empresa")) { char b[256]; std::snprintf(b,sizeof(b),"%s",s.general.company.c_str()); if (ImGui::InputText("Empresa/Autor", b, sizeof(b))) { s.general.company=b; dirty(); } }

        if (section("escena inicial")) { char b[512]; std::snprintf(b,sizeof(b),"%s",s.general.startScene.c_str()); if (ImGui::InputText("Escena inicial", b, sizeof(b))) { s.general.startScene=b; dirty(); } }

        if (section("escena fallback")) { char b[512]; std::snprintf(b,sizeof(b),"%s",s.general.fallbackScene.c_str()); if (ImGui::InputText("Escena fallback", b, sizeof(b))) { s.general.fallbackScene=b; dirty(); } }

        if (section("safe mode")) { if (ImGui::Checkbox("Safe mode si falla la escena", &s.general.safeModeOnSceneError)) dirty(); }

    } else if (ui.projectSettingsCategory == 1) { // Window

        const char* modes[] = {"Ventana", "Pantalla completa sin bordes", "Pantalla completa exclusiva"};

        int mode = (int)s.window.mode;

        if (section("modo ventana") && ImGui::Combo("Modo de pantalla", &mode, modes, 3)) { s.window.mode = (WindowMode)mode; dirty(); }

        if (section("resolucion ancho")) { if (ImGui::InputInt("Ancho", &s.window.width)) dirty(); }

        if (section("resolucion alto")) { if (ImGui::InputInt("Alto", &s.window.height)) dirty(); }

        if (section("redimensionable")) { if (ImGui::Checkbox("Redimensionable", &s.window.resizable)) dirty(); }

        if (section("maximizada")) { if (ImGui::Checkbox("Iniciar maximizada", &s.window.maximized)) dirty(); }

        if (section("centrada")) { if (ImGui::Checkbox("Centrar al iniciar", &s.window.startCentered)) dirty(); }

        if (section("siempre encima")) { if (ImGui::Checkbox("Siempre encima", &s.window.alwaysOnTop)) dirty(); }

        if (section("cursor")) { if (ImGui::Checkbox("Mostrar cursor", &s.window.showCursor)) dirty(); }

        if (section("capturar cursor")) { if (ImGui::Checkbox("Capturar cursor al iniciar", &s.window.captureCursorOnStart)) dirty(); }

        if (section("minimo")) { if (ImGui::InputInt("Ancho mínimo", &s.window.minWidth)) dirty(); if (ImGui::InputInt("Alto mínimo", &s.window.minHeight)) dirty(); }

    } else if (ui.projectSettingsCategory == 2) { // Quality

        const char* presets[] = {"Baja", "Media", "Alta", "Ultra", "Personalizada"};

        int preset = (int)s.quality.preset;

        if (section("preset calidad") && ImGui::Combo("Preset de calidad", &preset, presets, 5)) {

            s.quality.preset = (QualityPreset)preset; dirty();

            if (s.quality.preset == QualityPreset::Low) { s.quality.msaa=MsaaMode::Off; s.quality.vsync=VSyncMode::On; s.quality.renderScale=0.75f; s.quality.shadows=false; s.quality.fpsLimitMode=FpsLimitMode::Fps60; }

            if (s.quality.preset == QualityPreset::Medium) { s.quality.msaa=MsaaMode::X2; s.quality.vsync=VSyncMode::On; s.quality.renderScale=1.0f; s.quality.shadows=true; s.quality.fpsLimitMode=FpsLimitMode::Fps60; }

            if (s.quality.preset == QualityPreset::High) { s.quality.msaa=MsaaMode::X4; s.quality.vsync=VSyncMode::On; s.quality.renderScale=1.0f; s.quality.shadows=true; s.quality.fpsLimitMode=FpsLimitMode::Fps60; }

            if (s.quality.preset == QualityPreset::Ultra) { s.quality.msaa=MsaaMode::X8; s.quality.vsync=VSyncMode::On; s.quality.renderScale=1.0f; s.quality.shadows=true; s.quality.fpsLimitMode=FpsLimitMode::Unlimited; }

        }

        const char* vsyncs[] = {"Off", "On", "Adaptativo"};

        int vs = (int)s.quality.vsync;

        if (section("vsync") && ImGui::Combo("VSync", &vs, vsyncs, 3)) { s.quality.vsync=(VSyncMode)vs; s.quality.preset=QualityPreset::Custom; dirty(); }

        const char* fpsModes[] = {"Ilimitado", "30", "60", "120", "144", "Personalizado"};

        int fm = (int)s.quality.fpsLimitMode;

        if (section("fps limite") && ImGui::Combo("Límite de FPS", &fm, fpsModes, 6)) { s.quality.fpsLimitMode=(FpsLimitMode)fm; s.quality.preset=QualityPreset::Custom; dirty(); }

        if (s.quality.fpsLimitMode == FpsLimitMode::Custom && section("fps personalizado")) { if (ImGui::InputInt("FPS personalizado", &s.quality.fpsLimitCustom)) { s.quality.preset=QualityPreset::Custom; dirty(); } }

        if (section("fps fondo")) { if (ImGui::InputInt("FPS en segundo plano", &s.quality.backgroundFps)) { s.quality.preset=QualityPreset::Custom; dirty(); } }

        const char* msaas[] = {"Off", "2x", "4x", "8x"}; int msaaVals[] = {0,2,4,8};

        int msaaIdx = 2; for (int i=0;i<4;++i) if (msaaVals[i] == (int)s.quality.msaa) msaaIdx=i;

        if (section("msaa") && ImGui::Combo("MSAA (requiere reinicio)", &msaaIdx, msaas, 4)) { s.quality.msaa=(MsaaMode)msaaVals[msaaIdx]; s.quality.preset=QualityPreset::Custom; dirty(); }

        if (section("escala render")) { if (ImGui::SliderFloat("Escala de render", &s.quality.renderScale, 0.5f, 2.0f, "%.2f")) { s.quality.preset=QualityPreset::Custom; dirty(); } }

        if (section("sombras")) { if (ImGui::Checkbox("Sombras", &s.quality.shadows)) { s.quality.preset=QualityPreset::Custom; dirty(); } }

        if (section("distancia sombras")) { if (ImGui::DragFloat("Distancia de sombras", &s.quality.shadowDistance, 1.0f, 1.0f, 10000.0f)) dirty(); }

        if (section("texturas")) { if (ImGui::SliderInt("Calidad de texturas", &s.quality.textureQuality, 0, 3)) dirty(); }

        if (section("anisotropico")) { if (ImGui::SliderInt("Filtrado anisotrópico", &s.quality.anisotropicFiltering, 0, 16)) dirty(); }

    } else if (ui.projectSettingsCategory == 3) { // Render

        if (section("color fondo clear")) { if (ImGui::ColorEdit4("Color de fondo", s.rendering.clearColor)) dirty(); }

        if (section("fov fallback")) { if (ImGui::SliderFloat("FOV fallback", &s.rendering.cameraFovFallback, 20.f, 120.f)) dirty(); }

        if (section("near")) { if (ImGui::DragFloat("Near fallback", &s.rendering.cameraNearFallback, 0.01f, 0.001f, 10.f)) dirty(); }

        if (section("far")) { if (ImGui::DragFloat("Far fallback", &s.rendering.cameraFarFallback, 1.0f, 1.0f, 100000.f)) dirty(); }

        const char* aspects[] = {"Libre","16:9","16:10","4:3","21:9"}; int am=(int)s.rendering.aspectMode;

        if (section("aspecto") && ImGui::Combo("Aspecto", &am, aspects, 5)) { s.rendering.aspectMode=(AspectMode)am; dirty(); }

        if (section("hdr")) { if (ImGui::Checkbox("HDR (futuro)", &s.rendering.hdr)) dirty(); }

        if (section("postprocesado")) { if (ImGui::Checkbox("Postprocesado (futuro)", &s.rendering.postProcessing)) dirty(); }

    } else if (ui.projectSettingsCategory == 4) { // Audio

        if (section("audio habilitado")) { if (ImGui::Checkbox("Audio habilitado", &s.audio.enabled)) dirty(); }

        if (section("volumen maestro")) { if (ImGui::SliderFloat("Volumen maestro", &s.audio.masterVolume, 0.f, 1.f)) dirty(); }

        if (section("volumen musica")) { if (ImGui::SliderFloat("Música", &s.audio.musicVolume, 0.f, 1.f)) dirty(); }

        if (section("volumen sfx")) { if (ImGui::SliderFloat("SFX", &s.audio.sfxVolume, 0.f, 1.f)) dirty(); }

        if (section("volumen ui")) { if (ImGui::SliderFloat("UI", &s.audio.uiVolume, 0.f, 1.f)) dirty(); }

        if (section("silenciar fondo")) { if (ImGui::Checkbox("Silenciar en segundo plano", &s.audio.muteInBackground)) dirty(); }

        ImGui::TextDisabled("Nota: el mixer de audio se aplicará cuando el subsistema de audio esté implementado; los valores ya se guardan.");

    } else if (ui.projectSettingsCategory == 5) { // Input

        if (section("sensibilidad mouse")) { if (ImGui::SliderFloat("Sensibilidad mouse", &s.input.mouseSensitivity, 0.01f, 10.f)) dirty(); }

        if (section("invertir y")) { if (ImGui::Checkbox("Invertir Y", &s.input.invertY)) dirty(); }

        if (section("deadzone gamepad")) { if (ImGui::SliderFloat("Deadzone gamepad", &s.input.gamepadDeadzone, 0.f, 0.95f)) dirty(); }

        if (section("teclado")) { if (ImGui::Checkbox("Habilitar teclado", &s.input.enableKeyboard)) dirty(); ImGui::SameLine(); }

        if (section("raton")) { if (ImGui::Checkbox("Habilitar ratón", &s.input.enableMouse)) dirty(); ImGui::SameLine(); }

        if (section("gamepad")) { if (ImGui::Checkbox("Habilitar gamepad", &s.input.enableGamepad)) dirty(); }



        static const char* kKeyNames[] = {

            "A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z",

            "1","2","3","4","5","6","7","8","9","0",

            "Return","Escape","Backspace","Tab","Space","Minus","Equals","LeftBracket","RightBracket","Backslash","Semicolon","Apostrophe","Grave","Comma","Period","Slash",

            "CapsLock","F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12",

            "PrintScreen","ScrollLock","Pause","Insert","Home","PageUp","Delete","End","PageDown","Right","Left","Down","Up",

            "LeftCtrl","LeftShift","LeftAlt","LeftGui","RightCtrl","RightShift","RightAlt","RightGui"

        };

        static const char* kMouseBtns[] = {"Left","Middle","Right"};

        static const char* kGamepadBtns[] = {"a","b","x","y","back","guide","start","leftstick","rightstick","leftshoulder","rightshoulder","dpup","dpdown","dpleft","dpright"};

        static const char* kGamepadAxes[] = {"leftx","lefty","rightx","righty","triggerleft","triggerright"};

        static int captureAction = -1, captureBinding = -1;



        auto draw_binding_code = [&](InputBinding& b, int id, bool& changed) {

            ImGui::PushID(id);

            const char** list = kKeyNames; int count = (int)(sizeof(kKeyNames)/sizeof(kKeyNames[0]));

            if (b.type == InputBindingType::MouseButton) { list = kMouseBtns; count = 3; }

            else if (b.type == InputBindingType::GamepadButton) { list = kGamepadBtns; count = (int)(sizeof(kGamepadBtns)/sizeof(kGamepadBtns[0])); }

            else if (b.type == InputBindingType::GamepadAxis) { list = kGamepadAxes; count = (int)(sizeof(kGamepadAxes)/sizeof(kGamepadAxes[0])); }

            int cur = 0; for (int i=0;i<count;++i) if (b.code == list[i]) { cur=i; break; }

            ImGui::SetNextItemWidth(160);

            if (ImGui::BeginCombo("##code", b.code.empty() ? "(sin asignar)" : b.code.c_str())) {

                for (int i=0;i<count;++i) {

                    bool sel = (cur==i);

                    if (ImGui::Selectable(list[i], sel)) { b.code = list[i]; changed = true; }

                    if (sel) ImGui::SetItemDefaultFocus();

                }

                ImGui::EndCombo();

            }

            ImGui::SameLine();

            bool capturing = (captureAction == ui.projectSettingsSelectedAction && captureBinding == id);

            if (ImGui::Button(capturing ? "Pulsa tecla..." : "Mapear")) { captureAction = ui.projectSettingsSelectedAction; captureBinding = id; }

            if (capturing) {

            ImGui::SameLine(); ImGui::TextDisabled("(Esc cancela)");

            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) { captureAction = -1; captureBinding = -1; }

            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && capturing; ++k) {

                if (!ImGui::IsKeyPressed((ImGuiKey)k, false)) continue;

                const char* kn = ImGui::GetKeyName((ImGuiKey)k);

                if (!kn || !*kn) continue;

                SDL_Scancode sc = SDL_GetScancodeFromName(kn);

                const char* sname = SDL_GetScancodeName(sc);

                if (sc != SDL_SCANCODE_UNKNOWN && sname && *sname) b.code = sname;

                else b.code = kn;

                changed = true; captureAction = -1; captureBinding = -1; capturing = false;

            }

        }

            ImGui::PopID();

        };



        ImGui::Separator();

        ImGui::TextUnformatted("Acciones / Input Mapping");

        if (ImGui::Button("+ Acción")) { s.input.actions.push_back({"NewAction","Nueva acción",{}}); ui.projectSettingsSelectedAction = (int)s.input.actions.size()-1; dirty(); }

        ImGui::SameLine();

        if (ImGui::Button("- Acción") && !s.input.actions.empty() && ui.projectSettingsSelectedAction < (int)s.input.actions.size()) {

            std::string removed = s.input.actions[ui.projectSettingsSelectedAction].name;

            s.input.actions.erase(s.input.actions.begin()+ui.projectSettingsSelectedAction);

            for (auto& ax : s.input.axes) { if (ax.negativeAction==removed) ax.negativeAction.clear(); if (ax.positiveAction==removed) ax.positiveAction.clear(); }

            if (ui.projectSettingsSelectedAction>0) ui.projectSettingsSelectedAction--;

            dirty();

        }

        ImGui::BeginChild("##actions", ImVec2(260, 220), true);

        for (int i=0;i<(int)s.input.actions.size();++i) {

            auto& a=s.input.actions[i];

            if (settings_search_match(search, a.name.c_str()) || settings_search_match(search,a.label.c_str()) || !*search)

                if (ImGui::Selectable((a.label.empty()?a.name:a.label).c_str(), ui.projectSettingsSelectedAction==i)) ui.projectSettingsSelectedAction=i;

        }

        if (s.input.actions.empty()) ImGui::TextDisabled("Sin acciones. Añade una con + Acción.");

        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("##actionDetail", ImVec2(0,220), true);

        if (!s.input.actions.empty() && ui.projectSettingsSelectedAction < (int)s.input.actions.size()) {

            auto& a=s.input.actions[ui.projectSettingsSelectedAction];

            char nb[128]; std::snprintf(nb,sizeof(nb),"%s",a.name.c_str()); if (ImGui::InputText("Nombre##act", nb, sizeof(nb))) { a.name=nb; dirty(); }

            char lb[128]; std::snprintf(lb,sizeof(lb),"%s",a.label.c_str()); if (ImGui::InputText("Etiqueta##act", lb, sizeof(lb))) { a.label=lb; dirty(); }

            if (ImGui::Button("+ Binding")) { a.bindings.push_back({InputBindingType::Key,"",1.f,false}); dirty(); }

            for (int bidx=0;bidx<(int)a.bindings.size();++bidx) {

                auto& b=a.bindings[bidx]; ImGui::PushID(bidx);

                const char* types[]={"Tecla","Botón ratón","Eje ratón","Botón gamepad","Eje gamepad"};

                int t=(int)b.type; ImGui::SetNextItemWidth(130); if (ImGui::Combo("##type",&t,types,5)){b.type=(InputBindingType)t; b.code.clear(); dirty();}

                ImGui::SameLine();

                bool changed=false; draw_binding_code(b, bidx, changed); if (changed) dirty();

                ImGui::SameLine(); ImGui::SetNextItemWidth(70); if (ImGui::DragFloat("##scale",&b.scale,0.1f,-1.f,1.f,"%.1f")) dirty();

                ImGui::SameLine(); if (ImGui::Checkbox("Inv##b",&b.invert)) dirty();

                ImGui::SameLine(); if (ImGui::Button("X")) { a.bindings.erase(a.bindings.begin()+bidx); dirty(); ImGui::PopID(); break; }

                ImGui::PopID();

            }

        }

        ImGui::EndChild();



        ImGui::Separator();

        ImGui::TextUnformatted("Ejes");

        if (ImGui::Button("+ Eje")) { s.input.axes.push_back({"NewAxis","Nuevo eje","","","",0.15f,1.f,false,true}); ui.projectSettingsSelectedAxis=(int)s.input.axes.size()-1; dirty(); }

        ImGui::SameLine();

        if (ImGui::Button("- Eje") && !s.input.axes.empty() && ui.projectSettingsSelectedAxis < (int)s.input.axes.size()) { s.input.axes.erase(s.input.axes.begin()+ui.projectSettingsSelectedAxis); if (ui.projectSettingsSelectedAxis>0) ui.projectSettingsSelectedAxis--; dirty(); }

        ImGui::BeginChild("##axes", ImVec2(260,180), true);

        for (int i=0;i<(int)s.input.axes.size();++i) { auto& ax=s.input.axes[i]; if (ImGui::Selectable(ax.name.c_str(), ui.projectSettingsSelectedAxis==i)) ui.projectSettingsSelectedAxis=i; }

        if (s.input.axes.empty()) ImGui::TextDisabled("Sin ejes.");

        ImGui::EndChild(); ImGui::SameLine();

        ImGui::BeginChild("##axisDetail", ImVec2(0,180), true);

        if (!s.input.axes.empty() && ui.projectSettingsSelectedAxis < (int)s.input.axes.size()) {

            auto& ax=s.input.axes[ui.projectSettingsSelectedAxis];

            char nb[128]; std::snprintf(nb,sizeof(nb),"%s",ax.name.c_str()); if (ImGui::InputText("Nombre##ax",nb,sizeof(nb))) { ax.name=nb; dirty(); }

            char lb[128]; std::snprintf(lb,sizeof(lb),"%s",ax.label.c_str()); if (ImGui::InputText("Etiqueta##ax",lb,sizeof(lb))) { ax.label=lb; dirty(); }

            auto action_combo = [&](const char* label, std::string& val) {

                ImGui::SetNextItemWidth(220);

                if (ImGui::BeginCombo(label, val.empty()?"(ninguna)":val.c_str())) {

                    if (ImGui::Selectable("(ninguna)", val.empty())) { val.clear(); dirty(); }

                    for (auto& act : s.input.actions) {

                        bool sel = (val == act.name);

                        if (ImGui::Selectable(act.name.c_str(), sel)) { val = act.name; dirty(); }

                        if (sel) ImGui::SetItemDefaultFocus();

                    }

                    ImGui::EndCombo();

                }

            };

            action_combo("Acción negativa", ax.negativeAction);

            action_combo("Acción positiva", ax.positiveAction);

            ImGui::SetNextItemWidth(220);

            if (ImGui::BeginCombo("Eje gamepad", ax.gamepadAxis.empty()?"(ninguno)":ax.gamepadAxis.c_str())) {

                if (ImGui::Selectable("(ninguno)", ax.gamepadAxis.empty())) { ax.gamepadAxis.clear(); dirty(); }

                for (int i=0;i<(int)(sizeof(kGamepadAxes)/sizeof(kGamepadAxes[0]));++i) { bool sel=ax.gamepadAxis==kGamepadAxes[i]; if (ImGui::Selectable(kGamepadAxes[i], sel)) { ax.gamepadAxis=kGamepadAxes[i]; dirty(); } }

                ImGui::EndCombo();

            }

            if (ImGui::DragFloat("Deadzone##ax",&ax.deadzone,0.01f,0.f,0.95f)) dirty();

            if (ImGui::DragFloat("Sensibilidad##ax",&ax.sensitivity,0.01f,0.01f,10.f)) dirty();

            if (ImGui::Checkbox("Invertir##ax",&ax.invert)) dirty(); ImGui::SameLine();

            if (ImGui::Checkbox("Snap##ax",&ax.snap)) dirty();

        }

        ImGui::EndChild();

        ImGui::TextDisabled("Usa 'Mapear' y pulsa una tecla. También puedes elegir desde el dropdown.");

    } else if (ui.projectSettingsCategory == 6) { // Physics

        if (section("fixed timestep")) { if (ImGui::DragFloat("Fixed timestep (s)", &s.physics.fixedTimestep, 0.001f, 1.f/240.f, 0.1f, "%.4f")) dirty(); }

        if (section("gravedad")) { if (ImGui::DragFloat("Gravedad Y", &s.physics.gravityY, 0.1f, -100.f, 100.f)) dirty(); }

        if (section("max delta")) { if (ImGui::DragFloat("Max delta time", &s.physics.maxDeltaTime, 0.001f, 0.001f, 1.f)) dirty(); }

        if (section("solver")) { if (ImGui::InputInt("Iteraciones solver", &s.physics.solverIterations)) dirty(); }

        ImGui::TextDisabled("Se aplicará cuando el subsistema de física esté activo; los valores se guardan.");

    } else if (ui.projectSettingsCategory == 7) { // Runtime

        if (section("pausa foco")) { if (ImGui::Checkbox("Pausar al perder foco", &s.runtime.pauseOnFocusLoss)) dirty(); }

        if (section("permitir pausa")) { if (ImGui::Checkbox("Permitir pausa", &s.runtime.allowPause)) dirty(); }

        if (section("fps overlay")) { if (ImGui::Checkbox("Mostrar FPS overlay", &s.runtime.showFpsOverlay)) dirty(); }

        if (section("instancia unica")) { if (ImGui::Checkbox("Instancia única (futuro)", &s.runtime.singleInstance)) dirty(); }

        if (section("confirmar salir")) { if (ImGui::Checkbox("Confirmar al salir (futuro)", &s.runtime.confirmOnQuit)) dirty(); }

    } else if (ui.projectSettingsCategory == 8) { // Debug

        const char* lvls[]={"Error","Warn","Info","Debug"}; int l=(int)s.debug.logLevel;

        if (section("nivel log") && ImGui::Combo("Nivel de log", &l, lvls, 4)) { s.debug.logLevel=(LogLevelSetting)l; dirty(); }

        if (section("log archivo")) { if (ImGui::Checkbox("Log a archivo", &s.debug.logToFile)) dirty(); }

        { char b[256]; std::snprintf(b,sizeof(b),"%s",s.debug.logFile.c_str()); if (section("archivo log") && ImGui::InputText("Archivo log", b, sizeof(b))) { s.debug.logFile=b; dirty(); } }

        if (section("consola verbose")) { if (ImGui::Checkbox("Consola verbose por defecto", &s.debug.verboseConsole)) dirty(); }

        if (section("stats")) { if (ImGui::Checkbox("Mostrar stats", &s.debug.showStats)) dirty(); }

    } else if (ui.projectSettingsCategory == 9) { // Assets/Export

        const char* modes[]={"Empaquetado en ejecutable","Ejecutable + .kpack","Carpeta assets (dev)"};

        int m=(int)s.assets.exportDataMode; if (section("export empaquetado") && ImGui::Combo("Modo de datos en export", &m, modes, 3)) { s.assets.exportDataMode=(ExportDataMode)m; dirty(); }

        if (section("encriptacion")) { if (ImGui::Checkbox("Encriptar pack exportado", &s.assets.encryptPack)) dirty(); }

        if (s.assets.encryptPack) {

            char kbuf[256]; std::snprintf(kbuf, sizeof(kbuf), "%s", s.assets.encryptionKey.c_str());

            if (ImGui::InputText("Clave de encriptación", kbuf, sizeof(kbuf), ImGuiInputTextFlags_Password)) { s.assets.encryptionKey = kbuf; dirty(); }

            ImGui::TextDisabled("El runtime requiere KITSU_PACK_KEY con esta clave. No se incluye la clave en el ejecutable.");

        }

        if (section("shaders motor")) { if (ImGui::Checkbox("Incluir shaders del motor", &s.assets.includeEngineShaders)) dirty(); }

        if (section("validar carga")) { if (ImGui::Checkbox("Validar assets al cargar", &s.assets.validateOnLoad)) dirty(); }

        ImGui::TextUnformatted("Patrones de exclusión (uno por línea):");

        static char excludeBuf[2048]; static bool excludeInit=false;

        if (!excludeInit || !ui.projectSettingsDirty) { // refresh when loaded/saved

            std::string joined; for (size_t i=0;i<s.assets.excludePatterns.size();++i){ joined+=s.assets.excludePatterns[i]; if(i+1<s.assets.excludePatterns.size()) joined+="\n"; }

            std::snprintf(excludeBuf,sizeof(excludeBuf),"%s",joined.c_str()); excludeInit=true;

        }

        if (ImGui::InputTextMultiline("##exclude", excludeBuf, sizeof(excludeBuf), ImVec2(-1,120))) {

            s.assets.excludePatterns.clear(); std::string e=excludeBuf; size_t start=0;

            while (start<=e.size()) { size_t end=e.find('\n',start); std::string line=e.substr(start, end==std::string::npos?std::string::npos:end-start); if(!line.empty() && line.back()=='\r') line.pop_back(); if(!line.empty()) s.assets.excludePatterns.push_back(line); if(end==std::string::npos) break; start=end+1; }

            dirty();

        }

        ImGui::TextDisabled("Recomendación: para distribución usa empaquetado o .kpack; carpeta assets es para desarrollo.");

    }



    ImGui::EndChild();



    if (ImGui::Button("Guardar")) {

        project_settings_sanitize(s);

        std::string err;

        if (project_settings_save(projectRoot, s, err)) { ui.projectSettingsDirty=false; log::info("Project settings guardadas"); }

        else log::error("Project settings: %s", err.c_str());

    }

    ImGui::SameLine();

    if (ImGui::Button("Revertir")) {

        std::string err; project_settings_load(projectRoot, s, err); ui.projectSettingsDirty=false;

    }

    ImGui::SameLine();

    if (ImGui::Button("Cerrar")) ui.showProjectSettings=false;



    ImGui::End();

}



constexpr f32 kInfoBarHeight = 26.0f;



void draw_info_bar(EditorUI& ui) {

    const ImGuiViewport* viewport = ImGui::GetMainViewport();

    const ImVec2 pos(viewport->WorkPos.x,

                     viewport->WorkPos.y + viewport->WorkSize.y - kInfoBarHeight);

    const ImVec2 size(viewport->WorkSize.x, kInfoBarHeight);



    ImGui::SetNextWindowPos(pos);

    ImGui::SetNextWindowSize(size);

    ImGui::SetNextWindowViewport(viewport->ID);



    ImGuiWindowFlags flags =

        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |

        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |

        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;



    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(30, 32, 36, 255));



    if (ImGui::Begin("##InfoBar", nullptr, flags)) {

        // Hacer clickeable toda la barra para enfocar consola.

        ImGui::InvisibleButton("##infobar_btn", ImVec2(ImGui::GetContentRegionAvail().x - 120.0f, ImGui::GetContentRegionAvail().y));

        if (ImGui::IsItemClicked()) ui.focusConsoleRequested = true;

        ImGui::SameLine();



        // Mensaje resumido

        const char* msg = ui.infoBarMessage.empty() ? "Listo" : ui.infoBarMessage.c_str();

        ImVec4 col = ImVec4(0.75f, 0.75f, 0.75f, 1.0f);

        if (ui.infoBarLevel == log::Level::Error) col = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);

        else if (ui.infoBarLevel == log::Level::Warn) col = ImVec4(0.95f, 0.80f, 0.25f, 1.0f);

        else if (ui.infoBarLevel == log::Level::Info && !ui.infoBarMessage.empty()) col = ImVec4(0.70f, 0.85f, 0.70f, 1.0f);



        // Truncar mensaje a una línea

        std::string shortMsg = msg;

        if (shortMsg.size() > 160) shortMsg = shortMsg.substr(0, 157) + "...";

        for (char& c : shortMsg) { if (c == '\n' || c == '\r') c = ' '; }



        ImGui::SetCursorPosX(8.0f);

        ImGui::SetCursorPosY(4.0f);

        ImGui::TextColored(col, "%s", shortMsg.c_str());



        // Contadores a la derecha

        char counts[64];

        std::snprintf(counts, sizeof(counts), "W:%u  E:%u", ui.consoleWarnCount, ui.consoleErrorCount);

        const float countsW = ImGui::CalcTextSize(counts).x;

        ImGui::SameLine(size.x - countsW - 12.0f);

        ImVec4 eCol = ui.consoleErrorCount > 0 ? ImVec4(0.95f,0.35f,0.35f,1.0f) : ImVec4(0.5f,0.5f,0.5f,1.0f);

        ImVec4 wCol = ui.consoleWarnCount > 0 ? ImVec4(0.95f,0.80f,0.25f,1.0f) : ImVec4(0.5f,0.5f,0.5f,1.0f);

        ImGui::TextColored(wCol, "W:%u", ui.consoleWarnCount);

        ImGui::SameLine();

        ImGui::TextColored(eCol, "E:%u", ui.consoleErrorCount);

    }

    ImGui::End();

    ImGui::PopStyleColor();

    ImGui::PopStyleVar(3);

}



void draw_dockspace() {

    const ImGuiViewport* viewport = ImGui::GetMainViewport();



    const ImVec2 dockPos = viewport->WorkPos;

    const ImVec2 dockSize(viewport->WorkSize.x, std::max(0.0f, viewport->WorkSize.y - kInfoBarHeight));



    ImGui::SetNextWindowPos(dockPos);

    ImGui::SetNextWindowSize(dockSize);

    ImGui::SetNextWindowViewport(viewport->ID);



    const ImGuiWindowFlags flags =

        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |

        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |

        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus |

        ImGuiWindowFlags_NoNavFocus;



    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));



    ImGui::Begin("##DockSpaceHost", nullptr, flags);

    ImGui::PopStyleVar(3);



    const ImGuiID dockspaceId = ImGui::GetID("KitsuDockSpace");

    if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr) {

        build_default_layout(dockspaceId, dockSize);

    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f));



    ImGui::End();

}



void draw_edit_menu(EditorUI& ui, Scene& scene) {

    if (!ImGui::BeginMenu("Editar")) {

        return;

    }



    const bool hasSelection = !scene.selection().empty();

    const bool singleSelection = scene.selection().size() == 1;

    const bool canEdit = !sandbox_locks_editing(ui);



    if (ImGui::MenuItem("Deshacer", "Ctrl+Z", false, canEdit && ui.canUndo)) {

        ui.undoRequested = true;

    }

    if (ImGui::MenuItem("Rehacer", "Ctrl+Y", false, canEdit && ui.canRedo)) {

        ui.redoRequested = true;

    }



    ImGui::Separator();



    if (ImGui::MenuItem("Copiar", "Ctrl+C", false, hasSelection)) {

        scene.copy_selection();

    }

    if (ImGui::MenuItem("Cortar", "Ctrl+X", false, hasSelection && canEdit)) {

        scene.cut_selection();

    }

    if (ImGui::MenuItem("Pegar", "Ctrl+V", false, scene.has_clipboard() && canEdit)) {

        scene.paste_clipboard();

    }

    if (ImGui::MenuItem("Duplicar", "Ctrl+D", false, hasSelection && canEdit)) {

        scene.duplicate_selection();

    }

    if (ImGui::MenuItem("Renombrar", "F2", false, singleSelection && canEdit)) {

        begin_rename(ui, scene.selection().front());

    }



    ImGui::Separator();



    if (ImGui::MenuItem("Eliminar", "Supr", false, hasSelection && canEdit)) {

        if (ui.scriptSystem && ui.inputState) {

            for (auto e : scene.selection()) {

                ui.scriptSystem->entity_destroyed(scene, e, *ui.inputState);

            }

        }

        scene.delete_selection();

    }



    ImGui::EndMenu();

}



void handle_shortcuts(EditorUI& ui, Scene& scene) {

    ImGuiIO& io = ImGui::GetIO();

    if (io.WantTextInput ||

        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) {

        return;

    }



    const bool hasSelection = !scene.selection().empty();

    const bool canEdit = !sandbox_locks_editing(ui);



    // View shortcuts (Blender-style numpad). Ctrl flips to the opposite side.

    if (ImGui::IsKeyPressed(ImGuiKey_Keypad5)) {

        ui.viewOrthoToggleRequest = true;

    }

    if (ImGui::IsKeyPressed(ImGuiKey_Keypad1)) {

        ui.viewSnapRequest = io.KeyCtrl ? 5 : 4;

    }

    if (ImGui::IsKeyPressed(ImGuiKey_Keypad3)) {

        ui.viewSnapRequest = io.KeyCtrl ? 1 : 0;

    }

    if (ImGui::IsKeyPressed(ImGuiKey_Keypad7)) {

        ui.viewSnapRequest = io.KeyCtrl ? 3 : 2;

    }

    if (io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_2)) {

        ui.view2DToggleRequest = true;

    }

    if (io.KeyShift && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) {

        ui.snapEnabled2D = !ui.snapEnabled2D;

    }



    if (io.KeyCtrl) {

        if (canEdit && ImGui::IsKeyPressed(ImGuiKey_Z)) {

            if (io.KeyShift) ui.redoRequested = true;

            else ui.undoRequested = true;

        }

        if (canEdit && ImGui::IsKeyPressed(ImGuiKey_Y)) {

            ui.redoRequested = true;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_N)) {

            ui.newSceneRequested = true;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_O)) {

            ui.openSceneRequested = true;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_S)) {

            if (io.KeyShift) ui.saveSceneAsRequested = true;

            else ui.saveSceneRequested = true;

        }

        if (hasSelection && ImGui::IsKeyPressed(ImGuiKey_C)) {

            scene.copy_selection();

        }

        if (canEdit && hasSelection && ImGui::IsKeyPressed(ImGuiKey_X)) {

            scene.cut_selection();

            ui.sceneDirty = true;

        }

        if (canEdit && scene.has_clipboard() && ImGui::IsKeyPressed(ImGuiKey_V)) {

            scene.paste_clipboard();

            ui.sceneDirty = true;

        }

        if (canEdit && hasSelection && ImGui::IsKeyPressed(ImGuiKey_D)) {

            scene.duplicate_selection();

            ui.sceneDirty = true;

        }

    }



    if (canEdit && hasSelection && ImGui::IsKeyPressed(ImGuiKey_Delete)) {

        if (ui.scriptSystem && ui.inputState) {

            for (auto e : scene.selection()) {

                ui.scriptSystem->entity_destroyed(scene, e, *ui.inputState);

            }

        }

        scene.delete_selection();

        ui.sceneDirty = true;

    }



    if (scene.selection().size() == 1 &&

        ImGui::IsKeyPressed(ImGuiKey_F2)) {

        begin_rename(ui, scene.selection().front());

    }



    // Unity-style tool shortcuts. W/E also fly the camera, so they are ignored

    // while RMB navigation is active.

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ui.gizmo.drag.active) {

        if (ImGui::IsKeyPressed(ImGuiKey_Q)) {

            ui.gizmo.tool = EditorTool::Select;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_W)) {

            ui.gizmo.tool = EditorTool::Move;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_E)) {

            ui.gizmo.tool = EditorTool::Rotate;

        }

        if (ImGui::IsKeyPressed(ImGuiKey_R)) {

            ui.gizmo.tool = EditorTool::Scale;

        }

    }

}



} // namespace




void editor_ui_push_console(EditorUI& ui, log::Level level, const std::string& text) {

    std::lock_guard<std::mutex> lock(ui.consoleMutex);

    ui.consolePending.push_back(ConsoleLine{level, text, 1});

}



void editor_ui_flush_console(EditorUI& ui) {

    std::vector<ConsoleLine> pending;

    {

        std::lock_guard<std::mutex> lock(ui.consoleMutex);

        pending.swap(ui.consolePending);

    }



    for (const ConsoleLine& line : pending) {

        // Contadores para infobar (contamos cada llegada, incluso si compactamos visualmente).

        if (line.level == log::Level::Error) ++ui.consoleErrorCount;

        else if (line.level == log::Level::Warn) ++ui.consoleWarnCount;



        // Último mensaje relevante para infobar.

        if (line.level == log::Level::Error ||

            line.level == log::Level::Warn ||

            ui.infoBarLevel == log::Level::Info) {

            ui.infoBarMessage = line.text;

            ui.infoBarLevel = line.level;

        } else if (ui.infoBarLevel != log::Level::Error && ui.infoBarLevel != log::Level::Warn) {

            ui.infoBarMessage = line.text;

            ui.infoBarLevel = line.level;

        }



        if (ui.consoleViewMode == ConsoleViewMode::Compact &&

            !ui.consoleLines.empty()) {

            ConsoleLine& last = ui.consoleLines.back();

            if (last.level == line.level && last.text == line.text) {

                last.count += 1;

                continue;

            }

        }

        ui.consoleLines.push_back(line);

        if (ui.consoleLines.size() > 2000) {

            ui.consoleLines.erase(ui.consoleLines.begin(),

                                  ui.consoleLines.begin() +

                                      (ui.consoleLines.size() - 2000));

        }

    }

}



bool editor_ui_init(EditorUI& ui, const Window& window) {

    (void)window;

    // Avoid assigning EditorUI (contains std::mutex). Reset fields explicitly.

    ui.showAbout = false;

    ui.quitRequested = false;

    ui.createPrimitiveRequested = -1;

    ui.createCameraRequested = false;

    ui.runtimeState = RuntimeState::Edit;

    ui.playRequested = ui.pauseRequested = ui.stopRequested = false;

    ui.buildRequested = ui.projectSettingsRequested = false;

    ui.lastClicked = ui.pendingSelect = ui.renaming = entt::null;

    ui.renameFocus = false;

    ui.componentOrder.clear();

    ui.componentOrderContext.clear();

    ui.draggingComponent.clear();

    ui.previewCamera = false;

    ui.previewCameraEntity = entt::null;

    ui.viewSnapRequest = -1;

    ui.viewOrthoToggleRequest = false;

    ui.view2DToggleRequest = false;

    ui.snapEnabled2D = true;

    ui.snapGridSize2D = 1.0f;

    ui.snapRotation2D = true;

    ui.snapRotationDegrees2D = 15.0f;

    ui.materialSelectedSlot = 0;

    ui.materialSaveAsRequest = false;

    ui.materialSaveAsLink = true;

    ui.materialSaveAsName[0] = '\0';

    ui.materialSaveAsData = MaterialData{};

    ui.materialSaveAsEntity = entt::null;

    ui.materialSaveAsSlot = 0;

    ui.assetRoot = std::filesystem::current_path();

    ui.assetCurrent = ui.assetRoot;

    ui.assetViewMode = AssetViewMode::Grid;

    ui.assetIconSize = 64.0f;

    ui.consoleLines.clear();

    {

        std::lock_guard<std::mutex> lock(ui.consoleMutex);

        ui.consolePending.clear();

    }

    ui.consoleErrorCount = 0;

    ui.consoleWarnCount = 0;

    ui.infoBarMessage.clear();

    ui.infoBarLevel = log::Level::Info;

    ui.focusConsoleRequested = false;

    ui.consoleViewMode = ConsoleViewMode::Compact;

    ui.consoleFontSize = 14.0f;

    ui.consoleAutoScroll = true;

    ui.consoleSelStart = ui.consoleSelEnd = -1;

    ui.gizmo = GizmoState{};

    ui.viewportSelectArmed = false;

    ui.viewportSelectStart = Vec2(0.0f);

    ui.viewportWidth = ui.viewportHeight = 0.0f;

    ui.viewportHovered = false;

    ui.showEngineSettings = false;

    {

        std::string err;

        engine_settings_load(ui.engineSettings, err);

        ui.engineSettingsLoaded = true;

        ui.engineSettingsDirty = false;

        ui.consoleFontSize = ui.engineSettings.appearance.consoleFontSize;

        ui.consoleAutoScroll = ui.engineSettings.editor.consoleAutoScroll;

        ui.assetIconSize = ui.engineSettings.editor.assetIconSize;

        ui.assetViewMode = ui.engineSettings.editor.assetBrowserGridDefault ? AssetViewMode::Grid : AssetViewMode::List;

    }

    return true;

}



void editor_ui_shutdown(EditorUI& ui) {

    icon_cache_shutdown(ui.icons);

    ui.consoleLines.clear();

    ui.consoleErrorCount = 0;

    ui.consoleWarnCount = 0;

    ui.infoBarMessage.clear();

    std::lock_guard<std::mutex> lock(ui.consoleMutex);

    ui.consolePending.clear();

}



void editor_ui_begin_frame(EditorUI& ui) {

    (void)ui;

    ImGui_ImplOpenGL3_NewFrame();

    ImGui_ImplSDL2_NewFrame();

    ImGui::NewFrame();

}



void editor_ui_draw(EditorUI& ui,

                    Scene& scene,

                    unsigned int viewportTexture,

                    unsigned int gameTexture,

                    const EditorCamera& camera) {

    ui.viewportHovered = false;



    if (ImGui::BeginMainMenuBar()) {

        if (ImGui::BeginMenu("Archivo")) {

            if (ImGui::MenuItem("Nueva escena", "Ctrl+N")) {

                ui.newSceneRequested = true;

            }

            if (ImGui::MenuItem("Abrir escena...", "Ctrl+O")) {

                ui.openSceneRequested = true;

            }

            ImGui::Separator();

            if (ImGui::MenuItem("Guardar escena", "Ctrl+S", false, !ui.scenePath.empty())) {

                ui.saveSceneRequested = true;

            }

            if (ImGui::MenuItem("Guardar escena como...", "Ctrl+Shift+S")) {

                ui.saveSceneAsRequested = true;

            }

            ImGui::Separator();

            if (ImGui::MenuItem("Salir", "Esc")) {

                ui.quitRequested = true;

            }

            ImGui::EndMenu();

        }



        draw_edit_menu(ui, scene);



        if (ImGui::BeginMenu("Vista")) {

            int snap = -1;

            if (ImGui::MenuItem("Frontal (+Z)", "Numpad 1", false, !camera.twoD)) {

                snap = 4;

            }

            if (ImGui::MenuItem("Trasera (-Z)", "Ctrl+Numpad 1", false, !camera.twoD)) {

                snap = 5;

            }

            if (ImGui::MenuItem("Derecha (+X)", "Numpad 3", false, !camera.twoD)) {

                snap = 0;

            }

            if (ImGui::MenuItem("Izquierda (-X)", "Ctrl+Numpad 3", false, !camera.twoD)) {

                snap = 1;

            }

            if (ImGui::MenuItem("Superior (+Y)", "Numpad 7", false, !camera.twoD)) {

                snap = 2;

            }

            if (ImGui::MenuItem("Inferior (-Y)", "Ctrl+Numpad 7", false, !camera.twoD)) {

                snap = 3;

            }

            ImGui::Separator();

            if (ImGui::MenuItem("Perspectiva / Ortografica",

                                "Numpad 5",

                                camera.projectionBlend > 0.5f,

                                !camera.twoD)) {

                ui.viewOrthoToggleRequest = true;

            }

            ImGui::Separator();

            ImGui::MenuItem("Límites del canvas",

                            nullptr,

                            &ui.showCanvasGuide,

                            camera.twoD);

            ImGui::MenuItem("Imán 2D (cuadrícula)",

                            "Shift+S",

                            &ui.snapEnabled2D,

                            camera.twoD);

            ImGui::EndMenu();

            if (snap >= 0) {

                ui.viewSnapRequest = snap;

            }

        }



        if (ImGui::BeginMenu("Proyecto")) {

            const bool isEdit = ui.runtimeState == RuntimeState::Edit;

            const bool isPlaying = ui.runtimeState == RuntimeState::Playing;

            const bool isPaused = ui.runtimeState == RuntimeState::Paused;



            if (ImGui::MenuItem("Run / Play", "F5", false, isEdit)) {

                ui.playRequested = true;

            }

            if (ImGui::MenuItem("Pausar", nullptr, false, isPlaying)) {

                ui.pauseRequested = true;

            }

            if (ImGui::MenuItem("Reanudar", nullptr, false, isPaused)) {

                ui.playRequested = true;

            }

            if (ImGui::MenuItem("Detener", "F5", false, !isEdit)) {

                ui.stopRequested = true;

            }

            ImGui::Separator();

            if (ImGui::MenuItem("Build Settings...", nullptr, false, true)) {

                ui.showBuildSettings = true;

            }

            if (ImGui::MenuItem("Build / Export", nullptr, false, true)) {

                ui.showBuildSettings = true;

                ui.buildExportRequested = true;

            }

            ImGui::Separator();

            if (ImGui::MenuItem("Configuración del proyecto", nullptr, false, true)) {

                ui.projectSettingsRequested = true;

            }

            if (ImGui::MenuItem("Preferencias del motor...", nullptr, false, true)) {

                ui.showEngineSettings = true;

                ui.engineSettingsDirty = false;

            }

            ImGui::EndMenu();

        }



        if (ImGui::BeginMenu("Crear")) {

            if (ImGui::MenuItem("Vacío")) ui.createEmptyRequested = true;

            if (ImGui::BeginMenu("Objeto 3D")) {

                if (ImGui::MenuItem("Cubo"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Cube;

                if (ImGui::MenuItem("Esfera"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Sphere;

                if (ImGui::MenuItem("Plano"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Plane;

                if (ImGui::MenuItem("Cilindro"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Cylinder;

                if (ImGui::MenuItem("Cono"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Cone;

                if (ImGui::MenuItem("Cápsula"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Capsule;

                if (ImGui::MenuItem("Toro"))

                    ui.createPrimitiveRequested = (int)PrimitiveMesh::Torus;

                if (ImGui::MenuItem("Vacío")) ui.createEmptyRequested = true;

                ImGui::EndMenu();

            }

            if (ImGui::BeginMenu("Luz")) {

                if (ImGui::MenuItem("Direccional")) ui.createLightDirRequested = true;

                if (ImGui::MenuItem("Puntual")) ui.createLightPointRequested = true;

                if (ImGui::MenuItem("Spot")) ui.createLightSpotRequested = true;

                ImGui::EndMenu();

            }

            if (ImGui::BeginMenu("Objeto 2D")) {

                if (ImGui::MenuItem("Sprite")) ui.createSpriteRequested = true;

                if (ImGui::MenuItem("Cámara 2D")) ui.create2DCameraRequested = true;

                if (ImGui::MenuItem("Vacío")) ui.createEmptyRequested = true;

                ImGui::EndMenu();

            }

            if (ImGui::BeginMenu("UI")) {

                if (ImGui::MenuItem("Canvas")) ui.createCanvasRequested = true;

                if (ImGui::MenuItem("UIPanel")) ui.createUIPanelRequested = true;

                if (ImGui::MenuItem("UI Image")) ui.createUIImageRequested = true;

                if (ImGui::MenuItem("UI Label")) ui.createUILabelRequested = true;

                if (ImGui::BeginMenu("Contenedor")) {

                    if (ImGui::MenuItem("HBox (horizontal)")) ui.createUILayoutRequested = 0;

                    if (ImGui::MenuItem("VBox (vertical)")) ui.createUILayoutRequested = 1;

                    if (ImGui::MenuItem("Grid (cuadricula)")) ui.createUILayoutRequested = 2;

                    if (ImGui::MenuItem("Margin (margen)")) ui.createUILayoutRequested = 3;

                    ImGui::EndMenu();

                }

                if (ImGui::BeginMenu("Controles")) {

                    if (ImGui::MenuItem("Boton")) ui.createUIControlRequested = 0;

                    if (ImGui::MenuItem("Checkbox")) ui.createUIControlRequested = 1;

                    if (ImGui::MenuItem("Toggle")) ui.createUIControlRequested = 2;

                    if (ImGui::MenuItem("Slider")) ui.createUIControlRequested = 3;

                    if (ImGui::MenuItem("Progress Bar")) ui.createUIControlRequested = 4;

                    if (ImGui::MenuItem("Input Field")) ui.createUIAdvancedRequested = 1;

                    if (ImGui::MenuItem("Dropdown")) ui.createUIAdvancedRequested = 2;

                    if (ImGui::MenuItem("Pestañas")) ui.createUIAdvancedRequested = 3;

                    if (ImGui::MenuItem("Radio Group")) ui.createUIAdvancedRequested = 4;

                    ImGui::EndMenu();

                }

                if (ImGui::MenuItem("Scroll View")) ui.createUIAdvancedRequested = 0;

                ImGui::EndMenu();

            }

            if (ImGui::MenuItem("Cámara")) {

                ui.createCameraRequested = true;

            }

            ImGui::EndMenu();

        }



        if (ImGui::BeginMenu("Ayuda")) {

            if (ImGui::MenuItem("Acerca de KitsuEngine")) {

                ui.showAbout = true;

            }

            ImGui::EndMenu();

        }



        // Runtime status indicator on the right.

        const char* status = "Edit";

        ImVec4 statusColor = ImVec4(0.7f, 0.7f, 0.7f, 1.0f);

        if (ui.runtimeState == RuntimeState::Playing) {

            status = "Playing";

            statusColor = ImVec4(0.3f, 0.9f, 0.4f, 1.0f);

        } else if (ui.runtimeState == RuntimeState::Paused) {

            status = "Paused";

            statusColor = ImVec4(0.95f, 0.8f, 0.25f, 1.0f);

        }

        const float statusWidth = ImGui::CalcTextSize(status).x + 24.0f;

        ImGui::SameLine(ImGui::GetWindowWidth() - statusWidth);

        ImGui::TextColored(statusColor, "%s", status);



        ImGui::EndMainMenuBar();

    }



    handle_shortcuts(ui, scene);



    if (ui.createPrimitiveRequested >= 0) {

        const int requested = std::clamp(ui.createPrimitiveRequested, 0,

                                         (int)PrimitiveMesh::Count - 1);

        const PrimitiveMesh primitive = (PrimitiveMesh)requested;

        const Vec3 position = primitive == PrimitiveMesh::Plane

                                  ? Vec3(0.0f, 0.0f, 0.0f)

                                  : Vec3(0.0f, 0.5f, 0.0f);

        scene.create_primitive(primitive, position);

        ui.createPrimitiveRequested = -1;

        ui.sceneDirty = true;

    }

    if (ui.createCameraRequested) {

        ui.createCameraRequested = false;

        scene.create_camera();

        ui.sceneDirty = true;

    }

    if (ui.createSpriteRequested) {

        ui.createSpriteRequested = false;

        const Vec3 position = camera.twoD

                                  ? Vec3(camera.pivot.x, camera.pivot.y, 0.0f)

                                  : Vec3(0.0f);

        scene.create_sprite(std::string(),

                            snap_world_position_2d(ui, camera, position));

        ui.sceneDirty = true;

    }

    if (ui.create2DCameraRequested) {

        ui.create2DCameraRequested = false;

        const entt::entity camEntity = scene.create_camera(Vec3(0.0f, 0.0f, 10.0f));

        if (auto* cam = scene.registry().try_get<CameraComponent>(camEntity)) {

            cam->orthographic = true;

            cam->orthoSize = 5.0f;

        }

        ui.sceneDirty = true;

    }

    if (ui.createLightDirRequested) {

        ui.createLightDirRequested = false;

        scene.create_light(LightType::Directional);

        ui.sceneDirty = true;

    }

    if (ui.createLightPointRequested) {

        ui.createLightPointRequested = false;

        scene.create_light(LightType::Point);

        ui.sceneDirty = true;

    }

    if (ui.createLightSpotRequested) {

        ui.createLightSpotRequested = false;

        scene.create_light(LightType::Spot);

        ui.sceneDirty = true;

    }

    if (ui.createEmptyRequested) {

        ui.createEmptyRequested = false;

        const Vec3 position = camera.twoD

                                  ? Vec3(camera.pivot.x, camera.pivot.y, 0.0f)

                                  : Vec3(0.0f);

        scene.create_empty(camera.twoD

                               ? snap_world_position_2d(ui, camera, position)

                               : position);

        ui.sceneDirty = true;

    }

    if (ui.createCanvasRequested) {

        ui.createCanvasRequested = false;

        const entt::entity canvasEntity = scene.create_canvas();

        if (CanvasComponent* canvas =

                scene.registry().try_get<CanvasComponent>(canvasEntity)) {

            canvas->referenceResolution =

                Vec2((f32)std::max(ui.projectSettings.window.width, 1),

                     (f32)std::max(ui.projectSettings.window.height, 1));

        }

        ui.sceneDirty = true;

    }

    if (ui.createUIPanelRequested) {

        ui.createUIPanelRequested = false;

        scene.create_ui_panel();

        ui.sceneDirty = true;

    }

    if (ui.createUIImageRequested) {

        ui.createUIImageRequested = false;

        scene.create_ui_image();

        ui.sceneDirty = true;

    }

    if (ui.createUILabelRequested) {

        ui.createUILabelRequested = false;

        scene.create_ui_label();

        ui.sceneDirty = true;

    }

    if (ui.createUILayoutRequested >= 0) {
        const int layoutType = ui.createUILayoutRequested;

        ui.createUILayoutRequested = -1;

        const entt::entity container = scene.create_ui_panel();

        if (LayoutGroup* group = scene.registry().try_get<LayoutGroup>(container)) {

            group->type = (LayoutGroupType)layoutType;

        } else {

            auto& g = scene.registry().emplace<LayoutGroup>(container);

            g.type = (LayoutGroupType)layoutType;

        }

        ui.sceneDirty = true;

    }

    if (ui.createUIControlRequested >= 0) {
        const int kind = ui.createUIControlRequested;
        ui.createUIControlRequested = -1;
        entt::registry& reg = scene.registry();
        entt::entity widget = entt::null;
        switch (kind) {
        case 0:
            widget = scene.create_ui_widget("UIButton", Vec2(160.0f, 40.0f));
            reg.emplace<UIButton>(widget);
            break;
        case 1:
            widget = scene.create_ui_widget("UICheckbox", Vec2(200.0f, 24.0f));
            reg.emplace<UICheckbox>(widget);
            break;
        case 2:
            widget = scene.create_ui_widget("UIToggle", Vec2(52.0f, 28.0f));
            reg.emplace<UIToggle>(widget);
            break;
        case 3:
            widget = scene.create_ui_widget("UISlider", Vec2(220.0f, 24.0f));
            reg.emplace<UISlider>(widget);
            break;
        case 4:
            widget = scene.create_ui_widget("UIProgressBar", Vec2(220.0f, 20.0f));
            reg.emplace<UIProgressBar>(widget);
            break;
        default:
            break;
        }
        ui.sceneDirty = true;
    }

    if (ui.createUIAdvancedRequested >= 0) {
        const int kind = ui.createUIAdvancedRequested;
        ui.createUIAdvancedRequested = -1;
        entt::registry& reg = scene.registry();
        entt::entity widget = entt::null;
        switch (kind) {
        case 0:
            widget = scene.create_ui_widget("UIScrollView", Vec2(320.0f, 220.0f));
            reg.emplace<UIScrollView>(widget);
            reg.emplace<UIMask>(widget);
            break;
        case 1:
            widget = scene.create_ui_widget("UIInputField", Vec2(240.0f, 34.0f));
            reg.emplace<UIInputField>(widget);
            break;
        case 2:
            widget = scene.create_ui_widget("UIDropdown", Vec2(200.0f, 32.0f));
            reg.emplace<UIDropdown>(widget);
            break;
        case 3:
            widget = scene.create_ui_widget("UITabBar", Vec2(320.0f, 34.0f));
            reg.emplace<UITabBar>(widget);
            break;
        case 4:
            widget = scene.create_ui_widget("UIRadioGroup", Vec2(260.0f, 24.0f));
            reg.emplace<UIRadioGroup>(widget);
            break;
        default:
            break;
        }
        ui.sceneDirty = true;
    }

    draw_dockspace();

    draw_info_bar(ui);



    if (ui.focusConsoleRequested) {

        ImGui::SetWindowFocus("Consola");

        ui.focusConsoleRequested = false;

    }



    if (ui.focusWindow) {

        ImGui::SetWindowFocus(ui.focusWindow);

        ui.focusWindow = nullptr;

    }



    draw_viewport(ui, scene, viewportTexture, camera);

    draw_game_view(ui, scene, gameTexture);

    draw_hierarchy(scene, ui);

    draw_properties(scene, ui);

    draw_material_save_as_popup(ui, scene);

    draw_asset_browser(ui);



    // Asset browser "Crear sprite en la escena" request (same frame).

    if (!ui.createSpriteFromAssetPath.empty()) {

        const std::string texturePath =

            ui.createSpriteFromAssetPath.generic_string();

        if (is_texture_path(texturePath)) {

            const Vec3 position = camera.twoD

                                      ? Vec3(camera.pivot.x, camera.pivot.y, 0.0f)

                                      : Vec3(0.0f);

            scene.create_sprite(texturePath,

                                snap_world_position_2d(ui, camera, position));

            ui.sceneDirty = true;

        }

        ui.createSpriteFromAssetPath.clear();

    }



    draw_console(ui);

    draw_build_settings(ui, ui.assetRoot);

    draw_project_settings(ui, ui.assetRoot);

    draw_engine_settings(ui);



    if (ui.showAbout) {

        ImGui::OpenPopup("Acerca de KitsuEngine");

        ui.showAbout = false;

    }



    if (ImGui::BeginPopupModal(

            "Acerca de KitsuEngine", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {

        ImGui::TextUnformatted("KitsuEngine 0.1.0");

        ImGui::TextDisabled("SDL2 + OpenGL 3.3 + EnTT + Dear ImGui");

        ImGui::Separator();

        if (ImGui::Button("Cerrar", ImVec2(120.0f, 0.0f)) ||

            ImGui::IsKeyPressed(ImGuiKey_Escape)) {

            ImGui::CloseCurrentPopup();

        }

        ImGui::EndPopup();

    }

}



void editor_ui_end_frame(EditorUI& ui) {

    (void)ui;

    ImGui::Render();

}



bool editor_ui_wants_mouse(const EditorUI& ui) {

    (void)ui;

    return ImGui::GetIO().WantCaptureMouse;

}





bool editor_ui_wants_keyboard(const EditorUI& ui) {

    (void)ui;

    return ImGui::GetIO().WantCaptureKeyboard ||

           ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);

}



void editor_ui_process_event(const SDL_Event& event, void* userData) {

    (void)userData;

    ImGui_ImplSDL2_ProcessEvent(&event);

}



} // namespace kitsu
