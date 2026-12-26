#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"
#include <atomic>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include "windows_args.h"
#endif
#include "native_hashes.h"
#include "sdk_check.h"
namespace fs = std::filesystem;
namespace {
std::atomic<bool> complete{false}, settings_ready{false};
void completed_command(const std::vector<std::string> &args) {
    if (std::find(args.begin(), args.end(), "inspect") != args.end())
        settings_ready = true;
    if (std::find(args.begin(), args.end(), "import") != args.end() ||
        std::find(args.begin(), args.end(), "scan") != args.end() ||
        std::find(args.begin(), args.end(), "preview-source") != args.end())
        complete = true;
}
} // namespace

bool asset_pipeline_command(const std::vector<std::string> &args, AssetImportLog log, void *user) {
    const char *python_override = getenv("ZEPHYRA_PYTHON");
    std::string python = python_override && *python_override ? python_override : ZEPHYRA_PYTHON;
    fs::path base = fs::u8path(ed.exe_dir);
    fs::path script = base / "asset_pipeline/pipeline.py";
    bool native = !fs::is_regular_file(script) || (!python_override && !fs::is_regular_file(python));
#ifdef _WIN32
    fs::path tool = base / "zephyra_assets.exe";
#else
    fs::path tool = base / "zephyra_assets";
#endif
    if (native && !fs::is_regular_file(tool)) {
        log("Missing zephyra_assets. Restore the complete editor package beside the executable.", user);
        return false;
    }
#ifdef _WIN32
    fs::path codec = fs::path(ed.exe_dir) / "zephyra_asset_codec.exe";
#else
    fs::path codec = fs::path(ed.exe_dir) / "zephyra_asset_codec";
#endif
    std::vector<std::string> command = {python, script.string(), "--project", fs::current_path().string()};
    if (native) {
        const auto issue = sdk_check(tool, ASSETS_SHA256);
        if (!issue.empty()) {
            log(issue.c_str(), user);
            return false;
        }
        command = {tool.u8string()};
    }
    for (const auto &arg : args)
        command.push_back(arg == ZEPHYRA_ASSET_CODEC && fs::exists(codec) ? codec.string() : arg);
#ifdef _WIN32
    if (!windows_command(command, log, user)) {
        log(("Asset job failed using " + command.front()).c_str(), user);
        return false;
    }
    completed_command(args);
    return true;
#else
    std::string shell;
    for (const auto &arg : command) {
        shell += " '";
        for (char c : arg)
            shell += c == '\'' ? "'\\''" : std::string(1, c);
        shell += "'";
    }
    FILE *p = popen((shell + " 2>&1").c_str(), "r");
    if (!p) {
        log("Cannot start asset pipeline", user);
        return false;
    }
    char line[2048];
    while (fgets(line, sizeof line, p)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        log(line, user);
    }
    bool ok = pclose(p) == 0;
    if (ok)
        completed_command(args);
    return ok;
#endif
}

bool show_asset_import = false;
namespace {
std::thread worker;
std::atomic<bool> busy{false};
std::mutex messages_mutex;
std::vector<std::string> messages;
std::set<std::string> selection;
std::string preview_source = getenv("ZEPHYRA_IMPORT_PREVIEW") ? getenv("ZEPHYRA_IMPORT_PREVIEW") : "";
char blender[512] = "";
int profile = 0, max_resolution = 2048, job_count = 2;
bool normal_map = false, mips = true, linear = false, border = true, force = false;
ZRenderTarget preview_target{};
ZScene preview_scene{};
bool preview_initialized = false;
float reduction = 0, error = .01f;
int lod_count = 0;
float lod_reduction[3] = {25, 50, 75}, lod_distance[3] = {10, 25, 60};
const char *profiles[] = {"desktop", "switch", "mobile"};
void log_line(const char *line, void *) {
    std::lock_guard<std::mutex> l(messages_mutex);
    messages.emplace_back(line);
}
void start(std::vector<std::string> args) {
    if (busy || ed.build_running || content_browser_working())
        return;
    if (worker.joinable())
        worker.join();
    fs::remove("Library/.cancel-import");
    std::vector<std::string> followup;
    if (!args.empty() && (args[0] == "settings" || args[0] == "apply-source")) {
        followup = {"--cancel-file",
                    "Library/.cancel-import",
                    "import",
                    "--profile",
                    profiles[profile],
                    "--codec",
                    ZEPHYRA_ASSET_CODEC,
                    "--jobs",
                    std::to_string(job_count)};
        if (blender[0]) {
            followup.push_back("--blender");
            followup.push_back(blender);
        }
    }
    args.insert(args.begin(), {"--cancel-file", "Library/.cancel-import"});
    {
        std::lock_guard<std::mutex> l(messages_mutex);
        messages.clear();
    }
    busy = true;
    worker = std::thread([args, followup] {
        bool ok = asset_pipeline_command(args, log_line, nullptr);
        if (ok && !followup.empty())
            ok = asset_pipeline_command(followup, log_line, nullptr);
        log_line(ok ? "Asset job completed" : "Asset job failed; previous generation retained", nullptr);
        busy = false;
    });
}
void mesh_preview(const std::string &path) {
    const ZModel *model = z_model_is_path(path.c_str()) ? z_model_get(path.c_str()) : nullptr;
    const ZMesh *mesh = model ? nullptr : z_mesh_get(path.c_str());
    if (!mesh && !model)
        return;
    int indices = mesh ? mesh->index_count : 0, vertices = mesh ? mesh->vertex_count : 0;
    if (model)
        for (int i = 0; i < model->part_count; i++) {
            indices += model->parts[i].mesh->index_count;
            vertices += model->parts[i].mesh->vertex_count;
        }
    ImGui::Text("Triangles / polygons: %d (triangulated); vertices: %d", indices / 3, vertices);
    ZVec3 lo = model ? model->bounds_min : mesh->bounds_min, hi = model ? model->bounds_max : mesh->bounds_max;
    ZRenderTarget &target = preview_target;
    ZScene &scene = preview_scene;
    bool &initialized = preview_initialized;
    if (!initialized) {
        z_scene_init(&scene, "Asset preview");
        initialized = true;
    }
    if (!target.fbo) {
        z_rt_create(&target, 320, 240);
        z_rt_set_depth(&target, true);
    }
    ZEntity e = z_entity_create(&scene, "Asset preview", Z_NULL_ENTITY);
    ZEntityData *d = z_entity_get(&scene, e);
    z_entity_add_mesh(d, path.c_str());
    ZVec3 center = z_v3_mul(z_v3_add(lo, hi), .5f);
    float radius = fmaxf(.1f, z_v3_len(z_v3_sub(hi, lo)) * .5f);
    ZRenderView3D view{};
    view.eye = z_v3_add(center, z_v3(radius * 1.6f, radius, radius * 1.6f));
    view.view = z_mat4_look_at(view.eye, center, z_v3(0, 1, 0));
    view.proj = z_mat4_perspective(45 * Z_DEG2RAD, 320.f / 240.f, radius * .01f, radius * 20);
    view.clear = {.08f, .08f, .1f, 1};
    view.default_light = true;
    view.exposure = 1;
    int window_width, window_height;
    z_window_size(ed.window, &window_width, &window_height);
    z_rt_bind(&target, window_width, window_height);
    z_render3d_scene(&scene, &view, 320, 240);
    z_rt_bind(nullptr, window_width, window_height);
    ImGui::Image((ImTextureID)(intptr_t)target.color.id, ImVec2(320, 240), ImVec2(0, 1), ImVec2(1, 0));
    z_entity_destroy(&scene, e);
}
} // namespace
void asset_import_shutdown() {
    if (busy) {
        std::ofstream f("Library/.cancel-import");
        f << "cancel";
    }
    if (worker.joinable())
        worker.join();
    if (preview_initialized) {
        z_scene_free(&preview_scene);
        preview_initialized = false;
    }
    if (preview_target.fbo)
        z_rt_destroy(&preview_target);
}
void asset_import_poll() {
    static bool initial_import = false;
    if (!initial_import) {
        initial_import = true;
        if (!preview_source.empty())
            selection.insert(preview_source);
        std::vector<std::string> args = {"import",
                                         "--profile",
                                         profiles[profile],
                                         "--codec",
                                         ZEPHYRA_ASSET_CODEC,
                                         "--jobs",
                                         std::to_string(job_count)};
        const char *tool = getenv("ZEPHYRA_BLENDER");
        if (tool && *tool) {
            snprintf(blender, sizeof blender, "%s", tool);
            args.push_back("--blender");
            args.push_back(tool);
        }
        start(args);
    }
    if (!busy && settings_ready.exchange(false)) {
        std::ifstream input("Library/import-inspect.txt");
        std::string header;
        std::getline(input, header);
        int lin = 0, norm = 0, mip = 0, lock = 0, count = 0, res = 0;
        float red = 0, err = 0;
        if (header == "ZIMPORTINFO 1" && (input >> res >> lin >> norm >> mip >> red >> lock >> err >> count) &&
            count >= 0 && count <= 3) {
            max_resolution = res;
            linear = lin != 0;
            normal_map = norm != 0;
            mips = mip != 0;
            reduction = red;
            border = lock != 0;
            error = err;
            lod_count = count;
            for (int i = 0; i < count; i++)
                input >> lod_reduction[i] >> lod_distance[i];
        }
    }
    if (!busy && worker.joinable()) {
        worker.join();
        std::lock_guard<std::mutex> lock(messages_mutex);
        for (const auto &line : messages)
            Z_INFO("[Import] %s", line.c_str());
    }
    if (!busy && ed.play == PlayState::Edit && !ed.build_running && complete.exchange(false)) {
        // Manifest lookup tables are immutable while the texture worker reads them.
        ed_timeline_preview_end();
        z_texture_stream_clear();
        z_font_cache_clear();
        z_script_cache_clear();
        z_anim_cache_clear();
        z_anim3d_cache_clear();
        z_sprite2d_cache_clear();
        z_sprite_effect_cache_clear();
        z_audio_clip_cache_clear();
        z_model_cache_clear();
        z_mesh_cache_clear();
        z_texture_cache_clear();
        z_assets_load("Assets/.zassets");
        z_render3d_reload_materials();
        ed_rescan_assets(true);
        if (selection.size() == 1)
            start({"inspect", *selection.begin(), "--profile", profiles[profile]});
    }
}
void panel_asset_import() {
    if (!show_asset_import)
        return;
    ImGui::SetNextWindowSize(ImVec2(950, 850),
                             getenv("ZEPHYRA_IMPORT_PREVIEW") ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Asset Import (3.1)", &show_asset_import)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("Select sources for batch settings. Originals stay in Assets; processed copies are published to "
                       "Library. Import All validates dependencies and cooks the chosen platform profile.");
    if (busy) {
        ImGui::TextUnformatted("Import running in background...");
        if (ImGui::Button("Cancel import")) {
            std::ofstream f("Library/.cancel-import");
            f << "cancel";
        }
    }
    ImGui::BeginDisabled(busy || ed.build_running);
    if (ImGui::Combo("Target profile", &profile, profiles, 3) && selection.size() == 1)
        start({"inspect", *selection.begin(), "--profile", profiles[profile]});
    ImGui::InputInt("Import jobs", &job_count);
    job_count = std::clamp(job_count, 1, 64);
    ImGui::InputText("Blender 4.2 (optional FBX/USD)", blender, sizeof blender);
    ImGui::Checkbox("Force reimport", &force);
    if (ImGui::Button("Import All")) {
        std::vector<std::string> args = {"import",
                                         "--profile",
                                         profiles[profile],
                                         "--codec",
                                         ZEPHYRA_ASSET_CODEC,
                                         "--jobs",
                                         std::to_string(job_count)};
        if (blender[0]) {
            args.push_back("--blender");
            args.push_back(blender);
        }
        if (force)
            args.push_back("--force");
        start(args);
    }
    ImGui::SameLine();
    if (ImGui::Button("Scan / migrate legacy paths to registry"))
        start({"scan"});
    ImGui::BeginChild("sources", ImVec2(360, 250), ImGuiChildFlags_Borders);
    std::error_code ec;
    for (fs::recursive_directory_iterator it("Assets", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file() || it->path().filename().string()[0] == '.' || it->path().extension() == ".zmeta" ||
            it->path().extension() == ".zimport")
            continue;
        std::string p = it->path().generic_string();
        bool selected = selection.count(p) > 0;
        if (ImGui::Selectable(p.c_str(), selected)) {
            if (!ImGui::GetIO().KeyCtrl)
                selection.clear();
            if (selected && ImGui::GetIO().KeyCtrl)
                selection.erase(p);
            else
                selection.insert(p);
            preview_source = p;
            if (selection.size() == 1)
                start({"inspect", p, "--profile", profiles[profile]});
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushItemWidth(230);
    ImGui::Text("Batch override for %zu selected source(s)", selection.size());
    ImGui::InputInt("Max In-Game Resolution", &max_resolution);
    max_resolution = std::clamp(max_resolution, 1, 8192);
    ImGui::Checkbox("Linear data (otherwise sRGB)", &linear);
    ImGui::Checkbox("Normal map (renormalize)", &normal_map);
    ImGui::Checkbox("Mipmaps", &mips);
    ImGui::TextDisabled("Disk: PNG for LDR / RGBE for HDR; no BC/ASTC");
    ImGui::SliderFloat("Triangle reduction (%)", &reduction, 0, 99);
    ImGui::Checkbox("Lock mesh border / preserve UV + normal seams", &border);
    ImGui::SliderFloat("Relative simplification error", &error, 0, 1, "%.4f");
    ImGui::SliderInt("LOD levels", &lod_count, 0, 3);
    for (int i = 0; i < lod_count; i++) {
        ImGui::PushID(i);
        ImGui::SliderFloat("Reduction %", &lod_reduction[i], 0, 99);
        ImGui::InputFloat("Distance", &lod_distance[i]);
        ImGui::PopID();
    }
    if (ImGui::Button("Apply overrides to selected (this profile)") && !selection.empty()) {
        // The helper validates the full batch before writing any metadata.
        std::string json = "{\"max_resolution\":" + std::to_string(max_resolution) + ",\"color_space\":\"" +
                           (linear ? "linear" : "srgb") + "\",\"normal_map\":" + (normal_map ? "true" : "false") +
                           ",\"mipmaps\":" + (mips ? "true" : "false") + ",\"reduction\":" + std::to_string(reduction) +
                           ",\"lock_border\":" + (border ? "true" : "false") + ",\"error\":" + std::to_string(error) +
                           ",\"lods\":[";
        for (int i = 0; i < lod_count; i++) {
            if (i)
                json += ",";
            json += "{\"reduction\":" + std::to_string(lod_reduction[i]) +
                    ",\"distance\":" + std::to_string(lod_distance[i]) + "}";
        }
        json += "]}";
        std::vector<std::string> args = {"settings", "--profile", profiles[profile], "--json", json};
        args.insert(args.end(), selection.begin(), selection.end());
        start(args);
    }
    ImGui::PopItemWidth();
    ImGui::EndGroup();
    ImGui::EndDisabled();
    if (!busy && !preview_source.empty()) {
        if (fs::path(preview_source).extension() == ".png") {
            if (ImGui::Button("Preview original PNG reduction (does not modify source)"))
                start({"preview-source", preview_source, "--codec", ZEPHYRA_ASSET_CODEC, "--max-resolution",
                       std::to_string(max_resolution), "--mode", normal_map ? "normal" : (linear ? "linear" : "srgb")});
            char source_id[39];
            if (z_asset_reference(preview_source.c_str(), "texture", source_id, sizeof source_id)) {
                std::string receipt = "Library/source-previews/" + std::string(source_id + 6) + "/preview.json";
                if (fs::exists(receipt)) {
                    const ZTexture *image =
                        z_texture_cache_get((fs::path(receipt).parent_path() / "preview.png").string().c_str());
                    if (image)
                        ImGui::Image((ImTextureID)(intptr_t)image->id, ImVec2(128, 128));
                    if (ImGui::Button("Replace original from preview + keep backup"))
                        start({"apply-source", receipt});
                }
            }
        }
        ImGui::Separator();
        ImGui::Text("Stored metadata: %s.zmeta", preview_source.c_str());
        std::ifstream f(preview_source + ".zmeta");
        std::string meta((std::istreambuf_iterator<char>(f)), {});
        if (ImGui::CollapsingHeader("Stored metadata")) {
            ImGui::BeginChild("metadata", ImVec2(0, 100), ImGuiChildFlags_Borders);
            ImGui::TextUnformatted(meta.c_str());
            ImGui::EndChild();
        }
        const char *cooked = z_asset_resolve(preview_source.c_str(), nullptr);
        if (z_file_exists((preview_source + ".thumbnail.png").c_str())) {
            const ZTexture *thumb = z_texture_cache_get((preview_source + ".thumbnail.png").c_str());
            if (thumb)
                ImGui::Image((ImTextureID)(intptr_t)thumb->id, ImVec2((float)thumb->width, (float)thumb->height));
        }
        if (cooked && (fs::path(preview_source).extension() == ".obj" || z_model_is_path(preview_source.c_str()))) {
            static int preview_lod = 0;
            static bool original = false;
            if (fs::path(preview_source).extension() == ".obj" || fs::path(preview_source).extension() == ".gltf" ||
                fs::path(preview_source).extension() == ".glb")
                ImGui::Checkbox("Preview original geometry", &original);
            else
                original = false;
            ImGui::SliderInt("Preview LOD (0 = imported base)", &preview_lod, 0, 3);
            ZSceneOptimization levels{};
            std::string path = cooked;
            if (preview_lod && z_asset_lods(preview_source.c_str(), &levels) && levels.lod_mesh[preview_lod - 1][0])
                path = levels.lod_mesh[preview_lod - 1];
            if (original)
                path = "./" + preview_source;
            ImGui::TextUnformatted(path.c_str());
            mesh_preview(path);
            fs::path report = fs::path(path).parent_path() /
                              (preview_lod ? "lod" + std::to_string(preview_lod) + ".json"
                                           : (z_model_is_path(path.c_str()) ? "model.json" : "mesh.json"));
            std::ifstream r(report);
            std::string stats((std::istreambuf_iterator<char>(r)), {});
            ImGui::TextWrapped("%s", stats.c_str());
        }
    }
    ImGui::Separator();
    ImGui::BeginChild("diagnostics", ImVec2(0, 160), ImGuiChildFlags_Borders);
    {
        std::lock_guard<std::mutex> l(messages_mutex);
        for (const auto &m : messages)
            ImGui::TextWrapped("%s", m.c_str());
    }
    ImGui::EndChild();
    ImGui::End();
}

bool asset_import_busy() { return busy; }
void asset_import_request() {
    std::vector<std::string> args = {
        "import", "--profile", profiles[profile], "--codec", ZEPHYRA_ASSET_CODEC, "--jobs", std::to_string(job_count)};
    if (blender[0]) {
        args.push_back("--blender");
        args.push_back(blender);
    }
    start(args);
}

void asset_import_select(const std::string &path) {
    show_asset_import = true;
    if (busy)
        return;
    selection.clear();
    selection.insert(path);
    preview_source = path;
    start({"inspect", path, "--profile", profiles[profile]});
}

void asset_import_content_changed(const std::string &source, const std::string &destination) {
    auto remap = [&](const std::string &path) {
        if (path == source || path.find(source + "/") == 0)
            return destination.empty() ? std::string{} : destination + path.substr(source.size());
        return path;
    };
    std::set<std::string> next;
    for (const auto &path : selection) {
        auto n = remap(path);
        if (!n.empty())
            next.insert(n);
    }
    selection = std::move(next);
    preview_source = remap(preview_source);
}
