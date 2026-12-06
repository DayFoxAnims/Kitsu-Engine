#include "gfx/material.h"

#include "core/asset_guid.h"
#include "core/asset_pack.h"
#include "core/log.h"
#include "platform/paths.h"

#include <nlohmann/json.hpp>

#include <fstream>

namespace kitsu {
namespace {

using json = nlohmann::json;

std::string norm(std::string p) { for(char& c:p) if(c=='\\') c='/'; return p; }

json v2j(const Vec2& v){ return json::array({v.x,v.y}); }
json v3j(const Vec3& v){ return json::array({v.x,v.y,v.z}); }
json v4j(const Vec4& v){ return json::array({v.x,v.y,v.z,v.w}); }
Vec2 j2v2(const json& j, Vec2 d){ if(!j.is_array()||j.size()!=2) return d; return {j[0].get<f32>(), j[1].get<f32>()}; }
Vec3 j2v3(const json& j, Vec3 d){ if(!j.is_array()||j.size()!=3) return d; return {j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>()}; }
Vec4 j2v4(const json& j, Vec4 d){ if(!j.is_array()||j.size()!=4) return d; return {j[0].get<f32>(), j[1].get<f32>(), j[2].get<f32>(), j[3].get<f32>()}; }

json tex_ref_to_json(const TextureRef& t) {
    if (t.empty() &&
        t.tiling == Vec2(1.0f, 1.0f) && t.offset == Vec2(0.0f, 0.0f) &&
        t.filter == TextureFilter::Trilinear && t.wrap == TextureWrap::Repeat &&
        t.compression == TextureCompression::Default) {
        return std::string();
    }
    json j;
    j["path"] = asset_reference_to_guid(t.path);
    j["tiling"] = v2j(t.tiling);
    j["offset"] = v2j(t.offset);
    j["filter"] = texture_filter_name(t.filter);
    j["wrap"] = texture_wrap_name(t.wrap);
    j["compression"] = texture_compression_name(t.compression);
    return j;
}

TextureRef tex_ref_from_json(const json& j, const TextureRef& def = {}) {
    TextureRef t = def;
    if (j.is_string()) {
        t.path = asset_reference_to_path(j.get<std::string>());
        return t;
    }
    if (!j.is_object()) return t;
    t.path = asset_reference_to_path(j.value("path", t.path));
    t.tiling = j2v2(j.value("tiling", json()), t.tiling);
    t.offset = j2v2(j.value("offset", json()), t.offset);
    t.filter = texture_filter_from_name(j.value("filter", std::string(texture_filter_name(t.filter))));
    t.wrap = texture_wrap_from_name(j.value("wrap", std::string(texture_wrap_name(t.wrap))));
    t.compression = texture_compression_from_name(j.value("compression", std::string(texture_compression_name(t.compression))));
    return t;
}

json material_to_json(const MaterialData& d) {
    json j;
    j["kmatVersion"] = d.version;
    j["name"] = d.name;
    j["shader"] = material_shader_name(d.shader);
    j["renderMode"] = material_render_mode_name(d.renderMode);
    j["cull"] = material_cull_mode_name(d.cull);
    j["shading"] = material_shading_model_name(d.shading);
    j["blend"] = material_blend_mode_name(d.blend);
    j["depthTest"] = d.depthTest;
    j["depthWrite"] = d.depthWrite;
    j["renderQueue"] = d.renderQueue;
    json p;
    p["albedoColor"] = v4j(d.albedoColor);
    p["albedoMap"] = tex_ref_to_json(d.albedoMap);
    p["metallic"] = d.metallic;
    p["smoothness"] = d.smoothness;
    p["metallicMap"] = tex_ref_to_json(d.metallicMap);
    p["normalMap"] = tex_ref_to_json(d.normalMap);
    p["normalScale"] = d.normalScale;
    p["occlusionMap"] = tex_ref_to_json(d.occlusionMap);
    p["occlusionStrength"] = d.occlusionStrength;
    p["emissionColor"] = v3j(d.emissionColor);
    p["emissionIntensity"] = d.emissionIntensity;
    p["emissionMap"] = tex_ref_to_json(d.emissionMap);
    p["specularColor"] = v4j(d.specularColor);
    p["specularMap"] = tex_ref_to_json(d.specularMap);
    p["glossiness"] = d.glossiness;
    p["alphaCutoff"] = d.alphaCutoff;
    p["tiling"] = v2j(d.tiling);
    p["offset"] = v2j(d.offset);
    j["properties"] = p;
    return j;
}

bool material_from_json(const json& j,
                        const std::string& fallbackName,
                        MaterialData& out,
                        std::string& err) {
    if (j.is_discarded() || !j.is_object()) {
        err = "Material JSON inválido";
        return false;
    }

    out = MaterialData{};
    out.version = j.value("kmatVersion", 1u);
    out.name = j.value("name", fallbackName);
    out.shader = material_shader_from_name(j.value("shader", std::string("Standard")));
    out.renderMode = material_render_mode_from_name(j.value("renderMode", std::string("Opaque")));
    out.cull = material_cull_mode_from_name(
        j.value("cull", std::string(material_cull_mode_name(out.cull))));
    out.shading = material_shading_model_from_name(
        j.value("shading", std::string(material_shading_model_name(out.shading))));
    out.blend = material_blend_mode_from_name(
        j.value("blend", std::string(material_blend_mode_name(out.blend))));
    out.depthTest = j.value("depthTest", out.depthTest);
    out.depthWrite = j.value("depthWrite", out.depthWrite);
    out.renderQueue = j.value("renderQueue", out.renderQueue);

    const json p = j.contains("properties") && j["properties"].is_object()
                       ? j["properties"]
                       : json::object();
    out.albedoColor = j2v4(p.value("albedoColor", json()), out.albedoColor);
    out.albedoMap = tex_ref_from_json(p.value("albedoMap", json()), out.albedoMap);
    out.metallic = p.value("metallic", out.metallic);
    out.smoothness = p.value("smoothness", out.smoothness);
    out.metallicMap = tex_ref_from_json(p.value("metallicMap", json()), out.metallicMap);
    out.normalMap = tex_ref_from_json(p.value("normalMap", json()), out.normalMap);
    out.normalScale = p.value("normalScale", out.normalScale);
    out.occlusionMap = tex_ref_from_json(p.value("occlusionMap", json()), out.occlusionMap);
    out.occlusionStrength = p.value("occlusionStrength", out.occlusionStrength);
    out.emissionColor = j2v3(p.value("emissionColor", json()), out.emissionColor);
    out.emissionIntensity = p.value("emissionIntensity", out.emissionIntensity);
    out.emissionMap = tex_ref_from_json(p.value("emissionMap", json()), out.emissionMap);
    out.specularColor = j2v4(p.value("specularColor", json()), out.specularColor);
    out.specularMap = tex_ref_from_json(p.value("specularMap", json()), out.specularMap);
    out.glossiness = p.value("glossiness", out.glossiness);
    out.alphaCutoff = p.value("alphaCutoff", out.alphaCutoff);
    out.tiling = j2v2(p.value("tiling", json()), out.tiling);
    out.offset = j2v2(p.value("offset", json()), out.offset);
    return true;
}

} // namespace

MaterialData material_make_default() {
    MaterialData d;
    d.version = 2;
    d.name = "Default";
    d.shader = MaterialShader::Standard;
    return d;
}

std::string material_to_json_string(const MaterialData& data) {
    return material_to_json(data).dump(2);
}

bool material_from_json_string(const std::string& text,
                               MaterialData& out,
                               std::string& err) {
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        err = "Material JSON inválido";
        return false;
    }
    return material_from_json(j, "Material", out, err);
}

const char* material_shader_name(MaterialShader s) {
    switch (s) {
        case MaterialShader::Standard: return "Standard";
        case MaterialShader::Specular: return "Specular";
        case MaterialShader::Diffuse: return "Diffuse";
        case MaterialShader::Unlit: return "Unlit";
    }
    return "Standard";
}
MaterialShader material_shader_from_name(const std::string& n) {
    if (n == "Specular") return MaterialShader::Specular;
    if (n == "Diffuse") return MaterialShader::Diffuse;
    if (n == "Unlit") return MaterialShader::Unlit;
    return MaterialShader::Standard;
}
const char* material_render_mode_name(MaterialRenderMode m) {
    switch (m) {
        case MaterialRenderMode::Opaque: return "Opaque";
        case MaterialRenderMode::Cutout: return "Cutout";
        case MaterialRenderMode::Transparent: return "Transparent";
    }
    return "Opaque";
}
MaterialRenderMode material_render_mode_from_name(const std::string& n) {
    if (n == "Cutout") return MaterialRenderMode::Cutout;
    if (n == "Transparent") return MaterialRenderMode::Transparent;
    return MaterialRenderMode::Opaque;
}
const char* material_cull_mode_name(CullMode m) {
    switch (m) {
        case CullMode::Back: return "Back";
        case CullMode::Front: return "Front";
        case CullMode::None: return "None";
    }
    return "Back";
}
CullMode material_cull_mode_from_name(const std::string& n) {
    if (n == "Front") return CullMode::Front;
    if (n == "None" || n == "Off" || n == "DoubleSided") return CullMode::None;
    return CullMode::Back;
}
const char* material_shading_model_name(ShadingModel m) {
    switch (m) {
        case ShadingModel::PerPixel: return "PerPixel";
        case ShadingModel::PerVertex: return "PerVertex";
    }
    return "PerPixel";
}
ShadingModel material_shading_model_from_name(const std::string& n) {
    if (n == "PerVertex" || n == "Vertex") return ShadingModel::PerVertex;
    return ShadingModel::PerPixel;
}
const char* material_blend_mode_name(BlendMode m) {
    switch (m) {
        case BlendMode::Alpha: return "Alpha";
        case BlendMode::Additive: return "Additive";
        case BlendMode::Multiply: return "Multiply";
        case BlendMode::Premultiplied: return "Premultiplied";
    }
    return "Alpha";
}
BlendMode material_blend_mode_from_name(const std::string& n) {
    if (n == "Additive") return BlendMode::Additive;
    if (n == "Multiply") return BlendMode::Multiply;
    if (n == "Premultiplied") return BlendMode::Premultiplied;
    return BlendMode::Alpha;
}
int material_effective_render_queue(const MaterialData& data) {
    if (data.renderQueue >= 0) return data.renderQueue;
    switch (data.renderMode) {
        case MaterialRenderMode::Opaque: return 2000;
        case MaterialRenderMode::Cutout: return 2450;
        case MaterialRenderMode::Transparent: return 3000;
    }
    return 2000;
}

const char* texture_filter_name(TextureFilter f) {
    switch (f) {
        case TextureFilter::Point: return "Point";
        case TextureFilter::Bilinear: return "Bilinear";
        case TextureFilter::Trilinear: return "Trilinear";
    }
    return "Trilinear";
}
TextureFilter texture_filter_from_name(const std::string& n) {
    if (n == "Point") return TextureFilter::Point;
    if (n == "Bilinear") return TextureFilter::Bilinear;
    return TextureFilter::Trilinear;
}
const char* texture_wrap_name(TextureWrap w) {
    switch (w) {
        case TextureWrap::Repeat: return "Repeat";
        case TextureWrap::Clamp: return "Clamp";
        case TextureWrap::Mirror: return "Mirror";
    }
    return "Repeat";
}
TextureWrap texture_wrap_from_name(const std::string& n) {
    if (n == "Clamp") return TextureWrap::Clamp;
    if (n == "Mirror") return TextureWrap::Mirror;
    return TextureWrap::Repeat;
}
const char* texture_compression_name(TextureCompression c) {
    switch (c) {
        case TextureCompression::None: return "None";
        case TextureCompression::Default: return "Default";
    }
    return "Default";
}
TextureCompression texture_compression_from_name(const std::string& n) {
    if (n == "None") return TextureCompression::None;
    return TextureCompression::Default;
}

MaterialData MaterialCache::make_default() {
    return material_make_default();
}

bool MaterialCache::init() {
    if (ready_) return true;
    default_ = make_default();
    defaultAsset_.data = default_;
    defaultAsset_.valid = true;
    ready_ = true;
    return true;
}

void MaterialCache::shutdown() {
    cache_.clear();
    ready_ = false;
}

bool MaterialCache::load_from_file(const std::filesystem::path& path, MaterialData& out, std::string& err) {
    std::ifstream f(path);
    if (!f.is_open()) { err = "No se pudo abrir material: " + path.string(); return false; }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        err = "Material JSON inválido: " + path.string();
        return false;
    }
    if (!material_from_json(j, path.stem().string(), out, err)) {
        err += ": " + path.string();
        return false;
    }
    return true;
}

bool MaterialCache::save_to_file(const std::filesystem::path& path, const MaterialData& d, std::string& err) {
    const json j = material_to_json(d);

    // Relative asset paths must be written inside the project, not next to the
    // editor executable (whose CWD is usually build/<preset>).
    std::filesystem::path outPath = path;
    if (!outPath.is_absolute() && !project_root_dir().empty()) {
        outPath = std::filesystem::path(project_root_dir()) / outPath;
    }
    outPath = outPath.lexically_normal();

    std::error_code ec;
    std::filesystem::create_directories(outPath.parent_path(), ec);
    std::ofstream f(outPath);
    if (!f.is_open()) { err = "No se pudo escribir material: " + outPath.string(); return false; }
    f << j.dump(2);
    f.close();

    // Every material is a first-class asset and needs a stable identity.
    asset_guid_ensure_meta(outPath, true);
    return true;
}

MaterialAsset MaterialCache::load(const std::string& path) {
    MaterialAsset a;
    a.path = path;
    const std::string key = norm(path);

    // Embedded pack
    if (const AssetPack* pack = assets_embedded()) {
        const std::string pk = asset_pack_normalize_key(key);
        if (asset_pack_has(*pack, pk)) {
            std::string text;
            if (asset_pack_read_text(*pack, pk, text)) {
                json j = json::parse(text, nullptr, false);
                MaterialData d;
                std::string parseErr;
                if (material_from_json(j, std::filesystem::path(key).stem().string(),
                                       d, parseErr)) {
                    a.data = d;
                    a.valid = true;
                    return a;
                }
            }
        }
    }

    std::error_code ec;
    std::filesystem::path fp(resolve_asset_path(path));
    if (std::filesystem::exists(fp, ec)) {
        a.mtime = std::filesystem::last_write_time(fp, ec);
        std::string err;
        if (load_from_file(fp, a.data, err)) { a.valid = true; }
        else { log::warn("MaterialCache: %s", err.c_str()); }
    }
    return a;
}

const MaterialAsset& MaterialCache::get(const std::string& path) {
    if (!ready_) init();
    if (path.empty()) return defaultAsset_;
    const std::string key = norm(path);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;
    MaterialAsset a = load(path);
    if (!a.valid) {
        a.data = default_;
        // keep invalid but with default data; don't spam loads? cache it
    }
    auto [ins, _] = cache_.emplace(key, std::move(a));
    return ins->second;
}

u32 MaterialCache::reload_if_changed() {
    if (!ready_) return 0;
    u32 count = 0;
    for (auto& [k, a] : cache_) {
        if (a.path.empty()) continue;
        std::error_code ec;
        const std::string fsPath = resolve_asset_path(a.path);
        if (!std::filesystem::exists(fsPath, ec)) continue;
        auto mt = std::filesystem::last_write_time(fsPath, ec);
        if (ec || mt == a.mtime) continue;
        std::string err; MaterialData d;
        if (load_from_file(fsPath, d, err)) { a.data = d; a.valid = true; a.mtime = mt; count++; }
    }
    return count;
}

} // namespace kitsu
