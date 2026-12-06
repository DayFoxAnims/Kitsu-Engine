#include "scripting/script_build_manager.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <sys/wait.h>
#endif

namespace kitsu {
namespace {

std::string shell_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

struct CmdResult {
    int code = -1;
    std::string output;
};

CmdResult run_command_capture(const std::string& cmd) {
    CmdResult r;
#if defined(_WIN32)
    FILE* pipe = _popen((cmd + " 2>&1").c_str(), "r");
#else
    FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
#endif
    if (!pipe) { r.output = "No se pudo ejecutar comando"; return r; }
    std::array<char, 1024> buf{};
    while (fgets(buf.data(), (int)buf.size(), pipe)) r.output += buf.data();
#if defined(_WIN32)
    r.code = _pclose(pipe);
#else
    int st = pclose(pipe);
    if (WIFEXITED(st)) r.code = WEXITSTATUS(st);
    else r.code = -1;
#endif
    return r;
}

bool has_ccache() {
#if defined(_WIN32)
    return std::system("where ccache >nul 2>nul") == 0;
#else
    return std::system("which ccache >/dev/null 2>&1") == 0;
#endif
}

std::string module_ext() {
#if defined(_WIN32)
    return ".dll";
#elif defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

double now_seconds() {
    using namespace std::chrono;
    return duration_cast<duration<double>>(steady_clock::now().time_since_epoch()).count();
}

} // namespace

ScriptBuildManager::~ScriptBuildManager() {
    if (thread_.joinable()) thread_.join();
}

void ScriptBuildManager::set_project_root(const std::filesystem::path& root) {
    std::lock_guard<std::mutex> lock(mutex_);
    projectRoot_ = root;
    modulesDir_ = projectRoot_ / ".kitsu" / "script_modules";
    knownMt_.clear();
    lastScanSeconds_ = -1000.0;
}

void ScriptBuildManager::set_log_callback(LogCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    onLog_ = std::move(cb);
}

bool ScriptBuildManager::is_building() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return building_;
}

std::string ScriptBuildManager::last_error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastError_;
}

std::filesystem::path ScriptBuildManager::module_path_for(const std::filesystem::path& cppSource) const {
    std::error_code ec;
    auto base = cppSource.stem().string();
    if (base.empty()) return {};
    auto dir = modulesDir_;
    if (dir.empty()) {
        // fallback if not configured
        return {};
    }
    return dir / (base + module_ext());
}

void ScriptBuildManager::push_log(log::Level level, std::string text) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.emplace_back(level, std::move(text));
}

void ScriptBuildManager::poll() {
    // Drenar logs
    std::vector<std::pair<log::Level, std::string>> pending;
    LogCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending.swap(pending_);
        cb = onLog_;
    }
    for (auto& [lvl, msg] : pending) {
        if (cb) cb(lvl, msg);
        else {
            if (lvl == log::Level::Error) log::error("%s", msg.c_str());
            else if (lvl == log::Level::Warn) log::warn("%s", msg.c_str());
            else log::info("%s", msg.c_str());
        }
    }

    // No escanear si ya hay build en curso
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (building_) return;
    }

    const double now = now_seconds();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (now - lastScanSeconds_ < 1.0) return; // debounce 1s
        lastScanSeconds_ = now;
    }

    scan_and_maybe_build();
}

void ScriptBuildManager::scan_and_maybe_build() {
    std::filesystem::path root;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        root = projectRoot_;
    }
    if (root.empty()) return;

    const auto scriptsDir = root / "assets" / "scripts";
    std::error_code ec;
    if (!std::filesystem::exists(scriptsDir, ec)) return;

    std::vector<std::filesystem::path> cppSources;
    std::unordered_map<std::string, std::filesystem::file_time_type> mtNow;

    for (auto it = std::filesystem::recursive_directory_iterator(scriptsDir, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        if (!it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){ return (char)std::tolower(c); });
        if (ext != ".cpp" && ext != ".cc" && ext != ".cxx") continue;
        auto mt = it->last_write_time(ec);
        if (ec) { ec.clear(); continue; }
        const std::string key = it->path().generic_string();
        mtNow[key] = mt;
    }

    bool changed = false;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        // Detectar nuevos o modificados
        for (auto& [k, mt] : mtNow) {
            auto it = knownMt_.find(k);
            if (it == knownMt_.end() || it->second != mt) { changed = true; break; }
        }
        // Detectar borrados
        if (!changed) {
            for (auto& [k, _] : knownMt_) {
                if (mtNow.find(k) == mtNow.end()) { changed = true; break; }
            }
        }

        if (!changed) return;

        // Limpiar módulos huérfanos de scripts borrados
        for (auto& [k, _] : knownMt_) {
            if (mtNow.find(k) == mtNow.end()) {
                std::filesystem::path cpp(k);
                auto mod = module_path_for(cpp);
                std::error_code ec2;
                if (!mod.empty() && std::filesystem::exists(mod, ec2)) std::filesystem::remove(mod, ec2);
                auto obj = modulesDir_ / (cpp.stem().string() + ".o");
                if (std::filesystem::exists(obj, ec2)) std::filesystem::remove(obj, ec2);
            }
        }

        // Actualizar knownMt_ ahora; el build usa esta instantánea.
        knownMt_ = mtNow;

        if (building_) return;
    }

    // Recompilar TODOS los scripts C++ (rápido con ccache, 1 núcleo secuencial).
    std::vector<std::filesystem::path> toBuild;
    for (auto& [k, _] : mtNow) toBuild.push_back(std::filesystem::path(k));
    if (toBuild.empty()) return;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (building_) return;
        building_ = true;
        hasErrors_ = false;
        lastError_.clear();
    }

    // Lanzar build en hilo
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread(&ScriptBuildManager::build_thread, this, std::move(toBuild));
}

void ScriptBuildManager::build_thread(std::vector<std::filesystem::path> sources) {
    std::filesystem::path root;
    std::filesystem::path modulesDir;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        root = projectRoot_;
        modulesDir = modulesDir_;
    }
    if (root.empty() || modulesDir.empty()) {
        std::lock_guard<std::mutex> lock(mutex_);
        building_ = false;
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories(modulesDir, ec);

    push_log(log::Level::Info, "ScriptBuild: compilando " + std::to_string(sources.size()) + " script(s) C++...");

    const std::string srcDir = KITSU_SOURCE_DIR;
    const bool useCcache = has_ccache();
    const std::string compiler = useCcache ? "ccache g++" : "g++";

    bool anyError = false;
    std::string firstError;

    for (const auto& cpp : sources) {
        const auto out = module_path_for(cpp);
        if (out.empty()) continue;

        // Compile-check MVP: compilar a .o (no enlazar). Detecta errores rápido
        // sin depender de ABI/link de módulos. Usa ccache y corre secuencialmente.
        const auto objOut = modulesDir / (cpp.stem().string() + ".o");
        std::string cmd = compiler;
        cmd += " -std=c++20 -fPIC -fno-exceptions -fno-rtti -c";
        cmd += " -I" + shell_quote(srcDir + "/src");
        cmd += " -I" + shell_quote(srcDir + "/third_party/entt/src");
        cmd += " -I" + shell_quote(srcDir + "/third_party/lua");
        cmd += " -I" + shell_quote((srcDir + "/third_party/glm"));
        cmd += " -I" + shell_quote((srcDir + "/third_party/imgui"));
        cmd += " -I" + shell_quote((srcDir + "/third_party/nlohmann"));
        cmd += " -I/usr/include/SDL2 -D_REENTRANT";
        cmd += " -DKITSU_SCRIPT_BUILD=1";
        cmd += " -o " + shell_quote(objOut.string());
        cmd += " " + shell_quote(cpp.string());

        CmdResult r = run_command_capture(cmd);
        if (r.code != 0) {
            anyError = true;
            std::string msg = "ScriptBuild ERROR: " + cpp.filename().string();
            if (!r.output.empty()) {
                // Tomar primera línea relevante
                std::string firstLine;
                for (size_t i = 0; i < r.output.size(); ++i) {
                    if (r.output[i] == '\n') { firstLine = r.output.substr(0, i); break; }
                }
                if (firstLine.empty()) firstLine = r.output.substr(0, 200);
                msg += ": " + firstLine;
                if (firstError.empty()) firstError = msg;
            }
            push_log(log::Level::Error, msg);
            if (!r.output.empty()) push_log(log::Level::Error, r.output);
        } else {
            push_log(log::Level::Info, "ScriptBuild OK: " + cpp.filename().string());
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        building_ = false;
        hasErrors_ = anyError;
        lastError_ = firstError;
    }

    if (!anyError) push_log(log::Level::Info, "ScriptBuild: compilación finalizada sin errores.");
    else push_log(log::Level::Warn, "ScriptBuild: compilación finalizada con errores.");
}

} // namespace kitsu
