#pragma once

#include "core/log.h"

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace kitsu {

// Compila scripts C++ del proyecto a módulos dinámicos (.so/.dll/.dylib)
// en .kitsu/script_modules/. Detecta cambios por mtime y recompila en
// background (1 núcleo, ccache si está disponible).
class ScriptBuildManager {
public:
    using LogCallback = std::function<void(log::Level, const std::string&)>;

    ~ScriptBuildManager();

    void set_project_root(const std::filesystem::path& root);
    void set_log_callback(LogCallback cb);

    // Llamar periódicamente desde el hilo principal. Detecta cambios y drena logs.
    void poll();

    bool is_building() const;
    bool has_errors() const { return hasErrors_; }
    std::string last_error() const;

    // Devuelve la ruta al .so/.dll compilado para un .cpp dado (puede no existir).
    std::filesystem::path module_path_for(const std::filesystem::path& cppSource) const;

private:
    void scan_and_maybe_build();
    void build_thread(std::vector<std::filesystem::path> sources);
    void push_log(log::Level level, std::string text);

    std::filesystem::path projectRoot_;
    std::filesystem::path modulesDir_;

    mutable std::mutex mutex_;
    std::thread thread_;
    bool building_ = false;
    bool hasErrors_ = false;
    std::string lastError_;
    std::vector<std::pair<log::Level, std::string>> pending_;
    LogCallback onLog_;

    std::unordered_map<std::string, std::filesystem::file_time_type> knownMt_;
    double lastScanSeconds_ = -1000.0;
};

} // namespace kitsu
