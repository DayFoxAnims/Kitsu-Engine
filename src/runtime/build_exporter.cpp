#include "runtime/build_exporter.h"

#include "core/asset_guid.h"
#include "core/asset_pack.h"
#include "core/crypto.h"
#include "core/project_settings.h"
#include "platform/paths.h"
#include "runtime/build_settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sys/wait.h>
#include <unordered_map>

namespace kitsu {
namespace {

struct CmdResult { int code = -1; std::string output; };

CmdResult run_capture(const std::string& cmd) {
    CmdResult r;
    std::array<char, 512> buf{};
    FILE* p = popen((cmd + " 2>&1").c_str(), "r");
    if (!p) { r.output = "popen failed"; return r; }
    while (fgets(buf.data(), (int)buf.size(), p)) r.output += buf.data();
    int st = pclose(p);
    r.code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return r;
}

std::string q(const std::string& s) {
    std::string o = "'";
    for (char c : s) { if (c == '\'') o += "'\\''"; else o += c; }
    return o + "'";
}

std::filesystem::path template_cache_root() {
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "kitsu" / "templates";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".cache" / "kitsu" / "templates";
    }
    return std::filesystem::temp_directory_path() / "kitsu_templates";
}

std::filesystem::file_time_type max_source_mtime(const std::filesystem::path& src) {
    std::error_code ec;
    std::filesystem::file_time_type latest{};
    for (auto it = std::filesystem::recursive_directory_iterator(src, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const auto ext = it->path().extension().string();
        if (ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".c" ||
            ext == ".cmake" || ext == ".txt") {
            auto t = it->last_write_time(ec);
            if (!ec && t > latest) latest = t;
        }
    }
    return latest;
}

std::filesystem::file_time_type read_stamp(const std::filesystem::path& p) {
    std::ifstream f(p);
    long long v = 0;
    if (!(f >> v)) return std::filesystem::file_time_type{};
    return std::filesystem::file_time_type(
        std::chrono::duration_cast<std::filesystem::file_time_type::duration>(
            std::chrono::nanoseconds(v)));
}

void write_stamp(const std::filesystem::path& p, std::filesystem::file_time_type t) {
    std::ofstream f(p);
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
    f << ns;
}

void add_file_from_disk(std::vector<PackFile>& files, const std::filesystem::path& root,
                        const std::filesystem::path& rel) {
    std::ifstream f(root / rel, std::ios::binary);
    if (!f) return;
    PackFile pf;
    pf.name = asset_pack_normalize_key(rel.generic_string());
    pf.bytes.assign(std::istreambuf_iterator<char>(f), {});
    files.push_back(std::move(pf));
}

} // namespace

BuildExporter::~BuildExporter() {
    if (thread_.joinable()) thread_.join();
}

bool BuildExporter::is_building() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return building_;
}

void BuildExporter::push_log(log::Level level, std::string text) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.push_back({level, std::move(text)});
}

void BuildExporter::poll() {
    std::vector<std::pair<log::Level, std::string>> logs;
    LogCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        logs.swap(pending_);
        cb = onLog_;
    }
    if (cb) for (auto& [l, m] : logs) cb(l, m);
}

void BuildExporter::start(const ProjectInfo& project, const BuildPreset& preset, LogCallback onLog) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (building_) { pending_.push_back({log::Level::Warn, "Ya hay una compilación en curso"}); return; }
        building_ = true;
        onLog_ = std::move(onLog);
    }
    if (thread_.joinable()) thread_.join();

    // Generate .meta sidecars on the calling (UI) thread before the worker
    // touches the asset index. Files copied in outside the editor still need a
    // stable GUID so references resolve in the exported game.
    asset_guid_generate_missing(project.rootDirectory);

    thread_ = std::thread(&BuildExporter::build_thread, this, project, preset);
}

void BuildExporter::build_thread(ProjectInfo project, BuildPreset preset) {
    push_log(log::Level::Info, "Build: iniciando exportación (" + preset.name + ")");

    auto tools = build_settings_check_tools(preset);
    for (auto& t : tools) {
        if (t.required && !t.found) {
            push_log(log::Level::Error, "Build: falta herramienta requerida: " + t.name);
            std::lock_guard<std::mutex> lock(mutex_);
            building_ = false;
            return;
        }
    }

    const std::filesystem::path srcDir = KITSU_SOURCE_DIR;
    std::filesystem::path outDir = preset.outputDir;
    if (outDir.is_relative()) outDir = project.rootDirectory / outDir;
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);

    const std::string generator = preset.generator == "Ninja" ? "Ninja" : "Unix Makefiles";
    const std::string genKey = preset.generator == "Ninja" ? "ninja" : "make";

    // --- 1) Build a reusable player template once (Unity/Godot-style) --------
    const auto templateRoot = template_cache_root() / (genKey + "-" + preset.arch);
    const auto templateBuild = templateRoot / "build";
    const auto templateExe = templateBuild / "kitsu-player";
    const auto templateStamp = templateRoot / "source.stamp";
    // Always rebuild the template for exports so code/script/runtime changes in the
    // working tree cannot be missed by stale caches.
    push_log(log::Level::Info, "Build: limpiando cache de plantilla...");
    std::filesystem::remove_all(templateRoot, ec);
    ec.clear();
    std::filesystem::create_directories(templateBuild, ec);

    const auto latestSource = max_source_mtime(srcDir);
    const bool needTemplate = true;

    if (needTemplate) {
        push_log(log::Level::Info, "Build: preparando plantilla del player (una sola vez)...");
        std::string configCmd = "cmake -S " + q(srcDir.string()) + " -B " + q(templateBuild.string()) +
                                " -G " + q(generator) + " -DCMAKE_BUILD_TYPE=Release";
        if (build_tool_exists("ccache")) configCmd += " -DCMAKE_CXX_COMPILER_LAUNCHER=ccache";
        auto cfg = run_capture(configCmd);
        if (!cfg.output.empty()) push_log(cfg.code == 0 ? log::Level::Info : log::Level::Error, cfg.output);
        if (cfg.code != 0) {
            push_log(log::Level::Error, "Build: configuración de plantilla falló");
            std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
        }

        push_log(log::Level::Info, "Build: compilando plantilla kitsu-player...");
        auto build = run_capture("cmake --build " + q(templateBuild.string()) + " --target kitsu-player -j");
        if (!build.output.empty()) push_log(build.code == 0 ? log::Level::Info : log::Level::Error, build.output);
        if (build.code != 0) {
            push_log(log::Level::Error, "Build: compilación de plantilla falló");
            std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
        }
        write_stamp(templateStamp, latestSource);
    }

    if (!std::filesystem::exists(templateExe, ec)) {
        push_log(log::Level::Error, "Build: no se encontró la plantilla kitsu-player");
        std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
    }

    // --- 2) Build the game data pack -----------------------------------------
    push_log(log::Level::Info, "Build: empaquetando datos del proyecto...");
    std::vector<PackFile> packFiles;

    std::unordered_map<std::string, size_t> packIndex;
    auto add_bytes = [&](const std::string& name, std::vector<uint8_t> bytes) {
        PackFile pf;
        pf.name = asset_pack_normalize_key(name);
        pf.bytes = std::move(bytes);
        auto it = packIndex.find(pf.name);
        if (it != packIndex.end()) packFiles[it->second] = std::move(pf);
        else { packIndex[pf.name] = packFiles.size(); packFiles.push_back(std::move(pf)); }
    };
    auto add_file_abs = [&](const std::filesystem::path& abs, const std::string& packName) {
        std::ifstream f(abs, std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
        add_bytes(packName, std::move(bytes));
        return true;
    };

    kitsu::ProjectSettings psettings = kitsu::project_settings_defaults(project.name, project.defaultScene);
    {
        std::string psErr;
        kitsu::project_settings_load(project.rootDirectory, psettings, psErr);
        if (!psErr.empty()) push_log(log::Level::Warn, "Build: project_settings: " + psErr);
    }
    psettings.general.productName = project.name.empty() ? psettings.general.productName : project.name;
    if (!project.defaultScene.empty()) psettings.general.startScene = project.defaultScene;
    kitsu::project_settings_sanitize(psettings);
    push_log(log::Level::Info, "Build: settings: " + std::to_string(psettings.window.width) + "x" +
             std::to_string(psettings.window.height) + " modo=" + std::to_string((int)psettings.window.mode));

    // Engine runtime assets (shaders) from source tree. Project assets can override.
    const auto engineShaders = srcDir / "assets" / "shaders";
    if (std::filesystem::exists(engineShaders, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(engineShaders, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto rel = std::filesystem::relative(it->path(), engineShaders, ec);
            add_file_abs(it->path(), "assets/shaders/" + rel.generic_string());
        }
        push_log(log::Level::Info, "Build: shaders del motor incluidos en el pack");
    } else {
        push_log(log::Level::Warn, "Build: no se encontraron shaders del motor en " + engineShaders.string());
    }

    // Engine UI fonts: text widgets need a glyph source at runtime.
    const auto engineFonts = srcDir / "assets" / "fonts";
    if (std::filesystem::exists(engineFonts, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(engineFonts, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto rel = std::filesystem::relative(it->path(), engineFonts, ec);
            add_file_abs(it->path(), "assets/fonts/" + rel.generic_string());
        }
        push_log(log::Level::Info, "Build: fuentes de UI del motor incluidas en el pack");
    }

    auto is_excluded = [&](const std::string& relGeneric) {
        for (const auto& pat : psettings.assets.excludePatterns) {
            if (pat.empty()) continue;
            if (pat.find('*') == std::string::npos) {
                if (relGeneric == pat || relGeneric.find(pat) != std::string::npos) return true;
            } else {
                std::string p = pat;
                if (p.rfind("./",0)==0) p=p.substr(2);
                if (p.size() > 2 && p[0]=='*' && p[1]=='/' ) p = p.substr(2);
                if (p.back() == '*') { if (relGeneric.rfind(p.substr(0,p.size()-1),0)==0) return true; }
                else if (p.front() == '*') { auto suf=p.substr(1); if (relGeneric.size()>=suf.size() && relGeneric.compare(relGeneric.size()-suf.size(), suf.size(), suf)==0) return true; }
                else if (relGeneric.find(p) != std::string::npos) return true;
            }
        }
        return false;
    };

    const auto projectAssets = project.rootDirectory / "assets";
    if (std::filesystem::exists(projectAssets, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(projectAssets, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto rel = std::filesystem::relative(it->path(), project.rootDirectory, ec);
            const std::string relGeneric = rel.generic_string();
            if (is_excluded(relGeneric)) continue;
            add_file_from_disk(packFiles, project.rootDirectory, rel);
        }
    } else {
        push_log(log::Level::Warn, "Build: el proyecto no tiene carpeta assets/");
    }

    // Legacy projects could store materials outside assets/ (for example
    // <project>/materials). Include that folder when present so external
    // material references still resolve in the exported game.
    const auto legacyMaterials = project.rootDirectory / "materials";
    if (std::filesystem::is_directory(legacyMaterials, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(legacyMaterials, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto rel = std::filesystem::relative(it->path(), project.rootDirectory, ec);
            const std::string relGeneric = rel.generic_string();
            if (is_excluded(relGeneric)) continue;
            add_file_from_disk(packFiles, project.rootDirectory, rel);
        }
        push_log(log::Level::Info, "Build: carpeta legacy materials/ incluida en el pack");
    }

    // Canonical manifest inside the pack.
    std::string projectName = psettings.general.productName.empty() ? "KitsuGame" : psettings.general.productName;
    std::string defaultScene = asset_pack_normalize_key(
        psettings.general.startScene.empty() ? "assets/scenes/main.kscene" : psettings.general.startScene);
    {
        nlohmann::json j;
        j["format"] = "kitsu-pack-manifest";
        j["version"] = 1;
        j["name"] = projectName;
        j["defaultScene"] = defaultScene;
        const std::string json = j.dump(2);
        add_bytes("manifest.json", std::vector<uint8_t>(json.begin(), json.end()));
    }

    // Embed project settings into pack (sanitized).
    {
        nlohmann::json j = project_settings_to_json(psettings);
        // Never bake encryption key into distributed settings; player gets it via
        // build-time secret (embedded in the pack metadata file below).
        if (j.contains("assets") && j["assets"].is_object()) {
            j["assets"]["encryptionKey"] = "";
        }
        const std::string json = j.dump(2);
        add_bytes("project_settings.json", std::vector<uint8_t>(json.begin(), json.end()));
    }

    // Encryption: optional. Store encrypted pack as a single blob + tiny marker.
    const bool encrypt = psettings.assets.encryptPack && !psettings.assets.encryptionKey.empty();
    if (encrypt) {
        std::vector<uint8_t> plainPack;
        if (!game_pack_build_bytes(plainPack, packFiles)) {
            push_log(log::Level::Error, "Build: no se pudo construir el pack para encriptar");
            std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
        }
        crypto_encrypt(plainPack, psettings.assets.encryptionKey);
        packFiles.clear();
        add_bytes("__pack.enc", std::move(plainPack));
        push_log(log::Level::Info, "Build: pack encriptado (ChaCha20, clave configurada en Project Settings)");
    }

    if (packFiles.empty()) {
        push_log(log::Level::Error, "Build: no hay datos para empaquetar");
        std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
    }

    // --- 3) Produce the final standalone executable ---------------------------
    std::filesystem::remove_all(outDir / "dist", ec);
    const auto distDir = outDir / "dist";
    std::filesystem::create_directories(distDir, ec);
    const auto exeName = project.name.empty() ? std::string("game") : project.name;
    const auto exeDst = distDir / exeName;
    std::filesystem::copy_file(templateExe, exeDst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        push_log(log::Level::Error, "Build: no se pudo copiar el player: " + ec.message());
        std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
    }

    // Strip before embedding: strip may rewrite the ELF file.
    if (build_tool_exists("strip")) {
        auto sr = run_capture("strip --strip-all " + q(exeDst.string()));
        if (sr.code != 0) push_log(log::Level::Warn, "Build: strip falló, se conserva sin strip");
        else push_log(log::Level::Info, "Build: símbolos eliminados del ejecutable");
    }

    const auto exportMode = psettings.assets.exportDataMode;
    // The build preset's packageAssets is a legacy/shortcut: when enabled and the
    // project settings mode is not explicitly LooseAssets, embed into the binary.
    const bool embed = (exportMode == kitsu::ExportDataMode::EmbeddedPack) ||
                       (preset.packageAssets && exportMode != kitsu::ExportDataMode::LooseAssets);
    if (embed) {
        std::string embedErr;
        if (!game_pack_embed_into_executable(exeDst, packFiles, embedErr)) {
            push_log(log::Level::Error, "Build: no se pudo embeber el pack: " + embedErr);
            std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
        }
        push_log(log::Level::Info, "Build: ejecutable standalone con datos embebidos (" +
                 std::to_string(packFiles.size()) + " archivos)");
    } else if (exportMode == kitsu::ExportDataMode::SidecarPack) {
        const auto packPath = distDir / "game.kpack";
        if (!game_pack_write(packPath, packFiles)) {
            push_log(log::Level::Error, "Build: no se pudo escribir game.kpack");
            std::lock_guard<std::mutex> lock(mutex_); building_ = false; return;
        }
        push_log(log::Level::Info, "Build: ejecutable + game.kpack (" +
                 std::to_string(packFiles.size()) + " archivos)");
    } else { // LooseAssets (dev)
        // Write assets folder + project_settings.json + manifest.json next to exe
        for (const auto& f : packFiles) {
            auto out = distDir / f.name;
            std::error_code ec3;
            std::filesystem::create_directories(out.parent_path(), ec3);
            std::ofstream of(out, std::ios::binary);
            if (of) of.write((const char*)f.bytes.data(), (std::streamsize)f.bytes.size());
        }
        push_log(log::Level::Info, "Build: assets exportados como archivos/carpetas hermanos en " + distDir.string() +
                 " (" + std::to_string(packFiles.size()) + " archivos)");
    }

    push_log(log::Level::Info, "Build: exportación completada en " + distDir.string());
    std::lock_guard<std::mutex> lock(mutex_);
    building_ = false;
}

} // namespace kitsu
