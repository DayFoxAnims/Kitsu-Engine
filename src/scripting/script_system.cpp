#include "scripting/script_system.h"

#include "core/asset_pack.h"
#include "core/log.h"
#include "core/uuid.h"

#include <SDL.h>

extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace kitsu {
namespace {

std::filesystem::path resolve_script_path(const std::filesystem::path& projectRoot,
                                          const std::string& scriptPath) {
    if (scriptPath.empty()) return {};
    std::filesystem::path p(scriptPath);
    if (p.is_absolute()) return p;
    std::string s = scriptPath;
    for (char& c : s) if (c == '\\') c = '/';
    if (s.rfind("assets/", 0) == 0) return projectRoot / s;
    return projectRoot / "assets" / "scripts" / s;
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string normalize_script_key(const std::string& scriptPath) {
    std::string s = scriptPath;
    for (char& c : s) if (c == '\\') c = '/';
    while (s.rfind("./", 0) == 0) s = s.substr(2);
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
    if (s.rfind("assets/", 0) != 0) {
        s = "assets/scripts/" + s;
    }
    return asset_pack_normalize_key(s);
}

std::string read_script_source(const std::filesystem::path& projectRoot,
                               const std::string& scriptPath,
                               std::filesystem::path* outResolvedPath = nullptr) {
    if (scriptPath.empty()) return {};

    if (const AssetPack* pack = assets_embedded()) {
        const std::string key = normalize_script_key(scriptPath);
        std::string text;
        if (asset_pack_read_text(*pack, key, text)) {
            if (outResolvedPath) *outResolvedPath = std::filesystem::path(key);
            return text;
        }
    }

    const std::filesystem::path fs = resolve_script_path(projectRoot, scriptPath);
    if (outResolvedPath) *outResolvedPath = fs;
    return read_file(fs);
}

bool is_ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}
bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// Allows `export name = value` / `export name = { ... }` as sugar for
// `Properties.name = ...`, so scripts can expose variables without writing
// the Properties table by hand. Comments, quoted strings and long strings are
// copied verbatim so the word `export` inside them is not rewritten.
std::string preprocess_export_syntax(const std::string& src) {
    std::string out;
    out.reserve(src.size() + 64);
    const size_t n = src.size();
    size_t i = 0;
    while (i < n) {
        // Comments: `--` line and `--[[ ]]` / `--[==[ ]==]` block.
        if (src[i] == '-' && i + 1 < n && src[i + 1] == '-') {
            size_t j = i + 2;
            if (j < n && src[j] == '[') {
                size_t k = j + 1;
                size_t eq = 0;
                while (k < n && src[k] == '=') { ++eq; ++k; }
                if (k < n && src[k] == '[') {
                    const std::string close = "]" + std::string(eq, '=') + "]";
                    size_t pos = src.find(close, k + 1);
                    if (pos == std::string::npos) { out.append(src, i, n - i); break; }
                    pos += close.size();
                    out.append(src, i, pos - i);
                    i = pos;
                    continue;
                }
            }
            const size_t pos = src.find('\n', i);
            if (pos == std::string::npos) { out.append(src, i, n - i); break; }
            out.append(src, i, pos - i);
            i = pos;
            continue;
        }
        // Quoted strings.
        if (src[i] == '"' || src[i] == '\'') {
            const char quote = src[i];
            size_t j = i + 1;
            while (j < n) {
                if (src[j] == '\\' && j + 1 < n) { j += 2; continue; }
                if (src[j] == quote) { ++j; break; }
                ++j;
            }
            out.append(src, i, j - i);
            i = j;
            continue;
        }
        // Long strings `[[ ... ]]` / `[==[ ... ]==]`.
        if (src[i] == '[') {
            size_t k = i + 1;
            size_t eq = 0;
            while (k < n && src[k] == '=') { ++eq; ++k; }
            if (k < n && src[k] == '[') {
                const std::string close = "]" + std::string(eq, '=') + "]";
                const size_t pos = src.find(close, k + 1);
                if (pos == std::string::npos) { out.append(src, i, n - i); break; }
                const size_t end = pos + close.size();
                out.append(src, i, end - i);
                i = end;
                continue;
            }
        }
        // Identifiers / keywords.
        if (is_ident_start(src[i])) {
            size_t j = i + 1;
            while (j < n && is_ident_char(src[j])) ++j;
            const std::string word = src.substr(i, j - i);
            if (word == "export") {
                size_t k = j;
                while (k < n && (src[k] == ' ' || src[k] == '\t')) ++k;
                if (k < n && is_ident_start(src[k])) {
                    size_t m = k + 1;
                    while (m < n && is_ident_char(src[m])) ++m;
                    const std::string name = src.substr(k, m - k);
                    size_t eq = m;
                    while (eq < n && (src[eq] == ' ' || src[eq] == '\t')) ++eq;
                    if (eq < n && src[eq] == '=' && (eq + 1 >= n || src[eq + 1] != '=')) {
                        out += "Properties = Properties or {}; Properties.";
                        out += name;
                        i = m; // keep the original whitespace and '='.
                        continue;
                    }
                }
            }
            out.append(src, i, j - i);
            i = j;
            continue;
        }
        out += src[i++];
    }
    return out;
}

struct LuaBindingCtx {
    ScriptSystem* sys = nullptr;
    Scene* scene = nullptr;
    entt::entity entity = entt::null;
    const InputMapState* input = nullptr;
    f32 dt = 0.0f;
    std::vector<ScriptLogEntry>* logs = nullptr;
    std::vector<entt::entity>* deferredDestroys = nullptr;
    std::filesystem::path projectRoot;
};

LuaBindingCtx* get_ctx(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "kitsu_ctx");
    auto* ctx = static_cast<LuaBindingCtx*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return ctx;
}

void push_log(LuaBindingCtx* ctx, log::Level lvl, const std::string& msg) {
    if (ctx && ctx->logs) {
        ScriptLogEntry se; se.level = lvl; se.message = msg;
        ctx->logs->push_back(std::move(se));
        return;
    }
    if (lvl == log::Level::Error) log::error("[Lua] %s", msg.c_str());
    else if (lvl == log::Level::Warn) log::warn("[Lua] %s", msg.c_str());
    else log::info("[Lua] %s", msg.c_str());
}

int l_log(lua_State* L, log::Level lvl) {
    auto* ctx = get_ctx(L);
    int n = lua_gettop(L);
    std::string msg;
    for (int i = 1; i <= n; ++i) {
        size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (i > 1) msg += " ";
        if (s) msg.append(s, len);
        lua_pop(L, 1);
    }
    push_log(ctx, lvl, msg);
    return 0;
}
int l_log_info(lua_State* L) { return l_log(L, log::Level::Info); }
int l_log_warn(lua_State* L) { return l_log(L, log::Level::Warn); }
int l_log_error(lua_State* L) { return l_log(L, log::Level::Error); }

int l_input_action_down(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    lua_pushboolean(L, ctx && ctx->input && input_action_down(*ctx->input, name));
    return 1;
}
int l_input_action_pressed(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    lua_pushboolean(L, ctx && ctx->input && input_action_pressed(*ctx->input, name));
    return 1;
}
int l_input_action_released(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    lua_pushboolean(L, (ctx && ctx->input ? (ctx->input->actionReleased.count(name) ? ctx->input->actionReleased.at(name) : false) : false));
    return 1;
}
int l_input_axis(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    lua_pushnumber(L, ctx && ctx->input ? input_axis(*ctx->input, name) : 0.0f);
    return 1;
}

int l_time_dt(lua_State* L) {
    auto* ctx = get_ctx(L);
    lua_pushnumber(L, ctx ? ctx->dt : 0.0);
    return 1;
}

int l_entity_name(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) { lua_pushnil(L); return 1; }
    if (auto* n = ctx->scene->registry().try_get<Name>(ctx->entity)) lua_pushstring(L, n->value.c_str());
    else lua_pushnil(L);
    return 1;
}

int l_entity_id(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) { lua_pushnil(L); return 1; }
    if (auto* id = ctx->scene->registry().try_get<ID>(ctx->entity)) lua_pushstring(L, uuid_to_string(id->value).c_str());
    else lua_pushnil(L);
    return 1;
}

void push_vec3(lua_State* L, const Vec3& v) {
    lua_newtable(L);
    lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
}
Vec3 read_vec3(lua_State* L, int idx, const Vec3& def) {
    if (!lua_istable(L, idx)) return def;
    Vec3 v = def;
    lua_rawgeti(L, idx, 1); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 2); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 3); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "x"); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "y"); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "z"); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    return v;
}
void push_vec4(lua_State* L, const Vec4& v) {
    lua_newtable(L);
    lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
    lua_pushnumber(L, v.w); lua_setfield(L, -2, "w");
}
Vec4 read_vec4(lua_State* L, int idx, const Vec4& def) {
    if (!lua_istable(L, idx)) return def;
    Vec4 v = def;
    lua_rawgeti(L, idx, 1); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 2); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 3); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 4); if (lua_isnumber(L, -1)) v.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "x"); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "y"); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "z"); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "w"); if (lua_isnumber(L, -1)) v.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "r"); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "g"); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "b"); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "a"); if (lua_isnumber(L, -1)) v.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    return v;
}
void push_quat(lua_State* L, const Quat& q) {
    lua_newtable(L);
    lua_pushnumber(L, q.w); lua_setfield(L, -2, "w");
    lua_pushnumber(L, q.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, q.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, q.z); lua_setfield(L, -2, "z");
}
Quat read_quat(lua_State* L, int idx, const Quat& def) {
    if (!lua_istable(L, idx)) return def;
    Quat q = def;
    lua_getfield(L, idx, "w"); if (lua_isnumber(L, -1)) q.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "x"); if (lua_isnumber(L, -1)) q.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "y"); if (lua_isnumber(L, -1)) q.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "z"); if (lua_isnumber(L, -1)) q.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    return glm::normalize(q);
}

entt::entity lua_resolve_entity(lua_State* L, int idx, LuaBindingCtx* ctx) {
    if (!ctx || !ctx->scene) return entt::null;
    const int top = lua_gettop(L);
    if (idx > top || lua_isnoneornil(L, idx)) return ctx->entity;
    if (lua_type(L, idx) == LUA_TSTRING) {
        const char* s = lua_tostring(L, idx);
        if (!s) return entt::null;
        UUID id = uuid_from_string(s);
        if (!id.valid()) return entt::null;
        entt::entity e = ctx->scene->find_by_uuid(id);
        return (e != entt::null && ctx->scene->registry().valid(e)) ? e : entt::null;
    }
    if (lua_type(L, idx) == LUA_TNUMBER) {
        const u64 v = (u64)lua_tointeger(L, idx);
        entt::entity e = static_cast<entt::entity>(static_cast<entt::id_type>(v));
        return (e != entt::null && ctx->scene->registry().valid(e)) ? e : entt::null;
    }
    return entt::null;
}

bool push_entity_uuid(lua_State* L, Scene& scene, entt::entity e) {
    if (!scene.registry().valid(e)) { lua_pushnil(L); return false; }
    if (auto* id = scene.registry().try_get<ID>(e)) { lua_pushstring(L, uuid_to_string(id->value).c_str()); return true; }
    lua_pushnil(L); return false;
}

std::filesystem::path resolve_asset_path(const std::filesystem::path& projectRoot, const std::string& p) {
    if (p.empty()) return {};
    std::filesystem::path path(p);
    if (path.is_absolute()) return path;
    std::string s = p;
    for (char& c : s) if (c == '\\') c = '/';
    if (s.rfind("assets/", 0) == 0 || s.rfind("kitsu://", 0) == 0) return projectRoot / s;
    return projectRoot / "assets" / s;
}

std::string normalize_asset_key(std::string key) {
    for (char& c : key) if (c == '\\') c = '/';
    while (key.rfind("./", 0) == 0) key = key.substr(2);
    if (key.rfind("assets/", 0) != 0 && key.rfind("kitsu://", 0) != 0) key = "assets/" + key;
    return key;
}

int l_transform_get_position(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) { lua_pushnil(L); return 1; }
    auto* t = ctx->scene->registry().try_get<Transform>(ctx->entity);
    if (!t) { lua_pushnil(L); return 1; }
    push_vec3(L, t->position);
    return 1;
}
int l_transform_set_position(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) return 0;
    auto* t = ctx->scene->registry().try_get<Transform>(ctx->entity);
    if (!t) return 0;
    t->position = read_vec3(L, 1, t->position);
    return 0;
}
int l_transform_get_scale(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) { lua_pushnil(L); return 1; }
    auto* t = ctx->scene->registry().try_get<Transform>(ctx->entity);
    if (!t) { lua_pushnil(L); return 1; }
    push_vec3(L, t->scale);
    return 1;
}
int l_transform_set_scale(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) return 0;
    auto* t = ctx->scene->registry().try_get<Transform>(ctx->entity);
    if (!t) return 0;
    t->scale = read_vec3(L, 1, t->scale);
    return 0;
}
int l_transform_translate(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene || ctx->entity == entt::null) return 0;
    auto* t = ctx->scene->registry().try_get<Transform>(ctx->entity);
    if (!t) return 0;
    Vec3 d = read_vec3(L, 1, Vec3(0.0f));
    t->position += d;
    return 0;
}

// --- entity API ---
int l_entity_valid(lua_State* L) {
    auto* ctx = get_ctx(L);
    entt::entity e = lua_resolve_entity(L, 1, ctx);
    lua_pushboolean(L, ctx && ctx->scene && e != entt::null && ctx->scene->registry().valid(e));
    return 1;
}
int l_entity_find(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    if (!ctx || !ctx->scene) { lua_pushnil(L); return 1; }
    entt::entity e = ctx->scene->find_by_name(name ? name : "");
    if (e == entt::null) { lua_pushnil(L); return 1; }
    push_entity_uuid(L, *ctx->scene, e);
    return 1;
}
int l_entity_find_all(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* name = luaL_checkstring(L, 1);
    lua_newtable(L);
    if (!ctx || !ctx->scene) return 1;
    auto list = ctx->scene->find_all_by_name(name ? name : "");
    int i = 1;
    for (entt::entity e : list) {
        if (auto* id = ctx->scene->registry().try_get<ID>(e)) {
            lua_pushstring(L, uuid_to_string(id->value).c_str());
            lua_rawseti(L, -2, i++);
        }
    }
    return 1;
}
int l_entity_find_by_id(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* s = luaL_checkstring(L, 1);
    if (!ctx || !ctx->scene || !s) { lua_pushnil(L); return 1; }
    UUID id = uuid_from_string(s);
    if (!id.valid()) { lua_pushnil(L); return 1; }
    entt::entity e = ctx->scene->find_by_uuid(id);
    if (e == entt::null) { lua_pushnil(L); return 1; }
    push_entity_uuid(L, *ctx->scene, e);
    return 1;
}
int l_entity_create(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushnil(L); return 1; }
    const char* name = lua_gettop(L) >= 1 && lua_isstring(L, 1) ? lua_tostring(L, 1) : "Entity";
    entt::entity e = ctx->scene->create_entity(name ? name : "Entity");
    push_entity_uuid(L, *ctx->scene, e);
    return 1;
}
int l_entity_destroy(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity e = lua_resolve_entity(L, 1, ctx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    if (ctx->deferredDestroys) {
        auto& v = *ctx->deferredDestroys;
        if (std::find(v.begin(), v.end(), e) == v.end()) v.push_back(e);
    } else {
        ctx->scene->destroy_entity(e);
    }
    lua_pushboolean(L, true);
    return 1;
}
int l_entity_set_name(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    int nameIdx = 2;
    entt::entity e = ctx->entity;
    if (lua_gettop(L) >= 2 && (lua_isstring(L, 1) == 0)) { e = lua_resolve_entity(L, 1, ctx); nameIdx = 2; }
    else if (lua_gettop(L) == 1) { nameIdx = 1; }
    else { e = lua_resolve_entity(L, 1, ctx); nameIdx = 2; }
    const char* name = luaL_checkstring(L, nameIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    if (auto* n = ctx->scene->registry().try_get<Name>(e)) n->value = name ? name : "";
    lua_pushboolean(L, true);
    return 1;
}
int l_entity_get_name(lua_State* L) {
    auto* ctx = get_ctx(L);
    entt::entity e = lua_resolve_entity(L, 1, ctx);
    if (!ctx || !ctx->scene || e == entt::null) { lua_pushnil(L); return 1; }
    if (auto* n = ctx->scene->registry().try_get<Name>(e)) lua_pushstring(L, n->value.c_str());
    else lua_pushnil(L);
    return 1;
}

// --- hierarchy API ---
int l_hierarchy_get_parent(lua_State* L) {
    auto* ctx = get_ctx(L);
    entt::entity e = lua_resolve_entity(L, 1, ctx);
    if (!ctx || !ctx->scene || e == entt::null) { lua_pushnil(L); return 1; }
    auto* h = ctx->scene->registry().try_get<Hierarchy>(e);
    if (!h || h->parent == entt::null) { lua_pushnil(L); return 1; }
    push_entity_uuid(L, *ctx->scene, h->parent);
    return 1;
}
int l_hierarchy_set_parent(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity child = lua_resolve_entity(L, 1, ctx);
    entt::entity parent = entt::null;
    if (lua_gettop(L) >= 2 && !lua_isnoneornil(L, 2)) parent = lua_resolve_entity(L, 2, ctx);
    if (child == entt::null) { lua_pushboolean(L, false); return 1; }
    lua_pushboolean(L, ctx->scene->reparent(child, parent));
    return 1;
}
int l_hierarchy_get_children(lua_State* L) {
    auto* ctx = get_ctx(L);
    entt::entity e = lua_resolve_entity(L, 1, ctx);
    lua_newtable(L);
    if (!ctx || !ctx->scene || e == entt::null) return 1;
    auto* h = ctx->scene->registry().try_get<Hierarchy>(e);
    if (!h) return 1;
    int i = 1;
    for (entt::entity c : h->children) {
        if (ctx->scene->registry().valid(c)) {
            if (auto* id = ctx->scene->registry().try_get<ID>(c)) {
                lua_pushstring(L, uuid_to_string(id->value).c_str());
                lua_rawseti(L, -2, i++);
            }
        }
    }
    return 1;
}
int l_hierarchy_is_ancestor(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity ancestor = lua_resolve_entity(L, 1, ctx);
    entt::entity e = lua_resolve_entity(L, 2, ctx);
    lua_pushboolean(L, ancestor != entt::null && e != entt::null && ctx->scene->is_ancestor(ancestor, e));
    return 1;
}

// --- component API ---
static std::string lua_check_string_at(lua_State* L, int idx) {
    const char* s = luaL_checkstring(L, idx);
    return s ? std::string(s) : std::string();
}

int l_component_has(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity e = ctx->entity;
    int compIdx = 1;
    if (lua_gettop(L) >= 2) { e = lua_resolve_entity(L, 1, ctx); compIdx = 2; }
    else { compIdx = 1; }
    const std::string comp = lua_check_string_at(L, compIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    auto& r = ctx->scene->registry();
    bool has = false;
    if (comp == "Transform") has = r.any_of<Transform>(e);
    else if (comp == "Name") has = r.any_of<Name>(e);
    else if (comp == "Visibility") has = r.any_of<Visibility>(e);
    else if (comp == "MeshRenderer") has = r.any_of<MeshRenderer>(e);
    else if (comp == "Camera") has = r.any_of<CameraComponent>(e);
    else if (comp == "Light") has = r.any_of<LightComponent>(e);
    else if (comp == "Material") has = r.any_of<MaterialComponent>(e);
    else if (comp == "SpriteRenderer") has = r.any_of<SpriteRenderer>(e);
    else if (comp == "Canvas") has = r.any_of<CanvasComponent>(e);
    else if (comp == "RectTransform") has = r.any_of<RectTransform>(e);
    else if (comp == "UIPanel") has = r.any_of<UIPanel>(e);
    else if (comp == "UIImage") has = r.any_of<UIImage>(e);
    else if (comp == "UILabel") has = r.any_of<UILabel>(e);
    else if (comp == "UIMask") has = r.any_of<UIMask>(e);
    else if (comp == "UIButton") has = r.any_of<UIButton>(e);
    else if (comp == "UICheckbox") has = r.any_of<UICheckbox>(e);
    else if (comp == "UIToggle") has = r.any_of<UIToggle>(e);
    else if (comp == "UISlider") has = r.any_of<UISlider>(e);
    else if (comp == "UIProgressBar") has = r.any_of<UIProgressBar>(e);
    else if (comp == "UIInputField") has = r.any_of<UIInputField>(e);
    else if (comp == "UIDropdown") has = r.any_of<UIDropdown>(e);
    else if (comp == "UIScrollView") has = r.any_of<UIScrollView>(e);
    else if (comp == "UICanvasGroup") has = r.any_of<UICanvasGroup>(e);
    else if (comp == "LayoutGroup") has = r.any_of<LayoutGroup>(e);
    else if (comp == "Script") has = r.any_of<ScriptComponent>(e);
    else if (comp == "ID") has = r.any_of<ID>(e);
    lua_pushboolean(L, has);
    return 1;
}

static void push_component_table(lua_State* L, Scene& scene, entt::entity e, const std::string& comp) {
    auto& r = scene.registry();
    if (comp == "Transform") {
        if (auto* c = r.try_get<Transform>(e)) {
            lua_newtable(L);
            push_vec3(L, c->position); lua_setfield(L, -2, "position");
            push_quat(L, c->rotation); lua_setfield(L, -2, "rotation");
            push_vec3(L, c->scale); lua_setfield(L, -2, "scale");
            return;
        }
    } else if (comp == "Name") {
        if (auto* c = r.try_get<Name>(e)) { lua_newtable(L); lua_pushstring(L, c->value.c_str()); lua_setfield(L, -2, "value"); return; }
    } else if (comp == "Visibility") {
        if (auto* c = r.try_get<Visibility>(e)) { lua_newtable(L); lua_pushboolean(L, c->visible); lua_setfield(L, -2, "visible"); return; }
    } else if (comp == "MeshRenderer") {
        if (auto* c = r.try_get<MeshRenderer>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, (lua_Integer)c->primitive); lua_setfield(L, -2, "primitive");
            push_vec4(L, c->baseColor); lua_setfield(L, -2, "baseColor");
            lua_pushboolean(L, c->castShadows); lua_setfield(L, -2, "castShadows");
            lua_pushboolean(L, c->receiveShadows); lua_setfield(L, -2, "receiveShadows");
            return;
        }
    } else if (comp == "Camera") {
        if (auto* c = r.try_get<CameraComponent>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->fovY); lua_setfield(L, -2, "fovY");
            lua_pushnumber(L, c->nearPlane); lua_setfield(L, -2, "nearPlane");
            lua_pushnumber(L, c->farPlane); lua_setfield(L, -2, "farPlane");
            lua_pushboolean(L, c->primary); lua_setfield(L, -2, "primary");
            lua_pushboolean(L, c->orthographic); lua_setfield(L, -2, "orthographic");
            lua_pushnumber(L, c->orthoSize); lua_setfield(L, -2, "orthoSize");
            return;
        }
    } else if (comp == "Light") {
        if (auto* c = r.try_get<LightComponent>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, (lua_Integer)c->type); lua_setfield(L, -2, "type");
            push_vec3(L, c->color); lua_setfield(L, -2, "color");
            lua_pushnumber(L, c->intensity); lua_setfield(L, -2, "intensity");
            lua_pushnumber(L, c->range); lua_setfield(L, -2, "range");
            lua_pushnumber(L, c->spotInner); lua_setfield(L, -2, "spotInner");
            lua_pushnumber(L, c->spotOuter); lua_setfield(L, -2, "spotOuter");
            lua_pushboolean(L, c->castShadows); lua_setfield(L, -2, "castShadows");
            lua_pushnumber(L, c->shadowBias); lua_setfield(L, -2, "shadowBias");
            lua_pushnumber(L, c->shadowNormalBias); lua_setfield(L, -2, "shadowNormalBias");
            lua_pushnumber(L, c->shadowStrength); lua_setfield(L, -2, "shadowStrength");
            lua_pushnumber(L, c->shadowSoftness); lua_setfield(L, -2, "shadowSoftness");
            lua_pushinteger(L, c->shadowResolution); lua_setfield(L, -2, "shadowResolution");
            lua_pushnumber(L, c->shadowNear); lua_setfield(L, -2, "shadowNear");
            lua_pushnumber(L, c->shadowFar); lua_setfield(L, -2, "shadowFar");
            lua_pushnumber(L, c->shadowDistance); lua_setfield(L, -2, "shadowDistance");
            return;
        }
    } else if (comp == "Material") {
        if (auto* c = r.try_get<MaterialComponent>(e)) {
            lua_newtable(L);
            lua_newtable(L);
            for (size_t i = 0; i < c->slots.size(); ++i) {
                lua_pushstring(L, c->slots[i].materialPath.c_str());
                lua_rawseti(L, -2, (lua_Integer)i + 1);
            }
            lua_setfield(L, -2, "slots");
            return;
        }
    } else if (comp == "Script") {
        if (auto* c = r.try_get<ScriptComponent>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, (lua_Integer)c->language); lua_setfield(L, -2, "language");
            lua_pushstring(L, c->scriptPath.c_str()); lua_setfield(L, -2, "scriptPath");
            lua_pushboolean(L, c->enabled); lua_setfield(L, -2, "enabled");
            return;
        }
    } else if (comp == "SpriteRenderer") {
        if (auto* c = r.try_get<SpriteRenderer>(e)) {
            lua_newtable(L);
            lua_pushstring(L, c->texturePath.c_str()); lua_setfield(L, -2, "texturePath");
            push_vec4(L, c->color); lua_setfield(L, -2, "color");
            lua_pushnumber(L, c->size.x); lua_setfield(L, -2, "sizeX");
            lua_pushnumber(L, c->size.y); lua_setfield(L, -2, "sizeY");
            lua_pushnumber(L, c->pivot.x); lua_setfield(L, -2, "pivotX");
            lua_pushnumber(L, c->pivot.y); lua_setfield(L, -2, "pivotY");
            lua_pushboolean(L, c->flipX); lua_setfield(L, -2, "flipX");
            lua_pushboolean(L, c->flipY); lua_setfield(L, -2, "flipY");
            lua_pushinteger(L, (lua_Integer)c->filter); lua_setfield(L, -2, "filter");
            lua_pushinteger(L, (lua_Integer)c->wrap); lua_setfield(L, -2, "wrap");
            lua_pushinteger(L, c->sortingLayer); lua_setfield(L, -2, "sortingLayer");
            lua_pushinteger(L, c->orderInLayer); lua_setfield(L, -2, "orderInLayer");
            lua_pushinteger(L, (lua_Integer)c->cull); lua_setfield(L, -2, "cull");
            return;
        }
    } else if (comp == "Canvas") {
        if (auto* c = r.try_get<CanvasComponent>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, (lua_Integer)c->renderMode); lua_setfield(L, -2, "renderMode");
            lua_pushinteger(L, (lua_Integer)c->scaleMode); lua_setfield(L, -2, "scaleMode");
            lua_pushnumber(L, c->referenceResolution.x); lua_setfield(L, -2, "referenceWidth");
            lua_pushnumber(L, c->referenceResolution.y); lua_setfield(L, -2, "referenceHeight");
            lua_pushnumber(L, c->matchWidthOrHeight); lua_setfield(L, -2, "matchWidthOrHeight");
            lua_pushnumber(L, c->scaleFactor); lua_setfield(L, -2, "scaleFactor");
            lua_pushinteger(L, (lua_Integer)c->screenMatchMode); lua_setfield(L, -2, "screenMatchMode");
            lua_pushnumber(L, c->referencePixelsPerUnit); lua_setfield(L, -2, "referencePixelsPerUnit");
            lua_pushnumber(L, c->fallbackScreenDPI); lua_setfield(L, -2, "fallbackScreenDPI");
            lua_pushinteger(L, (lua_Integer)c->physicalUnit); lua_setfield(L, -2, "physicalUnit");
            lua_pushnumber(L, c->planeDistance); lua_setfield(L, -2, "planeDistance");
            lua_pushinteger(L, c->sortOrder); lua_setfield(L, -2, "sortOrder");
            lua_pushboolean(L, c->pixelPerfect); lua_setfield(L, -2, "pixelPerfect");
            lua_pushstring(L, c->targetCamera.valid() ? uuid_to_string(c->targetCamera).c_str() : ""); lua_setfield(L, -2, "targetCamera");
            lua_pushstring(L, c->themePath.c_str()); lua_setfield(L, -2, "themePath");
            push_vec4(L, c->backgroundColor); lua_setfield(L, -2, "backgroundColor");
            return;
        }
    } else if (comp == "RectTransform") {
        if (auto* c = r.try_get<RectTransform>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->anchorMin.x); lua_setfield(L, -2, "anchorMinX");
            lua_pushnumber(L, c->anchorMin.y); lua_setfield(L, -2, "anchorMinY");
            lua_pushnumber(L, c->anchorMax.x); lua_setfield(L, -2, "anchorMaxX");
            lua_pushnumber(L, c->anchorMax.y); lua_setfield(L, -2, "anchorMaxY");
            lua_pushnumber(L, c->pivot.x); lua_setfield(L, -2, "pivotX");
            lua_pushnumber(L, c->pivot.y); lua_setfield(L, -2, "pivotY");
            lua_pushnumber(L, c->anchoredPosition.x); lua_setfield(L, -2, "positionX");
            lua_pushnumber(L, c->anchoredPosition.y); lua_setfield(L, -2, "positionY");
            lua_pushnumber(L, c->sizeDelta.x); lua_setfield(L, -2, "sizeX");
            lua_pushnumber(L, c->sizeDelta.y); lua_setfield(L, -2, "sizeY");
            return;
        }
    } else if (comp == "UIPanel") {
        if (auto* c = r.try_get<UIPanel>(e)) {
            lua_newtable(L);
            push_vec4(L, c->background.tint); lua_setfield(L, -2, "color");
            lua_pushboolean(L, c->raycastTarget); lua_setfield(L, -2, "raycastTarget");
            return;
        }
    } else if (comp == "UILabel") {
        if (auto* c = r.try_get<UILabel>(e)) {
            lua_newtable(L);
            lua_pushstring(L, c->text.text.c_str()); lua_setfield(L, -2, "text");
            push_vec4(L, c->text.color); lua_setfield(L, -2, "color");
            lua_pushnumber(L, c->text.fontSize); lua_setfield(L, -2, "fontSize");
            return;
        }
    } else if (comp == "UIButton") {
        if (auto* c = r.try_get<UIButton>(e)) {
            lua_newtable(L);
            lua_pushboolean(L, c->isOn); lua_setfield(L, -2, "isOn");
            lua_pushboolean(L, c->state.hovered); lua_setfield(L, -2, "hovered");
            lua_pushboolean(L, c->state.pressed); lua_setfield(L, -2, "pressed");
            lua_pushboolean(L, c->state.clicked); lua_setfield(L, -2, "clicked");
            lua_pushboolean(L, c->interactable); lua_setfield(L, -2, "interactable");
            lua_pushstring(L, c->text.c_str()); lua_setfield(L, -2, "text");
            return;
        }
    } else if (comp == "UICheckbox") {
        if (auto* c = r.try_get<UICheckbox>(e)) {
            lua_newtable(L);
            lua_pushboolean(L, c->checked); lua_setfield(L, -2, "checked");
            lua_pushboolean(L, c->state.clicked); lua_setfield(L, -2, "clicked");
            return;
        }
    } else if (comp == "UIToggle") {
        if (auto* c = r.try_get<UIToggle>(e)) {
            lua_newtable(L);
            lua_pushboolean(L, c->on); lua_setfield(L, -2, "on");
            lua_pushboolean(L, c->state.clicked); lua_setfield(L, -2, "clicked");
            return;
        }
    } else if (comp == "UISlider") {
        if (auto* c = r.try_get<UISlider>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->value); lua_setfield(L, -2, "value");
            lua_pushnumber(L, c->minValue); lua_setfield(L, -2, "minValue");
            lua_pushnumber(L, c->maxValue); lua_setfield(L, -2, "maxValue");
            return;
        }
    } else if (comp == "UIProgressBar") {
        if (auto* c = r.try_get<UIProgressBar>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->value); lua_setfield(L, -2, "value");
            lua_pushnumber(L, c->minValue); lua_setfield(L, -2, "minValue");
            lua_pushnumber(L, c->maxValue); lua_setfield(L, -2, "maxValue");
            return;
        }
    } else if (comp == "UIInputField") {
        if (auto* c = r.try_get<UIInputField>(e)) {
            lua_newtable(L);
            lua_pushstring(L, c->text.c_str()); lua_setfield(L, -2, "text");
            lua_pushboolean(L, c->state.focused); lua_setfield(L, -2, "focused");
            return;
        }
    } else if (comp == "UIDropdown") {
        if (auto* c = r.try_get<UIDropdown>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, c->selected); lua_setfield(L, -2, "selected");
            lua_pushboolean(L, c->open); lua_setfield(L, -2, "open");
            return;
        }
    } else if (comp == "UIScrollView") {
        if (auto* c = r.try_get<UIScrollView>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->scrollPosition.x); lua_setfield(L, -2, "scrollX");
            lua_pushnumber(L, c->scrollPosition.y); lua_setfield(L, -2, "scrollY");
            lua_pushnumber(L, c->contentSize.x); lua_setfield(L, -2, "contentWidth");
            lua_pushnumber(L, c->contentSize.y); lua_setfield(L, -2, "contentHeight");
            return;
        }
    } else if (comp == "UIScrollbar") {
        if (auto* c = r.try_get<UIScrollbar>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->value); lua_setfield(L, -2, "value");
            lua_pushnumber(L, c->size); lua_setfield(L, -2, "size");
            lua_pushboolean(L, c->horizontal); lua_setfield(L, -2, "horizontal");
            return;
        }
    } else if (comp == "UITabBar") {
        if (auto* c = r.try_get<UITabBar>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, c->selected); lua_setfield(L, -2, "selected");
            lua_newtable(L);
            for (size_t i = 0; i < c->tabs.size(); ++i) {
                lua_pushstring(L, c->tabs[i].c_str());
                lua_rawseti(L, -2, (lua_Integer)i + 1);
            }
            lua_setfield(L, -2, "tabs");
            return;
        }
    } else if (comp == "UIRadioGroup") {
        if (auto* c = r.try_get<UIRadioGroup>(e)) {
            lua_newtable(L);
            lua_pushinteger(L, c->selected); lua_setfield(L, -2, "selected");
            lua_newtable(L);
            for (size_t i = 0; i < c->options.size(); ++i) {
                lua_pushstring(L, c->options[i].c_str());
                lua_rawseti(L, -2, (lua_Integer)i + 1);
            }
            lua_setfield(L, -2, "options");
            return;
        }
    } else if (comp == "UITooltip") {
        if (auto* c = r.try_get<UITooltip>(e)) {
            lua_newtable(L);
            lua_pushstring(L, c->text.c_str()); lua_setfield(L, -2, "text");
            lua_pushnumber(L, c->fontSize); lua_setfield(L, -2, "fontSize");
            return;
        }
    } else if (comp == "UICanvasGroup") {
        if (auto* c = r.try_get<UICanvasGroup>(e)) {
            lua_newtable(L);
            lua_pushnumber(L, c->alpha); lua_setfield(L, -2, "alpha");
            lua_pushboolean(L, c->interactable); lua_setfield(L, -2, "interactable");
            return;
        }
    } else if (comp == "Gui") {
        if (auto* c = r.try_get<GuiComponent>(e)) {
            lua_newtable(L);
            lua_pushstring(L, c->texturePath.c_str()); lua_setfield(L, -2, "texturePath");
            push_vec4(L, c->color); lua_setfield(L, -2, "color");
            lua_pushboolean(L, c->isHovered); lua_setfield(L, -2, "isHovered");
            lua_pushboolean(L, c->isPressed); lua_setfield(L, -2, "isPressed");
            lua_pushboolean(L, c->isToggled); lua_setfield(L, -2, "isToggled");
            lua_pushboolean(L, c->clickSounds); lua_setfield(L, -2, "clickSounds");
            return;
        }
    } else if (comp == "ID") {
        if (auto* c = r.try_get<ID>(e)) { lua_newtable(L); lua_pushstring(L, uuid_to_string(c->value).c_str()); lua_setfield(L, -2, "value"); return; }
    }
    lua_pushnil(L);
}

int l_component_get(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushnil(L); return 1; }
    entt::entity e = ctx->entity;
    int compIdx = 1;
    if (lua_gettop(L) >= 2) { e = lua_resolve_entity(L, 1, ctx); compIdx = 2; }
    const std::string comp = lua_check_string_at(L, compIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushnil(L); return 1; }
    push_component_table(L, *ctx->scene, e, comp);
    return 1;
}

static bool set_component_from_table(lua_State* L, int tblIdx, Scene& scene, entt::entity e, const std::string& comp) {
    if (!lua_istable(L, tblIdx)) return false;
    auto& r = scene.registry();
    if (comp == "Transform") {
        auto* c = r.try_get<Transform>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "position"); if (lua_istable(L, -1)) c->position = read_vec3(L, -1, c->position); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "rotation"); if (lua_istable(L, -1)) c->rotation = read_quat(L, -1, c->rotation); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "scale"); if (lua_istable(L, -1)) c->scale = read_vec3(L, -1, c->scale); lua_pop(L, 1);
        return true;
    } else if (comp == "Name") {
        auto* c = r.try_get<Name>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "value"); if (lua_isstring(L, -1)) c->value = lua_tostring(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "Visibility") {
        auto* c = r.try_get<Visibility>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "visible"); if (lua_isboolean(L, -1)) c->visible = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "MeshRenderer") {
        auto* c = r.try_get<MeshRenderer>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "primitive"); if (lua_isnumber(L, -1)) c->primitive = (PrimitiveMesh)lua_tointeger(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "baseColor"); if (lua_istable(L, -1)) c->baseColor = read_vec4(L, -1, c->baseColor); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "castShadows"); if (lua_isboolean(L, -1)) c->castShadows = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "receiveShadows"); if (lua_isboolean(L, -1)) c->receiveShadows = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "Camera") {
        auto* c = r.try_get<CameraComponent>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "fovY"); if (lua_isnumber(L, -1)) c->fovY = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "nearPlane"); if (lua_isnumber(L, -1)) c->nearPlane = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "farPlane"); if (lua_isnumber(L, -1)) c->farPlane = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "primary"); if (lua_isboolean(L, -1)) { bool p = lua_toboolean(L, -1); if (p) scene.set_primary_camera(e); else c->primary = false; } lua_pop(L, 1);
        lua_getfield(L, tblIdx, "orthographic"); if (lua_isboolean(L, -1)) c->orthographic = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "orthoSize"); if (lua_isnumber(L, -1)) c->orthoSize = std::clamp((f32)lua_tonumber(L, -1), 0.001f, 10000.0f); lua_pop(L, 1);
        return true;
    } else if (comp == "Light") {
        auto* c = r.try_get<LightComponent>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "type"); if (lua_isnumber(L, -1)) c->type = (LightType)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "color"); if (lua_istable(L, -1)) c->color = read_vec3(L, -1, c->color); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "intensity"); if (lua_isnumber(L, -1)) c->intensity = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "range"); if (lua_isnumber(L, -1)) c->range = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "spotInner"); if (lua_isnumber(L, -1)) c->spotInner = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "spotOuter"); if (lua_isnumber(L, -1)) c->spotOuter = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "castShadows"); if (lua_isboolean(L, -1)) c->castShadows = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowBias"); if (lua_isnumber(L, -1)) c->shadowBias = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 0.05f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowNormalBias"); if (lua_isnumber(L, -1)) c->shadowNormalBias = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowStrength"); if (lua_isnumber(L, -1)) c->shadowStrength = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowSoftness"); if (lua_isnumber(L, -1)) c->shadowSoftness = std::max(0.0f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowResolution"); if (lua_isnumber(L, -1)) c->shadowResolution = std::clamp((int)lua_tointeger(L, -1), 256, 4096); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowNear"); if (lua_isnumber(L, -1)) c->shadowNear = std::max(0.01f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowFar"); if (lua_isnumber(L, -1)) c->shadowFar = std::max(0.1f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "shadowDistance"); if (lua_isnumber(L, -1)) c->shadowDistance = std::max(1.0f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        c->shadowFar = std::max(c->shadowFar, c->shadowNear + 0.1f);
        return true;
    } else if (comp == "Material") {
        auto* c = r.try_get<MaterialComponent>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "slots");
        if (lua_istable(L, -1)) {
            c->slots.clear();
            size_t n = lua_rawlen(L, -1);
            for (size_t i = 1; i <= n; ++i) {
                lua_rawgeti(L, -1, (lua_Integer)i);
                MaterialSlot s;
                s.local = false;
                if (lua_isstring(L, -1)) s.materialPath = lua_tostring(L, -1);
                else if (lua_istable(L, -1)) { lua_getfield(L, -1, "path"); if (lua_isstring(L, -1)) s.materialPath = lua_tostring(L, -1); lua_pop(L, 1); }
                c->slots.push_back(std::move(s));
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
        return true;
    } else if (comp == "SpriteRenderer") {
        auto* c = r.try_get<SpriteRenderer>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "texturePath"); if (lua_isstring(L, -1)) c->texturePath = lua_tostring(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "color"); if (lua_istable(L, -1)) c->color = read_vec4(L, -1, c->color); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sizeX"); if (lua_isnumber(L, -1)) c->size.x = std::max(0.000001f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sizeY"); if (lua_isnumber(L, -1)) c->size.y = std::max(0.000001f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "pivotX"); if (lua_isnumber(L, -1)) c->pivot.x = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "pivotY"); if (lua_isnumber(L, -1)) c->pivot.y = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "flipX"); if (lua_isboolean(L, -1)) c->flipX = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "flipY"); if (lua_isboolean(L, -1)) c->flipY = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "filter"); if (lua_isnumber(L, -1)) c->filter = (TextureFilter)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "wrap"); if (lua_isnumber(L, -1)) c->wrap = (TextureWrap)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sortingLayer"); if (lua_isnumber(L, -1)) c->sortingLayer = (int)lua_tointeger(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "orderInLayer"); if (lua_isnumber(L, -1)) c->orderInLayer = (int)lua_tointeger(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "cull"); if (lua_isnumber(L, -1)) c->cull = (CullMode)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        return true;
    } else if (comp == "Canvas") {
        auto* c = r.try_get<CanvasComponent>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "renderMode"); if (lua_isnumber(L, -1)) c->renderMode = (CanvasRenderMode)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "scaleMode"); if (lua_isnumber(L, -1)) c->scaleMode = (CanvasScaleMode)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "referenceWidth"); if (lua_isnumber(L, -1)) c->referenceResolution.x = std::max(1.0f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "referenceHeight"); if (lua_isnumber(L, -1)) c->referenceResolution.y = std::max(1.0f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "matchWidthOrHeight"); if (lua_isnumber(L, -1)) c->matchWidthOrHeight = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "scaleFactor"); if (lua_isnumber(L, -1)) c->scaleFactor = std::max((f32)lua_tonumber(L, -1), 0.0001f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "screenMatchMode"); if (lua_isnumber(L, -1)) c->screenMatchMode = (CanvasScreenMatchMode)std::clamp((int)lua_tointeger(L, -1), 0, 2); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "referencePixelsPerUnit"); if (lua_isnumber(L, -1)) c->referencePixelsPerUnit = std::max((f32)lua_tonumber(L, -1), 0.0001f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "fallbackScreenDPI"); if (lua_isnumber(L, -1)) c->fallbackScreenDPI = std::max((f32)lua_tonumber(L, -1), 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "physicalUnit"); if (lua_isnumber(L, -1)) c->physicalUnit = (CanvasPhysicalUnit)std::clamp((int)lua_tointeger(L, -1), 0, 4); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "planeDistance"); if (lua_isnumber(L, -1)) c->planeDistance = std::max(0.01f, (f32)lua_tonumber(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sortOrder"); if (lua_isnumber(L, -1)) c->sortOrder = (int)lua_tointeger(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "pixelPerfect"); if (lua_isboolean(L, -1)) c->pixelPerfect = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "targetCamera"); if (lua_isstring(L, -1)) c->targetCamera = uuid_from_string(lua_tostring(L, -1)); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "themePath"); if (lua_isstring(L, -1)) c->themePath = lua_tostring(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "backgroundColor"); if (lua_istable(L, -1)) c->backgroundColor = read_vec4(L, -1, c->backgroundColor); lua_pop(L, 1);
        return true;
    } else if (comp == "RectTransform") {
        auto* c = r.try_get<RectTransform>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "anchorMinX"); if (lua_isnumber(L, -1)) c->anchorMin.x = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "anchorMinY"); if (lua_isnumber(L, -1)) c->anchorMin.y = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "anchorMaxX"); if (lua_isnumber(L, -1)) c->anchorMax.x = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "anchorMaxY"); if (lua_isnumber(L, -1)) c->anchorMax.y = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "pivotX"); if (lua_isnumber(L, -1)) c->pivot.x = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "pivotY"); if (lua_isnumber(L, -1)) c->pivot.y = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "positionX"); if (lua_isnumber(L, -1)) c->anchoredPosition.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "positionY"); if (lua_isnumber(L, -1)) c->anchoredPosition.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sizeX"); if (lua_isnumber(L, -1)) c->sizeDelta.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "sizeY"); if (lua_isnumber(L, -1)) c->sizeDelta.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UIPanel") {
        auto* c = r.try_get<UIPanel>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "color"); if (lua_istable(L, -1)) c->background.tint = read_vec4(L, -1, c->background.tint); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "raycastTarget"); if (lua_isboolean(L, -1)) c->raycastTarget = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UILabel") {
        auto* c = r.try_get<UILabel>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "text"); if (lua_isstring(L, -1)) c->text.text = lua_tostring(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "color"); if (lua_istable(L, -1)) c->text.color = read_vec4(L, -1, c->text.color); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "fontSize"); if (lua_isnumber(L, -1)) c->text.fontSize = std::clamp((f32)lua_tonumber(L, -1), 1.0f, 512.0f); lua_pop(L, 1);
        return true;
    } else if (comp == "UIButton") {
        auto* c = r.try_get<UIButton>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "isOn"); if (lua_isboolean(L, -1)) c->isOn = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "interactable"); if (lua_isboolean(L, -1)) c->interactable = lua_toboolean(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "text"); if (lua_isstring(L, -1)) c->text = lua_tostring(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UICheckbox") {
        auto* c = r.try_get<UICheckbox>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "checked"); if (lua_isboolean(L, -1)) c->checked = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UIToggle") {
        auto* c = r.try_get<UIToggle>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "on"); if (lua_isboolean(L, -1)) c->on = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UISlider") {
        auto* c = r.try_get<UISlider>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "value"); if (lua_isnumber(L, -1)) c->value = std::clamp((f32)lua_tonumber(L, -1), c->minValue, c->maxValue); lua_pop(L, 1);
        return true;
    } else if (comp == "UIProgressBar") {
        auto* c = r.try_get<UIProgressBar>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "value"); if (lua_isnumber(L, -1)) c->value = std::clamp((f32)lua_tonumber(L, -1), c->minValue, c->maxValue); lua_pop(L, 1);
        return true;
    } else if (comp == "UIInputField") {
        auto* c = r.try_get<UIInputField>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "text"); if (lua_isstring(L, -1)) { c->text = lua_tostring(L, -1); c->caret = (int)c->text.size(); } lua_pop(L, 1);
        return true;
    } else if (comp == "UIDropdown") {
        auto* c = r.try_get<UIDropdown>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "selected"); if (lua_isnumber(L, -1)) c->selected = std::clamp((int)lua_tointeger(L, -1), 0, (int)std::max(c->options.size(), (size_t)1) - 1); lua_pop(L, 1);
        return true;
    } else if (comp == "UIScrollView") {
        auto* c = r.try_get<UIScrollView>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "scrollX"); if (lua_isnumber(L, -1)) c->scrollPosition.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "scrollY"); if (lua_isnumber(L, -1)) c->scrollPosition.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UIScrollbar") {
        auto* c = r.try_get<UIScrollbar>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "value"); if (lua_isnumber(L, -1)) c->value = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "size"); if (lua_isnumber(L, -1)) c->size = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        return true;
    } else if (comp == "UITabBar") {
        auto* c = r.try_get<UITabBar>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "selected"); if (lua_isnumber(L, -1)) c->selected = std::clamp((int)lua_tointeger(L, -1), 0, (int)std::max(c->tabs.size(), (size_t)1) - 1); lua_pop(L, 1);
        return true;
    } else if (comp == "UIRadioGroup") {
        auto* c = r.try_get<UIRadioGroup>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "selected"); if (lua_isnumber(L, -1)) c->selected = std::clamp((int)lua_tointeger(L, -1), 0, (int)std::max(c->options.size(), (size_t)1) - 1); lua_pop(L, 1);
        return true;
    } else if (comp == "UITooltip") {
        auto* c = r.try_get<UITooltip>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "text"); if (lua_isstring(L, -1)) c->text = lua_tostring(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "UICanvasGroup") {
        auto* c = r.try_get<UICanvasGroup>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "alpha"); if (lua_isnumber(L, -1)) c->alpha = std::clamp((f32)lua_tonumber(L, -1), 0.0f, 1.0f); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "interactable"); if (lua_isboolean(L, -1)) c->interactable = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    } else if (comp == "Script") {
        auto* c = r.try_get<ScriptComponent>(e); if (!c) return false;
        lua_getfield(L, tblIdx, "language"); if (lua_isnumber(L, -1)) c->language = (ScriptLanguage)lua_tointeger(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "scriptPath"); if (lua_isstring(L, -1)) c->scriptPath = lua_tostring(L, -1); lua_pop(L, 1);
        lua_getfield(L, tblIdx, "enabled"); if (lua_isboolean(L, -1)) c->enabled = lua_toboolean(L, -1); lua_pop(L, 1);
        return true;
    }
    return false;
}

int l_component_set(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity e = ctx->entity;
    int compIdx = 1, tblIdx = 2;
    if (lua_gettop(L) >= 3) { e = lua_resolve_entity(L, 1, ctx); compIdx = 2; tblIdx = 3; }
    else { compIdx = 1; tblIdx = 2; }
    const std::string comp = lua_check_string_at(L, compIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    bool ok = set_component_from_table(L, tblIdx, *ctx->scene, e, comp);
    lua_pushboolean(L, ok);
    return 1;
}

int l_component_add(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity e = ctx->entity; int compIdx = 1;
    if (lua_gettop(L) >= 2) { e = lua_resolve_entity(L, 1, ctx); compIdx = 2; }
    const std::string comp = lua_check_string_at(L, compIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    auto& r = ctx->scene->registry();
    bool ok = true;
    if (comp == "Transform" && !r.any_of<Transform>(e)) r.emplace<Transform>(e);
    else if (comp == "Name" && !r.any_of<Name>(e)) r.emplace<Name>(e, Name{"Entity"});
    else if (comp == "Visibility" && !r.any_of<Visibility>(e)) r.emplace<Visibility>(e);
    else if (comp == "MeshRenderer" && !r.any_of<MeshRenderer>(e)) r.emplace<MeshRenderer>(e);
    else if (comp == "Camera" && !r.any_of<CameraComponent>(e)) { r.emplace<CameraComponent>(e); }
    else if (comp == "Light" && !r.any_of<LightComponent>(e)) r.emplace<LightComponent>(e);
    else if (comp == "Material" && !r.any_of<MaterialComponent>(e)) { auto& mc=r.emplace<MaterialComponent>(e); mc.slots.push_back(MaterialSlot{}); }
    else if (comp == "SpriteRenderer" && !r.any_of<SpriteRenderer>(e)) r.emplace<SpriteRenderer>(e);
    else if (comp == "Canvas") {
        if (!r.any_of<CanvasComponent>(e)) r.emplace<CanvasComponent>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    } else if (comp == "RectTransform" && !r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    else if (comp == "UIPanel") {
        if (!r.any_of<UIPanel>(e)) r.emplace<UIPanel>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIImage") {
        if (!r.any_of<UIImage>(e)) r.emplace<UIImage>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UILabel") {
        if (!r.any_of<UILabel>(e)) r.emplace<UILabel>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIButton") {
        if (!r.any_of<UIButton>(e)) r.emplace<UIButton>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UICheckbox") {
        if (!r.any_of<UICheckbox>(e)) r.emplace<UICheckbox>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIToggle") {
        if (!r.any_of<UIToggle>(e)) r.emplace<UIToggle>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UISlider") {
        if (!r.any_of<UISlider>(e)) r.emplace<UISlider>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIProgressBar") {
        if (!r.any_of<UIProgressBar>(e)) r.emplace<UIProgressBar>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIInputField") {
        if (!r.any_of<UIInputField>(e)) r.emplace<UIInputField>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIDropdown") {
        if (!r.any_of<UIDropdown>(e)) r.emplace<UIDropdown>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UIMask" && !r.any_of<UIMask>(e)) r.emplace<UIMask>(e);
    else if (comp == "UIScrollView") {
        if (!r.any_of<UIScrollView>(e)) r.emplace<UIScrollView>(e);
        if (!r.any_of<RectTransform>(e)) r.emplace<RectTransform>(e);
    }
    else if (comp == "UICanvasGroup" && !r.any_of<UICanvasGroup>(e)) r.emplace<UICanvasGroup>(e);
    else if (comp == "Script" && !r.any_of<ScriptComponent>(e)) r.emplace<ScriptComponent>(e);
    else ok = r.any_of<Transform,Name,Visibility,MeshRenderer,CameraComponent,LightComponent,MaterialComponent,SpriteRenderer,CanvasComponent,RectTransform,UIPanel,ScriptComponent,ID>(e); // already has or unknown
    lua_pushboolean(L, ok);
    return 1;
}

int l_component_remove(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->scene) { lua_pushboolean(L, false); return 1; }
    entt::entity e = ctx->entity; int compIdx = 1;
    if (lua_gettop(L) >= 2) { e = lua_resolve_entity(L, 1, ctx); compIdx = 2; }
    const std::string comp = lua_check_string_at(L, compIdx);
    if (e == entt::null || !ctx->scene->registry().valid(e)) { lua_pushboolean(L, false); return 1; }
    auto& r = ctx->scene->registry();
    bool ok = true;
    if (comp == "MeshRenderer") r.remove<MeshRenderer>(e);
    else if (comp == "Camera") r.remove<CameraComponent>(e);
    else if (comp == "Light") r.remove<LightComponent>(e);
    else if (comp == "Material") r.remove<MaterialComponent>(e);
    else if (comp == "SpriteRenderer") r.remove<SpriteRenderer>(e);
    else if (comp == "Canvas") r.remove<CanvasComponent>(e);
    else if (comp == "RectTransform") r.remove<RectTransform>(e);
    else if (comp == "UIPanel") r.remove<UIPanel>(e);
    else if (comp == "Script") r.remove<ScriptComponent>(e); // ScriptSystem cleanup pass will handle instance
    else if (comp == "Visibility") r.remove<Visibility>(e);
    else ok = false; // don't allow removing Transform/Name/ID/Hierarchy/WorldTransform via script
    lua_pushboolean(L, ok);
    return 1;
}

// --- scene API ---
int l_scene_load(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->sys) { lua_pushboolean(L, false); return 1; }
    const char* p = luaL_checkstring(L, 1);
    if (!p || !*p) { lua_pushboolean(L, false); return 1; }
    ScriptSceneRequest req;
    req.type = ScriptSceneRequest::Type::Load;
    req.path = p;
    ctx->sys->request_scene(req);
    lua_pushboolean(L, true);
    return 1;
}
int l_scene_reload(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->sys) { lua_pushboolean(L, false); return 1; }
    ScriptSceneRequest req;
    req.type = ScriptSceneRequest::Type::Reload;
    ctx->sys->request_scene(req);
    lua_pushboolean(L, true);
    return 1;
}
int l_scene_current(lua_State* L) {
    auto* ctx = get_ctx(L);
    if (!ctx || !ctx->sys) { lua_pushnil(L); return 1; }
    const std::string& p = ctx->sys->current_scene_path();
    if (p.empty()) { lua_pushnil(L); return 1; }
    lua_pushstring(L, p.c_str());
    return 1;
}

// --- assets API ---
static std::string asset_key_from_lua(const std::string& p) {
    std::string s = p;
    for (char& c : s) if (c == '\\') c = '/';
    while (!s.empty() && s[0] == '/') s.erase(s.begin());
    if (s.rfind("./", 0) == 0) s = s.substr(2);
    if (s.rfind("assets/", 0) != 0 && s.rfind("kitsu://", 0) != 0) s = "assets/" + s;
    return asset_pack_normalize_key(s);
}
int l_assets_exists(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* p = luaL_checkstring(L, 1);
    if (!p) { lua_pushboolean(L, false); return 1; }
    const std::string key = asset_key_from_lua(p);
    if (const AssetPack* pack = assets_embedded()) {
        if (asset_pack_has(*pack, key)) { lua_pushboolean(L, true); return 1; }
    }
    std::filesystem::path fs = ctx ? resolve_asset_path(ctx->projectRoot, p) : std::filesystem::path(p);
    std::error_code ec;
    lua_pushboolean(L, std::filesystem::exists(fs, ec));
    return 1;
}
int l_assets_read_text(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* p = luaL_checkstring(L, 1);
    if (!p) { lua_pushnil(L); return 1; }
    const std::string key = asset_key_from_lua(p);
    std::string text;
    if (const AssetPack* pack = assets_embedded()) {
        if (asset_pack_read_text(*pack, key, text)) { lua_pushlstring(L, text.data(), text.size()); return 1; }
    }
    std::filesystem::path fs = ctx ? resolve_asset_path(ctx->projectRoot, p) : std::filesystem::path(p);
    std::ifstream f(fs, std::ios::binary);
    if (!f) { lua_pushnil(L); return 1; }
    std::ostringstream ss; ss << f.rdbuf();
    text = ss.str();
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}
int l_assets_resolve(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* p = luaL_checkstring(L, 1);
    if (!p) { lua_pushnil(L); return 1; }
    std::filesystem::path fs = ctx ? resolve_asset_path(ctx->projectRoot, p) : std::filesystem::path(p);
    lua_pushstring(L, fs.generic_string().c_str());
    return 1;
}

// --- storage API (small per-project save files) ---
std::filesystem::path storage_path(const LuaBindingCtx* ctx,
                                   const std::string& rawKey) {
    std::string key = rawKey.empty() ? "data" : rawKey;
    std::string clean;
    clean.reserve(key.size());
    for (char c : key) {
        if (c == '\\') c = '/';
        if (std::isalnum((unsigned char)c) || c == '_' || c == '-' ||
            c == '.' || c == '/') {
            clean += c;
        } else {
            clean += '_';
        }
    }
    while (!clean.empty() && clean.front() == '/') clean.erase(clean.begin());
    for (size_t pos = clean.find(".."); pos != std::string::npos;
         pos = clean.find("..")) {
        clean.replace(pos, 2, "__");
    }
    if (clean.empty()) clean = "data";
    std::filesystem::path root =
        ctx != nullptr ? ctx->projectRoot : std::filesystem::path(".");
    if (root.empty()) root = ".";
    return root / "savedata" / clean;
}
int l_storage_read(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* key = luaL_checkstring(L, 1);
    if (!key) { lua_pushnil(L); return 1; }
    std::ifstream file(storage_path(ctx, key), std::ios::binary);
    if (!file) { lua_pushnil(L); return 1; }
    std::ostringstream ss;
    ss << file.rdbuf();
    const std::string text = ss.str();
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}
int l_storage_write(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* key = luaL_checkstring(L, 1);
    size_t size = 0;
    const char* data = luaL_checklstring(L, 2, &size);
    if (!key || !data) { lua_pushboolean(L, false); return 1; }
    const std::filesystem::path path = storage_path(ctx, key);
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) { lua_pushboolean(L, false); return 1; }
    file.write(data, (std::streamsize)size);
    lua_pushboolean(L, file.good());
    return 1;
}
int l_storage_exists(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* key = luaL_checkstring(L, 1);
    if (!key) { lua_pushboolean(L, false); return 1; }
    std::error_code ec;
    lua_pushboolean(L, std::filesystem::exists(storage_path(ctx, key), ec));
    return 1;
}
int l_storage_remove(lua_State* L) {
    auto* ctx = get_ctx(L);
    const char* key = luaL_checkstring(L, 1);
    if (!key) { lua_pushboolean(L, false); return 1; }
    std::error_code ec;
    lua_pushboolean(L, std::filesystem::remove(storage_path(ctx, key), ec));
    return 1;
}

// --- window API (thin SDL wrappers for runtime options) ---
int l_window_set_fullscreen(lua_State* L) {
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (window == nullptr) { lua_pushboolean(L, false); return 1; }
    const bool on = lua_gettop(L) >= 1 ? lua_toboolean(L, 1) != 0 : true;
    const Uint32 flags = SDL_GetWindowFlags(window);
    const bool current =
        (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0;
    if (current != on) {
        SDL_SetWindowFullscreen(window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    lua_pushboolean(L, true);
    return 1;
}
int l_window_get_fullscreen(lua_State* L) {
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (window == nullptr) { lua_pushboolean(L, false); return 1; }
    const Uint32 flags = SDL_GetWindowFlags(window);
    lua_pushboolean(L,
                    (flags & (SDL_WINDOW_FULLSCREEN |
                              SDL_WINDOW_FULLSCREEN_DESKTOP)) != 0);
    return 1;
}
int l_window_set_vsync(lua_State* L) {
    const bool on = lua_gettop(L) >= 1 ? lua_toboolean(L, 1) != 0 : true;
    lua_pushboolean(L, SDL_GL_SetSwapInterval(on ? 1 : 0) == 0);
    return 1;
}
int l_window_get_vsync(lua_State* L) {
    lua_pushboolean(L, SDL_GL_GetSwapInterval() != 0);
    return 1;
}
int l_window_set_size(lua_State* L) {
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (window == nullptr) { lua_pushboolean(L, false); return 1; }
    const int width = std::max(1, (int)luaL_optinteger(L, 1, 1280));
    const int height = std::max(1, (int)luaL_optinteger(L, 2, 720));
    SDL_SetWindowSize(window, width, height);
    lua_pushboolean(L, true);
    return 1;
}
int l_window_get_size(lua_State* L) {
    SDL_Window* window = SDL_GetKeyboardFocus();
    int width = 0, height = 0;
    if (window != nullptr) SDL_GetWindowSize(window, &width, &height);
    lua_pushinteger(L, width);
    lua_pushinteger(L, height);
    return 2;
}
int l_window_quit(lua_State* L) {
    SDL_Event event;
    std::memset(&event, 0, sizeof(event));
    event.type = SDL_QUIT;
    lua_pushboolean(L, SDL_PushEvent(&event) >= 0);
    return 1;
}

void open_kitsu_api(lua_State* L) {
    // log
    lua_newtable(L);
    lua_pushcfunction(L, l_log_info); lua_setfield(L, -2, "info");
    lua_pushcfunction(L, l_log_warn); lua_setfield(L, -2, "warn");
    lua_pushcfunction(L, l_log_error); lua_setfield(L, -2, "error");
    lua_setglobal(L, "log");

    // input
    lua_newtable(L);
    lua_pushcfunction(L, l_input_action_down); lua_setfield(L, -2, "action_down");
    lua_pushcfunction(L, l_input_action_pressed); lua_setfield(L, -2, "action_pressed");
    lua_pushcfunction(L, l_input_action_released); lua_setfield(L, -2, "action_released");
    lua_pushcfunction(L, l_input_axis); lua_setfield(L, -2, "axis");
    lua_setglobal(L, "input");

    // time
    lua_newtable(L);
    lua_pushcfunction(L, l_time_dt); lua_setfield(L, -2, "dt");
    lua_setglobal(L, "time");

    // entity
    lua_newtable(L);
    lua_pushcfunction(L, l_entity_name); lua_setfield(L, -2, "name");
    lua_pushcfunction(L, l_entity_id); lua_setfield(L, -2, "id");
    lua_pushcfunction(L, l_entity_valid); lua_setfield(L, -2, "valid");
    lua_pushcfunction(L, l_entity_find); lua_setfield(L, -2, "find");
    lua_pushcfunction(L, l_entity_find_all); lua_setfield(L, -2, "find_all");
    lua_pushcfunction(L, l_entity_find_by_id); lua_setfield(L, -2, "find_by_id");
    lua_pushcfunction(L, l_entity_create); lua_setfield(L, -2, "create");
    lua_pushcfunction(L, l_entity_destroy); lua_setfield(L, -2, "destroy");
    lua_pushcfunction(L, l_entity_set_name); lua_setfield(L, -2, "set_name");
    lua_pushcfunction(L, l_entity_get_name); lua_setfield(L, -2, "get_name");
    lua_setglobal(L, "entity");

    // transform (legacy convenience)
    lua_newtable(L);
    lua_pushcfunction(L, l_transform_get_position); lua_setfield(L, -2, "get_position");
    lua_pushcfunction(L, l_transform_set_position); lua_setfield(L, -2, "set_position");
    lua_pushcfunction(L, l_transform_get_scale); lua_setfield(L, -2, "get_scale");
    lua_pushcfunction(L, l_transform_set_scale); lua_setfield(L, -2, "set_scale");
    lua_pushcfunction(L, l_transform_translate); lua_setfield(L, -2, "translate");
    lua_setglobal(L, "transform");

    // hierarchy
    lua_newtable(L);
    lua_pushcfunction(L, l_hierarchy_get_parent); lua_setfield(L, -2, "get_parent");
    lua_pushcfunction(L, l_hierarchy_set_parent); lua_setfield(L, -2, "set_parent");
    lua_pushcfunction(L, l_hierarchy_get_children); lua_setfield(L, -2, "get_children");
    lua_pushcfunction(L, l_hierarchy_is_ancestor); lua_setfield(L, -2, "is_ancestor");
    lua_setglobal(L, "hierarchy");

    // component
    lua_newtable(L);
    lua_pushcfunction(L, l_component_has); lua_setfield(L, -2, "has");
    lua_pushcfunction(L, l_component_get); lua_setfield(L, -2, "get");
    lua_pushcfunction(L, l_component_set); lua_setfield(L, -2, "set");
    lua_pushcfunction(L, l_component_add); lua_setfield(L, -2, "add");
    lua_pushcfunction(L, l_component_remove); lua_setfield(L, -2, "remove");
    lua_setglobal(L, "component");

    // scene
    lua_newtable(L);
    lua_pushcfunction(L, l_scene_load); lua_setfield(L, -2, "load");
    lua_pushcfunction(L, l_scene_reload); lua_setfield(L, -2, "reload");
    lua_pushcfunction(L, l_scene_current); lua_setfield(L, -2, "current");
    lua_setglobal(L, "scene");

    // assets
    lua_newtable(L);
    lua_pushcfunction(L, l_assets_exists); lua_setfield(L, -2, "exists");
    lua_pushcfunction(L, l_assets_read_text); lua_setfield(L, -2, "read_text");
    lua_pushcfunction(L, l_assets_resolve); lua_setfield(L, -2, "resolve");
    lua_setglobal(L, "assets");

    // storage (per-project user data, saved next to the project)
    lua_newtable(L);
    lua_pushcfunction(L, l_storage_read); lua_setfield(L, -2, "read");
    lua_pushcfunction(L, l_storage_write); lua_setfield(L, -2, "write");
    lua_pushcfunction(L, l_storage_exists); lua_setfield(L, -2, "exists");
    lua_pushcfunction(L, l_storage_remove); lua_setfield(L, -2, "remove");
    lua_setglobal(L, "storage");

    // window (runtime graphics options)
    lua_newtable(L);
    lua_pushcfunction(L, l_window_set_fullscreen); lua_setfield(L, -2, "set_fullscreen");
    lua_pushcfunction(L, l_window_get_fullscreen); lua_setfield(L, -2, "get_fullscreen");
    lua_pushcfunction(L, l_window_set_vsync); lua_setfield(L, -2, "set_vsync");
    lua_pushcfunction(L, l_window_get_vsync); lua_setfield(L, -2, "get_vsync");
    lua_pushcfunction(L, l_window_set_size); lua_setfield(L, -2, "set_size");
    lua_pushcfunction(L, l_window_get_size); lua_setfield(L, -2, "get_size");
    lua_pushcfunction(L, l_window_quit); lua_setfield(L, -2, "quit");
    lua_setglobal(L, "window");
}

void sandbox_lua(lua_State* L) {
    // Minimal sandbox: remove dangerous libs/functions.
    const char* nilGlobals[] = {"os", "io", "package", "dofile", "loadfile", "require", nullptr};
    for (int i = 0; nilGlobals[i]; ++i) {
        lua_pushnil(L);
        lua_setglobal(L, nilGlobals[i]);
    }
    // Keep debug off by default.
    lua_pushnil(L);
    lua_setglobal(L, "debug");
}

} // namespace

struct ScriptSystem::Instance {
    ScriptLanguage language = ScriptLanguage::Lua;
    std::string path;
    std::filesystem::file_time_type mtime{};
    void* nativeHandle = nullptr;
    lua_State* L = nullptr;
    bool started = false;
    bool failed = false;
    bool wasEnabled = false; // para detectar cambios de enabled y disparar on_enable/on_disable
    std::vector<ScriptFieldDef> schema;
};

bool ScriptSystem::init(const ScriptRuntimeConfig& cfg) {
    cfg_ = cfg;
    logs_.clear();
    sceneRequest_ = {};
    luaAvailable_ = true;
    log::info("ScriptSystem: inicializado (Lua=%s, C++=%s)",
              cfg_.enableLua ? "on" : "off", cfg_.enableCpp ? "on" : "off");
    return true;
}

ScriptSceneRequest ScriptSystem::consume_scene_request() {
    ScriptSceneRequest r = sceneRequest_;
    sceneRequest_ = {};
    return r;
}

void ScriptSystem::shutdown() {
    for (auto& [k, inst] : instances_) {
        if (inst) {
            if (inst->L) { lua_close(inst->L); inst->L = nullptr; }
            if (inst->nativeHandle) { SDL_UnloadObject(inst->nativeHandle); inst->nativeHandle = nullptr; }
            delete inst;
        }
    }
    instances_.clear();
    deferredDestroys_.clear();
    sceneRequest_ = {};
}

void ScriptSystem::release_instance(Instance* inst) {
    if (!inst) return;
    if (inst->L) lua_close(inst->L);
    if (inst->nativeHandle) SDL_UnloadObject(inst->nativeHandle);
    delete inst;
}

void ScriptSystem::clear_entity(entt::entity e) {
    const u64 key = (u64)entt::to_integral(e);
    auto it = instances_.find(key);
    if (it == instances_.end()) return;
    release_instance(it->second);
    instances_.erase(it);
}

void ScriptSystem::entity_destroyed(Scene& scene, entt::entity e, const InputMapState& input) {
    const u64 key = (u64)entt::to_integral(e);
    auto it = instances_.find(key);
    if (it != instances_.end() && it->second) {
        if (scene.registry().valid(e)) {
            lua_call_hook(it->second, scene, e, "on_destroy", 0.0f, input, logs_);
        }
        release_instance(it->second);
    }
    instances_.erase(key);
}

void ScriptSystem::begin_frame(Scene&, f32, const InputMapState&) {}
void ScriptSystem::end_frame() {}

bool ScriptSystem::lua_load_instance(ScriptSystem::Instance* inst, Scene& scene, entt::entity e,
                              const ScriptRuntimeConfig& cfg, std::vector<ScriptLogEntry>& logs) {
    if (inst->L) { lua_close(inst->L); inst->L = nullptr; }
    inst->L = luaL_newstate();
    if (!inst->L) return false;
    luaL_openlibs(inst->L);
    if (cfg.sandboxLua) sandbox_lua(inst->L);
    open_kitsu_api(inst->L);

    auto* ctx = static_cast<LuaBindingCtx*>(lua_newuserdata(inst->L, sizeof(LuaBindingCtx)));
    new (ctx) LuaBindingCtx{};
    ctx->sys = nullptr; // set by caller through hook/update context
    ctx->scene = &scene;
    ctx->entity = e;
    ctx->logs = &logs;
    ctx->deferredDestroys = nullptr;
    ctx->projectRoot = cfg.projectRoot;

    // Ensure C++ destructor runs when Lua GC collects the userdata.
    if (luaL_newmetatable(inst->L, "KitsuScriptCtx")) {
        lua_pushcfunction(inst->L, [](lua_State* L) -> int {
            auto* p = static_cast<LuaBindingCtx*>(lua_touserdata(L, 1));
            if (p) p->~LuaBindingCtx();
            return 0;
        });
        lua_setfield(inst->L, -2, "__gc");
    }
    lua_setmetatable(inst->L, -2);
    lua_setfield(inst->L, LUA_REGISTRYINDEX, "kitsu_ctx");

    const std::string rawSrc = read_script_source(cfg.projectRoot, inst->path);
    const std::string src = preprocess_export_syntax(rawSrc);
    if (src.empty()) {
        { ScriptLogEntry se; se.level=log::Level::Error; se.message="Lua: no se pudo leer " + inst->path; logs.push_back(std::move(se)); }
        return false;
    }
    if (luaL_loadbuffer(inst->L, src.c_str(), src.size(), inst->path.c_str()) != LUA_OK) {
        const char* err = lua_tostring(inst->L, -1);
        { ScriptLogEntry se; se.level=log::Level::Error; se.message=std::string("Lua load: ") + (err ? err : "error"); logs.push_back(std::move(se)); }
        lua_pop(inst->L, 1);
        return false;
    }
    if (lua_pcall(inst->L, 0, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(inst->L, -1);
        { ScriptLogEntry se; se.level=log::Level::Error; se.message=std::string("Lua run: ") + (err ? err : "error"); logs.push_back(std::move(se)); }
        lua_pop(inst->L, 1);
        return false;
    }
    inst->failed = false;
    return true;
}

static ScriptFieldType script_type_from_string(const std::string& s) {
    if (s == "bool") return ScriptFieldType::Bool;
    if (s == "int") return ScriptFieldType::Int;
    if (s == "float" || s == "number") return ScriptFieldType::Float;
    if (s == "string") return ScriptFieldType::String;
    if (s == "vec2") return ScriptFieldType::Vec2;
    if (s == "vec3") return ScriptFieldType::Vec3;
    if (s == "vec4") return ScriptFieldType::Vec4;
    if (s == "color") return ScriptFieldType::Color;
    if (s == "enum") return ScriptFieldType::Enum;
    if (s == "asset") return ScriptFieldType::Asset;
    if (s == "entity") return ScriptFieldType::Entity;
    if (s == "array") return ScriptFieldType::Array;
    if (s == "object") return ScriptFieldType::Object;
    if (s == "group") return ScriptFieldType::Group;
    return ScriptFieldType::Float;
}

static ScriptFieldValue script_default_value(ScriptFieldType t) {
    ScriptFieldValue v; v.type = t;
    switch (t) {
        case ScriptFieldType::Bool: v.data = false; break;
        case ScriptFieldType::Int: v.data = (i64)0; break;
        case ScriptFieldType::Float: v.data = 0.0; break;
        case ScriptFieldType::String: case ScriptFieldType::Asset: case ScriptFieldType::Entity: v.data = std::string(); break;
        case ScriptFieldType::Vec2: v.data = Vec2(0.0f); break;
        case ScriptFieldType::Vec3: v.data = Vec3(0.0f); break;
        case ScriptFieldType::Vec4: case ScriptFieldType::Color: v.data = Vec4(1.0f); break;
        case ScriptFieldType::Enum: v.data = std::string(); break;
        case ScriptFieldType::Array: v.data = std::make_shared<ScriptArray>(); break;
        case ScriptFieldType::Object: case ScriptFieldType::Group: v.data = std::make_shared<ScriptObject>(); break;
    }
    return v;
}

static Vec3 lua_read_vec3_table(lua_State* L, int idx, const Vec3& def) {
    if (!lua_istable(L, idx)) return def; Vec3 v = def;
    lua_rawgeti(L, idx, 1); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 2); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 3); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "x"); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "y"); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "z"); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    return v;
}
static Vec4 lua_read_vec4_table(lua_State* L, int idx, const Vec4& def) {
    if (!lua_istable(L, idx)) return def; Vec4 v = def;
    lua_rawgeti(L, idx, 1); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 2); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 3); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_rawgeti(L, idx, 4); if (lua_isnumber(L, -1)) v.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "r"); if (lua_isnumber(L, -1)) v.x = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "g"); if (lua_isnumber(L, -1)) v.y = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "b"); if (lua_isnumber(L, -1)) v.z = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    lua_getfield(L, idx, "a"); if (lua_isnumber(L, -1)) v.w = (f32)lua_tonumber(L, -1); lua_pop(L, 1);
    return v;
}

static ScriptFieldDef parse_property_def(lua_State* L, const std::string& key, int idx);
static ScriptFieldValue lua_read_value(lua_State* L, int idx, const ScriptFieldDef& def) {
    ScriptFieldValue v = script_default_value(def.type);
    if (idx < 0) idx = lua_gettop(L) + idx + 1;
    switch (def.type) {
        case ScriptFieldType::Bool: v.data = (bool)lua_toboolean(L, idx); break;
        case ScriptFieldType::Int: v.data = (i64)lua_tointeger(L, idx); break;
        case ScriptFieldType::Float: v.data = (double)lua_tonumber(L, idx); break;
        case ScriptFieldType::String: case ScriptFieldType::Asset: case ScriptFieldType::Entity:
            v.data = lua_type(L, idx) == LUA_TSTRING ? std::string(lua_tostring(L, idx)) : std::string(); break;
        case ScriptFieldType::Enum:
            v.enumValue = lua_type(L, idx) == LUA_TSTRING ? lua_tostring(L, idx) : ""; v.data = v.enumValue; break;
        case ScriptFieldType::Vec2: {
            Vec2 vv(0.0f); if (lua_istable(L,idx)) { lua_rawgeti(L,idx,1); if(lua_isnumber(L,-1)) vv.x=(f32)lua_tonumber(L,-1); lua_pop(L,1); lua_rawgeti(L,idx,2); if(lua_isnumber(L,-1)) vv.y=(f32)lua_tonumber(L,-1); lua_pop(L,1);} v.data=vv; break; }
        case ScriptFieldType::Vec3: v.data = lua_read_vec3_table(L, idx, Vec3(0.0f)); break;
        case ScriptFieldType::Vec4: case ScriptFieldType::Color: v.data = lua_read_vec4_table(L, idx, Vec4(1,1,1,1)); break;
        case ScriptFieldType::Array: {
            auto arr = std::make_shared<ScriptArray>(); if (lua_istable(L, idx)) { size_t n = lua_rawlen(L, idx); for (size_t i=1;i<=n;++i){ lua_rawgeti(L,idx,(lua_Integer)i); if(def.itemDef) arr->push_back(lua_read_value(L,-1,*def.itemDef)); lua_pop(L,1);} } v.data = arr; break; }
        case ScriptFieldType::Object: case ScriptFieldType::Group: {
            auto obj = std::make_shared<ScriptObject>(); if (lua_istable(L,idx)) { for (const auto& c : def.children) { lua_getfield(L,idx,c.key.c_str()); ScriptObjectField f; f.key=c.key; f.value = lua_isnil(L,-1)?c.defaultValue:lua_read_value(L,-1,c); obj->push_back(std::move(f)); lua_pop(L,1);} } v.data=obj; break; }
    }
    return v;
}

static void lua_push_script_value(lua_State* L, const ScriptFieldValue& v) {
    switch (v.type) {
        case ScriptFieldType::Bool: lua_pushboolean(L, std::get<bool>(v.data)); break;
        case ScriptFieldType::Int: lua_pushinteger(L, (lua_Integer)std::get<i64>(v.data)); break;
        case ScriptFieldType::Float: lua_pushnumber(L, std::get<double>(v.data)); break;
        case ScriptFieldType::String: case ScriptFieldType::Asset: case ScriptFieldType::Entity: lua_pushstring(L, std::get<std::string>(v.data).c_str()); break;
        case ScriptFieldType::Enum: lua_pushstring(L, v.enumValue.c_str()); break;
        case ScriptFieldType::Vec2: { auto vv=std::get<Vec2>(v.data); lua_newtable(L); lua_pushnumber(L,vv.x); lua_rawseti(L,-2,1); lua_pushnumber(L,vv.x); lua_setfield(L,-2,"x"); lua_pushnumber(L,vv.y); lua_rawseti(L,-2,2); lua_pushnumber(L,vv.y); lua_setfield(L,-2,"y"); break; }
        case ScriptFieldType::Vec3: { auto vv=std::get<Vec3>(v.data); lua_newtable(L); lua_pushnumber(L,vv.x); lua_rawseti(L,-2,1); lua_pushnumber(L,vv.x); lua_setfield(L,-2,"x"); lua_pushnumber(L,vv.y); lua_rawseti(L,-2,2); lua_pushnumber(L,vv.y); lua_setfield(L,-2,"y"); lua_pushnumber(L,vv.z); lua_rawseti(L,-2,3); lua_pushnumber(L,vv.z); lua_setfield(L,-2,"z"); break; }
        case ScriptFieldType::Vec4: case ScriptFieldType::Color: { auto vv=std::get<Vec4>(v.data); lua_newtable(L); lua_pushnumber(L,vv.x); lua_rawseti(L,-2,1); lua_pushnumber(L,vv.x); lua_setfield(L,-2,"r"); lua_pushnumber(L,vv.y); lua_rawseti(L,-2,2); lua_pushnumber(L,vv.y); lua_setfield(L,-2,"g"); lua_pushnumber(L,vv.z); lua_rawseti(L,-2,3); lua_pushnumber(L,vv.z); lua_setfield(L,-2,"b"); lua_pushnumber(L,vv.w); lua_rawseti(L,-2,4); lua_pushnumber(L,vv.w); lua_setfield(L,-2,"a"); break; }
        case ScriptFieldType::Array: { const auto& arr=script_array(v); lua_newtable(L); for(size_t i=0;i<arr.size();++i){ lua_push_script_value(L,arr[i]); lua_rawseti(L,-2,(lua_Integer)i+1);} break; }
        case ScriptFieldType::Object: case ScriptFieldType::Group: { const auto& obj=script_object(v); lua_newtable(L); for(const auto& f:obj){ lua_push_script_value(L,f.value); lua_setfield(L,-2,f.key.c_str()); } break; }
    }
}

static ScriptFieldDef parse_property_def(lua_State* L, const std::string& key, int idx) {
    if (idx < 0) idx = lua_gettop(L) + idx + 1;
    ScriptFieldDef def; def.key = key; def.name = key;
    if (!lua_istable(L, idx)) {
        if (lua_isboolean(L, idx)) { def.type=ScriptFieldType::Bool; def.defaultValue=script_default_value(def.type); def.defaultValue.data=(bool)lua_toboolean(L,idx); }
        else if (lua_isinteger(L, idx)) { def.type=ScriptFieldType::Int; def.defaultValue=script_default_value(def.type); def.defaultValue.data=(i64)lua_tointeger(L,idx); }
        else if (lua_isnumber(L, idx)) { def.type=ScriptFieldType::Float; def.defaultValue=script_default_value(def.type); def.defaultValue.data=(double)lua_tonumber(L,idx); }
        else if (lua_isstring(L, idx)) { def.type=ScriptFieldType::String; def.defaultValue=script_default_value(def.type); def.defaultValue.data=std::string(lua_tostring(L,idx)); }
        else { def.defaultValue = script_default_value(ScriptFieldType::Float); }
        return def;
    }

    // Plain value table: `export axis = {0, 1, 0}` or `export tint = {r=..., g=...}`.
    // Infer the field type from its shape when no explicit definition keys exist.
    const auto has_field = [L, idx](const char* name) {
        lua_getfield(L, idx, name);
        const bool has = !lua_isnil(L, -1);
        lua_pop(L, 1);
        return has;
    };
    if (!has_field("type") && !has_field("value") && !has_field("fields") &&
        !has_field("item") && !has_field("options")) {
        const int len = (int)lua_rawlen(L, idx);
        if (has_field("r") && has_field("g") && has_field("b")) {
            def.type = ScriptFieldType::Color;
        } else if (has_field("x") && has_field("y")) {
            def.type = has_field("w") ? ScriptFieldType::Vec4
                      : (has_field("z") ? ScriptFieldType::Vec3 : ScriptFieldType::Vec2);
        } else if (len == 2) {
            def.type = ScriptFieldType::Vec2;
        } else if (len == 3) {
            def.type = ScriptFieldType::Vec3;
        } else if (len == 4) {
            def.type = ScriptFieldType::Vec4;
        } else {
            return def; // Not a recognized plain value table; leave as Float default.
        }
        def.defaultValue = lua_read_value(L, idx, def);
        return def;
    }

    lua_getfield(L,idx,"type"); if (lua_isstring(L,-1)) def.type=script_type_from_string(lua_tostring(L,-1)); lua_pop(L,1);
    lua_getfield(L,idx,"name"); if (lua_isstring(L,-1)) def.name=lua_tostring(L,-1); lua_pop(L,1);
    lua_getfield(L,idx,"tooltip"); if (lua_isstring(L,-1)) def.tooltip=lua_tostring(L,-1); lua_pop(L,1);
    lua_getfield(L,idx,"min"); if (lua_isnumber(L,-1)) { def.min=(float)lua_tonumber(L,-1); def.hasMin=true; } lua_pop(L,1);
    lua_getfield(L,idx,"max"); if (lua_isnumber(L,-1)) { def.max=(float)lua_tonumber(L,-1); def.hasMax=true; } lua_pop(L,1);
    lua_getfield(L,idx,"step"); if (lua_isnumber(L,-1)) { def.step=(float)lua_tonumber(L,-1); def.hasStep=true; } lua_pop(L,1);
    lua_getfield(L,idx,"assetKind"); if (lua_isstring(L,-1)) def.assetKind=lua_tostring(L,-1); lua_pop(L,1);
    lua_getfield(L,idx,"options"); if (lua_istable(L,-1)) { size_t n=lua_rawlen(L,-1); for(size_t i=1;i<=n;++i){ lua_rawgeti(L,-1,(lua_Integer)i); if(lua_isstring(L,-1)) def.enumOptions.push_back(lua_tostring(L,-1)); lua_pop(L,1);} } lua_pop(L,1);
    def.defaultValue = script_default_value(def.type);
    if (def.type==ScriptFieldType::Enum && !def.enumOptions.empty()) { def.defaultValue.enumValue=def.enumOptions[0]; def.defaultValue.data=def.enumOptions[0]; }
    if (def.type==ScriptFieldType::Array) {
        lua_getfield(L,idx,"item");
        if (lua_isstring(L,-1)) { def.itemDef=std::make_shared<ScriptFieldDef>(); def.itemDef->type=script_type_from_string(lua_tostring(L,-1)); def.itemDef->defaultValue=script_default_value(def.itemDef->type); }
        else if (lua_istable(L,-1)) { auto d=parse_property_def(L,"item",-1); def.itemDef=std::make_shared<ScriptFieldDef>(std::move(d)); }
        lua_pop(L,1);
    }
    if (def.type==ScriptFieldType::Object || def.type==ScriptFieldType::Group) {
        def.isGroup = def.type==ScriptFieldType::Group;
        lua_getfield(L,idx,"fields");
        if (lua_istable(L,-1)) { lua_pushnil(L); while(lua_next(L,-2)!=0){ if(lua_isstring(L,-2)){ def.children.push_back(parse_property_def(L,lua_tostring(L,-2),-1)); } lua_pop(L,1);} }
        lua_pop(L,1);
    }
    lua_getfield(L,idx,"value"); if (!lua_isnil(L,-1)) def.defaultValue = lua_read_value(L,-1,def); lua_pop(L,1);
    if (def.type==ScriptFieldType::Asset) def.defaultValue.assetKind = def.assetKind;
    return def;
}

static void collect_property_keys_in_order(const std::string& src, std::vector<std::string>& out) {
    auto add = [&](const std::string& k) {
        if (k.empty()) return;
        for (const auto& e : out) if (e == k) return;
        out.push_back(k);
    };
    const size_t n = src.size();
    size_t i = 0;
    while (i < n) {
        // skip comments
        if (src[i] == '-' && i + 1 < n && src[i + 1] == '-') {
            size_t j = i + 2;
            if (j < n && src[j] == '[') {
                size_t k = j + 1, eq = 0;
                while (k < n && src[k] == '=') { ++eq; ++k; }
                if (k < n && src[k] == '[') {
                    std::string close = "]" + std::string(eq, '=') + "]";
                    size_t pos = src.find(close, k + 1);
                    i = (pos == std::string::npos) ? n : pos + close.size();
                    continue;
                }
            }
            size_t pos = src.find('\n', i);
            i = (pos == std::string::npos) ? n : pos + 1;
            continue;
        }
        // skip strings
        if (src[i] == '"' || src[i] == '\'') {
            char q = src[i++]; 
            while (i < n) {
                if (src[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (src[i] == q) { ++i; break; }
                ++i;
            }
            continue;
        }
        if (src[i] == '[') {
            size_t k = i + 1, eq = 0;
            while (k < n && src[k] == '=') { ++eq; ++k; }
            if (k < n && src[k] == '[') {
                std::string close = "]" + std::string(eq, '=') + "]";
                size_t pos = src.find(close, k + 1);
                i = (pos == std::string::npos) ? n : pos + close.size();
                continue;
            }
        }
        // export ident = ...
        if (is_ident_start(src[i])) {
            size_t j = i + 1;
            while (j < n && is_ident_char(src[j])) ++j;
            std::string word = src.substr(i, j - i);
            if (word == "export") {
                size_t k = j;
                while (k < n && (src[k] == ' ' || src[k] == '\t')) ++k;
                if (k < n && is_ident_start(src[k])) {
                    size_t m = k + 1;
                    while (m < n && is_ident_char(src[m])) ++m;
                    add(src.substr(k, m - k));
                    i = m;
                    continue;
                }
            }
            // Properties.ident or Properties["ident"]
            if (word == "Properties") {
                size_t k = j;
                while (k < n && (src[k] == ' ' || src[k] == '\t')) ++k;
                if (k < n && src[k] == '.') {
                    ++k;
                    while (k < n && (src[k] == ' ' || src[k] == '\t')) ++k;
                    if (k < n && is_ident_start(src[k])) {
                        size_t m = k + 1;
                        while (m < n && is_ident_char(src[m])) ++m;
                        // only count assignments (avoid Properties.foo in expressions? better include; duplicates harmless)
                        size_t p = m;
                        while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n')) ++p;
                        if (p < n && src[p] == '=') add(src.substr(k, m - k));
                        i = m;
                        continue;
                    }
                } else if (k < n && src[k] == '[') {
                    ++k;
                    while (k < n && (src[k] == ' ' || src[k] == '\t')) ++k;
                    char q = src[k];
                    if (q == '"' || q == '\'') {
                        ++k;
                        std::string key;
                        while (k < n && src[k] != q) { if (src[k] == '\\' && k+1<n) { key += src[k+1]; k+=2; } else { key += src[k++]; } }
                        if (k < n) ++k;
                        size_t p = k;
                        while (p < n && src[p] != ']') ++p;
                        if (p < n) ++p;
                        while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n')) ++p;
                        if (p < n && src[p] == '=') add(key);
                        i = k;
                        continue;
                    }
                } else if (k < n && src[k] == '=') {
                    // Properties = { key = ..., "key" = ..., [1] skip }
                    ++k;
                    while (k < n && (src[k] == ' ' || src[k] == '\t' || src[k] == '\r' || src[k] == '\n')) ++k;
                    if (k < n && src[k] == '{') {
                        ++k;
                        int depth = 1;
                        while (k < n && depth > 0) {
                            char c = src[k];
                            if (c == '"' || c == '\'') {
                                char q = c; ++k;
                                while (k < n) { if (src[k]=='\\' && k+1<n){k+=2;continue;} if(src[k]==q){++k;break;} ++k; }
                                continue;
                            }
                            if (c == '-' && k+1<n && src[k+1]=='-') { size_t e=src.find('\n',k); k=(e==std::string::npos)?n:e+1; continue; }
                            if (c == '{') { ++depth; ++k; continue; }
                            if (c == '}') { --depth; ++k; continue; }
                            if (depth == 1 && is_ident_start(c)) {
                                size_t m = k + 1;
                                while (m < n && is_ident_char(src[m])) ++m;
                                std::string key = src.substr(k, m-k);
                                size_t p = m;
                                while (p < n && (src[p]==' '||src[p]=='\t'||src[p]=='\r'||src[p]=='\n')) ++p;
                                if (p < n && src[p] == '=') add(key);
                                k = m;
                                continue;
                            }
                            ++k;
                        }
                        i = k;
                        continue;
                    }
                }
            }
            i = j;
            continue;
        }
        ++i;
    }
}

std::vector<ScriptFieldDef> ScriptSystem::parse_lua_properties(const std::filesystem::path& path, std::vector<ScriptLogEntry>& logs) {
    std::vector<ScriptFieldDef> defs;
    std::string rawSrc = read_file(path);
    if (rawSrc.empty() && assets_embedded()) {
        rawSrc = read_script_source({}, path.generic_string(), nullptr);
    }
    const std::string src = preprocess_export_syntax(rawSrc);
    if (src.empty()) return defs;
    lua_State* L = luaL_newstate(); if (!L) return defs;
    luaL_openlibs(L);
    const char* nilGlobals[] = {"os","io","package","dofile","loadfile","require","debug",nullptr};
    for(int i=0;nilGlobals[i];++i){ lua_pushnil(L); lua_setglobal(L,nilGlobals[i]); }
    if (luaL_loadbuffer(L, src.c_str(), src.size(), path.string().c_str()) != LUA_OK) { lua_close(L); return defs; }
    if (lua_pcall(L,0,0,0) != LUA_OK) { const char* err=lua_tostring(L,-1); ScriptLogEntry se; se.level=log::Level::Warn; se.message=std::string("Lua parse properties: ")+(err?err:"error"); logs.push_back(std::move(se)); lua_close(L); return defs; }
    lua_getglobal(L, "Properties");
    if (lua_istable(L,-1)) {
        std::vector<std::string> ordered;
        collect_property_keys_in_order(src, ordered);
        std::unordered_set<std::string> seen;
        for (const auto& k : ordered) {
            lua_getfield(L, -1, k.c_str());
            if (!lua_isnil(L, -1)) {
                defs.push_back(parse_property_def(L, k.c_str(), -1));
                seen.insert(k);
            }
            lua_pop(L, 1);
        }
        // Fallback for keys not detected in source scan.
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_isstring(L, -2)) {
                const char* k = lua_tostring(L, -2);
                if (k && seen.find(k) == seen.end()) {
                    defs.push_back(parse_property_def(L, k, -1));
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L,1); lua_close(L); return defs;
}

void ScriptSystem::push_value(lua_State* L, const ScriptFieldValue& v) { lua_push_script_value(L, v); }
ScriptFieldDef ScriptSystem::make_default_def(const std::string& key, ScriptFieldType t) { ScriptFieldDef d; d.key=d.name=key; d.type=t; d.defaultValue=script_default_value(t); return d; }

static void apply_properties_to_lua(lua_State* L, const std::vector<ScriptFieldDef>& schema,
                                    const std::unordered_map<std::string, ScriptFieldValue>& overrides) {
    lua_getglobal(L, "self");
    if (!lua_istable(L,-1)) { lua_pop(L,1); lua_newtable(L); lua_pushvalue(L,-1); lua_setglobal(L,"self"); }
    lua_newtable(L);
    for (const auto& def : schema) {
        ScriptFieldValue v = def.defaultValue;
        auto it = overrides.find(def.key);
        if (it != overrides.end()) v = it->second;
        lua_push_script_value(L, v);
        lua_pushvalue(L, -1);
        lua_setfield(L, -4, def.key.c_str());
        lua_setfield(L, -2, def.key.c_str());
    }
    lua_setfield(L, -2, "props");
    lua_pop(L,1);
}


void ScriptSystem::reload_if_needed(Scene& scene) {
    if (!cfg_.hotReload) return;
    const bool embedded = assets_embedded() != nullptr;
    auto view = scene.registry().view<ID, ScriptComponent>();
    for (auto [e, id, sc] : view.each()) {
        (void)id;
        if (!sc.enabled || sc.scriptPath.empty()) continue;
        const u64 key = (u64)entt::to_integral(e);

        if (embedded) {
            auto it = instances_.find(key);
            if (it != instances_.end() && it->second && !it->second->failed) continue;
            clear_entity(e);
            auto* inst = new Instance{};
            inst->language = sc.language;
            inst->path = sc.scriptPath;
            inst->mtime = {};
            if (sc.language == ScriptLanguage::Lua) {
                const std::string src = read_script_source(cfg_.projectRoot, sc.scriptPath);
                if (src.empty()) {
                    ScriptLogEntry se; se.level = log::Level::Error;
                    se.message = "Script empaquetado no encontrado: " + sc.scriptPath;
                    logs_.push_back(std::move(se));
                    delete inst;
                    continue;
                }
                std::filesystem::path tmp = std::filesystem::temp_directory_path() /
                    ("kitsu_script_" + std::to_string(key) + ".lua");
                { std::ofstream f(tmp, std::ios::binary); f << src; }
                inst->schema = parse_lua_properties(tmp, logs_);
                sc.schema = inst->schema;
                std::error_code ec; std::filesystem::remove(tmp, ec);
            }
            instances_[key] = inst;
            { ScriptLogEntry se; se.level = log::Level::Info; se.message = "Script cargado (pack): " + sc.scriptPath; logs_.push_back(std::move(se)); }
            if (sc.language == ScriptLanguage::Lua && cfg_.enableLua) {
                if (lua_load_instance(inst, scene, e, cfg_, logs_)) {
                    apply_properties_to_lua(inst->L, inst->schema, sc.overrides);
                    lua_call_hook(inst, scene, e, "on_start", 0.0f, {}, logs_);
                }
            }
            continue;
        }

        auto path = resolve_script_path(cfg_.projectRoot, sc.scriptPath);
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) continue;
        auto mt = std::filesystem::last_write_time(path, ec);
        auto it = instances_.find(key);
        if (it != instances_.end() && it->second && it->second->mtime == mt && !it->second->failed) continue;
        clear_entity(e);
        auto* inst = new Instance{};
        inst->language = sc.language;
        inst->path = path.string();
        inst->mtime = mt;
        if (sc.language == ScriptLanguage::Lua) {
            inst->schema = parse_lua_properties(path, logs_);
            sc.schema = inst->schema;
        }
        instances_[key] = inst;
        { ScriptLogEntry se; se.level=log::Level::Info; se.message="Script cargado: " + sc.scriptPath; logs_.push_back(std::move(se)); }
        if (sc.language == ScriptLanguage::Lua && cfg_.enableLua) {
            if (!lua_load_instance(inst, scene, e, cfg_, logs_)) inst->failed = true;
            else {
                apply_properties_to_lua(inst->L, inst->schema, sc.overrides);
                lua_call_hook(inst, scene, e, "on_start", 0.0f, {}, logs_);
            }
        }
    }
}


void ScriptSystem::lua_call_hook(ScriptSystem::Instance* inst, Scene& scene, entt::entity e,
                          const char* fnName, f32 dt, const InputMapState& input,
                          std::vector<ScriptLogEntry>& logs) {
    if (!inst || !inst->L || inst->failed) return;
    lua_getfield(inst->L, LUA_REGISTRYINDEX, "kitsu_ctx");
    auto* ctx = static_cast<LuaBindingCtx*>(lua_touserdata(inst->L, -1));
    lua_pop(inst->L, 1);
    if (ctx) { ctx->sys = this; ctx->scene = &scene; ctx->entity = e; ctx->dt = dt; ctx->input = &input; ctx->logs = &logs; ctx->deferredDestroys = &deferredDestroys_; ctx->projectRoot = cfg_.projectRoot; }

    lua_getglobal(inst->L, fnName);
    if (!lua_isfunction(inst->L, -1)) { lua_pop(inst->L, 1); return; }
    int nargs = 0;
    if (std::string(fnName) == "on_update") { lua_pushnumber(inst->L, dt); nargs = 1; }
    if (lua_pcall(inst->L, nargs, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(inst->L, -1);
        { ScriptLogEntry se; se.level=log::Level::Error; se.message=std::string("Lua ") + fnName + ": " + (err ? err : "error"); logs.push_back(std::move(se)); }
        lua_pop(inst->L, 1);
        inst->failed = true; // avoid spamming every frame; will reload on change
    }
}

void ScriptSystem::update(Scene& scene, f32 dt, const InputMapState& input) {
    reload_if_needed(scene);
    deferredDestroys_.clear();

    auto view = scene.registry().view<ID, ScriptComponent>();
    for (auto [e, id, sc] : view.each()) {
        (void)id;
        const u64 key = (u64)entt::to_integral(e);
        auto it = instances_.find(key);
        if (it == instances_.end() || !it->second) continue;
        Instance* inst = it->second;

        // Detectar cambios de enabled y disparar on_enable / on_disable.
        if (sc.enabled != inst->wasEnabled) {
            if (sc.enabled) {
                lua_call_hook(inst, scene, e, "on_enable", 0.0f, input, logs_);
            } else {
                lua_call_hook(inst, scene, e, "on_disable", 0.0f, input, logs_);
            }
            inst->wasEnabled = sc.enabled;
            if (inst->failed) continue;
        }

        if (!sc.enabled || sc.scriptPath.empty()) continue;

        if (sc.language == ScriptLanguage::Cpp) {
            if (!cfg_.enableCpp) continue;
            auto path = resolve_script_path(cfg_.projectRoot, sc.scriptPath);
            std::error_code ec;
            const auto ext = path.extension().string();
            if (ext == ".so" || ext == ".dylib" || ext == ".dll") {
                if (!inst->nativeHandle && std::filesystem::exists(path, ec)) {
                    inst->nativeHandle = SDL_LoadObject(path.string().c_str());
                    if (!inst->nativeHandle) {
                        { ScriptLogEntry se; se.level=log::Level::Error; se.message=std::string("C++ script load failed: ") + SDL_GetError(); logs_.push_back(std::move(se)); }
                        continue;
                    }
                    using Fn = void (*)();
                    if (auto fn = (Fn)SDL_LoadFunction(inst->nativeHandle, "kitsu_script_on_load")) fn();
                }
                if (inst->nativeHandle) {
                    using UpdateFn = void (*)(float);
                    if (!inst->started) {
                        if (auto fn = (void (*)())SDL_LoadFunction(inst->nativeHandle, "kitsu_script_on_create")) fn();
                        inst->started = true;
                    }
                    if (auto fn = (UpdateFn)SDL_LoadFunction(inst->nativeHandle, "kitsu_script_on_update")) fn(dt);
                }
            }
        } else if (sc.language == ScriptLanguage::Lua) {
            if (!cfg_.enableLua) continue;
            if (!inst->L && !inst->failed) {
                if (!lua_load_instance(inst, scene, e, cfg_, logs_)) { inst->failed = true; continue; }
                apply_properties_to_lua(inst->L, inst->schema, sc.overrides);
            }
            if (!inst->L) continue;
            apply_properties_to_lua(inst->L, inst->schema, sc.overrides);
            if (!inst->started) {
                lua_call_hook(inst, scene, e, "on_create", dt, input, logs_);
                inst->started = true;
                if (inst->failed) continue;
            }
            lua_call_hook(inst, scene, e, "on_update", dt, input, logs_);
        }
    }

    // Pasada de limpieza: instancias cuya entidad fue destruida o perdió su ScriptComponent.
    for (auto it = instances_.begin(); it != instances_.end(); ) {
        entt::entity e = static_cast<entt::entity>(it->first);
        bool stillValid = scene.registry().valid(e) && scene.registry().any_of<ScriptComponent>(e);
        if (!stillValid) {
            if (it->second) {
                if (scene.registry().valid(e)) {
                    lua_call_hook(it->second, scene, e, "on_destroy", 0.0f, input, logs_);
                }
                release_instance(it->second);
            }
            it = instances_.erase(it);
        } else {
            ++it;
        }
    }

    // Destrucciones diferidas solicitadas por scripts (seguro fuera de iteración de hooks).
    if (!deferredDestroys_.empty()) {
        // Dedup
        std::sort(deferredDestroys_.begin(), deferredDestroys_.end());
        deferredDestroys_.erase(std::unique(deferredDestroys_.begin(), deferredDestroys_.end()), deferredDestroys_.end());
        for (entt::entity e : deferredDestroys_) {
            if (scene.registry().valid(e)) {
                // Si tenía script, disparar on_destroy y limpiar instancia.
                if (scene.registry().any_of<ScriptComponent>(e)) {
                    entity_destroyed(scene, e, input);
                }
                if (scene.registry().valid(e)) scene.destroy_entity(e);
            } else {
                clear_entity(e);
            }
        }
        deferredDestroys_.clear();
    }
}

} // namespace kitsu
