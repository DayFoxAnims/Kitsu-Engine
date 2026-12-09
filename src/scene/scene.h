#pragma once

#include "core/uuid.h"
#include "scene/components.h"

#include <entt/entt.hpp>

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kitsu {

// Serializable-ish copy of an entity used by copy/paste and duplicate.
struct EntitySnapshot {
    UUID source;
    std::string name;
    Transform transform;
    Visibility visibility;
    MeshRenderer mesh;
    bool hasMesh = false;
    MaterialComponent material;
    bool hasMaterial = false;
    SpriteRenderer sprite;
    bool hasSprite = false;
    CameraComponent camera;
    bool hasCamera = false;
    LightComponent light;
    bool hasLight = false;
    ScriptComponent script;
    bool hasScript = false;
    CanvasComponent canvas;
    bool hasCanvas = false;
    RectTransform rectTransform;
    bool hasRectTransform = false;
    UIPanel uiPanel;
    bool hasUIPanel = false;
    UIImage uiImage;
    bool hasUIImage = false;
    UILabel uiLabel;
    bool hasUILabel = false;
    UIMask uiMask;
    bool hasUIMask = false;
    LayoutGroup layoutGroup;
    bool hasLayoutGroup = false;
    UUID parent;
};

class Scene {
public:
    // `hierarchyOrder` < 0 allocates a new stable order at the end.
    entt::entity create_entity(std::string_view name, int hierarchyOrder = -1);
    entt::entity create_cube(const Vec3& position = Vec3(0.0f, 0.5f, 0.0f));
    entt::entity create_primitive(
        PrimitiveMesh primitive,
        const Vec3& position = Vec3(0.0f, 0.5f, 0.0f));
    entt::entity create_camera(const Vec3& position = Vec3(0.0f, 2.0f, 5.0f));
    entt::entity create_light(LightType type, const Vec3& position = Vec3(0.0f, 3.0f, 0.0f));
    entt::entity create_sprite(const std::string& texturePath = std::string(),
                               const Vec3& position = Vec3(0.0f));
    // Transform-only entity, usable in 2D and 3D.
    entt::entity create_empty(const Vec3& position = Vec3(0.0f));
    // Canvas root (Canvas + RectTransform).
    entt::entity create_canvas();
    // UIPanel parented to the selected canvas when possible.
    entt::entity create_ui_panel();
    // UI image / label parented to the selected canvas when possible.
    entt::entity create_ui_image();
    entt::entity create_ui_label();
    // Generic UI widget: parents to the selected Canvas (creating a root one
    // if needed), adds a RectTransform and selects the entity.
    entt::entity create_ui_widget(std::string_view name, const Vec2& size);

    void destroy_entity(entt::entity entity);
    entt::entity find_by_uuid(const UUID& id) const;
    entt::entity find_by_name(std::string_view name) const;
    std::vector<entt::entity> find_all_by_name(std::string_view name) const;

    // Editor selection (multi). Keeps EditorInfo::selected in sync.
    void select_only(entt::entity entity);
    void toggle_selection(entt::entity entity);
    void set_selection(const std::vector<entt::entity>& entities);
    void clear_selection();
    bool is_selected(entt::entity entity) const;
    const std::vector<entt::entity>& selection() const { return selection_; }

    // Reparenting. parent == entt::null detaches the entity. World transform is
    // preserved and cycles are rejected.
    bool reparent(entt::entity child, entt::entity parent);
    // Links an entity to a parent WITHOUT modifying its local Transform. Use
    // this when the local transform is already relative to the parent (scene
    // loading, paste/duplicate). parent == entt::null detaches the entity.
    bool set_parent_local(entt::entity child, entt::entity parent);
    bool is_ancestor(entt::entity ancestor, entt::entity entity) const;

    // Clipboard / editing operations.
    void copy_selection();
    void cut_selection();
    void paste_clipboard();
    void duplicate_selection();
    void delete_selection();
    bool has_clipboard() const { return !clipboard_.empty(); }

    // Recomputes cached world matrices. Hierarchy support comes later.
    void update_world_transforms();

    // Rebuilds internal UUID->entity map from ID components. Call after manual
    // ID changes (e.g. scene deserialization).
    void rebuild_uuid_map();

    // Devuelve la cámara con primary=true, o entt::null si no hay.
    entt::entity primary_camera() const;
    // Marca `entity` como primaria y desmarca el resto.
    void set_primary_camera(entt::entity entity);

    entt::registry& registry() { return registry_; }
    const entt::registry& registry() const { return registry_; }

private:
    std::vector<EntitySnapshot> snapshot_selection() const;
    void paste_snapshots(const std::vector<EntitySnapshot>& snapshots);

    entt::registry registry_;
    std::unordered_map<UUID, entt::entity, UUIDHash> uuids_;
    std::vector<entt::entity> selection_;
    std::vector<EntitySnapshot> clipboard_;
    u32 primitiveCounts_[(size_t)PrimitiveMesh::Count] = {};
    int nextHierarchyOrder_ = 0;
};

} // namespace kitsu
