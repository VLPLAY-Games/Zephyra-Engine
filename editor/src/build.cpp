#include "codec_notices.h"
#include "zephyra/package_protection.h"
#include "renderer_profile.h"
#include "save_review.h"
#include "player_plugins.h"
// "Build Game": compiles every visual script to C, generates a CMake project
// around the player runtime and builds a standalone executable in <project>/Build.
#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"

#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>
#include <utility>
#include <fstream>
#include <algorithm>
#include <chrono>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>
#endif
#include "native_hashes.h"
#include "sdk_check.h"
BuildOptions build_options;
static std::atomic<bool> cancelled{false};
static std::thread build_worker;
static std::atomic<int> progress{0};
#ifdef _WIN32
#include "windows_args.h"
#endif

void build_cancel() {
    cancelled = true;
    std::ofstream("Library/.cancel-import") << "cancel";
}
void build_shutdown() {
    build_cancel();
    if (build_worker.joinable())
        build_worker.join();
}

namespace fs = std::filesystem;

typedef void (*LogFn)(const char *, void *);

static std::string identifier_for(const std::string &path) {
    std::string id;
    for (char c : path)
        id += isalnum((unsigned char)c) ? c : '_';
    return id;
}

static bool run_command(const std::vector<std::string> &args, LogFn log, void *user) {
#ifdef _WIN32
    return windows_command(args, log, user, &cancelled);
#else
    int fd[2];
    if (pipe(fd))
        return false;
    std::vector<char *> argv;
    for (const auto &a : args)
        argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        dup2(fd[1], 1);
        dup2(fd[1], 2);
        close(fd[0]);
        close(fd[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        return false;
    }
    setpgid(pid, pid);
    fcntl(fd[0], F_SETFL, O_NONBLOCK);
    std::string line;
    int status = 0;
    bool done = false, killed = false;
    char buf[1024];
    double kill_time = 0;
    while (!done) {
        ssize_t n;
        while ((n = read(fd[0], buf, sizeof buf)) > 0)
            for (ssize_t i = 0; i < n; i++) {
                if (buf[i] == '\n') {
                    log(line.c_str(), user);
                    line.clear();
                } else if (buf[i] != '\r')
                    line += buf[i];
            }
        if (cancelled && !killed) {
            kill(-pid, SIGTERM);
            killed = true;
            kill_time = z_time_now();
        }
        if (killed && z_time_now() - kill_time > .5)
            kill(-pid, SIGKILL);
        done = waitpid(pid, &status, WNOHANG) == pid;
        if (!done)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ssize_t n;
    while ((n = read(fd[0], buf, sizeof buf)) > 0)
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                log(line.c_str(), user);
                line.clear();
            } else if (buf[i] != '\r')
                line += buf[i];
        }
    close(fd[0]);
    if (!line.empty())
        log(line.c_str(), user);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 && !cancelled;
#endif
}

static std::string find_zproject() {
    std::error_code ec;
    for (fs::directory_iterator it(".", ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && it->path().extension() == ".zproject")
            return it->path().generic_string();
    return "";
}

static std::string exe_name_for(const ZProjectSettings &st) {
    std::string n;
    for (char c : std::string(st.product[0] ? st.product : "game"))
        n += (isalnum((unsigned char)c) || c == '-' || c == '_') ? c : '_';
    return n.empty() ? "game" : n;
}

static void copy_output(const fs::path &source, const fs::path &target, std::error_code &ec) {
#ifdef _WIN32
    if (CopyFileW(source.c_str(), target.c_str(), FALSE))
        ec.clear();
    else
        ec = std::error_code(GetLastError(), std::system_category());
#else
    fs::copy_file(source, target, fs::copy_options::overwrite_existing, ec);
#endif
}

#include "switch_export.h"
#include "aot_export.h"

static fs::path native_sdk() { return fs::u8path(ed.exe_dir) / "sdk/native"; }
#ifdef _WIN32
static constexpr auto assets_name = "zephyra_assets.exe";
static constexpr auto host = "Windows";
#else
static constexpr auto assets_name = "zephyra_assets";
static constexpr auto host = "Linux";
#endif

static bool windows_target(const BuildOptions &options) {
    return options.target == "windows" || (options.target == "native" && std::string(host) == "Windows");
}

#include "xr_build_support.h"

static fs::path sdk_base(const BuildOptions &options) { return fs::u8path(ed.exe_dir) / "sdk" / options.target; }
static fs::path sdk_for(const BuildOptions &options) {
    auto root = sdk_base(options);
    if(xr_project_enabled()){root/="xr";if(options.profile=="Debug")root/="debug";return root;}
    if (options.renderer_mode == 1 || options.renderer_mode == 2)
        root /= options.renderer_mode == 1 ? "profiles/2D" : "profiles/3D";
    if (options.profile == "Debug") root /= "debug";
    return root;
}

static fs::path runtime_for(const BuildOptions &options) {
    if (options.target=="switch") return sdk_for(options)/"player.elf";
    return sdk_for(options) / (windows_target(options) ? "zephyra_player.exe" : "zephyra_player");
}

static std::string verify_player(const BuildOptions &options) {
    if(xr_project_enabled())return verify_player_package(sdk_for(options),options.target=="native"?(std::string(host)=="Windows"?"windows":"linux"):options.target,options.profile);
    if (options.renderer_mode == 1 || options.renderer_mode == 2) {
        std::ifstream descriptor(sdk_for(options)/"renderer.profile");
        std::string magic, version, dimension, extra;
        if (!(descriptor >> magic >> version >> dimension) || magic != "ZRENDERER" || version != "1" ||
            dimension != (options.renderer_mode == 1 ? "2D" : "3D") || descriptor >> extra)
            return "Missing or incompatible renderer SDK profile. Install matching profiles through Hub or select Auto/Mixed.";
    }
    if (options.target == "native") {
        if (options.profile == "Debug") return verify_player_package(sdk_for(options), std::string(host) == "Windows" ? "windows" : "linux", "Debug");
        if (options.renderer_mode == 1 || options.renderer_mode == 2)
            return verify_player_package(sdk_for(options), std::string(host) == "Windows" ? "windows" : "linux");
        return sdk_check(runtime_for(options), PLAYER_SHA256);
    }
    if(options.target=="switch") return switch_check(sdk_for(options));
    return verify_player_package(sdk_for(options), options.target, options.profile);
}

static std::string verify_renderer_archives(const BuildOptions &options) {
    auto root = sdk_for(options);
    if(options.profile=="Debug") root=root.parent_path();
    std::ifstream files(root/"renderer.files");
    std::string magic, version, hash, path;
    if (!(files >> magic >> version) || magic != "ZRENDERERFILES" || version != "1") return "Missing renderer archive manifest";
    std::set<std::string> required = {"player.o", "lib/libzephyra.a", options.renderer_mode == 1 ? "lib/libzephyra_2d.a" : "lib/libzephyra_3d.a"};
    if(fs::exists(root/"player-debug.o")) required.insert("player-debug.o");
    int count = 0;
    while (files >> hash) {
        if (!(files >> path) || ++count > 32 || hash.size() != 64 || path.find("..") != std::string::npos || fs::path(path).is_absolute()) return "Invalid renderer archive manifest";
        if (!required.erase(path)) return "Unexpected or duplicate renderer archive";
        auto issue = sdk_check(root/path, hash.c_str());
        if (!issue.empty()) return issue;
    }
    if (!files.eof() || !required.empty()) return "Incomplete renderer archive manifest";
    return {};
}

static std::string verify_tools(const BuildOptions &options) {
    if (options.target != "native" && options.target != "windows" && options.target != "linux" && options.target != "switch")
        return "Unsupported player package: " + options.target;
    auto xr_issue=xr_export_check(options,sdk_for(options),options.target!="native"||fs::exists(native_sdk()));
    if(!xr_issue.empty())return xr_issue;
    std::error_code ec;
    auto space = fs::space(".", ec);
    if (ec || space.available < 32ull*1024*1024) return "Free at least 32 MiB on the project drive.";
    std::vector<fs::path> tools;
    if (options.target != "native" || fs::exists(native_sdk())) {
        if (options.profile == "Debug" && options.target == "switch") return "Switch Debug SDK is not installed. Install a matching Debug player package.";
        if (options.dependency_only) return "Portable export requires all assets. Disable dependency filtering.";
        tools = {runtime_for(options), fs::u8path(ed.exe_dir)/assets_name};
        auto issue = verify_player(options);
        if (issue.empty() && options.aot) issue = verify_aot(sdk_base(options)/"aot",options.target);
        if(issue.empty()&&options.aot&&xr_project_enabled()){
            auto kit=sdk_base(options)/"aot";const char *entry=options.profile=="Debug"?"player-xr-debug.o":"player-xr.o";
            if(!fs::is_regular_file(kit/entry)||!fs::is_regular_file(kit/"libzephyra_xr.a")||!fs::is_regular_file(kit/"xr.abi"))issue="Install a matching XR AOT kit (XR entry and archive are missing).";
        }
        if (issue.empty() && options.aot && !xr_project_enabled() && (options.renderer_mode == 1 || options.renderer_mode == 2)) issue = verify_renderer_archives(options);
        if (issue.empty()) issue = sdk_check(tools[1], ASSETS_SHA256);
        if (!issue.empty()) return issue;
    } else {
        if (!fs::is_regular_file(fs::path(ZEPHYRA_SOURCE_DIR)/"engine/CMakeLists.txt"))
            return "Missing native SDK. Restore the sdk/native folder from the editor package.";
        tools = {ZEPHYRA_CMAKE};
    }
    for (auto &file : tools) {
        if (!fs::is_regular_file(file, ec)) return "Missing build component: " + file.u8string();
#ifndef _WIN32
        if ((options.target == "native" || file == tools.back()) && access(file.c_str(), X_OK)) return "Missing execute permission: " + file.string();
#endif
    }
    return {};
}

static std::string verification, report;
static std::string diagnostic(const BuildOptions &options, const std::string &issue,
                              const std::vector<std::string> &lines) {
    std::string message = "Zephyra " ZEPHYRA_VERSION_STRING "\nHost: ";
#if defined(__aarch64__) || defined(_M_ARM64)
    message += std::string(host) + " arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    message += std::string(host) + " x64";
#else
    message += std::string(host) + (sizeof(void*) == 8 ? " 64-bit" : " 32-bit");
#endif
    message += "\nTarget: " + options.target + " " + options.profile + "\nPlugin: ";
    if (options.target == "native") message += "none";
    else {
        std::string magic, version;
        int schema = 0;
        std::ifstream manifest(sdk_for(options) / "player.manifest");
        if (manifest >> magic >> schema >> version && schema == 1 &&
            (magic == "ZPLAYER" || magic == "ZSWITCH")) message += version;
        else message += "missing or unreadable";
        if (options.aot) message += " (AOT)";
    }
    message += "\nVerify Toolchain: " + (issue.empty() ? "passed" : issue) + "\n";
    for (auto &line : lines) message += line + "\n";
    return message;
}
bool build_project(const std::string &start_override, LogFn log, void *user) {
    BuildOptions options = build_options;
    const bool portable = options.target != "native" || fs::exists(native_sdk());
    const auto error = verify_tools(options);
    if (!error.empty()) {
        log(error.c_str(), user);
        return false;
    }
    if (options.profile != "Release" && options.profile != "Debug") {
        log("Invalid build profile", user);
        return false;
    }
    progress = 1;
    ZProjectSettings st;
    z_project_settings_default(&st);
    std::string zproj = find_zproject();
    if (!zproj.empty())
        z_project_settings_load(&st, zproj.c_str());
    std::string start_scene = start_override.empty() ? st.start_scene : start_override;
    std::string exe = exe_name_for(st);
    std::error_code ec;
    fs::path build = "Build", gen = build / "generated";
    if (!fs::is_directory("Assets")) {
        log("No Assets folder in the current project", user);
        return false;
    }


    fs::remove_all(gen, ec);
    if (ec || (!fs::create_directories(gen, ec) && ec)) {
        log(("Cannot prepare generated files: " + ec.message()).c_str(), user);
        return false;
    }

    fs::remove("Library/.cancel-import", ec);
    const bool nx=options.target=="switch";
    const char *asset_profile=nx?"switch":"desktop";
    log(nx?"[1/4] Importing Switch assets":"[1/4] Importing desktop assets", user);
    std::vector<std::string> import_args = {"--cancel-file", "Library/.cancel-import", "import", "--profile", asset_profile};
    import_args.insert(import_args.end(),
                       {"--jobs", std::to_string(std::min(64, options.jobs > 0 ? options.jobs : editor_build_jobs()))});
    const char *assimp_tool = editor_preferences.assimp[0] ? editor_preferences.assimp : getenv("ZEPHYRA_ASSIMP");
    if (assimp_tool && assimp_tool[0]) {
        import_args.push_back("--assimp");
        import_args.push_back(assimp_tool);
    }
    if (!asset_pipeline_command(import_args, log, user))
        return false;
    if (cancelled)
        return false;
    progress = 20;
    fs::path cooked = gen / "cooked";
    std::vector<std::string> export_args = {"export", "--profile", asset_profile, "--destination",
                                            fs::absolute(cooked).string()};
    if (options.dependency_only) {
        for (const char *root :
             std::initializer_list<const char *>{start_scene.c_str(), st.localization, st.icon, "Assets/input.zinput"})
            if (root && *root && fs::exists(root)) {
                export_args.push_back("--root");
                export_args.push_back(root);
            }
    }
    if (!asset_pipeline_command(export_args, log, user))
        return false;

    if (cancelled)
        return false;
    progress = 35;
    RendererNeeds needs;
    needs.scan(cooked / "Assets");
    const auto renderer_profile = needs.profile(options.renderer_mode);
    if (renderer_profile.empty()) {
        log("Renderer override conflicts with packaged assets. Select Auto or Mixed.", user);
        return false;
    }
    if (portable) {
        if (!xr_project_enabled() && options.renderer_mode == 0 && renderer_profile != "Mixed") {
            BuildOptions candidate = options;
            candidate.renderer_mode = renderer_profile == "2D" ? 1 : 2;
            if (fs::is_regular_file(runtime_for(candidate))) options = candidate;
            else log(("SDK has no " + renderer_profile + " player; retaining the Mixed runtime. Install renderer profiles for selective linking.").c_str(), user);
        }
        const auto issue = verify_tools(options);
        if (!issue.empty()) { log(issue.c_str(), user); return false; }
        log(("SDK renderer profile: " + std::string(options.renderer_mode == 1 ? "2D" : options.renderer_mode == 2 ? "3D" : "Mixed")).c_str(), user);
    }
    const std::string selected_renderer = xr_project_enabled()?std::string("Mixed"):portable ? (options.renderer_mode == 1 ? "2D" : options.renderer_mode == 2 ? "3D" : "Mixed") : renderer_profile;
    const bool interpreted = portable && !options.aot;
    log(interpreted ? "[2/4] Validating interpreted graphs" : "[2/4] Generating C11 from visual scripts", user);
    std::vector<std::string> idents;
    for (fs::recursive_directory_iterator it(cooked / "Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        const auto extension = it->path().extension();
        if (extension != ".zgraph" && extension != ".zactor") continue;
        if (extension == ".zactor") {
            std::ifstream actor(it->path());
            std::string contents((std::istreambuf_iterator<char>(actor)), {});
            if (contents.find("\nactorgraph\n") == std::string::npos) continue;
        }
        std::string path = fs::relative(it->path(), cooked).generic_string();
        ZGraph g;
        z_graph_init(&g, "Graph");
        if (!z_graph_load(&g, it->path().generic_string().c_str())) {
            z_graph_free(&g);
            log(("Failed to load " + path).c_str(), user);
            return false;
        }
        snprintf(g.path, sizeof g.path, "%s", path.c_str());
        for (int i = 0; i < g.node_count; ++i) {
            auto type = g.nodes[i].type;
            if (type == ZN_LOAD_SCENE || type == ZN_SCENE_ADDITIVE || type == ZN_SPAWN_PREFAB) needs.dynamic = true;
        }
        std::string id = identifier_for(path);
        char issue[512];
        char *code = z_graph_compile(&g, id.c_str(), nullptr, issue, sizeof issue);
        if (!code) {
            z_graph_free(&g);
            log((path + ": " + issue).c_str(), user);
            return false;
        }
        if (interpreted) {
            z_free(code);
            z_graph_free(&g);
            continue;
        }
        bool written=z_write_file((gen / (id + ".c")).string().c_str(), code, strlen(code));
        z_free(code);
        z_graph_free(&g);
        if(!written){log("Cannot write generated script",user);return false;}
        idents.push_back(id);
        log(("  compiled " + path + " -> generated/" + id + ".c").c_str(), user);
    }

    std::string reg = "/* Generated by Zephyra Engine. */\n#include \"zephyra/script.h\"\n\n";
    for (auto &id : idents)
        reg += "extern const ZScriptVTable zg_" + id + "_vtable;\n";
    reg += "\nvoid zg_register_all(void) {\n";
    for (auto &id : idents)
        reg += "    z_script_register(&zg_" + id + "_vtable);\n";
    reg += "}\n";
    if(ec){log("Failed to enumerate scripts",user);return false;}
    if (!interpreted && !z_write_file((gen / "registry.c").string().c_str(), reg.c_str(), reg.size())) {
        log("Cannot write script registry",user);return false;
    }
    if(portable && options.aot){
        log("[2/4] Compiling C11 and linking the target runtime",user);
        auto runtime = options.renderer_mode == 1 || options.renderer_mode == 2 ? sdk_for(options) : fs::path{};
        if(options.profile=="Debug" && !runtime.empty()) runtime=runtime.parent_path();
        if(!compile_aot(sdk_base(options)/"aot",nx,idents,log,user,runtime,options.target,options.profile=="Debug",xr_project_enabled()))return false;
    }

    if (cancelled)
        return false;
    progress = 50;
    fs::path assets_out = build / "Assets";
    fs::remove_all(assets_out, ec);
    fs::remove(build / "data.zpak", ec);
    fs::remove(build / "data.zpak.key",ec);
    if ((st.package_seed || st.encrypt_package) && !st.pack_assets) {
        log("Enable Pack Assets or reset the obfuscation key to zero.", user);
        return false;
    }
    if (st.pack_assets) {
        uint8_t key[32]={0};
        if(st.encrypt_package) {
            if(nx&&!st.ship_package_key){log("The standard Switch player needs Ship offline key enabled for encrypted RomFS. Environment-key injection requires a custom host.",user);return false;}
            if(st.package_seed){log("Choose encryption or legacy obfuscation; reset the obfuscation key to zero.",user);return false;}
            if(portable) {
                std::ifstream abi(sdk_for(options)/"package.abi");std::string version;
                if(!(abi>>version)||version!="3"){log("Encrypted packages require package ABI 3. Reinstall a freshly rebuilt player/AOT SDK in Hub.",user);return false;}
            }
            const char *environment=getenv("ZEPHYRA_PACKAGE_KEY");
            bool loaded=environment?z_package_key_parse(key,environment):z_package_key_load(key,".zephyra-package.key");
            if(!loaded){z_package_key_clear(key);log("Missing/invalid local package key. Configure it in Project Settings -> Build or supply ZEPHYRA_PACKAGE_KEY.",user);return false;}
        }
        log("[3/4] Packing data.zpak", user);
        ZPakWriter *pw = st.encrypt_package?z_pak_begin_encrypted((build/"data.zpak").string().c_str(),key):z_pak_begin_masked((build / "data.zpak").string().c_str(), st.package_seed);
        bool key_written=!st.encrypt_package||!st.ship_package_key||z_package_key_save(key,(build/"data.zpak.key").string().c_str());
        z_package_key_clear(key);
        if(!key_written){z_pak_abort(pw);log("Cannot write the requested offline package key.",user);return false;}
        if (!pw) {
            log("Cannot create data.zpak", user);
            return false;
        }
        int packed = 0;
        for (fs::recursive_directory_iterator it(cooked / "Assets", ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file())
                continue;
            std::string p = it->path().generic_string();
            size_t sz = 0;
            char *data = z_read_file(p.c_str(), &sz);
            if (!data) {
                log(("Cannot read " + p).c_str(), user);
                z_pak_abort(pw);
                return false;
            }
            std::string logical = fs::relative(it->path(), cooked).generic_string();
            bool added = z_pak_add(pw, logical.c_str(), data, sz);
            z_free(data);
            if (!added) {
                log(("Cannot pack " + logical).c_str(), user);
                z_pak_abort(pw);
                return false;
            }
            packed++;
        }
        if (!z_pak_end(pw) || ec) {
            log("Writing data.zpak failed", user);
            return false;
        }
        log(("  packed " + std::to_string(packed) + " files").c_str(), user);
    } else {
        log("[3/4] Copying loose assets", user);
        fs::copy(cooked / "Assets", assets_out, fs::copy_options::recursive, ec);
        if (ec) {
            log(("Asset copy failed: " + ec.message()).c_str(), user);
            return false;
        }
    }

    std::string src = portable ? sdk_for(options).generic_u8string() : ZEPHYRA_SOURCE_DIR;
    // Include notices for dependencies linked into exported players.
    fs::create_directories(build / "licenses", ec);
    if (ec || !z_write_file("Build/licenses/Codecs.txt", codec_notices, sizeof codec_notices - 1)) {
        log("Cannot write codec notices", user);
        return false;
    }
    const std::pair<const char *, const char *> runtime_notices[] = {
        {"third_party/monocypher/LICENCE.md", "Monocypher.txt"},
        {"third_party/nlohmann/COPYING", "JSON.txt"},
        {"LICENSE", "Zephyra.txt"},
        {"third_party/recast/License.txt", "Recast.txt"},
        {"third_party/harfbuzz/COPYING", "HarfBuzz.txt"},
        {"third_party/sheenbidi/LICENSE", "SheenBidi.txt"},
        {"third_party/unibreak/LICENCE", "libunibreak.txt"}};
    for (const auto &notice : runtime_notices) {
        copy_output(fs::path(src) / notice.first, build / "licenses" / notice.second, ec);
        if (ec) {
            log(("License copy failed: " + ec.message()).c_str(), user);
            return false;
        }
    }

    if(xr_project_enabled()){
        copy_output(fs::path(src)/"third_party/openxr/LICENSE",build/"licenses/OpenXR.txt",ec);
        if(ec){log("Cannot copy OpenXR license",user);return false;}
    }
    if (portable) {
        log(nx?"[4/4] Creating Switch metadata and .nro":options.aot?"[4/4] Installing compiled player":"[4/4] Installing target player (interpreted scripts)", user);
        if (start_scene.size() >= sizeof st.start_scene) {
            log("Start scene path too long", user);
            return false;
        }
        snprintf(st.start_scene, sizeof st.start_scene, "%s", start_scene.c_str());
        if (!z_project_settings_save(&st, "Build/game.zproject")) {
            log("Cannot save game.zproject", user);
            return false;
        }
        if(nx){
            if(!switch_export(sdk_for(options),exe,st,options.aot,log,user))return false;
        }else{
            fs::path output = build / exe;
            if (windows_target(options)) output += ".exe";
            copy_output(options.aot ? gen/"game.exe" : runtime_for(options), output, ec);
            if (ec) {
                log(("Player installation failed: " + ec.message()).c_str(), user);
                return false;
            }
        }
    } else {
        std::string cm = "cmake_minimum_required(VERSION 3.16)\nproject(Game C CXX)\nset(CMAKE_CXX_STANDARD "
                         "17)\nset(CMAKE_C_STANDARD 11)\n";
        auto profile = xr_project_enabled()?std::string("Mixed"):needs.profile(options.renderer_mode);
        if (profile.empty()) {
            log("Renderer override conflicts with packaged assets. Select Auto or Mixed.", user);
            return false;
        }
        log(("Static renderer profile: " + profile + (needs.dynamic ? " (dynamic load detected)" : "")).c_str(), user);
        cm += "set(ZEPHYRA_GAME_RENDERERS " + profile + ")\n";
        cm += "add_subdirectory(\"" + src + "/engine\" zephyra_engine)\n";
        cm += "file(GLOB GENERATED generated/*.c)\n";
        cm += "add_executable(game \"" + src + "/runtime/player_main.c\" ${GENERATED})\n";
        cm += "if(WIN32 AND NOT CMAKE_BUILD_TYPE STREQUAL \"Debug\")\n"
              "  set_target_properties(game PROPERTIES WIN32_EXECUTABLE ON)\n"
              "  if(MSVC)\n    target_link_options(game PRIVATE /ENTRY:mainCRTStartup)\n  endif()\nendif()\n";
        cm += "if(MINGW)\n  enable_language(RC)\n  target_sources(game PRIVATE \"" + src + "/runtime/windows.rc\")\n";
        cm += "  target_include_directories(game PRIVATE \"" + src + "/runtime\")\n  target_link_options(game PRIVATE -static)\nendif()\n";
        cm += "set_target_properties(game PROPERTIES OUTPUT_NAME \"" + exe + "\")\n";
        cm += "target_link_libraries(game PRIVATE zephyra)\n";
        if(xr_project_enabled()){
            cm += "set(ZEPHYRA_XR_ROOT \""+src+"\")\ninclude(\""+src+"/cmake/OpenXRLibrary.cmake\")\n";
            cm += "target_compile_definitions(game PRIVATE ZEPHYRA_HAS_XR)\ntarget_link_libraries(game PRIVATE zephyra_xr)\n";
        }
        cm += "if(NOT MSVC AND NOT APPLE)\n  target_link_options(game PRIVATE -Wl,-Map=renderer.map)\nendif()\n";
        cm += "target_compile_definitions(game PRIVATE ZG_START_SCENE=\"" + start_scene + "\")\n";
        cm += "set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}\"\n";
        cm += "  RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${CMAKE_CURRENT_SOURCE_DIR}\" RUNTIME_OUTPUT_DIRECTORY_DEBUG "
              "\"${CMAKE_CURRENT_SOURCE_DIR}\")\n";
        z_write_file((build / "CMakeLists.txt").string().c_str(), cm.c_str(), cm.size());

        if (!zproj.empty()) { // the game reads its window / physics / save settings from this copy
            std::error_code cec;
            copy_output(zproj, build / "game.zproject", cec);
        }
        if (options.profile == "Debug") {
            const fs::path font = fs::path(src) / "editor/assets/fonts/Roboto-Medium.ttf";
            if (fs::exists(font)) {
                copy_output(font, build / "DebugConsole.ttf", ec);
                copy_output(fs::path(src) / "editor/assets/fonts/Roboto-LICENSE.txt", build / "licenses/Roboto.txt", ec);
            }
        } else {
            fs::remove(build / "DebugConsole.ttf", ec);
            fs::remove(build / "licenses/Roboto.txt", ec);
        }
        log("[4/4] Compiling and linking", user);
        fs::path cache = build / "_cmake";
        if (*editor_preferences.build_cache) {
            std::string id = std::to_string(std::hash<std::string>{}(fs::current_path().string()));
            cache = fs::path(editor_preferences.build_cache) / id / options.profile;
        }
        fs::create_directories(cache, ec);
        std::vector<std::string> cfg = {ZEPHYRA_CMAKE, "-S",           "Build",
                                        "-B",          cache.string(), "-DCMAKE_BUILD_TYPE=" + options.profile,"-DZEPHYRA_BUILD_EDITOR=OFF"};
        if (!run_command(cfg, log, user)) {
            log("CMake configure failed (is cmake installed and in PATH?)", user);
            return false;
        }
        progress = 65;
        std::vector<std::string> bld = {ZEPHYRA_CMAKE,
                                        "--build",
                                        cache.string(),
                                        "--config",
                                        options.profile,
                                        "--parallel",
                                        std::to_string(options.jobs > 0 ? options.jobs : editor_build_jobs())};
        if (!run_command(bld, log, user)) {
            log("Compilation failed", user);
            return false;
        }

    }
    progress = 100;
    std::string binary = exe;
    if (windows_target(options)) binary += ".exe";
    if(nx) binary+=".nro";
    uintmax_t assets = 0, dependencies = 0;
    for (fs::recursive_directory_iterator it(build, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename() == "generated" || it->path().filename() == "_cmake") {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file())
            continue;
        auto size = it->file_size();
        if (it->path() == build / binary)
            continue;
        if (it->path().extension() == ".zpak" || it->path().generic_string().find("Build/Assets/") == 0)
            assets += size;
        else
            dependencies += size;
    }
    uintmax_t executable = fs::exists(build / binary) ? fs::file_size(build / binary) : 0;
    std::ofstream report(build / "size-report.txt");
    report << "Profile " << options.profile << "\nRenderer " << selected_renderer << "\nExecutable bytes " << executable << "\nAssets bytes " << assets
           << "\nOther files bytes " << dependencies << "\n";
    report.close();
    log(("Size: executable " + std::to_string(executable) + ", assets " + std::to_string(assets) + ", other " +
         std::to_string(dependencies) + " bytes")
            .c_str(),
        user);
    log(("== Build succeeded: Build/" + binary + (nx?" (Switch 1 homebrew) ==":" (run it from inside the Build folder) ==")).c_str(), user);
    return true;
}

static std::mutex g_mutex;

std::string ed_game_exe_name() { return exe_name_for(ed.settings); }

void ed_flush_build_logs() {
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        lines.swap(ed.pending_logs);
    }
    for (auto &l : lines)
        Z_INFO("%s", l.c_str());
}

void ed_start_build(bool run) {
    if (ed.build_running || asset_import_busy() || content_browser_working())
        return;
    if (build_worker.joinable())
        build_worker.join();
    if (!actor_editor_documents_clean() || !editor_scenes_documents_clean() || panel_material_dirty() ||
        ed.actions_dirty || ed.timeline_dirty || ed.clip_dirty || ed.ctrl_dirty) {
        request_save_review();
        Z_WARN("Save outstanding documents before building");
        return;
    }
    if (ed.settings_dirty && !ed_save_settings()) return;
    ed.run_after_build = run;
    if (ed.dirty && !ed_save_scene(ed.scene_path)) return;
    if (ed.graph_open && ed.graph_dirty && !ed_save_graph()) return;
    verification = verify_tools(build_options);
    report.clear();
    const auto options = build_options;
    cancelled = false;
    ed.build_running = true;
    const bool launch = run && build_options.target == "native";

    const std::string game_exe = ed_game_exe_name();
    build_worker = std::thread([launch, game_exe, options, issue = verification]() {
        std::vector<std::string> tail;
        auto capture = [](const char *line, void *data) {
            auto &lines = *static_cast<std::vector<std::string> *>(data);
            if (lines.size() == 40) lines.erase(lines.begin());
            lines.emplace_back(line);
            std::lock_guard<std::mutex> lock(g_mutex);
            ed.pending_logs.push_back(line);
        };
        bool ok = false;
        try {
            ok = build_project("", capture, &tail);
        } catch (const std::exception &e) {
            capture(e.what(), &tail);
        }
        if (!ok) {
            auto message = diagnostic(options, issue, tail);
            std::lock_guard<std::mutex> lock(g_mutex);
            report = std::move(message);
        }
        bool run = ok && launch;
        std::string exe = game_exe;
        ed.build_running = false;
        if (run) { // the game runs from inside Build/ so it finds its Assets folder
#ifdef _WIN32
            std::string cmd = "cd Build && " + exe + ".exe";
#else
            std::string cmd = "cd Build && ./" + exe;
#endif
#ifdef _WIN32
            STARTUPINFOW si = {};
            si.cb = sizeof si;
            PROCESS_INFORMATION pi = {};
            auto path = fs::absolute(fs::path("Build") / fs::u8path(exe + ".exe"));
            auto directory = fs::absolute("Build");
            if (CreateProcessW(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &si,
                               &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
#else
            pid_t pid = fork();
            if (pid == 0) {
                if(chdir("Build"))_exit(127);
                setsid();
                execl(("./" + exe).c_str(), exe.c_str(), (char *)nullptr);
                _exit(127);
            }
#endif
        }
    });
}

namespace {
struct PackSmoke {
    bool active = getenv("ZEPHYRA_AUTOTEST") && !strcmp(getenv("ZEPHYRA_AUTOTEST"), "buildpack");
    int frame = 0, phase = 0, builds = 0;
    ImVec2 checkbox;
    bool interactive = false;
} pack_smoke;
void pack_smoke_tick() {
    auto &s = pack_smoke;
    if (!s.active) return;
    auto check = [](bool valid, const char *why) { if (!valid) { Z_ERROR("Build packaging regression: %s", why); exit(1); } };
    ++s.frame;
    check(s.frame < 6000, "timed out");
    if (s.phase == 0 && s.frame > 8 && s.interactive) s.phase = 1;
    else if (s.phase >= 1 && s.phase <= 3) {
        if (!s.interactive) { s.phase=0; return; }
        auto &io = ImGui::GetIO();
        io.AddFocusEvent(true);
        io.AddMousePosEvent(s.checkbox.x, s.checkbox.y);
        if (s.phase == 2) io.AddMouseButtonEvent(0, true);
        if (s.phase == 3) io.AddMouseButtonEvent(0, false);
        ++s.phase;
    } else if (s.phase == 4 && ed.settings.pack_assets == (s.builds == 0)) {
        check(ed.settings_dirty, "checkbox did not mark project settings dirty");
        ed_start_build(false);
        check(!ed.settings_dirty && ed.build_running, "settings not saved before build");
        s.phase = 5;
    } else if (s.phase == 5 && !ed.build_running) {
        const bool packed = s.builds == 0;
        check(fs::is_regular_file("Build/data.zpak") == packed, "wrong package output");
        check(fs::is_directory("Build/Assets") != packed, "stale loose assets or missing Assets");
        ZProjectSettings saved; z_project_settings_default(&saved);
        check(z_project_settings_load(&saved, ed.settings_path.c_str()) && saved.pack_assets == packed,
              "project packaging preference was not persisted");
        if (++s.builds == 2) { Z_INFO("Build packaging smoke passed: real checkbox clicks, packed then loose exports and persisted settings"); ed.want_quit = true; s.phase = 6; }
        else { s.phase = 0; s.frame = 0; }
    }
}
}

void panel_build() {
    if (!ed.show_build)
        return;
    if (pack_smoke.active) ImGui::SetNextWindowFocus();
    ImGui::SetNextWindowSize(ImVec2(720, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Build Game"), &ed.show_build)) {
        ImGui::End();
        return;
    }
    ImGui::BeginDisabled(ed.build_running || asset_import_busy() || content_browser_working());
    int profile = build_options.profile == "Debug";
    if (ed_combo("Profile", &profile, "Release\0Debug\0"))
        build_options.profile = profile ? "Debug" : "Release";
    int cross = build_options.target=="switch"?2:build_options.target != "native";
#ifdef _WIN32
    constexpr auto other = "linux";
    constexpr auto native_label = "Windows (native)", cross_label = "Linux x64 (Beta)";
#else
    constexpr auto other = "windows";
    constexpr auto native_label = "Linux (native)", cross_label = "Windows x64 (Beta)";
#endif
    BuildOptions other_options = build_options;
    other_options.target = other;
    std::error_code file_error;
    bool other_missing = !fs::is_regular_file(runtime_for(other_options), file_error) ||
                   !fs::is_regular_file(sdk_for(other_options) / "player.manifest", file_error);
    std::string label = std::string(cross_label) + (other_missing ? " [Not Installed]" : "");
    other_options.target="switch";
    bool nx_missing=!fs::is_regular_file(runtime_for(other_options),file_error)||
                    !fs::is_regular_file(sdk_for(other_options)/"player.manifest",file_error);
    const char *choices[] = {native_label, label.c_str(),nx_missing?"Switch 1 .nro (Beta) [Not Installed]":"Switch 1 .nro (Beta)"};
    if (ed_combo("Target", &cross, choices, 3)) {
        build_options.aot=false;
        build_options.target = cross==2?"switch":cross ? other : "native";
        verification.clear();
    }
    const bool missing=cross==2?nx_missing:other_missing;
    if((cross || fs::exists(native_sdk())) && ImGui::Checkbox(ed_label("Compile visual scripts to C11 (AOT kit)"),&build_options.aot))verification.clear();
    ImGui::TextUnformatted(ed_text(build_options.aot?"C11 AOT / cross compiler":cross || fs::exists(native_sdk()) ? "Portable player / interpreted graphs" : "Native desktop / C11 AOT"));
    ed_combo("Renderer", &build_options.renderer_mode, "Auto\0" "2D\0" "3D\0Mixed\0");
    ImGui::SetItemTooltip(ed_text("%s"),ed_text("Auto scans cooked scenes, Actors and graphs. Dynamic scene loads keep both renderers. Explicit profiles require matching SDK players."));
    if (ImGui::Button(ed_label("Verify Toolchain"))) {
        verification = verify_tools(build_options);
        report = verification.empty() ? "" : diagnostic(build_options, verification, {});
        if (verification.empty()) Z_INFO("Build components verified");
        else Z_WARN("%s", verification.c_str());
    }
    if (!verification.empty()) ImGui::TextWrapped(ed_text("%s"), verification.c_str());
    if (!ed.build_running && !report.empty() && ImGui::Button(ed_label("Copy Diagnostic Report")))
        ImGui::SetClipboardText(report.c_str());
    static bool waiting = false;
    if (waiting && !missing && cross) {
        waiting = false;
        verification = verify_tools(build_options);
    }
    if (cross && (missing || !verification.empty()) && ImGui::Button(ed_label("Install in Zephyra Hub"))) {
        const char *path = getenv("ZEPHYRA_HUB");
        if (!path || !*path) verification = "Launch this editor from Zephyra Hub or use an offline package.";
        else {
#ifdef _WIN32
            auto app = fs::u8path(path);
            std::wstring command = L"\"" + app.wstring() + L"\" --plugins " + fs::u8path(build_options.target).wstring();
            STARTUPINFOW si{}; si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            waiting = CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
            if (waiting) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
#else
            auto child = fork();
            if (child == 0) {
                execl(path, path, "--plugins", build_options.target.c_str(), (char *)nullptr);
                _exit(127);
            }
            waiting = child > 0;
            if (waiting) std::thread([child]{ waitpid(child, nullptr, 0); }).detach();
#endif
            if (!waiting) verification = "Could not launch Zephyra Hub.";
        }
    }
    if (ImGui::Button(ed_label("Offline plugins"))) ImGui::OpenPopup(ed_label("Build plugins"));
    ImGui::SetNextWindowSize(ImVec2(530, 390), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(ed_label("Build plugins"))) {
        player_plugins_panel();
        if (ImGui::Button(ed_label("Close"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::Checkbox(ed_label("Include start-scene dependencies only"), &build_options.dependency_only);
    ImGui::SetItemTooltip(
        "Dynamic loads must be declared in .zimport dependencies_explicit; otherwise use all assets.");
    if (ImGui::Checkbox(ed_label("Single data.zpak"), &ed.settings.pack_assets)) ed.settings_dirty = true;
    if (pack_smoke.active) { auto a=ImGui::GetItemRectMin(); auto b=ImGui::GetItemRectMax(); pack_smoke.checkbox = ImVec2((a.x+b.x)/2, (a.y+b.y)/2); pack_smoke.interactive = ImGui::IsItemVisible() && !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled); }
    ImGui::TextDisabled(ed_text("%s"),ed_text("Packaging settings are saved to the project before Build."));
    if (ImGui::Button(ed_label("Package obfuscation settings..."))) { ed.show_settings = true; ed.focus_settings = true; }
    pack_smoke_tick();
    ImGui::Text(ed_text("Product: %s | %s | %s"), ed.settings.product, ed.settings.version, ed.settings.company);
    if (ImGui::Button(ed_label("Project metadata...")))
        ed.show_settings = true;
    ImGui::BeginDisabled(cross && missing);
    if (ImGui::Button(ed_label("Build")))
        ed_start_build(false);
    ImGui::SameLine();
    ImGui::BeginDisabled(cross);
    if (ImGui::Button(ed_label("Build and Run")))
        ed_start_build(true);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Editor build/cache settings")))
        ed.show_editor_settings = true;
    ImGui::EndDisabled();
    if (ed.build_running) {
        ImGui::ProgressBar(progress / 100.0f);
        if (ImGui::Button(ed_label("Cancel build")))
            build_cancel();
    }
    ImGui::Separator();
    ImGui::TextWrapped(ed_text("%s"),ed_text("Output: Build/. Size report: Build/size-report.txt. Dependency mode includes declared roots "
                       "and transitive references; dynamic loads require explicit dependencies."));
    ImGui::BeginChild(ed_label("Build log"), ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto &l : ed.log)
        ImGui::TextUnformatted(l.text.c_str());
    ImGui::EndChild();
    ImGui::End();
}

void build_backend_smoke() {
    const double start = z_time_now();
    cancelled=false;
    std::thread cancel([](){std::this_thread::sleep_for(std::chrono::milliseconds(150));cancelled=true;});
#ifdef _WIN32
    wchar_t executable[32768];
    DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
    if (!length || length >= 32768) abort();
    const auto program = fs::path(executable).u8string();
#else
    const auto program = fs::read_symlink("/proc/self/exe").string();
#endif
    bool ok=run_command({program,"--smoke-sleep"},[](const char*,void*){},nullptr);
    cancel.join();
    if(ok||z_time_now()-start>2)abort();
    cancelled=false;
    Z_INFO("Build backend smoke passed: cancelled child process group without waiting for completion");
}
