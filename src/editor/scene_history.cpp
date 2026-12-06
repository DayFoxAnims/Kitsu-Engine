#include "editor/scene_history.h"

#include "core/log.h"
#include "editor/asset_refs.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"

#include <utility>

namespace kitsu {
namespace {

std::vector<std::string> capture_selection(const Scene& scene) {
    std::vector<std::string> selection;
    selection.reserve(scene.selection().size());
    for (entt::entity entity : scene.selection()) {
        if (const ID* id = scene.registry().try_get<ID>(entity)) {
            selection.push_back(uuid_to_string(id->value));
        }
    }
    return selection;
}

void apply_selection(Scene& scene, const std::vector<std::string>& selection) {
    scene.clear_selection();
    if (selection.empty()) return;

    std::vector<entt::entity> entities;
    entities.reserve(selection.size());
    for (const std::string& text : selection) {
        const entt::entity entity = scene.find_by_uuid(uuid_from_string(text));
        if (entity != entt::null && scene.registry().valid(entity)) {
            entities.push_back(entity);
        }
    }
    if (!entities.empty()) scene.set_selection(entities);
}

bool serialize_scene(const Scene& scene, std::string& outJson) {
    std::string error;
    if (!scene_save_to_string(scene, outJson, error)) {
        log::warn("Historial: no se pudo serializar la escena: %s", error.c_str());
        return false;
    }
    return true;
}

bool restore_entry(const SceneHistoryEntry& entry, Scene& scene) {
    std::string error;
    Scene restored;
    if (!scene_load_from_memory(restored, entry.sceneJson, "<undo>", error)) {
        log::error("Historial: no se pudo restaurar escena: %s", error.c_str());
        return false;
    }
    scene = std::move(restored);
    scene.rebuild_uuid_map();
    apply_selection(scene, entry.selection);
    return true;
}

void push_undo(SceneHistory& history, SceneHistoryEntry entry) {
    if (!history.undo.empty() &&
        history.undo.back().sceneJson == entry.sceneJson &&
        history.undo.back().selection == entry.selection) {
        return;
    }
    history.undo.push_back(std::move(entry));
    if (history.undo.size() > history.maxEntries) {
        history.undo.erase(history.undo.begin());
    }
}

void push_redo(SceneHistory& history, SceneHistoryEntry entry) {
    if (!history.redo.empty() &&
        history.redo.back().sceneJson == entry.sceneJson &&
        history.redo.back().selection == entry.selection) {
        return;
    }
    history.redo.push_back(std::move(entry));
    if (history.redo.size() > history.maxEntries) {
        history.redo.erase(history.redo.begin());
    }
}

} // namespace

void scene_history_reset(SceneHistory& history, const Scene& scene) {
    history.undo.clear();
    history.redo.clear();
    history.baseline.clear();
    history.baselineSelection.clear();

    history.valid = serialize_scene(scene, history.baseline);
    if (history.valid) {
        history.baselineSelection = capture_selection(scene);
    }
}

void scene_history_sync(SceneHistory& history, const Scene& scene) {
    std::string current;
    if (!serialize_scene(scene, current)) return;
    history.baseline = std::move(current);
    history.baselineSelection = capture_selection(scene);
    history.valid = true;
}

bool scene_history_tick(SceneHistory& history,
                        Scene& scene,
                        bool editing,
                        bool interacting) {
    if (!editing) {
        return false;
    }
    if (!history.valid) {
        scene_history_reset(history, scene);
        return false;
    }

    // One undo step per gesture: while a widget or the gizmo is being dragged
    // we don't need to serialize the scene every frame. The whole gesture is
    // committed against the baseline once the user releases it.
    if (interacting) {
        return false;
    }

    std::string current;
    if (!serialize_scene(scene, current)) return false;
    if (current == history.baseline) {
        return false;
    }

    SceneHistoryEntry entry;
    entry.sceneJson = std::move(history.baseline);
    entry.selection = std::move(history.baselineSelection);

    push_undo(history, std::move(entry));
    history.redo.clear();

    history.baseline = std::move(current);
    history.baselineSelection = capture_selection(scene);
    return true;
}

bool scene_history_undo(SceneHistory& history, Scene& scene, bool editing) {
    if (!editing || history.undo.empty()) return false;

    std::string current;
    if (!serialize_scene(scene, current)) return false;
    const std::vector<std::string> currentSelection = capture_selection(scene);

    SceneHistoryEntry target = std::move(history.undo.back());
    history.undo.pop_back();

    if (!restore_entry(target, scene)) {
        // Put it back so the user can retry after fixing the problem.
        history.undo.push_back(std::move(target));
        return false;
    }

    SceneHistoryEntry currentEntry;
    currentEntry.sceneJson = std::move(current);
    currentEntry.selection = currentSelection;
    push_redo(history, std::move(currentEntry));

    history.baseline = target.sceneJson;
    history.baselineSelection = capture_selection(scene);
    return true;
}

bool scene_history_redo(SceneHistory& history, Scene& scene, bool editing) {
    if (!editing || history.redo.empty()) return false;

    std::string current;
    if (!serialize_scene(scene, current)) return false;
    const std::vector<std::string> currentSelection = capture_selection(scene);

    SceneHistoryEntry target = std::move(history.redo.back());
    history.redo.pop_back();

    if (!restore_entry(target, scene)) {
        history.redo.push_back(std::move(target));
        return false;
    }

    SceneHistoryEntry currentEntry;
    currentEntry.sceneJson = std::move(current);
    currentEntry.selection = currentSelection;
    push_undo(history, std::move(currentEntry));

    history.baseline = target.sceneJson;
    history.baselineSelection = capture_selection(scene);
    return true;
}

bool scene_history_can_undo(const SceneHistory& history) {
    return !history.undo.empty();
}

bool scene_history_can_redo(const SceneHistory& history) {
    return !history.redo.empty();
}

void scene_history_remap_asset(SceneHistory& history,
                               const std::filesystem::path& projectRoot,
                               const std::filesystem::path& oldPath,
                               const std::filesystem::path& newPath) {
    auto remap = [&](std::string& text) {
        if (text.empty()) return;
        remap_json_text(text, projectRoot, oldPath, newPath);
    };

    remap(history.baseline);
    for (SceneHistoryEntry& entry : history.undo) remap(entry.sceneJson);
    for (SceneHistoryEntry& entry : history.redo) remap(entry.sceneJson);
}

} // namespace kitsu
