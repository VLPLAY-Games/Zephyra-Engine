#include "save_review.h"
// Content browser: folder tree + thumbnail grid for the project's Assets folder.
#include "editor.h"
#include "editor_history.h"
#include "asset_import.h"
#include "content_browser.h"
#include "content_preview.h"
#include "content_search.h"
#include "content_listing.h"
#include "content_types.h"
#include "imgui_internal.h"
#include <fstream>
#include <iomanip>
#include <sstream>
#include <set>
#include <unordered_map>
#include <future>
#include <chrono>

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

static float g_thumb = 84.0f;
static char g_filter[256];
static std::string g_selected;

namespace {
// UI regression aid, active only in the explicit contentfixes autotest mode.
struct ContentSmoke {
    bool active = getenv("ZEPHYRA_AUTOTEST") && !strcmp(getenv("ZEPHYRA_AUTOTEST"), "contentfixes");
    std::unordered_map<std::string, ImVec2> targets;
    std::vector<std::string> listing;
    std::string click;
    int phase = 0, button = 0, step = 0, creator = 0, wait = 0;
    double started = 0;
    uint64_t marker = 0;
    bool saw_background = false, saw_mutation = false, invalid_attempt = false;
} smoke;
void smoke_item(const char *label) {
    if (!smoke.active || !ImGui::IsItemVisible() || (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled))
        return;
    auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    smoke.targets[label] = ImVec2((a.x + b.x) * .5f, (a.y + b.y) * .5f);
}
bool content_button(const char *label) {
    bool clicked = ImGui::Button(label);
    smoke_item(label);
    if (clicked && smoke.active)
        Z_INFO("Content UI smoke: activated %s", label);
    return clicked;
}
bool content_create_item(const char *label) {
    bool clicked = ImGui::MenuItem(label);
    smoke_item(label);
    if (clicked && smoke.active)
        Z_INFO("Content UI smoke: activated %s", label);
    return clicked;
}
struct AssetRow {
    std::string path, type, id, tags;
    std::vector<std::string> deps;
};
std::vector<AssetRow> database;
std::unordered_map<std::string, size_t> row_index;
std::vector<std::string> pending;
std::string sampling_path;
ZTextureImport sampling_settings{};
struct CommandResult {
    std::vector<std::string> args;
    bool ok;
    std::string log;
};
std::future<CommandResult> command_job;
bool command_mutates = false;
void command_output(const char *line, void *user) { *static_cast<std::string *>(user) += std::string(line) + "\n"; }
void launch_command(std::vector<std::string> args) {
    std::error_code ec;
    fs::remove("Library/.cancel-content", ec);
    command_mutates = args.size() > 1 && args[1] != "list";
    command_job = std::async(std::launch::async, [args = std::move(args)]() {
        CommandResult result{args, false, {}};
        try {
            auto command = args;
            command.insert(command.begin(), {"--cancel-file", "Library/.cancel-content"});
            result.ok = asset_pipeline_command(command, command_output, &result.log);
        } catch (const std::exception &e) {
            result.log = e.what();
        }
        return result;
    });
}
std::string status, operation, operation_source, project_root;
char destination[512] = "", tag_input[512] = "", type_filter[64] = "", tag_filter[128] = "", import_source[1024] = "";
bool index_needed = true, recursive = false, show_links = false, incoming = false, open_operation = false;
bool documents_clean() {
    return ed.play == PlayState::Edit && !ed.build_running && !asset_import_busy() && !ed.dirty && !ed.graph_dirty &&
           !ed.clip_dirty && !ed.ctrl_dirty && !ed.timeline_dirty && !ed.actions_dirty && !ed.settings_dirty &&
           !panel_material_dirty() && editor_scenes_documents_clean() && actor_editor_documents_clean();
}
bool operation_requires_clean(const std::string &op) { return op == "move" || op == "delete"; }
bool operation_ready(const std::string &op) {
    return ed.play == PlayState::Edit && !ed.build_running && !asset_import_busy() && !command_job.valid() &&
           (!operation_requires_clean(op) || documents_clean());
}
void read_index() {
    database.clear();
    row_index.clear();
    std::ifstream input("Library/content-index.txt");
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        AssetRow a;
        size_t count = 0;
        if (!(row >> std::quoted(a.path) >> std::quoted(a.type) >> std::quoted(a.id) >> std::quoted(a.tags) >> count) ||
            count > 16384)
            continue;
        for (size_t i = 0; i < count; ++i) {
            std::string d;
            if (row >> std::quoted(d))
                a.deps.push_back(d);
        }
        if (a.deps.size() != count)
            continue;
        row_index[a.path] = database.size();
        database.push_back(std::move(a));
    }
}
const AssetRow *asset_row(const std::string &path) {
    auto it = row_index.find(path);
    return it == row_index.end() ? nullptr : &database[it->second];
}
std::string lower(const std::string &s) { return content_search_fold(s); }
bool matches(const std::string &path, bool dir) {
    const AssetRow *a = asset_row(path);
    if (!content_type_query(type_filter).empty() && (dir || !content_type_matches(path, a ? a->type : "", type_filter)))
        return false;
    if (tag_filter[0]) {
        if (dir || !a)
            return false;
        std::set<std::string> available;
        std::string tag;
        std::istringstream tags(lower(a->tags));
        while (std::getline(tags, tag, ','))
            available.insert(tag);
        std::istringstream wanted(lower(tag_filter));
        while (std::getline(wanted, tag, ',')) {
            size_t lo = tag.find_first_not_of(' '), hi = tag.find_last_not_of(' ');
            if (lo != std::string::npos && !available.count(tag.substr(lo, hi - lo + 1)))
                return false;
        }
    }
    std::istringstream words(lower(g_filter));
    std::string word;
    std::string hay = lower(path + " " + (dir ? "folder" :
        (a ? a->tags + " " : "") + content_asset_type(path, a ? a->type : "")));
    while (words >> word)
        if (hay.find(word) == std::string::npos)
            return false;
    return true;
}
void request_operation(const char *op, const std::string &source) {
    operation = op;
    operation_source = source;
    open_operation = true;
    snprintf(destination, sizeof destination, "%s", source.c_str());
    auto a = asset_row(source);
    snprintf(tag_input, sizeof tag_input, "%s", a ? a->tags.c_str() : "");
}
std::string unique_path(const std::string &base) {
    fs::path p(base);
    for (int i = 0; i < 10000; ++i) {
        fs::path n = i ? p.parent_path() / (p.stem().string() + "_" + std::to_string(i) + p.extension().string()) : p;
        if (!fs::exists(n) && !fs::exists(n.string() + ".zmeta"))
            return n.generic_string();
    }
    return "";
}
// Each open context popup owns one query. Search also finds actions in submenus.
struct ActionFilter {
    std::string query;
    int count = 0;
    bool enter = false;
    bool taken = false;
    ActionFilter() {
        static char input[128]{};
        if (ImGui::IsWindowAppearing()) {
            input[0] = 0;
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(270);
        enter = ImGui::InputTextWithHint("##actions", "Search actions...", input, sizeof input,
                                         ImGuiInputTextFlags_EnterReturnsTrue);
        query = lower(input);
        ImGui::Separator();
    }
    bool matches(const char *name, const char *category = "") const {
        std::istringstream terms(query);
        std::string word, text = lower(std::string(category)+" "+name);
        while (terms >> word) if (text.find(word) == std::string::npos) return false;
        return true;
    }
    bool item(const char *label, bool enabled = true, const char *category = "") {
        if (!matches(label, category)) return false;
        ++count;
        ImGui::BeginDisabled(!enabled);
        bool clicked = content_create_item(label);
        if (enter && !query.empty() && !taken && !(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)) {
            clicked = taken = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        return clicked;
    }
    ~ActionFilter() {
        if (!count) ImGui::TextDisabled("No matching actions");
    }
};
void create_menu(ActionFilter &filter);
void asset_menu(const std::string &gp, bool dir, ActionFilter &filter) {
    if (filter.query.empty()) ImGui::SeparatorText("References and settings");
    if (filter.item("Copy path"))
        ImGui::SetClipboardText(gp.c_str());
    if (auto a = asset_row(gp))
        if (filter.item("Copy stable reference"))
            ImGui::SetClipboardText(("asset:" + a->id).c_str());
    if (filter.item("Dependencies")) {
        g_selected = gp;
        show_links = true;
        incoming = false;
    }
    if (filter.item("Who uses this asset?")) {
        g_selected = gp;
        show_links = true;
        incoming = true;
    }
    if (filter.item("Import settings", !dir)) {
        asset_import_select(gp);
    }
    if (!dir && icon_for_path(gp, false) == Icon::Image && filter.matches("Texture sampling") &&
        (++filter.count, ImGui::BeginMenu("Texture sampling"))) {
        ImGui::BeginDisabled(asset_import_busy() || ed.build_running || ed.play != PlayState::Edit);
        ZTextureImport st = z_texture_import_get(gp.c_str());
        bool changed = false;
        changed |= ImGui::Checkbox("Smooth (linear filter)", &st.linear);
        changed |= ImGui::Checkbox("Repeat (tiling)", &st.repeat);
        changed |= ImGui::Checkbox("Mipmaps", &st.mipmaps);
        if (changed) {
            sampling_path = gp;
            sampling_settings = st;
        }
        ImGui::EndDisabled();
        ImGui::EndMenu();
    }
    if (filter.query.empty()) ImGui::SeparatorText("File operations");
    ImGui::BeginDisabled(!operation_ready("move"));
    if (filter.item("Move / Rename..."))
        request_operation("move", gp);
    if (filter.item("Delete safely..."))
        request_operation("delete", gp);
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!operation_ready("duplicate"));
    if (filter.item("Duplicate...", !dir))
        request_operation("duplicate", gp);
    if (filter.item("Edit tags..."))
        request_operation("tags", gp);
    ImGui::EndDisabled();
    if (!documents_clean())
        ImGui::TextDisabled("Save all documents before moving or deleting existing assets.");
    if (dir && (!filter.query.empty() || (++filter.count, ImGui::BeginMenu("Create in folder")))) {
        std::string old = ed.content_dir;
        ed.content_dir = gp;
        create_menu(filter);
        ed.content_dir = old;
        if (filter.query.empty()) ImGui::EndMenu();
    }
}
void operation_dialog() {
    if (open_operation) {
        ImGui::OpenPopup("Content operation");
        open_operation = false;
    }
    if (!ImGui::BeginPopupModal("Content operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    ImGui::Text("%s: %s", operation.c_str(), operation_source.c_str());
    if (operation == "tags")
        ImGui::InputText("Comma separated tags", tag_input, sizeof tag_input);
    else if (operation != "delete") {
        if (operation == "copy-in")
            ImGui::InputText("Source file", import_source, sizeof import_source);
        ImGui::InputText("Destination in Assets", destination, sizeof destination);
    } else {
        ImGui::TextWrapped("Referenced assets cannot be deleted. The operation includes import sidecars.");
        for (const auto &a : database)
            for (const auto &d : a.deps)
                if (d == operation_source || d.find(operation_source + "/") == 0) {
                    ImGui::BulletText("Used by %s", a.path.c_str());
                    break;
                }
    }
    if (operation_requires_clean(operation) && !documents_clean())
        ImGui::TextWrapped("Save all documents before moving or deleting existing assets.");
    else if (!operation_ready(operation))
        ImGui::TextWrapped("Wait for the current operation/import/build to finish and stop Play.");
    else
        ImGui::TextDisabled("New assets keep all open documents and unsaved edits.");
    ImGui::BeginDisabled(!operation_ready(operation));
    if (content_button(operation == "delete" ? "Delete" : "Apply")) {
        pending = {"browser", operation, operation == "copy-in" ? std::string(import_source) : operation_source};
        if (operation == "tags") {
            pending.push_back("--tags");
            pending.push_back(tag_input);
        } else if (operation != "delete") {
            pending.push_back("--destination");
            pending.push_back(destination);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (content_button(ed_text("Cancel")))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
void create_menu(ActionFilter &filter) {
    bool native_created = false;
    ImGui::BeginDisabled(!operation_ready("create"));
    struct Creator {
        const char *category, *label, *kind, *file;
    };
    static const Creator creators[] = {{"Rendering", "Texture (white)", "texture", "NewTexture.png"},
                                       {"Rendering", "Static Mesh (triangle)", "model", "NewMesh.obj"},
                                       {"Audio", "Audio (silence)", "audio", "NewAudio.wav"},
                                       {"Rendering", "Custom Shader (GLSL)", "shader", "NewShader.glsl"},
                                       {"UI and data", "Localization", "localization", "NewStrings.zloc"},
                                       {"2D", "Sprite Atlas", "atlas", "NewAtlas.zatlas"},
                                       {"2D", "Skeleton 2D", "skeleton", "NewSkeleton.zskel2d"},
                                       {"Gameplay", "Actor Class", "actor", "NewActor.zactor"},
                                       {"Audio", "Audio Event", "audio_event", "NewEvent.zaudioevent"},
                                       {"UI and data", "Font (from imported face)", "font", "NewFont.zfont"},
                                       {"Rendering", "LUT (identity)", "lut", "NewLUT.cube"},
                                       {"UI and data", "Data file", "data", "NewData.txt"}};
    for (const char *category : {"Files", "Gameplay", "Animation", "Rendering", "2D", "Audio", "AI", "UI and data"}) {
        const bool grouped = filter.query.empty();
        if (grouped) {
            ++filter.count;
            if (!ImGui::BeginMenu(category)) continue;
        }
        if (!strcmp(category, "Files")) {
            if (filter.item("Folder", true, category) && (native_created = true)) {
                std::error_code ec;
                fs::create_directories(unique_path(ed.content_dir + "/New Folder"), ec);
                if (ec)
                    status = ec.message();
            }
        }
        if (!strcmp(category, "Animation")) {
            if (filter.item("Timeline", true, category) && (native_created = true))
                ed_create_timeline(unique_path(ed.content_dir + "/NewTimeline.ztimeline"));
        }
        if (!strcmp(category, "Animation")) {
            if (filter.item("Animation Clip", true, category) && (native_created = true))
                ed_create_clip(unique_path(ed.content_dir + "/NewAnimation.zanim"));
        }
        if (!strcmp(category, "Animation")) {
            if (filter.item("Animator Controller", true, category) && (native_created = true))
                ed_create_ctrl(unique_path(ed.content_dir + "/NewController.zctrl"));
        }
        if (!strcmp(category, "Rendering")) {
            if (filter.item("Material / Shader Graph", true, category) && (native_created = true)) {
                std::string shader = unique_path(ed.content_dir + "/NewShader.zshadergraph"),
                            path = unique_path(ed.content_dir + "/NewMaterial.zmat");
                ZMaterialGraph graph;
                z_material_graph_init(&graph, "New Shader");
                ZMaterial material;
                z_material_defaults(&material);
                material.shader_kind = Z_MATERIAL_GRAPH;
                snprintf(material.shader, sizeof material.shader, "%s", shader.c_str());
                if (z_material_graph_save(&graph, shader.c_str()) && z_material_save(&material, path.c_str()))
                    ed_open_material(path);
            }
        }
        if (!strcmp(category, "Gameplay")) {
            if (filter.item("Visual Script", true, category) && (native_created = true))
                ed_create_graph(unique_path(ed.content_dir + "/NewScript.zgraph"));
        }
        if (!strcmp(category, "Gameplay")) {
            if (filter.item("Scene", true, category) && (native_created = true)) {
                ZScene s;
                z_scene_init(&s, "NewScene");
                std::string p = unique_path(ed.content_dir + "/NewScene.zscene");
                z_scene_save(&s, p.c_str());
                z_scene_free(&s);
            }
        }
        if (!strcmp(category, "Gameplay")) {
            if (filter.item("Prefab from selected entity", ed.selected != 0, category) && (native_created = true))
                ed_create_prefab(ed.selected);
        }
        if (!strcmp(category, "Gameplay")) {
            if (filter.item("Input Actions", true, category) && (native_created = true)) {
                ZInputMap map;
                z_input_map_init(&map, nullptr);
                z_input_map_save(&map, unique_path(ed.content_dir + "/NewInput.zinput").c_str());
                z_input_map_free(&map);
            }
        }
        if (!strcmp(category, "Rendering")) {
            if (filter.item("Render Pipeline", true, category) && (native_created = true)) {
                ZRenderPipelineSettings p;
                z_render_pipeline_defaults(&p);
                z_render_pipeline_save(&p, unique_path(ed.content_dir + "/NewPipeline.zpipeline").c_str());
            }
        }
        if (!strcmp(category, "AI")) {
            if (filter.item("Behavior Tree", true, category) && (native_created = true)) {
                ZBehaviorTree tree{};
                tree.count = 1;
                tree.nodes[0] = {Z_BT_ACTION, -1, -1, 0, 0};
                z_ai_tree_save(&tree, unique_path(ed.content_dir + "/NewBehavior.zbt").c_str());
            }
        }
        if (!strcmp(category, "Animation")) {
            if (filter.item("3D Animator", true, category) && (native_created = true)) {
                ZAnim3DAsset a;
                z_anim3d_asset_default(&a);
                z_anim3d_asset_save(&a, unique_path(ed.content_dir + "/NewAnimator.zanim3d").c_str());
            }
        }
        if (!strcmp(category, "AI")) {
            if (filter.item("Navigation (bake static scene)", true, category) && (native_created = true)) {
                ZPolyNav *nav = z_poly_nav_build_scene(&ed.scene, z_poly_nav_defaults());
                if (nav) {
                    z_poly_nav_save(nav, unique_path(ed.content_dir + "/NewNavigation.znav").c_str());
                    z_poly_nav_free(nav);
                } else
                    status = "Navmesh bake failed: add walkable static scene geometry.";
            }
        }
        for (const auto &c : creators)
            if (!strcmp(category, c.category) && filter.item(c.label, true, category)) {
                request_operation("create", c.kind);
                snprintf(destination, sizeof destination, "%s", unique_path(ed.content_dir + "/" + c.file).c_str());
            }
        if (grouped) ImGui::EndMenu();
    }
    if (!filter.query.empty() || (++filter.count, ImGui::BeginMenu("Project templates"))) {
        std::error_code ec;
        bool any = false;
        for (fs::directory_iterator it("Editor/ContentTemplates", ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file()) {
                any = true;
                std::string p = it->path().generic_string();
                if (filter.item(it->path().filename().string().c_str(), true, "Project templates")) {
                    request_operation("template", p);
                    snprintf(destination, sizeof destination, "%s",
                             unique_path(ed.content_dir + "/" + it->path().filename().string()).c_str());
                }
            }
        if (!any && filter.query.empty())
            ImGui::TextDisabled("Place valid assets in Editor/ContentTemplates to register templates.");
        if (filter.query.empty()) ImGui::EndMenu();
    }
    if (filter.query.empty()) ImGui::Separator();
    if (filter.item("Import file (any registered type)...")) {
        request_operation("copy-in", "");
        snprintf(destination, sizeof destination, "%s/", ed.content_dir.c_str());
        import_source[0] = 0;
    }

    ImGui::EndDisabled();
    if (native_created) {
        index_needed = true;
        asset_import_request();
    }
}

void apply_content_result(const std::vector<std::string> &args) {
    index_needed = true;
    ed_rescan_assets(true);
    if (args[1] != "move" && args[1] != "delete") {
        // Adding an independent asset must not reload the scene, close
        // graph documents, or discard unsaved work.
        if (args[1] != "tags") {
            g_selected = args.back();
            asset_import_request();
        }
        return;
    }
    asset_import_content_changed(args[2], args[1] == "move" ? args.back() : "");
    // No ImGui draw data exists yet: invalidate asset pointers before submitting this frame.
    content_preview_shutdown();
    ed_timeline_preview_end();
    z_texture_stream_clear();
    z_assets_clear();
    z_script_cache_clear();
    z_anim_cache_clear();
    z_anim3d_cache_clear();
    z_sprite2d_cache_clear();
    z_audio_clip_cache_clear();
    z_model_cache_clear();
    z_mesh_cache_clear();
    z_texture_cache_clear();
    z_prefab_cache_clear();
    std::string scene = ed.scene_path;
    if (args[1] == "move" && (scene == args[2] || scene.find(args[2] + "/") == 0))
        scene = args.back() + scene.substr(args[2].size());
    ed.graph_open = ed.clip_open = ed.ctrl_open = ed.timeline_open = false;
    panel_material_close_document();
    if (fs::exists(scene))
        ed_open_scene(scene);
    else {
        ed.scene_path.clear();
        z_scene_free(&ed.scene);
        z_scene_init(&ed.scene, "Untitled");
        ed.dirty = false;
    }
    for (auto &s : ed.undo)
        z_scene_free(&s);
    ed.undo.clear();
    for (auto &s : ed.redo)
        z_scene_free(&s);
    ed.redo.clear();
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
    if (!ed.settings_path.empty())
        z_project_settings_load(&ed.settings, ed.settings_path.c_str());
    if (!fs::exists(ed.content_dir))
        ed.content_dir = "Assets";
    editor_scenes_content_changed((args[1] == "move" || args[1] == "delete") ? args[2] : "",
                                  args[1] == "move" ? args.back() : "");
    asset_import_request();
}
} // namespace
void content_browser_reindex() { index_needed = true; }
void content_browser_poll() {
    content_preview_poll();
    if (!sampling_path.empty()) {
        if (!asset_import_busy() && !ed.build_running && ed.play == PlayState::Edit) {
            z_texture_stream_clear();
            if (z_texture_import_save(sampling_path.c_str(), &sampling_settings))
                z_texture_cache_invalidate(sampling_path.c_str());
        }
        sampling_path.clear();
    }
    std::string cwd = fs::current_path().string();
    if (cwd != project_root) {
        if (!project_root.empty())
            content_preview_shutdown();
        database.clear();
        row_index.clear();
        g_selected.clear();
        project_root = cwd;
        index_needed = true;
    }
    if (command_job.valid()) {
        if (command_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        CommandResult result = command_job.get();
        command_mutates = false;
        auto args = result.args;
        if (!result.log.empty())
            Z_INFO("[Content] %s", result.log.c_str());
        if (args[1] == "list") {
            if (result.ok) {
                read_index();
                status = "Asset database updated.";
            } else
                status = result.log.empty() ? "Asset database update failed; use Refresh to retry." : result.log;
            return;
        }
        status = result.ok ? "Content operation completed." : result.log;
        if (result.ok) {
            apply_content_result(args);
            auto marker = result.log.find("CONTENT_HISTORY ");
            if (marker != std::string::npos) {
                std::string revision = result.log.substr(marker + 16, 32);
                size_t bytes = 0;
                std::error_code ec;
                for (auto &entry : fs::directory_iterator("Library/content-history/" + revision, ec))
                    if (entry.is_regular_file())
                        bytes += (size_t)entry.file_size();
                ed_history_external_end("Content " + args[1], bytes, [args, revision](bool forward) {
                    if (ed.play != PlayState::Edit || ed.build_running || asset_import_busy() || command_job.valid())
                        return false;
                    std::string log;
                    bool ok = asset_pipeline_command({"browser", forward ? "history-redo" : "history-undo", revision},
                                                     command_output, &log);
                    if (!ok) {
                        status = log;
                        Z_WARN("[Undo] %s", log.c_str());
                        return false;
                    }
                    auto refresh = args;
                    if (!forward && args[1] == "move") {
                        refresh[2] = args.back();
                        refresh.back() = args[2];
                    }
                    apply_content_result(refresh);
                    return true;
                });
            } else {
                ed_history_external_cancel();
                ed_history_reset();
                status = "Operation completed; document history cleared (no reversible file changes).";
            }
        } else
            ed_history_external_cancel();
    }
    if (!pending.empty()) {
        // An import may finish and start its inspection between Apply and this
        // poll. Keep the accepted operation queued instead of dropping it.
        if (asset_import_busy()) {
            status = "Content operation queued; waiting for asset import.";
            return;
        }
        auto args = pending;
        pending.clear();
        if (!operation_ready(args[1])) {
            status = operation_requires_clean(args[1]) && !documents_clean()
                         ? "Save all documents before moving or deleting existing assets."
                         : "Wait for Play/build/import to stop, then retry the operation.";
            return;
        }
        if (operation_requires_clean(args[1]))
            content_preview_shutdown();
        ed_timeline_preview_end();
        z_texture_stream_clear();
        ed_history_external_begin();
        launch_command(std::move(args));
        return;
    }
    if (index_needed && !asset_import_busy() && !ed.build_running) {
        index_needed = false;
        launch_command({"browser", "list"});
    }
}
bool content_browser_working() { return command_job.valid(); }
bool content_browser_editing_locked() { return command_job.valid() && command_mutates; }
void content_browser_cancel() {
    std::ofstream f("Library/.cancel-content");
    f << "cancel";
}
void content_browser_shutdown() {
    if (command_job.valid())
        command_job.get();
}

static void draw_folder_tree(const fs::path &dir) {
    std::error_code ec;
    std::vector<fs::path> subs;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (!it->is_symlink() && it->is_directory())
            subs.push_back(it->path());
    std::sort(subs.begin(), subs.end());

    std::string gp = dir.generic_string();
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (dir == fs::path("Assets"))
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    if (subs.empty())
        flags |= ImGuiTreeNodeFlags_Leaf;
    if (gp == ed.content_dir)
        flags |= ImGuiTreeNodeFlags_Selected;
    ImGui::PushID(gp.c_str());
    bool open = ImGui::TreeNodeEx("##n", flags, "      %s", dir.filename().string().c_str());
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    draw_icon(ImGui::GetWindowDrawList(), Icon::Folder,
              ImVec2(mn.x + ImGui::GetTreeNodeToLabelSpacing() + 4, (mn.y + mx.y) * 0.5f), 13,
              IM_COL32(230, 190, 90, 255));
    if (ImGui::IsItemClicked(0) && !ImGui::IsItemToggledOpen())
        ed.content_dir = gp;
    if (ImGui::BeginPopupContextItem("folder context")) {
        { ActionFilter filter; asset_menu(gp, true, filter); }
        ImGui::EndPopup();
    }
    if (open) {
        for (auto &s : subs)
            draw_folder_tree(s);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

static void draw_breadcrumbs() {
    fs::path p = ed.content_dir, acc;
    bool first = true;
    for (auto &part : p) {
        acc /= part;
        if (!first) {
            ImGui::SameLine(0, 2);
            ImGui::TextDisabled("/");
            ImGui::SameLine(0, 2);
        }
        first = false;
        ImGui::PushID(acc.string().c_str());
        if (ImGui::SmallButton(part.string().c_str()))
            ed.content_dir = acc.generic_string();
        ImGui::PopID();
        ImGui::SameLine(0, 2);
    }
    ImGui::NewLine();
}

static void clipped_label(ImDrawList *dl, ImVec2 pos, float width, const std::string &text, ImU32 col) {
    dl->PushClipRect(pos, ImVec2(pos.x + width, pos.y + ImGui::GetFontSize() + 4), true);
    ImVec2 ts = ImGui::CalcTextSize(text.c_str());
    float x = ts.x < width ? pos.x + (width - ts.x) * 0.5f : pos.x;
    dl->AddText(ImVec2(x, pos.y), col, text.c_str());
    dl->PopClipRect();
}

void panel_content() {
    if (!ed.show_content)
        return;
    if (!ImGui::Begin("Content Browser", &ed.show_content)) {
        ImGui::End();
        return;
    }
    ed_rescan_assets(false);

    // Top bar.
    if (content_button(ed_text("+ Add")))
        ImGui::OpenPopup("##add");
    if (ImGui::BeginPopup("##add")) {
        { ActionFilter filter; create_menu(filter); }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(content_browser_working() || asset_import_busy() || ed.build_running);
    if (content_button(ed_text("Refresh"))) {
        ed_rescan_assets(true);
        asset_import_request();
        index_needed = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (content_button(ed_text("Save All"))) request_save_review();
    ImGui::SameLine();
    draw_breadcrumbs();
    ImGui::SameLine(ImGui::GetWindowWidth() - 330);
    ImGui::SetNextItemWidth(150);
    ImGui::InputTextWithHint("##filter", "Search...", g_filter, sizeof g_filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderFloat("##size", &g_thumb, 56, 160, "Size %.0f");
    ImGui::Separator();

    for (const char *type : {"All", "Actor", "Scene", "Material", "Texture", "Audio", "Input", "Font", "Model"}) {
        const char *label = ed_text(type);
        float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
        if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
        bool selected = !strcmp(type, "All") ? content_type_query(type_filter).empty() : lower(type) == content_type_query(type_filter);
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        ImGui::PushID(type);
        if (ImGui::SmallButton(label)) snprintf(type_filter, sizeof type_filter, "%s", !strcmp(type, "All") ? "" : type);
        ImGui::PopID();
        if (selected) ImGui::PopStyleColor();
        ImGui::SameLine();
    }
    ImGui::NewLine();

    ImGui::SetNextItemWidth(130);
    ImGui::InputTextWithHint("##type", "Type or extension", type_filter, sizeof type_filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    ImGui::InputTextWithHint("##tag", "Tag filter", tag_filter, sizeof tag_filter);
    ImGui::SameLine();
    ImGui::Checkbox("Recursive", &recursive);
    smoke_item("Recursive");
    content_audio_controls();
    if (!status.empty())
        ImGui::TextWrapped("%s", status.c_str());
    operation_dialog();
    if (show_links) {
        ImGui::Text("%s: %s", incoming ? "Used by" : "Dependencies", g_selected.c_str());
        std::set<std::string> links;
        for (const auto &a : database) {
            if (incoming) {
                for (const auto &d : a.deps)
                    if (d == g_selected || d.find(g_selected + "/") == 0) {
                        links.insert(a.path);
                        break;
                    }
            } else if (a.path == g_selected || a.path.find(g_selected + "/") == 0)
                links.insert(a.deps.begin(), a.deps.end());
        }
        bool found = !links.empty();
        for (const auto &link : links)
            if (ImGui::SmallButton(link.c_str())) {
                const AssetRow *a = asset_row(link);
                if (a && a->type == "project") {
                    ed.show_settings = true;
                    ed.focus_settings = true;
                } else {
                    ed.content_dir = fs::path(link).parent_path().generic_string();
                    g_selected = link;
                }
            }
        if (!found)
            ImGui::TextDisabled("No registered references.");
        if (ImGui::SmallButton("Close references"))
            show_links = false;
        ImGui::Separator();
    }
    // Left: folder tree.
    float tree_w = 190;
    ImGui::BeginChild("##folders", ImVec2(tree_w, 0), ImGuiChildFlags_ResizeX);
    draw_folder_tree("Assets");
    ImGui::EndChild();
    ImGui::SameLine();

    // Right: grid.
    ImGui::BeginChild("##grid", ImVec2(0, 0));
    std::error_code ec;
    auto items = content_list_folder(ed.content_dir, recursive || g_filter[0] || !content_type_query(type_filter).empty() || tag_filter[0], ec);
    items.erase(std::remove_if(items.begin(), items.end(),
                               [](const ContentItem &item) { return !matches(item.path.generic_string(), item.dir); }),
                items.end());
    if (smoke.active) {
        smoke.listing.clear();
        for (auto &item : items)
            smoke.listing.push_back(item.path.generic_string());
    }
    if (ec)
        ImGui::TextWrapped("Cannot read folder: %s", ec.message().c_str());

    float cell = g_thumb, pad = 10, label_h = ImGui::GetFontSize() + 6;
    int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + pad) / (cell + pad)));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    int idx = 0;
    for (const ContentItem &it : items) {
        std::string gp = it.path.generic_string(), name = it.path.filename().string();
        std::string extension = lower(it.path.extension().string());
        Icon icon = icon_for_path(gp, it.dir);
        ImGui::PushID(idx);
        if (idx % cols != 0)
            ImGui::SameLine(0, pad);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 size(cell, cell + label_h);
        ImGui::InvisibleButton("##item", size);
        bool hov = ImGui::IsItemHovered(), sel = g_selected == gp;
        if (ImGui::IsItemClicked(0))
            g_selected = gp;
        if (sel || hov)
            dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y),
                              sel ? IM_COL32(61, 139, 255, 70) : IM_COL32(255, 255, 255, 18), 5);
        if (sel)
            dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(61, 139, 255, 200), 5);

        ImVec2 tp(p.x + 4, p.y + 4);
        float ts = cell - 8;
        dl->AddRectFilled(tp, ImVec2(tp.x + ts, tp.y + ts), IM_COL32(32, 33, 37, 255), 4);
        const ZTexture *tex = (icon == Icon::Image && ImGui::IsRectVisible(p, ImVec2(p.x + size.x, p.y + size.y)))
                                  ? z_texture_cache_get(gp.c_str())
                                  : nullptr;
        if (tex) {
            float s = fminf(ts / (float)tex->width, ts / (float)tex->height);
            ImVec2 isz((float)tex->width * s * 0.9f, (float)tex->height * s * 0.9f);
            ImVec2 o(tp.x + (ts - isz.x) * 0.5f, tp.y + (ts - isz.y) * 0.5f);
            dl->AddImage(tex_id(*tex), o, ImVec2(o.x + isz.x, o.y + isz.y));
        } else {
            ImU32 col = it.dir                    ? IM_COL32(230, 190, 90, 255)
                        : icon == Icon::Scene     ? IM_COL32(120, 190, 255, 255)
                        : icon == Icon::Timeline  ? IM_COL32(255, 200, 90, 255)
                        : icon == Icon::Prefab    ? IM_COL32(110, 170, 255, 255)
                        : icon == Icon::Graph     ? IM_COL32(255, 150, 110, 255)
                        : icon == Icon::Audio     ? IM_COL32(120, 220, 160, 255)
                        : icon == Icon::Animation ? IM_COL32(230, 130, 220, 255)
                                                  : IM_COL32(170, 172, 180, 255);
            draw_icon(dl, icon, ImVec2(tp.x + ts * 0.5f, tp.y + ts * 0.5f), ts * 0.5f, col);
        }
        clipped_label(dl, ImVec2(p.x + 4, p.y + cell + 1), cell - 8, name, ImGui::GetColorU32(ImGuiCol_Text));

        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
            if (it.dir)
                ed.content_dir = gp;
            else if (extension == ".zactor" || extension == ".zanim3d" || extension == ".zskel2d")
                panel_authoring_open(gp);
            else if (icon == Icon::Scene) {
                ed_stop();
                ed_open_scene(gp);
            } else if (extension == ".zmat" || extension == ".zshadergraph")
                ed_open_material(gp);
            else if (icon == Icon::Graph)
                ed_open_graph(gp);
            else if (icon == Icon::Animation) {
                if (gp.size() > 6 && gp.compare(gp.size() - 6, 6, ".zctrl") == 0)
                    ed_open_ctrl(gp);
                else
                    ed_open_clip(gp);
            } else if (icon == Icon::Timeline)
                ed_open_timeline(gp);
            else if (icon == Icon::Audio) {
            } // The explicit overlay controls playback.
            else if (icon == Icon::Image || extension == ".ico" || extension == ".ttf" || extension == ".otf" ||
                     extension == ".zfont")
                content_preview_open(gp);
        }
        if (!it.dir && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            char buf[512];
            snprintf(buf, sizeof buf, "%s", gp.c_str());
            ImGui::SetDragDropPayload("ASSET_PATH", buf, strlen(buf) + 1);
            ImGui::Text("%s", name.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem("##ctx")) {
            { ActionFilter filter;
            asset_menu(gp, it.dir, filter);
            if (!it.dir && (icon == Icon::Prefab || extension == ".zactor") &&
                filter.item("Instantiate in Scene")) {
                ZEntity n = ed_instantiate_prefab(gp, Z_NULL_ENTITY, nullptr);
                if (n)
                    ed_select(n);
            }
            if (!it.dir &&
                (icon == Icon::Image || extension == ".ico" || extension == ".ttf" || extension == ".otf" ||
                 extension == ".zfont") &&
                filter.item("Preview"))
                content_preview_open(gp);
            }
            ImGui::EndPopup();
        }
        if (!it.dir && icon == Icon::Audio && (hov || content_audio_playing(gp))) {
            bool playing = content_audio_playing(gp);
            ImVec2 a(tp.x + ts * .5f - 15, tp.y + ts * .5f - 15), b(a.x + 30, a.y + 30);
            dl->AddRectFilled(a, b, IM_COL32(20, 25, 30, 235), 5);
            if (playing)
                dl->AddRectFilled(ImVec2(a.x + 8, a.y + 8), ImVec2(b.x - 8, b.y - 8), IM_COL32(150, 240, 180, 255));
            else
                dl->AddTriangleFilled(ImVec2(a.x + 10, a.y + 7), ImVec2(a.x + 10, a.y + 23), ImVec2(a.x + 23, a.y + 15),
                                      IM_COL32(150, 240, 180, 255));
            if (hov && ImGui::IsMouseClicked(0) && ImGui::IsMouseHoveringRect(a, b))
                content_audio_toggle(gp);
        }
        if (ImGui::IsItemHovered()) {
            auto a = asset_row(gp);
            if (a)
                ImGui::SetItemTooltip("%s\nType: %s\nTags: %s\nID: %s", gp.c_str(), a->type.c_str(), a->tags.c_str(),
                                      a->id.c_str());
            else
                ImGui::SetItemTooltip("%s", gp.c_str());
        }
        ImGui::PopID();
        idx++;
    }
    if (items.empty())
        ImGui::TextDisabled("No matching assets");
    // Dropping a hierarchy entity here turns it into a prefab.
    ImGui::NewLine();
    ImVec2 rest = ImGui::GetContentRegionAvail();
    if (rest.x > 4 && rest.y > 4) {
        ImGui::InvisibleButton("##dropzone", rest);
        smoke_item("blank grid");
        // The drop target is an item covering the blank grid. Forward its
        // right-click to the same popup as the uncovered window background.
        ImGui::OpenPopupOnItemClick("##contentblank", ImGuiPopupFlags_MouseButtonRight);
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ENTITY"))
                ed_create_prefab(*(const ZEntity *)pl->Data);
            ImGui::EndDragDropTarget();
        }
    }
    if (ImGui::BeginPopupContextWindow("##contentblank",
                                       ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        { ActionFilter filter; create_menu(filter); }
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::End();
}

void content_browser_smoke_input() {
    if (!smoke.active || smoke.click.empty())
        return;
    auto target = smoke.targets.find(smoke.click);
    if (target == smoke.targets.end()) {
        Z_ERROR("Content UI smoke: missing target %s (step %d)", smoke.click.c_str(), smoke.step);
        std::abort();
    }
    auto &io = ImGui::GetIO();
    if (smoke.phase <= 2)
        io.AddMousePosEvent(target->second.x, target->second.y);
    if (smoke.phase == 1)
        io.AddMouseButtonEvent(smoke.button, true);
    if (smoke.phase == 2)
        io.AddMouseButtonEvent(smoke.button, false);
    if (++smoke.phase == 5) {
        smoke.click.clear();
        smoke.phase = 0;
    }
}

void content_browser_smoke_frame() {
    if (!smoke.active)
        return;
    auto require = [](bool ok, const char *why) {
        if (!ok) {
            Z_ERROR("Content UI smoke failed: %s (step %d, status: %s)", why, smoke.step, status.c_str());
            std::abort();
        }
    };
    if (!smoke.started)
        smoke.started = z_time_now();
    require(z_time_now() - smoke.started < 180, "timed out waiting for completion");
    if (content_browser_working()) {
        auto *content = ImGui::FindWindowByName("Content Browser");
        auto *scene = ImGui::FindWindowByName("Scene");
        require(content && content->Active && scene && scene->Active && !content->DrawList->VtxBuffer.empty() &&
                    !scene->DrawList->VtxBuffer.empty(),
                "editor windows disappeared during job");
        if (content_browser_editing_locked())
            smoke.saw_mutation = true;
        else
            smoke.saw_background = true;
    }
    if (!smoke.click.empty())
        return;
    auto click = [&](const char *label, int next, int button = 0) {
        require(smoke.targets.count(label) != 0, label);
        smoke.click = label;
        smoke.button = button;
        smoke.step = next;
    };
    bool idle = !content_browser_working() && !asset_import_busy() && !index_needed && pending.empty();
    static const char *creators[] = {"Actor Class",
                                     "Texture (white)",
                                     "Static Mesh (triangle)",
                                     "Audio (silence)",
                                     "Custom Shader (GLSL)",
                                     "Localization",
                                     "Sprite Atlas",
                                     "Skeleton 2D",
                                     "Audio Event",
                                     "Font (from imported face)",
                                     "LUT (identity)",
                                     "Data file"};
    static const char *files[] = {"NewActor.zactor",      "NewTexture.png",  "NewMesh.obj",     "NewAudio.wav",
                                  "NewShader.glsl",       "NewStrings.zloc", "NewAtlas.zatlas", "NewSkeleton.zskel2d",
                                  "NewEvent.zaudioevent", "NewFont.zfont",   "NewLUT.cube",     "NewData.txt"};
    switch (smoke.step) {
    case 0:
        if (!idle || ++smoke.wait < 8)
            break;
        require(!fs::exists("Assets/ContentSmoke"), "use a fresh fixture project");
        fs::create_directories("Assets/ContentSmoke/Empty");
        fs::create_directories("Assets/ContentSmoke/Scoped/Nested");
        std::ofstream("Assets/ContentSmoke/Scoped/direct.txt") << "direct";
        std::ofstream("Assets/ContentSmoke/Scoped/Nested/deep.txt") << "deep";
        std::ofstream("Assets/ContentSmoke/outside.txt") << "outside";
        ed.content_dir = "Assets/ContentSmoke/Empty";
        smoke.marker =
            z_entity_get(&ed.scene, z_entity_create(&ed.scene, "Unsaved content regression", 0))->persistent_id;
        ed.dirty = true;
        if (!ed.graph_open)
            z_graph_init(&ed.graph, "Unsaved graph");
        ed.graph_open = ed.graph_dirty = true;
        ImGui::SetWindowFocus("Content Browser");
        click("Refresh", 1);
        break;
    case 1:
        if (idle) {
            smoke.targets.clear();
            smoke.step = 2;
        }
        break;
    case 2:
        click("blank grid", 3, 1);
        break;
    case 3:
        require(!content_browser_working() && !index_needed, "opening context menu triggered indexing");
        smoke.targets.erase(creators[smoke.creator]);
        ImGui::GetIO().AddInputCharactersUTF8(creators[smoke.creator]);
        smoke.step = 19;
        break;
    case 4:
        require(operation == "create" && operation_ready(operation), "creation Apply disabled for dirty documents");
        require(ImGui::FindWindowByName("Content operation") && ImGui::FindWindowByName("Content operation")->Active,
                "creation dialog was not opened");
        if (smoke.creator == 11 && !smoke.invalid_attempt) {
            smoke.invalid_attempt = true;
            snprintf(destination, sizeof destination, "../escaped-content-smoke.txt");
            click("Apply", 15);
        } else
            click("Apply", 5);
        break;
    case 5:
        if (!idle)
            break;
        if (!fs::exists(fs::path("Assets/ContentSmoke/Empty") / files[smoke.creator])) {
            Z_ERROR("Content UI smoke expected %s, current source %s, pending %zu, dialog active %d",
                    files[smoke.creator], operation_source.c_str(), pending.size(),
                    ImGui::FindWindowByName("Content operation")->Active);
            require(false, "creation did not publish file");
        }
        require(ed.dirty && ed.graph_open && ed.graph_dirty && z_scene_find_id(&ed.scene, smoke.marker),
                "creation discarded unsaved scene/graph");
        if (smoke.creator == 0) {
            ZScene actor{};
            z_scene_init(&actor, "check");
            require(z_scene_load(&actor, "Assets/ContentSmoke/Empty/NewActor.zactor") && actor.root_first,
                    "created Actor cannot reopen");
            z_scene_free(&actor);
            Z_INFO("Content UI smoke: empty-folder context and Actor Apply passed");
        }
        if (++smoke.creator < int(sizeof creators / sizeof *creators)) {
            click("+ Add", 6);
        } else {
            ed.content_dir = "Assets/ContentSmoke/Scoped";
            smoke.step = 8;
        }
        break;
    case 6:
        require(!content_browser_working() && !index_needed, "opening Add triggered indexing");
        smoke.targets.erase(creators[smoke.creator]);
        ImGui::GetIO().AddInputCharactersUTF8(creators[smoke.creator]);
        smoke.step = 19;
        break;
    case 19:
        if (smoke.targets.count(creators[smoke.creator])) click(creators[smoke.creator], 4);
        break;
    case 8:
        require(smoke.listing.size() == 2, "nonrecursive folder scope");
        click("Recursive", 9);
        break;
    case 9:
        require(recursive && smoke.listing.size() == 3, "recursive folder scope");
        for (const auto &path : smoke.listing)
            require(path.find("Assets/ContentSmoke/Scoped/") == 0, "recursive listing escaped selected folder");
        snprintf(g_filter, sizeof g_filter, "deep");
        smoke.step = 10;
        break;
    case 10:
        require(smoke.listing.size() == 1 && smoke.listing[0] == "Assets/ContentSmoke/Scoped/Nested/deep.txt",
                "search scope");
        g_filter[0] = 0;
        snprintf(type_filter, sizeof type_filter, "data");
        smoke.step = 11;
        break;
    case 11:
        require(smoke.listing.size() == 2, "type-filter scope");
        type_filter[0] = 0;
        recursive = false;
        smoke.step = 12;
        break;
    case 12:
        require(smoke.listing.size() == 2, "recursive toggle did not restore direct children");
        click("Refresh", 13);
        break;
    case 13:
        if (!idle)
            break;
        launch_command({"browser", "list"});
        content_browser_cancel();
        smoke.step = 17;
        break;
    case 15:
        if (!idle)
            break;
        require(!fs::exists("../escaped-content-smoke.txt") && status != "Content operation completed.",
                "invalid destination did not report failure");
        require(ed.dirty && ed.graph_dirty && z_scene_find_id(&ed.scene, smoke.marker), "failure changed documents");
        click("+ Add", 6);
        break;
    case 17:
        if (!idle)
            break;
        require(!database.empty(), "cancelled indexing discarded the previous index");
        click("Refresh", 18);
        break;
    case 18:
        if (!idle)
            break;
        require(smoke.saw_background && smoke.saw_mutation, "background/mutation rendering was not exercised");
        Z_INFO("Content UI smoke: all 12 creation dialogs, dirty-document preservation, Add/Refresh rendering and "
               "scoped filters passed");
        ed.graph_dirty = ed.dirty = false;
        ed.want_quit = true;
        smoke.step = 14;
        break;
    }
}
