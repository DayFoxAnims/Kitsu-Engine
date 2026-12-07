#pragma once

#include "core/math.h"
#include "core/uuid.h"
#include "gfx/material.h"
#include "scripting/script_types.h"

#include <entt/entt.hpp>

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {

// Stable identity, independent from the runtime entity index.
struct ID {
    UUID value;
};

struct Name {
    std::string value;
};

struct Transform {
    Vec3 position{0.0f};
    Quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f};

    Mat4 local_matrix() const;
    Mat4 local_matrix_no_scale() const;
};

// Cached world matrix (identity until the hierarchy system lands).
struct WorldTransform {
    Mat4 matrix{1.0f};
};

struct Hierarchy {
    entt::entity parent = entt::null;
    std::vector<entt::entity> children;
    int order = 0;
};

struct Visibility {
    bool visible = true;
};

enum class PrimitiveMesh : u32 {
    Cube = 0,
    Sphere = 1,
    Plane = 2,
    Cylinder = 3,
    Cone = 4,
    Capsule = 5,
    Torus = 6,
    Count = 7,
};

struct MeshRenderer {
    PrimitiveMesh primitive = PrimitiveMesh::Cube;
    Vec4 baseColor{0.72f, 0.74f, 0.78f, 1.0f}; // legacy/fallback
    bool castShadows = true;
    bool receiveShadows = true;
};

struct MaterialSlot {
    std::string materialPath; // assets/materials/x.kmat
    // Local materials live inside the scene instead of a .kmat asset. They are
    // self-contained (textures still reference asset paths/GUIDs) and can be
    // promoted to a real asset with "Guardar como".
    bool local = false;
    MaterialData data;
};

struct MaterialComponent {
    std::vector<MaterialSlot> slots; // slot i = submesh i; empty => use MeshRenderer.baseColor/default
};

// Flat, camera-facing quad on the entity's local XY plane. Position/rotation
// come from Transform; the sprite adds its own size/pivot on top.
struct SpriteRenderer {
    std::string texturePath;             // project-relative asset path or GUID
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};   // tint multiplied with the texture
    Vec2 size{1.0f, 1.0f};                // world units
    Vec2 pivot{0.5f, 0.5f};               // 0..1, 0 = bottom/left
    bool flipX = false;
    bool flipY = false;
    TextureFilter filter = TextureFilter::Bilinear;
    TextureWrap wrap = TextureWrap::Clamp;
    int sortingLayer = 0;
    int orderInLayer = 0;
    // Culling for the sprite quad. Back matches the default mesh culling;
    // None keeps both sides visible.
    CullMode cull = CullMode::Back;
};

// Local-to-world matrix for a sprite quad (unit quad centered at the origin).
Mat4 sprite_model_matrix(const Mat4& world, const SpriteRenderer& sprite);

enum class CanvasRenderMode : u8 {
    ScreenSpaceOverlay = 0,
    ScreenSpaceCamera = 1,
    WorldSpace = 2,
};

enum class CanvasScaleMode : u8 {
    ConstantPixelSize = 0,
    ScaleWithScreenSize = 1,
};

// Root of a UI hierarchy. Screen-space canvases are drawn after the scene;
// world-space canvases live in the 3D scene like any other object.
struct CanvasComponent {
    CanvasRenderMode renderMode = CanvasRenderMode::ScreenSpaceOverlay;
    CanvasScaleMode scaleMode = CanvasScaleMode::ScaleWithScreenSize;
    Vec2 referenceResolution{1920.0f, 1080.0f};
    f32 matchWidthOrHeight = 0.5f;
    f32 planeDistance = 10.0f;
    int sortOrder = 0;
    bool pixelPerfect = true;
    UUID targetCamera; // Screen Space Camera mode
    Vec4 backgroundColor{0.0f, 0.0f, 0.0f, 0.0f};
};

// Unity-style UI rectangle. Anchors are normalized to the parent canvas and
// thousands of a unit; anchoredPosition/sizeDelta are in canvas pixels.
struct RectTransform {
    Vec2 anchorMin{0.5f, 0.5f};
    Vec2 anchorMax{0.5f, 0.5f};
    Vec2 pivot{0.5f, 0.5f};
    Vec2 anchoredPosition{0.0f, 0.0f};
    Vec2 sizeDelta{200.0f, 100.0f};
};

struct UIPanel {
    Vec4 color{0.16f, 0.17f, 0.20f, 1.0f};
    bool raycastTarget = true;
};

// Automatic child layout for UI containers (Godot-style). Children with a
// RectTransform are placed by the container and their own anchors/position are
// ignored while the parent owns a LayoutGroup.
enum class LayoutGroupType : u8 {
    HBox = 0,
    VBox = 1,
    Grid = 2,
    Margin = 3,
};

struct LayoutGroup {
    LayoutGroupType type = LayoutGroupType::VBox;
    f32 padding = 0.0f;
    f32 spacing = 4.0f;
    Vec2 cellSize{64.0f, 64.0f}; // Grid only
    int columns = 2;            // Grid only
    // Cross-axis alignment of children: 0 = start, 0.5 = center, 1 = end.
    Vec2 align{0.0f, 0.0f};
    bool expandChildren = true; // children fill their slot
};

struct GuiComponent {
    // Reference to a texture path (project-relative) or empty for solid color.
    // If empty and tint.a > 0, renders a filled rect with the tint color.
    std::string texturePath;          // project-relative asset path or GUID
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};// tint multiplied with the texture
    bool isHovered = false;           // set by input system each frame
    bool isPressed = false;           // while mouse button held
    bool isToggled = false;           // toggle state (on/off)
    bool clickSounds = false;         // flag for potential sound events
};

struct CameraComponent {
    f32 fovY = 1.04719755f; // 60 degrees
    f32 nearPlane = 0.1f;
    f32 farPlane = 1000.0f;
    bool primary = false;
    bool orthographic = false;
    f32 orthoSize = 5.0f; // half of the visible vertical world height
};

enum class LightType : u8 {
    Directional = 0,
    Point = 1,
    Spot = 2,
};

struct LightComponent {
    LightType type = LightType::Directional;
    Vec3 color{1.0f, 1.0f, 1.0f};
    f32 intensity = 1.0f;
    f32 range = 10.0f;      // Point/Spot
    f32 spotInner = 0.523599f; // 30 deg, radians
    f32 spotOuter = 0.785398f; // 45 deg, radians
    bool castShadows = false;
    // Shadow-map preparation shared by Directional/Point/Spot. The renderer
    // collects these values and renders a depth map per casting light.
    f32 shadowBias = 0.0015f;
    f32 shadowNormalBias = 0.02f;
    f32 shadowStrength = 1.0f;   // 0 = no shadow, 1 = fully dark
    f32 shadowSoftness = 1.5f;   // PCF radius in texels
    int shadowResolution = 1024; // 256..4096, per-light shadow map size
    f32 shadowNear = 0.1f;       // shadow camera near plane
    f32 shadowFar = 50.0f;       // shadow camera far plane
    f32 shadowDistance = 30.0f;  // Directional: ortho coverage around the camera
};

enum class ScriptLanguage : u8 {
    Lua = 0,
    Cpp = 1,
};

struct ScriptComponent {
    ScriptLanguage language = ScriptLanguage::Lua;
    std::string scriptPath; // assets/scripts/foo.lua or module name/path
    bool enabled = true;
    bool started = false; // runtime state, not serialized
    std::vector<ScriptFieldDef> schema; // parsed from script, not serialized
    std::unordered_map<std::string, ScriptFieldValue> overrides; // serialized
    // Editor cache: resolved script path + mtime used to build `schema`.
    // Runtime/editor state only; not serialized.
    std::string schemaPath;
    std::filesystem::file_time_type schemaMtime{};
};

struct EditorInfo {
    bool selected = false;
    bool expanded = true;
};

} // namespace kitsu
