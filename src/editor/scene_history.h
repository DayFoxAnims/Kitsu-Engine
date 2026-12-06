#pragma once

#include "core/types.h"

#include <filesystem>
#include <string>
#include <vector>

namespace kitsu {

class Scene;

// Snapshot-based undo/redo. Each entry stores the serialized scene and the
// selection (by UUID) so undoing also restores what the user was editing.
struct SceneHistoryEntry {
    std::string sceneJson;
    std::vector<std::string> selection;
};

struct SceneHistory {
    std::vector<SceneHistoryEntry> undo;
    std::vector<SceneHistoryEntry> redo;

    std::string baseline;
    std::vector<std::string> baselineSelection;

    bool valid = false;
    usize maxEntries = 128;
};

void scene_history_reset(SceneHistory& history, const Scene& scene);

// Adopt the current scene as the new baseline without touching undo/redo.
// Used after Play stops and after external changes (asset remapping) so the
// next frame does not record a spurious undo step.
void scene_history_sync(SceneHistory& history, const Scene& scene);

// Detect and commit scene changes. `editing` is false during Play, in which
// case history is frozen (the sandbox is not recorded). `interacting` should be
// true while a widget/gizmo is being dragged, so the whole drag is one step.
// Returns true when the scene differs from the last committed baseline.
bool scene_history_tick(SceneHistory& history,
                        Scene& scene,
                        bool editing,
                        bool interacting);

bool scene_history_undo(SceneHistory& history, Scene& scene, bool editing);
bool scene_history_redo(SceneHistory& history, Scene& scene, bool editing);

bool scene_history_can_undo(const SceneHistory& history);
bool scene_history_can_redo(const SceneHistory& history);

// Keep stored snapshots coherent when an asset is moved/renamed: references in
// old undo/redo states are rewritten to the new path.
void scene_history_remap_asset(SceneHistory& history,
                               const std::filesystem::path& projectRoot,
                               const std::filesystem::path& oldPath,
                               const std::filesystem::path& newPath);

} // namespace kitsu
