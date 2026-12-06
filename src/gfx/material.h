#pragma once

#include "core/math.h"
#include "core/types.h"

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {

enum class MaterialShader : u8 {
    Standard = 0,
    Specular = 1,
    Diffuse = 2,
    Unlit = 3,
};

enum class MaterialRenderMode : u8 {
    Opaque = 0,
    Cutout = 1,
    Transparent = 2,
};

enum class CullMode : u8 {
    Back = 0,
    Front = 1,
    None = 2,
};

enum class ShadingModel : u8 {
    PerPixel = 0,
    PerVertex = 1,
};

enum class BlendMode : u8 {
    Alpha = 0,
    Additive = 1,
    Multiply = 2,
    Premultiplied = 3,
};

enum class TextureFilter : u8 {
    Point = 0,
    Bilinear = 1,
    Trilinear = 2,
};

enum class TextureWrap : u8 {
    Repeat = 0,
    Clamp = 1,
    Mirror = 2,
};

enum class TextureCompression : u8 {
    None = 0,
    Default = 1,
};

struct TextureRef {
    std::string path;
    Vec2 tiling{1.0f, 1.0f};
    Vec2 offset{0.0f, 0.0f};
    TextureFilter filter = TextureFilter::Trilinear;
    TextureWrap wrap = TextureWrap::Repeat;
    TextureCompression compression = TextureCompression::Default;

    bool empty() const { return path.empty(); }
    explicit operator bool() const { return !path.empty(); }
};

struct MaterialData {
    u32 version = 2;
    std::string name;
    MaterialShader shader = MaterialShader::Standard;
    MaterialRenderMode renderMode = MaterialRenderMode::Opaque;

    // Advanced rendering options.
    CullMode cull = CullMode::Back;
    ShadingModel shading = ShadingModel::PerPixel;
    BlendMode blend = BlendMode::Alpha;
    bool depthTest = true;
    bool depthWrite = true;
    int renderQueue = -1; // -1 = automatic from renderMode

    // Standard (PBR metallic workflow)
    Vec4 albedoColor{1.0f, 1.0f, 1.0f, 1.0f};
    TextureRef albedoMap;
    f32 metallic = 0.0f;
    f32 smoothness = 0.5f;
    TextureRef metallicMap; // R=metallic, A=smoothness optional
    TextureRef normalMap;
    f32 normalScale = 1.0f;
    TextureRef occlusionMap;
    f32 occlusionStrength = 1.0f;
    Vec3 emissionColor{0.0f, 0.0f, 0.0f};
    f32 emissionIntensity = 1.0f;
    TextureRef emissionMap;

    // Specular setup / legacy
    Vec4 specularColor{0.2f, 0.2f, 0.2f, 1.0f};
    TextureRef specularMap;
    f32 glossiness = 0.5f;

    // Unlit/simple
    f32 alphaCutoff = 0.5f;

    // UV
    Vec2 tiling{1.0f, 1.0f};
    Vec2 offset{0.0f, 0.0f};
};

struct MaterialAsset {
    MaterialData data;
    std::string path;
    std::filesystem::file_time_type mtime{};
    bool valid = false;
};

class MaterialCache {
public:
    bool init();
    void shutdown();
    const MaterialAsset& get(const std::string& path);
    const MaterialData& default_data() const { return default_; }
    u32 reload_if_changed();

    static bool load_from_file(const std::filesystem::path& path, MaterialData& out, std::string& err);
    static bool save_to_file(const std::filesystem::path& path, const MaterialData& data, std::string& err);
    static MaterialData make_default();

private:
    MaterialAsset load(const std::string& path);
    std::unordered_map<std::string, MaterialAsset> cache_;
    MaterialData default_{};
    MaterialAsset defaultAsset_{};
    bool ready_ = false;
};

MaterialData material_make_default();

// Serialization helpers shared by .kmat files and embedded/local materials
// stored inside a scene. Texture references are written as GUIDs when possible
// and resolved back to project paths on read.
std::string material_to_json_string(const MaterialData& data);
bool material_from_json_string(const std::string& text,
                               MaterialData& out,
                               std::string& err);

const char* material_shader_name(MaterialShader s);
MaterialShader material_shader_from_name(const std::string& n);
const char* material_render_mode_name(MaterialRenderMode m);
MaterialRenderMode material_render_mode_from_name(const std::string& n);
const char* material_cull_mode_name(CullMode m);
CullMode material_cull_mode_from_name(const std::string& n);
const char* material_shading_model_name(ShadingModel m);
ShadingModel material_shading_model_from_name(const std::string& n);
const char* material_blend_mode_name(BlendMode m);
BlendMode material_blend_mode_from_name(const std::string& n);
// Effective render queue (-1 resolves to Opaque=2000, Cutout=2450,
// Transparent=3000).
int material_effective_render_queue(const MaterialData& data);
const char* texture_filter_name(TextureFilter f);
TextureFilter texture_filter_from_name(const std::string& n);
const char* texture_wrap_name(TextureWrap w);
TextureWrap texture_wrap_from_name(const std::string& n);
const char* texture_compression_name(TextureCompression c);
TextureCompression texture_compression_from_name(const std::string& n);

} // namespace kitsu
