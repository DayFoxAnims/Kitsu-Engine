#pragma once

struct lua_State;

#include "core/input_map.h"
#include "core/log.h"
#include "core/types.h"
#include "scene/scene.h"
#include "scripting/script_types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace kitsu {

struct ScriptRuntimeConfig {
    bool enableLua = true;
    bool enableCpp = true;
    bool hotReload = true;
    bool sandboxLua = true;
    std::filesystem::path projectRoot;
};

struct ScriptLogEntry {
    log::Level level = log::Level::Info;
    std::string message;
};

struct ScriptSceneRequest {
    enum class Type : u8 { None = 0, Load, Reload };
    Type type = Type::None;
    std::string path; // for Load: project/asset-relative or absolute
};

class ScriptSystem {
public:
    bool init(const ScriptRuntimeConfig& cfg);
    void shutdown();

    void begin_frame(Scene& scene, f32 dt, const InputMapState& input);
    void update(Scene& scene, f32 dt, const InputMapState& input);
    void end_frame();

    void reload_if_needed(Scene& scene);
    void clear_entity(entt::entity e);
    // Notifica que una entidad fue destruida (o perdió su ScriptComponent).
    // Llama a on_destroy si la entidad aún existe, luego limpia la instancia.
    void entity_destroyed(Scene& scene, entt::entity e, const InputMapState& input);

    bool has_scene_request() const { return sceneRequest_.type != ScriptSceneRequest::Type::None; }
    ScriptSceneRequest consume_scene_request();
    void request_scene(const ScriptSceneRequest& req) { sceneRequest_ = req; }
    void set_current_scene_path(const std::string& p) { currentScenePath_ = p; }
    const std::string& current_scene_path() const { return currentScenePath_; }

    const std::vector<ScriptLogEntry>& logs() const { return logs_; }
    void clear_logs() { logs_.clear(); }

    static std::vector<ScriptFieldDef> parse_lua_properties(const std::filesystem::path& path, std::vector<ScriptLogEntry>& logs);
    static void push_value(lua_State* L, const ScriptFieldValue& v);
    static ScriptFieldDef make_default_def(const std::string& key, ScriptFieldType t);

private:
    struct Instance;
    void release_instance(Instance* inst);

    static bool lua_load_instance(Instance* inst, Scene& scene, entt::entity e,
                                  const ScriptRuntimeConfig& cfg, std::vector<ScriptLogEntry>& logs);
    void lua_call_hook(Instance* inst, Scene& scene, entt::entity e,
                       const char* fnName, f32 dt, const InputMapState& input,
                       std::vector<ScriptLogEntry>& logs);
    ScriptRuntimeConfig cfg_{};
    std::unordered_map<u64, Instance*> instances_; // keyed by entity entt id for runtime
    std::vector<ScriptLogEntry> logs_;
    ScriptSceneRequest sceneRequest_{};
    std::string currentScenePath_;
    std::vector<entt::entity> deferredDestroys_;
    bool luaAvailable_ = false;
};

} // namespace kitsu
