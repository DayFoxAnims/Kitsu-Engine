#include "runtime/runtime_process.h"

#include "platform/paths.h"

#include <SDL.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace kitsu {
namespace {

struct CmdResult {
    int code = -1;
    std::string output;
};

CmdResult run_command_capture(const std::string& cmd) {
    CmdResult r;
    std::array<char, 512> buf{};
    std::string fullCmd = cmd + " 2>&1";
    FILE* pipe = popen(fullCmd.c_str(), "r");
    if (!pipe) {
        r.output = "popen failed";
        return r;
    }
    while (fgets(buf.data(), (int)buf.size(), pipe) != nullptr) {
        r.output += buf.data();
    }
    const int status = pclose(pipe);
    if (WIFEXITED(status)) r.code = WEXITSTATUS(status);
    else r.code = -1;
    return r;
}

std::filesystem::path runtime_temp_dir(const ProjectInfo& project) {
    std::error_code ec;
    auto base = std::filesystem::temp_directory_path(ec);
    if (ec) base = "/tmp";
    auto dir = base / "kitsu_runtime" / project.name;
    std::filesystem::create_directories(dir / "cache", ec);
    return dir;
}

std::string shell_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

} // namespace

RuntimeProcess::~RuntimeProcess() {
    stop();
    if (buildThread_.joinable()) buildThread_.join();
}

bool RuntimeProcess::is_building() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return building_;
}

bool RuntimeProcess::is_running() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return running_;
}

bool RuntimeProcess::is_paused() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return paused_;
}

void RuntimeProcess::push_log(log::Level level, std::string text) {
    std::lock_guard<std::mutex> lock(mutex_);
    pendingLogs_.push_back({level, std::move(text)});
}

void RuntimeProcess::poll() {
    std::vector<std::pair<log::Level, std::string>> logs;
    LogCallback cb;
    int pid = -1;
    bool running = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        logs.swap(pendingLogs_);
        cb = onLog_;
        pid = childPid_;
        running = running_;
    }

    if (cb) {
        for (auto& [lvl, msg] : logs) cb(lvl, msg);
    }

    // Check child process status.
    if (running && pid > 0) {
        int status = 0;
        const pid_t r = waitpid((pid_t)pid, &status, WNOHANG);
        if (r == (pid_t)pid) {
            std::lock_guard<std::mutex> lock(mutex_);
            running_ = false;
            paused_ = false;
            childPid_ = -1;
            pendingLogs_.push_back({log::Level::Info, "Runtime: proceso terminado"});
        }
    }
}

void RuntimeProcess::stop() {
    int pid = -1;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pid = childPid_;
    }
    if (pid > 0) {
        // If paused, resume so it can handle TERM cleanly.
        kill((pid_t)pid, SIGCONT);
        kill((pid_t)pid, SIGTERM);
        int status = 0;
        waitpid((pid_t)pid, &status, WNOHANG);
        std::lock_guard<std::mutex> lock(mutex_);
        if (childPid_ == pid) {
            running_ = false;
            paused_ = false;
            childPid_ = -1;
        }
    }
}

void RuntimeProcess::pause() {
    int pid = -1;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pid = childPid_;
        if (!running_ || paused_ || pid <= 0) return;
    }
    if (kill((pid_t)pid, SIGSTOP) == 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = true;
        push_log(log::Level::Info, "Runtime: pausado");
    }
}

void RuntimeProcess::resume() {
    int pid = -1;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pid = childPid_;
        if (!running_ || !paused_ || pid <= 0) return;
    }
    if (kill((pid_t)pid, SIGCONT) == 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = false;
        push_log(log::Level::Info, "Runtime: reanudado");
    }
}

void RuntimeProcess::start_build_and_run(const ProjectInfo& project,
                                         const std::filesystem::path& scenePath,
                                         LogCallback onLog) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (building_ || running_) {
            pendingLogs_.push_back({log::Level::Warn, "Runtime ya está en ejecución/compilación"});
            return;
        }
        building_ = true;
        onLog_ = std::move(onLog);
    }
    if (buildThread_.joinable()) buildThread_.join();
    buildThread_ = std::thread(&RuntimeProcess::build_thread, this, project, scenePath);
}

void RuntimeProcess::build_thread(ProjectInfo project, std::filesystem::path scenePath) {
    push_log(log::Level::Info, "Runtime: preparando compilación...");

    const auto tempDir = runtime_temp_dir(project);
    const auto buildDir = tempDir / "build";
    const auto cacheDir = tempDir / "cache";
    std::error_code ec;
    std::filesystem::create_directories(buildDir, ec);
    std::filesystem::create_directories(cacheDir, ec);

    const std::string srcDir = KITSU_SOURCE_DIR;
    const std::string buildDirStr = buildDir.string();
    const std::string cacheDirStr = cacheDir.string();

    // Configure if cache/build not configured.
    const bool hasCache = std::filesystem::exists(buildDir / "CMakeCache.txt", ec);
    if (!hasCache) {
        push_log(log::Level::Info, "Runtime: configurando CMake (cache)...");
        std::string cmd =
            "cmake -S " + shell_quote(srcDir) +
            " -B " + shell_quote(buildDirStr) +
            " -G Ninja -DCMAKE_BUILD_TYPE=Debug"
            " -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
            " -DCMAKE_EXPORT_COMPILE_COMMANDS=OFF";
        CmdResult r = run_command_capture(cmd);
        if (!r.output.empty()) push_log(r.code == 0 ? log::Level::Info : log::Level::Error, r.output);
        if (r.code != 0) {
            push_log(log::Level::Error, "Runtime: configuración CMake falló");
            std::lock_guard<std::mutex> lock(mutex_);
            building_ = false;
            return;
        }
    } else {
        push_log(log::Level::Info, "Runtime: usando cache de CMake existente");
    }

    push_log(log::Level::Info, "Runtime: compilando kitsu-runtime...");
    {
        std::string cmd = "cmake --build " + shell_quote(buildDirStr) + " --target kitsu-runtime -j";
        CmdResult r = run_command_capture(cmd);
        if (!r.output.empty()) push_log(r.code == 0 ? log::Level::Info : log::Level::Error, r.output);
        if (r.code != 0) {
            push_log(log::Level::Error, "Runtime: compilación falló");
            std::lock_guard<std::mutex> lock(mutex_);
            building_ = false;
            return;
        }
    }

    const auto exe = buildDir / "kitsu-runtime";
    if (!std::filesystem::exists(exe, ec)) {
        push_log(log::Level::Error, "Runtime: no se encontró el binario generado");
        std::lock_guard<std::mutex> lock(mutex_);
        building_ = false;
        return;
    }

    // Sync project assets into runtime build dir so game sees latest assets/scenes.
    {
        std::error_code ec2;
        const auto srcAssets = project.rootDirectory / "assets";
        const auto dstAssets = buildDir / "assets";
        if (std::filesystem::exists(srcAssets, ec2)) {
            std::filesystem::create_directories(dstAssets, ec2);
            std::filesystem::copy(srcAssets, dstAssets,
                                  std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing,
                                  ec2);
            if (ec2) {
                push_log(log::Level::Warn, std::string("Runtime: no se pudieron sincronizar assets: ") + ec2.message());
            } else {
                push_log(log::Level::Info, "Runtime: assets sincronizados");
            }
        }
        const auto srcSettings = project.rootDirectory / "project_settings.json";
        const auto dstSettings = buildDir / "project_settings.json";
        if (std::filesystem::exists(srcSettings, ec2)) {
            std::filesystem::copy_file(srcSettings, dstSettings,
                                       std::filesystem::copy_options::overwrite_existing, ec2);
            if (ec2) {
                push_log(log::Level::Warn, std::string("Runtime: no se pudo sincronizar project_settings.json: ") + ec2.message());
            } else {
                push_log(log::Level::Info, "Runtime: project_settings.json sincronizado");
            }
        }
    }

    push_log(log::Level::Info, "Runtime: lanzando juego...");

    // Launch as separate process.
    const std::string exeStr = exe.string();
    const std::string projStr = project.path.string();
    const std::string sceneStr = scenePath.string();
    pid_t pid = fork();
    if (pid == 0) {
        // child
        execl(exeStr.c_str(), exeStr.c_str(),
              "--project", projStr.c_str(),
              "--scene", sceneStr.c_str(),
              (char*)nullptr);
        _exit(127);
    }

    if (pid < 0) {
        push_log(log::Level::Error, "Runtime: fork falló");
        std::lock_guard<std::mutex> lock(mutex_);
        building_ = false;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        building_ = false;
        running_ = true;
        paused_ = false;
        childPid_ = (int)pid;
    }
    push_log(log::Level::Info, "Runtime: juego iniciado (PID " + std::to_string((int)pid) + ")");
}

} // namespace kitsu
