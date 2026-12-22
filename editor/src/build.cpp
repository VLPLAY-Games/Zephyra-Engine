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
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <fcntl.h>
#endif
BuildOptions build_options;
static std::atomic<bool> cancelled{false};
static std::thread build_worker;
static std::atomic<int> progress{0};
#ifdef _WIN32
static std::string windows_argument(const std::string &arg) {
    std::string out = "\"";
    int slashes = 0;
    for (char c : arg) {
        if (c == '\\') {
            slashes++;
            continue;
        }
        if (c == '\"') {
            out.append(slashes * 2 + 1, '\\');
            out += c;
        } else {
            out.append(slashes, '\\');
            out += c;
        }
        slashes = 0;
    }
    out.append(slashes * 2, '\\');
    return out + "\"";
}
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
    SECURITY_ATTRIBUTES security = {sizeof(security), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &security, 0))
        return false;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = write;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi = {};
    std::string command;
    for (const auto &a : args) {
        if (!command.empty())
            command += " ";
        command += windows_argument(a);
    }
    bool ok =
        CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(write);
    if (!ok) {
        CloseHandle(read);
        return false;
    }
    HANDLE job = CreateJobObjectA(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof info);
        AssignProcessToJobObject(job, pi.hProcess);
    }
    std::string line;
    char buf[1024];
    for (;;) {
        DWORD available = 0, n = 0;
        PeekNamedPipe(read, nullptr, 0, nullptr, &available, nullptr);
        if (available && ReadFile(read, buf, std::min<DWORD>(available, sizeof buf), &n, nullptr)) {
            for (DWORD i = 0; i < n; i++) {
                if (buf[i] == '\n') {
                    log(line.c_str(), user);
                    line.clear();
                } else if (buf[i] != '\r')
                    line += buf[i];
            }
        } else if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0)
            break;
        if (cancelled) {
            if (job)
                TerminateJobObject(job, 1);
            else
                TerminateProcess(pi.hProcess, 1);
        }
    }
    DWORD status = 1;
    GetExitCodeProcess(pi.hProcess, &status);
    if (!line.empty())
        log(line.c_str(), user);
    CloseHandle(read);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job)
        CloseHandle(job);
    return status == 0 && !cancelled;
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

bool build_project(const std::string &start_override, LogFn log, void *user) {
    const BuildOptions options = build_options;
    if (options.target != "native") {
        log("Target toolchain unavailable; Windows/Switch cross-packagers arrive in stage 4", user);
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
    if (!fs::exists("Assets")) {
        log("No Assets folder in the current project", user);
        return false;
    }

    log("== Build: generating C from visual scripts ==", user);
    fs::remove_all(gen, ec);
    fs::create_directories(gen, ec);

    fs::remove("Library/.cancel-import", ec);
    log("== Build: importing desktop asset profile ==", user);
    std::vector<std::string> import_args = {"--cancel-file", "Library/.cancel-import", "import", "--profile", "desktop",
                                            "--codec",       ZEPHYRA_ASSET_CODEC};
    import_args.insert(import_args.end(),
                       {"--jobs", std::to_string(std::min(64, options.jobs > 0 ? options.jobs : editor_build_jobs()))});
    const char *blender_tool = editor_preferences.blender[0] ? editor_preferences.blender : getenv("ZEPHYRA_BLENDER");
    if (blender_tool && blender_tool[0]) {
        import_args.push_back("--blender");
        import_args.push_back(blender_tool);
    }
    if (!asset_pipeline_command(import_args, log, user))
        return false;
    if (cancelled)
        return false;
    progress = 20;
    fs::path cooked = gen / "cooked";
    std::vector<std::string> export_args = {"export", "--profile", "desktop", "--destination",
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
    std::vector<std::string> idents;
    for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file() || it->path().extension() != ".zgraph")
            continue;
        std::string path = it->path().generic_string();
        ZGraph g;
        z_graph_init(&g, "Graph");
        if (!z_graph_load(&g, ("./" + path).c_str())) {
            z_graph_free(&g);
            log(("Failed to load " + path).c_str(), user);
            return false;
        }
        snprintf(g.path, sizeof g.path, "%s", path.c_str());
        std::string id = identifier_for(path);
        char *code = z_graph_to_c(&g, id.c_str());
        if (!code) {
            z_graph_free(&g);
            log(("Invalid graph inheritance: " + path).c_str(), user);
            return false;
        }
        z_write_file((gen / (id + ".c")).string().c_str(), code, strlen(code));
        z_free(code);
        z_graph_free(&g);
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
    z_write_file((gen / "registry.c").string().c_str(), reg.c_str(), reg.size());

    if (cancelled)
        return false;
    progress = 50;
    fs::path assets_out = build / "Assets";
    fs::remove_all(assets_out, ec);
    fs::remove(build / "data.zpak", ec);
    if (st.pack_assets) {
        log("== Build: packing assets into data.zpak ==", user);
        ZPakWriter *pw = z_pak_begin((build / "data.zpak").string().c_str());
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
            if (!data)
                continue;
            std::string logical = fs::relative(it->path(), cooked).generic_string();
            z_pak_add(pw, logical.c_str(), data, sz);
            z_free(data);
            packed++;
        }
        if (!z_pak_end(pw)) {
            log("Writing data.zpak failed", user);
            return false;
        }
        log(("  packed " + std::to_string(packed) + " files").c_str(), user);
    } else {
        log("== Build: copying assets ==", user);
        fs::copy(cooked / "Assets", assets_out, fs::copy_options::recursive, ec);
        if (ec) {
            log(("Asset copy failed: " + ec.message()).c_str(), user);
            return false;
        }
    }

    std::string src = ZEPHYRA_SOURCE_DIR;
    // Runtime Unicode dependencies are statically linked; ship their notices.
    fs::create_directories(build / "licenses", ec);
    const std::pair<const char *, const char *> unicode_notices[] = {
        {"third_party/harfbuzz/COPYING", "HarfBuzz.txt"},
        {"third_party/sheenbidi/LICENSE", "SheenBidi.txt"},
        {"third_party/unibreak/LICENCE", "libunibreak.txt"}};
    for (const auto &notice : unicode_notices) {
        fs::copy_file(fs::path(src) / notice.first, build / "licenses" / notice.second,
                      fs::copy_options::overwrite_existing, ec);
        if (ec) {
            log(("License copy failed: " + ec.message()).c_str(), user);
            return false;
        }
    }

    std::string cm = "cmake_minimum_required(VERSION 3.16)\nproject(Game C CXX)\nset(CMAKE_CXX_STANDARD "
                     "17)\nset(CMAKE_C_STANDARD 11)\n";
    cm += "add_subdirectory(\"" + src + "/engine\" zephyra_engine)\n";
    cm += "file(GLOB GENERATED generated/*.c)\n";
    cm += "add_executable(game \"" + src + "/runtime/player_main.c\" ${GENERATED})\n";
    cm += "set_target_properties(game PROPERTIES OUTPUT_NAME \"" + exe + "\")\n";
    cm += "target_link_libraries(game PRIVATE zephyra)\n";
    cm += "target_compile_definitions(game PRIVATE ZG_START_SCENE=\"" + start_scene + "\")\n";
    cm += "set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY \"${CMAKE_CURRENT_SOURCE_DIR}\"\n";
    cm += "  RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${CMAKE_CURRENT_SOURCE_DIR}\" RUNTIME_OUTPUT_DIRECTORY_DEBUG "
          "\"${CMAKE_CURRENT_SOURCE_DIR}\")\n";
    z_write_file((build / "CMakeLists.txt").string().c_str(), cm.c_str(), cm.size());

    if (!zproj.empty()) { // the game reads its window / physics / save settings from this copy
        std::error_code cec;
        fs::copy_file(zproj, build / "game.zproject", fs::copy_options::overwrite_existing, cec);
    }
    if (options.profile == "Debug") {
        const fs::path font = fs::path(src) / "editor/assets/fonts/Roboto-Medium.ttf";
        if (fs::exists(font)) {
            fs::copy_file(font, build / "DebugConsole.ttf", fs::copy_options::overwrite_existing, ec);
            fs::copy_file(fs::path(src) / "editor/assets/fonts/Roboto-LICENSE.txt", build / "licenses/Roboto.txt",
                          fs::copy_options::overwrite_existing, ec);
        }
    } else {
        fs::remove(build / "DebugConsole.ttf", ec);
        fs::remove(build / "licenses/Roboto.txt", ec);
    }
    log("== Build: compiling ==", user);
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

    progress = 100;
    std::string binary = exe;
#ifdef _WIN32
    binary += ".exe";
#endif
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
    report << "Profile " << options.profile << "\nExecutable bytes " << executable << "\nAssets bytes " << assets
           << "\nOther files bytes " << dependencies << "\n";
    report.close();
    log(("Size: executable " + std::to_string(executable) + ", assets " + std::to_string(assets) + ", other " +
         std::to_string(dependencies) + " bytes")
            .c_str(),
        user);
    log(("== Build succeeded: Build/" + exe + " (run it from inside the Build folder) ==").c_str(), user);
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
    if (!actor_editor_documents_clean()) {
        Z_WARN("Save Actor documents before building");
        return;
    }
    ed_save_settings();
    ed.run_after_build = run;
    if (ed.dirty)
        ed_save_scene(ed.scene_path);
    if (ed.graph_open && ed.graph_dirty)
        ed_save_graph();
    cancelled = false;
    ed.build_running = true;
    const bool launch = run;
    const std::string game_exe = ed_game_exe_name();
    build_worker = std::thread([launch, game_exe]() {
        bool ok = build_project(
            "",
            [](const char *line, void *) {
                std::lock_guard<std::mutex> lock(g_mutex);
                ed.pending_logs.push_back(line);
            },
            nullptr);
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
            STARTUPINFOA si = {};
            si.cb = sizeof si;
            PROCESS_INFORMATION pi = {};
            std::string path = fs::absolute(fs::path("Build") / (exe + ".exe")).string();
            std::string directory = fs::absolute("Build").string();
            if (CreateProcessA(path.c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &si,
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

void panel_build() {
    if (!ed.show_build)
        return;
    ImGui::SetNextWindowSize(ImVec2(720, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Build Game", &ed.show_build)) {
        ImGui::End();
        return;
    }
    ImGui::BeginDisabled(ed.build_running || asset_import_busy() || content_browser_working());
    int profile = build_options.profile == "Debug";
    if (ImGui::Combo("Profile", &profile, "Release\0Debug\0"))
        build_options.profile = profile ? "Debug" : "Release";
    ImGui::TextUnformatted("Target: native desktop (installed CMake + C/C++ toolchain)");
    ImGui::TextDisabled("Cross Windows/Linux and Switch packaging: unavailable until stage 4 toolchains.");
    ImGui::Checkbox("Include start-scene dependencies only", &build_options.dependency_only);
    ImGui::SetItemTooltip(
        "Dynamic loads must be declared in .zimport dependencies_explicit; otherwise use all assets.");
    ImGui::Checkbox("Single data.zpak", &ed.settings.pack_assets);
    ImGui::Text("Product: %s | %s | %s", ed.settings.product, ed.settings.version, ed.settings.company);
    if (ImGui::Button("Project metadata..."))
        ed.show_settings = true;
    if (ImGui::Button("Build"))
        ed_start_build(false);
    ImGui::SameLine();
    if (ImGui::Button("Build and Run"))
        ed_start_build(true);
    ImGui::SameLine();
    if (ImGui::Button("Editor build/cache settings"))
        ed.show_editor_settings = true;
    ImGui::EndDisabled();
    if (ed.build_running) {
        ImGui::ProgressBar(progress / 100.0f);
        if (ImGui::Button("Cancel build"))
            build_cancel();
    }
    ImGui::Separator();
    ImGui::TextWrapped("Output: Build/. Size report: Build/size-report.txt. Dependency mode includes declared roots "
                       "and transitive references; dynamic loads require explicit dependencies.");
    ImGui::BeginChild("Build log", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto &l : ed.log)
        ImGui::TextUnformatted(l.text.c_str());
    ImGui::EndChild();
    ImGui::End();
}

void build_backend_smoke() {
    const double start = z_time_now();
    cancelled=false;
    std::thread cancel([](){std::this_thread::sleep_for(std::chrono::milliseconds(150));cancelled=true;});
    bool ok=run_command({ZEPHYRA_CMAKE,"-E","sleep","5"},[](const char*,void*){},nullptr);
    cancel.join();
    if(ok||z_time_now()-start>2)abort();
    cancelled=false;
    Z_INFO("Build backend smoke passed: cancelled child process group without waiting for completion");
}
