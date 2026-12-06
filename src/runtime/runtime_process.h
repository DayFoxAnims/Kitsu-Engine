#pragma once

#include "core/log.h"
#include "core/project.h"

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kitsu {

struct RuntimeBuildResult {
    bool ok = false;
    std::string message;
    std::filesystem::path runtimeExe;
    std::filesystem::path buildDir;
};

class RuntimeProcess {
public:
    using LogCallback = std::function<void(log::Level, const std::string&)>;

    ~RuntimeProcess();

    bool is_building() const;
    bool is_running() const;

    void start_build_and_run(const ProjectInfo& project,
                             const std::filesystem::path& scenePath,
                             LogCallback onLog);
    void stop();
    void pause();
    void resume();
    bool is_paused() const;
    void poll(); // call from main thread to drain logs

private:
    void build_thread(ProjectInfo project, std::filesystem::path scenePath);
    void push_log(log::Level level, std::string text);

    mutable std::mutex mutex_;
    std::thread buildThread_;
    bool building_ = false;
    bool running_ = false;
    bool paused_ = false;
    int childPid_ = -1;
    std::vector<std::pair<log::Level, std::string>> pendingLogs_;
    LogCallback onLog_;
};

} // namespace kitsu
