#pragma once

#include "core/math.h"
#include "core/uuid.h"
#include "gfx/material.h"
#include "scene/ui_style.h"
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
    ConstantPhysicalSize = 2,
};

// How a Scale With Screen Size canvas adapts when the aspect ratio changes.
enum class CanvasScreenMatchMode : u8 {
    MatchWidthOrHeight = 0,
    Expand = 1, // canvas never smaller than the reference
    Shrink = 2, // canvas never larger than the reference
};

enum class CanvasPhysicalUnit : u8 {
    Centimeters = 0,
    Millimeters = 1,
    Inches = 2,
    Points = 3,
    Picas = 4,
};

// Root of a UI hierarchy. Screen-space canvases are drawn after the scene;
// world-space canvases live in the 3D scene like any other object.
struct CanvasComponent {
    CanvasRenderMode renderMode = CanvasRenderMode::ScreenSpaceOverlay;
    CanvasScaleMode scaleMode = CanvasScaleMode::ScaleWithScreenSize;
    Vec2 referenceResolution{1920.0f, 1080.0f};
    f32 matchWidthOrHeight = 0.5f;
    CanvasScreenMatchMode screenMatchMode =
        CanvasScreenMatchMode::MatchWidthOrHeight;
    f32 scaleFactor = 1.0f;          // Constant Pixel Size
    f32 referencePixelsPerUnit = 100.0f;
    f32 fallbackScreenDPI = 96.0f;   // Constant Physical Size
    CanvasPhysicalUnit physicalUnit = CanvasPhysicalUnit::Centimeters;
    f32 planeDistance = 10.0f;
    int sortOrder = 0;
    bool pixelPerfect = true;
    UUID targetCamera; // Screen Space Camera mode
    Vec4 backgroundColor{0.0f, 0.0f, 0.0f, 0.0f};
    std::string themePath; // .ktheme asset; empty = built-in Dark Fox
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

// Solid or textured background with optional rounded corners, border and a
// soft drop shadow. An empty sprite texture paints `tint` as a rounded rect.
struct UIPanel {
    UISprite background;
    bool raycastTarget = true;
    f32 cornerRadius = 0.0f;
    f32 borderWidth = 0.0f;
    Vec4 borderColor{0.2f, 0.22f, 0.27f, 1.0f};
    Vec2 shadowOffset{0.0f, -2.0f};
    f32 shadowBlur = 0.0f;
    Vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.0f};
};

// Textured/colored image. Uses the same mapping rules as panels.
struct UIImage {
    UISprite sprite;
    bool raycastTarget = false;
};

// Text label drawn with the UI font atlas.
struct UILabel {
    UITextStyle text;
    bool raycastTarget = false;
};

// Clips the children of this entity to its rect.
struct UIMask {
    bool showMaskGraphic = false;
};

// Runtime-only interaction flags for interactive widgets (not serialized).
struct UIWidgetState {
    bool hovered = false;
    bool pressed = false;
    bool held = false;
    bool clicked = false; // true for a single frame
    bool focused = false;
};

// Text/icon button with per-state backgrounds. Any state sprite may be a
// solid color (empty texture) or a texture.
struct UIButton {
    UISprite normal;
    UISprite hovered;
    UISprite pressed;
    UISprite disabled;
    std::string text = "Button";
    std::string fontPath;
    f32 fontSize = 16.0f;
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    bool interactable = true;
    bool isToggle = false;
    bool isOn = false;
    UIWidgetState state;

    UIButton() {
        normal.tint = Vec4(0.137f, 0.153f, 0.184f, 1.0f);
        hovered.tint = Vec4(0.192f, 0.216f, 0.259f, 1.0f);
        pressed.tint = Vec4(0.773f, 0.416f, 0.153f, 1.0f);
        disabled.tint = Vec4(0.10f, 0.11f, 0.13f, 0.7f);
    }
};

struct UICheckbox {
    bool checked = false;
    std::string label = "Checkbox";
    f32 fontSize = 16.0f;
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    Vec4 boxColor{0.137f, 0.153f, 0.184f, 1.0f};
    Vec4 borderColor{0.2f, 0.224f, 0.271f, 1.0f};
    Vec4 checkColor{0.91f, 0.53f, 0.23f, 1.0f};
    f32 boxSize = 18.0f;
    bool interactable = true;
    UIWidgetState state;
};

struct UIToggle {
    bool on = false;
    Vec4 trackOn{0.91f, 0.53f, 0.23f, 1.0f};
    Vec4 trackOff{0.192f, 0.216f, 0.259f, 1.0f};
    Vec4 knobColor{0.95f, 0.95f, 0.96f, 1.0f};
    bool interactable = true;
    UIWidgetState state;
};

struct UISlider {
    f32 value = 0.5f;
    f32 minValue = 0.0f;
    f32 maxValue = 1.0f;
    bool wholeNumbers = false;
    bool vertical = false;
    Vec4 trackColor{0.137f, 0.153f, 0.184f, 1.0f};
    Vec4 fillColor{0.91f, 0.53f, 0.23f, 1.0f};
    Vec4 handleColor{0.95f, 0.95f, 0.96f, 1.0f};
    bool interactable = true;
    UIWidgetState state;
};

struct UIProgressBar {
    f32 value = 0.5f;
    f32 minValue = 0.0f;
    f32 maxValue = 1.0f;
    bool vertical = false;
    UISprite background;
    UISprite fill;
    Vec4 backgroundColor{0.137f, 0.153f, 0.184f, 1.0f};
    Vec4 fillColor{0.91f, 0.53f, 0.23f, 1.0f};
};

// Propagates alpha/interactivity to the subtree.
struct UICanvasGroup {
    f32 alpha = 1.0f;
    bool interactable = true;
    bool blocksRaycasts = true;
};

// Optional sizing hints for LayoutGroup parents.
struct UILayoutElement {
    Vec2 minSize{0.0f, 0.0f};
    Vec2 preferredSize{-1.0f, -1.0f}; // negative = derive from content
    f32 flexibleWidth = -1.0f;        // negative = auto
    f32 flexibleHeight = -1.0f;
};

// Scrollable content area. Children are translated by `scrollPosition`
// (positive moves content right/up) and clipped by a UIMask on the same
// entity. `contentSize` is recomputed from the children each frame.
struct UIScrollView {
    Vec2 scrollPosition{0.0f, 0.0f};
    Vec2 contentSize{0.0f, 0.0f};
    bool horizontal = false;
    bool vertical = true;
    f32 wheelSpeed = 40.0f;
    bool dragWithMiddleMouse = true;
    UIWidgetState state;
};

struct UIScrollbar {
    bool horizontal = false;
    f32 value = 0.0f; // 0..1
    f32 size = 0.2f;  // handle fraction
    Vec4 trackColor{0.10f, 0.11f, 0.13f, 0.8f};
    Vec4 handleColor{0.35f, 0.38f, 0.44f, 1.0f};
    Vec4 handleHoverColor{0.47f, 0.41f, 0.33f, 1.0f};
    UIWidgetState state;
};

// Editable single/multi-line text box.
struct UIInputField {
    std::string text;
    std::string placeholder = "Escribe aqui...";
    std::string fontPath;
    f32 fontSize = 16.0f;
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    Vec4 placeholderColor{0.56f, 0.58f, 0.63f, 1.0f};
    Vec4 backgroundColor{0.137f, 0.153f, 0.184f, 1.0f};
    Vec4 borderColor{0.20f, 0.224f, 0.271f, 1.0f};
    Vec4 caretColor{0.91f, 0.53f, 0.23f, 1.0f};
    int characterLimit = 0; // 0 = unlimited
    bool password = false;
    bool multiline = false;
    bool interactable = true;
    // runtime
    int caret = 0;
    int selectionAnchor = 0; // other end of the selection; == caret when none
    f32 caretBlink = 0.0f;   // seconds since the last edit, for the caret blink
    UIWidgetState state;
};

struct UIDropdown {
    std::vector<std::string> options{"Opcion 1", "Opcion 2", "Opcion 3"};
    int selected = 0;
    f32 itemHeight = 26.0f;
    f32 fontSize = 16.0f;
    Vec4 backgroundColor{0.137f, 0.153f, 0.184f, 1.0f};
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    Vec4 highlightColor{0.91f, 0.53f, 0.23f, 0.85f};
    bool interactable = true;
    // runtime
    bool open = false;
    int hoveredItem = -1;
    UIWidgetState state;
};

struct UITabBar {
    std::vector<std::string> tabs{"Tab 1", "Tab 2", "Tab 3"};
    int selected = 0;
    f32 fontSize = 16.0f;
    Vec4 backgroundColor{0.10f, 0.11f, 0.13f, 1.0f};
    Vec4 selectedColor{0.91f, 0.53f, 0.23f, 1.0f};
    Vec4 textColor{0.75f, 0.77f, 0.81f, 1.0f};
    UIWidgetState state;
};

// Shows a tooltip while any interactive widget on the same entity is hovered.
struct UITooltip {
    std::string text = "Tooltip";
    f32 fontSize = 14.0f;
    Vec4 backgroundColor{0.14f, 0.15f, 0.18f, 0.98f};
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    Vec2 padding{8.0f, 4.0f};
};

struct UIRadioGroup {
    std::vector<std::string> options{"Opcion A", "Opcion B"};
    int selected = 0;
    bool horizontal = true;
    f32 fontSize = 16.0f;
    f32 optionSpacing = 24.0f;
    Vec4 textColor{0.91f, 0.91f, 0.93f, 1.0f};
    Vec4 markColor{0.91f, 0.53f, 0.23f, 1.0f};
    bool interactable = true;
    UIWidgetState state;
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
