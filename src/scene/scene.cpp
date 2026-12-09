#include "scene/scene.h"

#include "core/log.h"
#include "scene/ui_theme.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <limits>
#include <string>

namespace kitsu {
namespace {

void update_world_recursive(entt::registry& registry,
                            entt::entity entity,
                            const Mat4& parentMatrix) {
    const Transform* transform = registry.try_get<Transform>(entity);
    if (transform == nullptr) {
        return;
    }

    const bool isCamera = registry.any_of<CameraComponent>(entity);
    const Mat4 local = isCamera ? transform->local_matrix_no_scale()
                                : transform->local_matrix();
    Mat4 world = parentMatrix * local;

    if (isCamera) {
        // Cameras ignore scale completely, including inherited scale.
        const Vec3 pos(world[3]);
        Vec3 x(world[0]);
        Vec3 y(world[1]);
        Vec3 z(world[2]);
        const f32 lx = glm::length(x);
        const f32 ly = glm::length(y);
        const f32 lz = glm::length(z);
        if (lx > 0.000001f) x /= lx;
        if (ly > 0.000001f) y /= ly;
        if (lz > 0.000001f) z /= lz;
        world = Mat4(1.0f);
        world[0] = Vec4(x, 0.0f);
        world[1] = Vec4(y, 0.0f);
        world[2] = Vec4(z, 0.0f);
        world[3] = Vec4(pos, 1.0f);
    }

    if (WorldTransform* worldTransform = registry.try_get<WorldTransform>(entity)) {
        worldTransform->matrix = world;
    }

    const Hierarchy* hierarchy = registry.try_get<Hierarchy>(entity);
    if (hierarchy == nullptr) {
        return;
    }

    for (entt::entity child : hierarchy->children) {
        if (registry.valid(child)) {
            update_world_recursive(registry, child, world);
        }
    }
}

// Extracts TRS from a matrix produced by Transform::local_matrix().
void decompose_local(const Mat4& matrix, Transform& transform) {
    transform.position = Vec3(matrix[3]);

    Vec3 axisX(matrix[0]);
    Vec3 axisY(matrix[1]);
    Vec3 axisZ(matrix[2]);

    transform.scale = Vec3(glm::length(axisX), glm::length(axisY), glm::length(axisZ));

    if (transform.scale.x > 0.000001f) {
        axisX /= transform.scale.x;
    }
    if (transform.scale.y > 0.000001f) {
        axisY /= transform.scale.y;
    }
    if (transform.scale.z > 0.000001f) {
        axisZ /= transform.scale.z;
    }

    const Mat3 rotationMatrix(axisX, axisY, axisZ);
    transform.rotation = glm::normalize(glm::quat_cast(rotationMatrix));
}

} // namespace

Mat4 Transform::local_matrix() const {
    Mat4 matrix = glm::translate(Mat4(1.0f), position);
    matrix *= glm::mat4_cast(rotation);
    return glm::scale(matrix, scale);
}

Mat4 Transform::local_matrix_no_scale() const {
    Mat4 matrix = glm::translate(Mat4(1.0f), position);
    matrix *= glm::mat4_cast(rotation);
    return matrix;
}

Mat4 sprite_model_matrix(const Mat4& world, const SpriteRenderer& sprite) {
    const Vec2 size(glm::max(sprite.size.x, 0.000001f),
                    glm::max(sprite.size.y, 0.000001f));
    const Vec2 pivot(glm::clamp(sprite.pivot.x, 0.0f, 1.0f),
                     glm::clamp(sprite.pivot.y, 0.0f, 1.0f));
    Mat4 local = glm::translate(
        Mat4(1.0f),
        Vec3((0.5f - pivot.x) * size.x, (0.5f - pivot.y) * size.y, 0.0f));
    local = glm::scale(local, Vec3(sprite.flipX ? -size.x : size.x,
                                   sprite.flipY ? -size.y : size.y, 1.0f));
    return world * local;
}

entt::entity Scene::create_entity(std::string_view name, int hierarchyOrder) {
    const entt::entity entity = registry_.create();
    const UUID id = uuid_generate();

    const int order = hierarchyOrder >= 0 ? hierarchyOrder : nextHierarchyOrder_++;
    if (order >= nextHierarchyOrder_) nextHierarchyOrder_ = order + 1;

    registry_.emplace<ID>(entity, ID{id});
    registry_.emplace<Name>(entity, Name{std::string(name)});
    registry_.emplace<Transform>(entity);
    registry_.emplace<WorldTransform>(entity);
    registry_.emplace<Hierarchy>(entity, Hierarchy{entt::null, {}, order});
    registry_.emplace<Visibility>(entity);
    registry_.emplace<EditorInfo>(entity);

    uuids_.emplace(id, entity);
    return entity;
}

entt::entity Scene::create_cube(const Vec3& position) {
    return create_primitive(PrimitiveMesh::Cube, position);
}

entt::entity Scene::create_primitive(PrimitiveMesh primitive,
                                     const Vec3& position) {
    static const char* kNames[] = {
        "Cubo", "Esfera", "Plano", "Cilindro", "Cono", "Cápsula", "Toro",
    };
    const u32 index = (u32)primitive;
    const u32 safeIndex = index < (u32)PrimitiveMesh::Count
                              ? index
                              : (u32)PrimitiveMesh::Cube;
    const char* baseName = kNames[safeIndex];
    const u32 count = primitiveCounts_[safeIndex]++;
    const std::string name = count == 0
                                 ? std::string(baseName)
                                 : baseName + std::string(" (") +
                                       std::to_string(count) + ")";

    const entt::entity entity = create_entity(name);

    registry_.get<Transform>(entity).position = position;
    MeshRenderer mesh;
    mesh.primitive = (PrimitiveMesh)safeIndex;
    registry_.emplace<MeshRenderer>(entity, mesh);
    select_only(entity);

    const UUID id = registry_.get<ID>(entity).value;
    log::info("Objeto creado: %s | UUID %s | entidad %u",
              name.c_str(),
              uuid_to_string(id).c_str(),
              (unsigned)entt::to_integral(entity));
    return entity;
}

entt::entity Scene::create_camera(const Vec3& position) {
    const entt::entity entity = create_entity("Cámara");

    registry_.get<Transform>(entity).position = position;
    auto& cam = registry_.emplace<CameraComponent>(entity);
    // Si no hay otra cámara primaria, esta lo es.
    bool hasPrimary = false;
    auto camView = registry_.view<CameraComponent>();
    for (auto [e, c] : camView.each()) {
        if (e != entity && c.primary) { hasPrimary = true; break; }
    }
    cam.primary = !hasPrimary;
    select_only(entity);

    const UUID id = registry_.get<ID>(entity).value;
    log::info("Cámara creada: UUID %s | entidad %u",
              uuid_to_string(id).c_str(),
              (unsigned)entt::to_integral(entity));
    return entity;
}

entt::entity Scene::create_sprite(const std::string& texturePath,
                                  const Vec3& position) {
    const std::string baseName =
        texturePath.empty()
            ? std::string("Sprite")
            : std::filesystem::path(texturePath).stem().string();
    const std::string name = baseName.empty() ? std::string("Sprite") : baseName;
    const entt::entity entity = create_entity(name);

    registry_.get<Transform>(entity).position = position;
    auto& sprite = registry_.emplace<SpriteRenderer>(entity);
    sprite.texturePath = texturePath;
    select_only(entity);

    log::info("Sprite creado: %s | entidad %u",
              name.c_str(), (unsigned)entt::to_integral(entity));
    return entity;
}

entt::entity Scene::create_empty(const Vec3& position) {
    const entt::entity entity = create_entity("Vacío");
    registry_.get<Transform>(entity).position = position;
    select_only(entity);
    return entity;
}

entt::entity Scene::create_canvas() {
    const entt::entity entity = create_entity("Canvas");
    registry_.emplace<CanvasComponent>(entity);
    registry_.emplace<RectTransform>(entity);
    select_only(entity);
    return entity;
}

entt::entity Scene::create_ui_widget(std::string_view name, const Vec2& size) {
    entt::entity parent = entt::null;
    for (entt::entity selected : selection_) {
        if (registry_.valid(selected) &&
            registry_.any_of<RectTransform>(selected)) {
            parent = selected;
            break;
        }
    }

    // UI elements are only valid as children of a Canvas. When the user did
    // not pick one, create a root canvas so the widget gets a canvas space to
    // be relative to (overflow beyond the canvas bounds is allowed).
    if (parent == entt::null) {
        parent = create_canvas();
    }

    const entt::entity entity = create_entity(name);
    registry_.emplace<RectTransform>(entity);
    set_parent_local(entity, parent);
    RectTransform& rect = registry_.get<RectTransform>(entity);
    rect.anchorMin = Vec2(0.5f, 0.5f);
    rect.anchorMax = Vec2(0.5f, 0.5f);
    rect.anchoredPosition = Vec2(0.0f, 0.0f);
    rect.sizeDelta = size;

    select_only(entity);
    return entity;
}

entt::entity Scene::create_ui_panel() {
    const entt::entity entity = create_ui_widget("UIPanel", Vec2(400.0f, 240.0f));
    auto& panel = registry_.emplace<UIPanel>(entity);
    panel.background.tint = Vec4(0.16f, 0.17f, 0.20f, 1.0f);
    panel.cornerRadius = 8.0f;
    panel.borderWidth = 1.0f;
    panel.borderColor = Vec4(0.2f, 0.22f, 0.27f, 1.0f);
    panel.shadowOffset = Vec2(0.0f, -2.0f);
    panel.shadowBlur = 6.0f;
    panel.shadowColor = Vec4(0.0f, 0.0f, 0.0f, 0.35f);
    return entity;
}

entt::entity Scene::create_ui_image() {
    const entt::entity entity = create_ui_widget("UIImage", Vec2(128.0f, 128.0f));
    auto& image = registry_.emplace<UIImage>(entity);
    const UITheme& theme = ui_theme_default();
    image.sprite.tint = theme.surfaceRaised;
    return entity;
}

entt::entity Scene::create_ui_label() {
    const entt::entity entity = create_ui_widget("UILabel", Vec2(240.0f, 40.0f));
    auto& label = registry_.emplace<UILabel>(entity);
    const UITheme& theme = ui_theme_default();
    label.text.text = "Label";
    label.text.fontSize = 20.0f;
    label.text.color = theme.text;
    return entity;
}

entt::entity Scene::create_light(LightType type, const Vec3& position) {    const char* baseName = "Luz Direccional";
    if (type == LightType::Point) baseName = "Luz Puntual";
    else if (type == LightType::Spot) baseName = "Luz Spot";

    const entt::entity entity = create_entity(baseName);
    registry_.get<Transform>(entity).position = position;
    auto& l = registry_.emplace<LightComponent>(entity);
    l.type = type;
    if (type == LightType::Directional) {
        registry_.get<Transform>(entity).rotation =
            glm::quatLookAt(glm::normalize(Vec3(-0.35f, -1.0f, -0.25f)), Vec3(0,1,0));
    } else if (type == LightType::Point) {
        l.range = 12.0f;
    } else {
        l.range = 15.0f;
        l.spotInner = glm::radians(25.0f);
        l.spotOuter = glm::radians(35.0f);
    }
    select_only(entity);
    return entity;
}

void Scene::destroy_entity(entt::entity entity) {
    if (!registry_.valid(entity)) {
        return;
    }

    if (const ID* id = registry_.try_get<ID>(entity)) {
        uuids_.erase(id->value);
    }

    // Remove this entity from its parent's child list.
    if (const Hierarchy* hierarchy = registry_.try_get<Hierarchy>(entity)) {
        if (hierarchy->parent != entt::null) {
            if (Hierarchy* parentHierarchy =
                    registry_.try_get<Hierarchy>(hierarchy->parent)) {
                parentHierarchy->children.erase(
                    std::remove(parentHierarchy->children.begin(),
                                parentHierarchy->children.end(),
                                entity),
                    parentHierarchy->children.end());
            }
        }
    }

    // Detach children so they do not keep a dangling parent.
    if (Hierarchy* hierarchy = registry_.try_get<Hierarchy>(entity)) {
        for (entt::entity child : hierarchy->children) {
            if (Hierarchy* childHierarchy = registry_.try_get<Hierarchy>(child)) {
                childHierarchy->parent = entt::null;
            }
        }
        hierarchy->children.clear();
    }

    const auto it = std::find(selection_.begin(), selection_.end(), entity);
    if (it != selection_.end()) {
        selection_.erase(it);
    }

    registry_.destroy(entity);
}

void Scene::select_only(entt::entity entity) {
    std::vector<entt::entity> entities;
    if (registry_.valid(entity)) {
        entities.push_back(entity);
    }
    set_selection(entities);
}

std::vector<EntitySnapshot> Scene::snapshot_selection() const {
    std::vector<EntitySnapshot> snapshots;
    snapshots.reserve(selection_.size());

    // Copy/paste and duplicate must preserve the visible hierarchy order, not
    // the order in which entities were clicked in the editor.
    std::vector<entt::entity> ordered = selection_;
    const auto order_of = [&](entt::entity entity) {
        const Hierarchy* hierarchy = registry_.try_get<Hierarchy>(entity);
        return hierarchy != nullptr ? hierarchy->order
                                    : std::numeric_limits<int>::max();
    };
    std::sort(ordered.begin(), ordered.end(),
              [&](entt::entity left, entt::entity right) {
                  const int leftOrder = order_of(left);
                  const int rightOrder = order_of(right);
                  if (leftOrder != rightOrder) return leftOrder < rightOrder;
                  return entt::to_integral(left) < entt::to_integral(right);
              });

    for (entt::entity entity : ordered) {
        EntitySnapshot snapshot;

        if (const Name* name = registry_.try_get<Name>(entity)) {
            snapshot.name = name->value;
        }
        if (const ID* id = registry_.try_get<ID>(entity)) {
            snapshot.source = id->value;
        }
        if (const Transform* transform = registry_.try_get<Transform>(entity)) {
            snapshot.transform = *transform;
        }
        if (const Visibility* visibility = registry_.try_get<Visibility>(entity)) {
            snapshot.visibility = *visibility;
        }
        if (const MeshRenderer* mesh = registry_.try_get<MeshRenderer>(entity)) {
            snapshot.mesh = *mesh;
            snapshot.hasMesh = true;
        }
        if (const MaterialComponent* mat = registry_.try_get<MaterialComponent>(entity)) {
            snapshot.material = *mat;
            snapshot.hasMaterial = true;
        }
        if (const SpriteRenderer* sprite = registry_.try_get<SpriteRenderer>(entity)) {
            snapshot.sprite = *sprite;
            snapshot.hasSprite = true;
        }
        if (const CameraComponent* camera =
                registry_.try_get<CameraComponent>(entity)) {
            snapshot.camera = *camera;
            snapshot.hasCamera = true;
        }
        if (const LightComponent* light = registry_.try_get<LightComponent>(entity)) {
            snapshot.light = *light;
            snapshot.hasLight = true;
        }
        if (const ScriptComponent* script = registry_.try_get<ScriptComponent>(entity)) {
            snapshot.script = *script;
            snapshot.hasScript = true;
        }
        if (const CanvasComponent* canvas = registry_.try_get<CanvasComponent>(entity)) {
            snapshot.canvas = *canvas;
            snapshot.hasCanvas = true;
        }
        if (const RectTransform* rect = registry_.try_get<RectTransform>(entity)) {
            snapshot.rectTransform = *rect;
            snapshot.hasRectTransform = true;
        }
        if (const UIPanel* panel = registry_.try_get<UIPanel>(entity)) {
            snapshot.uiPanel = *panel;
            snapshot.hasUIPanel = true;
        }
        if (const UIImage* image = registry_.try_get<UIImage>(entity)) {
            snapshot.uiImage = *image;
            snapshot.hasUIImage = true;
        }
        if (const UILabel* label = registry_.try_get<UILabel>(entity)) {
            snapshot.uiLabel = *label;
            snapshot.hasUILabel = true;
        }
        if (const UIMask* mask = registry_.try_get<UIMask>(entity)) {
            snapshot.uiMask = *mask;
            snapshot.hasUIMask = true;
        }
        if (const LayoutGroup* group = registry_.try_get<LayoutGroup>(entity)) {
            snapshot.layoutGroup = *group;
            snapshot.hasLayoutGroup = true;
        }
        if (const Hierarchy* hierarchy = registry_.try_get<Hierarchy>(entity)) {
            if (hierarchy->parent != entt::null) {
                if (const ID* parentId =
                        registry_.try_get<ID>(hierarchy->parent)) {
                    snapshot.parent = parentId->value;
                }
            }
        }

        snapshots.push_back(snapshot);
    }

    return snapshots;
}

void Scene::paste_snapshots(const std::vector<EntitySnapshot>& snapshots) {
    std::vector<entt::entity> created(snapshots.size(), entt::null);
    std::unordered_map<UUID, entt::entity, UUIDHash> copies;

    // First pass: create all entities so parent references between copied
    // entities can be resolved to the new copies.
    for (size_t i = 0; i < snapshots.size(); ++i) {
        const EntitySnapshot& snapshot = snapshots[i];
        const entt::entity entity = create_entity(snapshot.name);

        if (Transform* transform = registry_.try_get<Transform>(entity)) {
            *transform = snapshot.transform;
        }
        if (Visibility* visibility = registry_.try_get<Visibility>(entity)) {
            *visibility = snapshot.visibility;
        }
        if (snapshot.hasMesh) {
            registry_.emplace<MeshRenderer>(entity, snapshot.mesh);
        }
        if (snapshot.hasMaterial) {
            registry_.emplace<MaterialComponent>(entity, snapshot.material);
        }
        if (snapshot.hasSprite) {
            registry_.emplace<SpriteRenderer>(entity, snapshot.sprite);
        }
        if (snapshot.hasCamera) {
            registry_.emplace<CameraComponent>(entity, snapshot.camera);
        }
        if (snapshot.hasLight) {
            registry_.emplace<LightComponent>(entity, snapshot.light);
        }
        if (snapshot.hasScript) {
            registry_.emplace<ScriptComponent>(entity, snapshot.script);
        }
        if (snapshot.hasCanvas) {
            registry_.emplace<CanvasComponent>(entity, snapshot.canvas);
        }
        if (snapshot.hasRectTransform) {
            registry_.emplace<RectTransform>(entity, snapshot.rectTransform);
        }
        if (snapshot.hasUIPanel) {
            registry_.emplace<UIPanel>(entity, snapshot.uiPanel);
        }
        if (snapshot.hasUIImage) {
            registry_.emplace<UIImage>(entity, snapshot.uiImage);
        }
        if (snapshot.hasUILabel) {
            registry_.emplace<UILabel>(entity, snapshot.uiLabel);
        }
        if (snapshot.hasUIMask) {
            registry_.emplace<UIMask>(entity, snapshot.uiMask);
        }
        if (snapshot.hasLayoutGroup) {
            registry_.emplace<LayoutGroup>(entity, snapshot.layoutGroup);
        }

        created[i] = entity;
        if (snapshot.source.valid()) {
            copies.emplace(snapshot.source, entity);
        }
    }

    // Second pass: restore parents (prefer the copied parent, else the
    // original one if it still exists).
    for (size_t i = 0; i < snapshots.size(); ++i) {
        const EntitySnapshot& snapshot = snapshots[i];
        if (!snapshot.parent.valid() || created[i] == entt::null) {
            continue;
        }

        entt::entity parent = entt::null;
        const auto it = copies.find(snapshot.parent);
        if (it != copies.end()) {
            parent = it->second;
        } else {
            parent = find_by_uuid(snapshot.parent);
        }

        if (parent != entt::null && parent != created[i]) {
            set_parent_local(created[i], parent);
        }
    }

    set_selection(created);
    update_world_transforms();
}

void Scene::copy_selection() {
    clipboard_ = snapshot_selection();
}

void Scene::cut_selection() {
    copy_selection();
    delete_selection();
}

void Scene::paste_clipboard() {
    if (!clipboard_.empty()) {
        paste_snapshots(clipboard_);
    }
}

void Scene::duplicate_selection() {
    const std::vector<EntitySnapshot> snapshots = snapshot_selection();
    if (!snapshots.empty()) {
        paste_snapshots(snapshots);
    }
}

void Scene::delete_selection() {
    const std::vector<entt::entity> entities = selection_;
    for (entt::entity entity : entities) {
        destroy_entity(entity);
    }
}

void Scene::toggle_selection(entt::entity entity) {
    if (!registry_.valid(entity)) {
        return;
    }

    const auto it = std::find(selection_.begin(), selection_.end(), entity);
    if (it == selection_.end()) {
        selection_.push_back(entity);
        if (EditorInfo* info = registry_.try_get<EditorInfo>(entity)) {
            info->selected = true;
        }
    } else {
        selection_.erase(it);
        if (EditorInfo* info = registry_.try_get<EditorInfo>(entity)) {
            info->selected = false;
        }
    }
}

void Scene::set_selection(const std::vector<entt::entity>& entities) {
    for (entt::entity entity : selection_) {
        if (EditorInfo* info = registry_.try_get<EditorInfo>(entity)) {
            info->selected = false;
        }
    }
    selection_.clear();

    for (entt::entity entity : entities) {
        if (!registry_.valid(entity) || is_selected(entity)) {
            continue;
        }
        selection_.push_back(entity);
        if (EditorInfo* info = registry_.try_get<EditorInfo>(entity)) {
            info->selected = true;
        }
    }
}

void Scene::clear_selection() {
    set_selection({});
}

bool Scene::is_selected(entt::entity entity) const {
    return std::find(selection_.begin(), selection_.end(), entity) !=
           selection_.end();
}

bool Scene::is_ancestor(entt::entity ancestor, entt::entity entity) const {
    entt::entity current = entity;
    u32 guard = 0;

    while (current != entt::null && registry_.valid(current) && guard < 1024) {
        if (current == ancestor) {
            return true;
        }

        const Hierarchy* hierarchy = registry_.try_get<Hierarchy>(current);
        if (hierarchy == nullptr) {
            break;
        }
        current = hierarchy->parent;
        ++guard;
    }

    return false;
}

bool Scene::set_parent_local(entt::entity child, entt::entity parent) {
    if (!registry_.valid(child)) {
        return false;
    }
    if (parent != entt::null && !registry_.valid(parent)) {
        return false;
    }
    if (child == parent) {
        return false;
    }
    if (parent != entt::null && is_ancestor(child, parent)) {
        return false;
    }

    Hierarchy* childHierarchy = registry_.try_get<Hierarchy>(child);
    if (childHierarchy == nullptr) {
        return false;
    }
    if (childHierarchy->parent == parent) {
        return true;
    }

    if (childHierarchy->parent != entt::null) {
        if (Hierarchy* oldParent = registry_.try_get<Hierarchy>(childHierarchy->parent)) {
            oldParent->children.erase(
                std::remove(oldParent->children.begin(),
                            oldParent->children.end(),
                            child),
                oldParent->children.end());
        }
    }

    childHierarchy->parent = parent;
    if (parent != entt::null) {
        if (Hierarchy* newParent = registry_.try_get<Hierarchy>(parent)) {
            newParent->children.push_back(child);
        }
    }

    return true;
}

bool Scene::reparent(entt::entity child, entt::entity parent) {
    if (!registry_.valid(child)) {
        return false;
    }
    if (parent != entt::null && !registry_.valid(parent)) {
        return false;
    }
    if (child == parent) {
        return false;
    }
    if (parent != entt::null && is_ancestor(child, parent)) {
        return false;
    }

    Hierarchy* childHierarchy = registry_.try_get<Hierarchy>(child);
    if (childHierarchy == nullptr) {
        return false;
    }
    if (childHierarchy->parent == parent) {
        return true;
    }

    update_world_transforms();

    const Mat4 identity(1.0f);
    const WorldTransform* childWorld = registry_.try_get<WorldTransform>(child);
    const Mat4 oldWorld =
        childWorld != nullptr ? childWorld->matrix
                              : registry_.get<Transform>(child).local_matrix();

    Mat4 parentWorld = identity;
    if (parent != entt::null) {
        if (const WorldTransform* worldTransform =
                registry_.try_get<WorldTransform>(parent)) {
            parentWorld = worldTransform->matrix;
        }
    }

    // Only move the hierarchy link; the child's local transform is derived
    // below so its current world transform is preserved.
    set_parent_local(child, parent);

    const Mat4 local = glm::inverse(parentWorld) * oldWorld;
    if (Transform* transform = registry_.try_get<Transform>(child)) {
        decompose_local(local, *transform);
    }

    update_world_transforms();
    return true;
}

entt::entity Scene::find_by_uuid(const UUID& id) const {
    const auto it = uuids_.find(id);
    return it == uuids_.end() ? entt::null : it->second;
}

entt::entity Scene::find_by_name(std::string_view name) const {
    auto view = registry_.view<Name>();
    for (auto [e, n] : view.each()) {
        if (n.value == name) return e;
    }
    return entt::null;
}

std::vector<entt::entity> Scene::find_all_by_name(std::string_view name) const {
    std::vector<entt::entity> out;
    auto view = registry_.view<Name>();
    for (auto [e, n] : view.each()) {
        if (n.value == name) out.push_back(e);
    }
    return out;
}

void Scene::update_world_transforms() {
    const Mat4 identity(1.0f);

    auto view = registry_.view<Hierarchy>();
    view.each([&](entt::entity entity, const Hierarchy& hierarchy) {
        if (hierarchy.parent != entt::null && registry_.valid(hierarchy.parent)) {
            return;
        }
        update_world_recursive(registry_, entity, identity);
    });
}

void Scene::rebuild_uuid_map() {
    uuids_.clear();
    auto view = registry_.view<ID>();
    for (auto [entity, id] : view.each()) {
        if (id.value.valid()) {
            uuids_[id.value] = entity;
        }
    }
}

entt::entity Scene::primary_camera() const {
    auto view = registry_.view<CameraComponent>();
    for (auto [entity, cam] : view.each()) {
        if (cam.primary) return entity;
    }
    return entt::null;
}

void Scene::set_primary_camera(entt::entity entity) {
    auto view = registry_.view<CameraComponent>();
    for (auto [e, cam] : view.each()) {
        cam.primary = (e == entity);
    }
}

} // namespace kitsu
