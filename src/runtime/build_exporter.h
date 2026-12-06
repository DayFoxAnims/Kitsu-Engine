#pragma once

#include "core/log.h"
#include "core/project.h"
#include "runtime/build_settings.h"

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kitsu {

class BuildExporter {
public:
    using LogCallback = std::function<void(log::Level, const std::string&)>;

    ~BuildExporter();

    bool is_building() const;
    void start(const ProjectInfo& project, const BuildPreset& preset, LogCallback onLog);
    void poll();

private:
    void build_thread(ProjectInfo project, BuildPreset preset);
    void push_log(log::Level level, std::string text);

    mutable std::mutex mutex_;
    std::thread thread_;
    bool building_ = false;
    std::vector<std::pair<log::Level, std::string>> pending_;
    LogCallback onLog_;
};

} // namespace kitsu
