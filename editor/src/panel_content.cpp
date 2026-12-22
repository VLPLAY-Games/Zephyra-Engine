// Content browser: folder tree + thumbnail grid for the project's Assets folder.
#include "editor.h"
#include "editor_history.h"
#include "asset_import.h"
#include "content_browser.h"
#include "content_preview.h"
#include "content_search.h"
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
void command_output(const char *line, void *user) { *static_cast<std::string *>(user) += std::string(line) + "\n"; }
void launch_command(std::vector<std::string> args) {
    std::error_code ec;
    fs::remove("Library/.cancel-content", ec);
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
           !panel_material_dirty() && editor_scenes_documents_clean();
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
    if (type_filter[0] && (dir || !a || a->type != lower(type_filter)))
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
    std::string hay = lower(path + " " + (a ? a->tags + " " + a->type : "folder"));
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
void create_menu();
void asset_menu(const std::string &gp, bool dir) {
    if (ImGui::MenuItem("Copy path"))
        ImGui::SetClipboardText(gp.c_str());
    if (auto a = asset_row(gp))
        if (ImGui::MenuItem("Copy stable reference"))
            ImGui::SetClipboardText(("asset:" + a->id).c_str());
    if (ImGui::MenuItem("Dependencies")) {
        g_selected = gp;
        show_links = true;
        incoming = false;
    }
    if (ImGui::MenuItem("Who uses this asset?")) {
        g_selected = gp;
        show_links = true;
        incoming = true;
    }
    if (ImGui::MenuItem("Import settings", nullptr, false, !dir)) {
        asset_import_select(gp);
    }
    if (!dir && icon_for_path(gp, false) == Icon::Image && ImGui::BeginMenu("Texture sampling")) {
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
    ImGui::Separator();
    ImGui::BeginDisabled(!documents_clean());
    if (ImGui::MenuItem("Move / Rename..."))
        request_operation("move", gp);
    if (ImGui::MenuItem("Duplicate...", nullptr, false, !dir))
        request_operation("duplicate", gp);
    if (ImGui::MenuItem("Edit tags..."))
        request_operation("tags", gp);
    if (ImGui::MenuItem("Delete safely..."))
        request_operation("delete", gp);
    ImGui::EndDisabled();
    if (!documents_clean())
        ImGui::TextDisabled("Save all documents; stop Play/build/import to edit files.");
    if (dir && ImGui::BeginMenu("Create in folder")) {
        std::string old = ed.content_dir;
        ed.content_dir = gp;
        create_menu();
        ed.content_dir = old;
        ImGui::EndMenu();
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
    ImGui::TextDisabled("All documents must be saved. Clean documents are reloaded after file operations.");
    ImGui::BeginDisabled(!documents_clean());
    if (ImGui::Button(operation == "delete" ? "Delete" : "Apply")) {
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
    if (ImGui::Button("Cancel"))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
void create_menu() {
    bool native_created = false;
    if (ImGui::IsMouseReleased(0))
        index_needed = true;
    ImGui::BeginDisabled(ed.play != PlayState::Edit || asset_import_busy() || ed.build_running);
    if (ImGui::MenuItem("Folder") && (native_created = true)) {
        std::error_code ec;
        fs::create_directories(unique_path(ed.content_dir + "/New Folder"), ec);
        if (ec)
            status = ec.message();
    }
    if (ImGui::MenuItem("Timeline") && (native_created = true))
        ed_create_timeline(unique_path(ed.content_dir + "/NewTimeline.ztimeline"));
    if (ImGui::MenuItem("Animation Clip") && (native_created = true))
        ed_create_clip(unique_path(ed.content_dir + "/NewAnimation.zanim"));
    if (ImGui::MenuItem("Animator Controller") && (native_created = true))
        ed_create_ctrl(unique_path(ed.content_dir + "/NewController.zctrl"));
    if (ImGui::MenuItem("Material / Shader Graph") && (native_created = true)) {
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
    if (ImGui::MenuItem("Visual Script") && (native_created = true))
        ed_create_graph(unique_path(ed.content_dir + "/NewScript.zgraph"));
    if (ImGui::MenuItem("Scene") && (native_created = true)) {
        ZScene s;
        z_scene_init(&s, "NewScene");
        std::string p = unique_path(ed.content_dir + "/NewScene.zscene");
        z_scene_save(&s, p.c_str());
        z_scene_free(&s);
    }
    if (ImGui::MenuItem("Prefab from selected entity", nullptr, false, ed.selected != 0) && (native_created = true))
        ed_create_prefab(ed.selected);
    if (ImGui::MenuItem("Input Actions") && (native_created = true)) {
        ZInputMap map;
        z_input_map_init(&map, nullptr);
        z_input_map_save(&map, unique_path(ed.content_dir + "/NewInput.zinput").c_str());
        z_input_map_free(&map);
    }
    if (ImGui::MenuItem("Render Pipeline") && (native_created = true)) {
        ZRenderPipelineSettings p;
        z_render_pipeline_defaults(&p);
        z_render_pipeline_save(&p, unique_path(ed.content_dir + "/NewPipeline.zpipeline").c_str());
    }
    if (ImGui::MenuItem("Behavior Tree") && (native_created = true)) {
        ZBehaviorTree tree{};
        tree.count = 1;
        tree.nodes[0] = {Z_BT_ACTION, -1, -1, 0, 0};
        z_ai_tree_save(&tree, unique_path(ed.content_dir + "/NewBehavior.zbt").c_str());
    }
    if (ImGui::MenuItem("3D Animator") && (native_created = true)) {
        ZAnim3DAsset a;
        z_anim3d_asset_default(&a);
        z_anim3d_asset_save(&a, unique_path(ed.content_dir + "/NewAnimator.zanim3d").c_str());
    }
    if (ImGui::MenuItem("Navigation (bake static scene)") && (native_created = true)) {
        ZPolyNav *nav = z_poly_nav_build_scene(&ed.scene, z_poly_nav_defaults());
        if (nav) {
            z_poly_nav_save(nav, unique_path(ed.content_dir + "/NewNavigation.znav").c_str());
            z_poly_nav_free(nav);
        } else
            status = "Navmesh bake failed: add walkable static scene geometry.";
    }
    struct Creator {
        const char *label, *kind, *file;
    };
    static const Creator creators[] = {{"Texture (white)", "texture", "NewTexture.png"},
                                       {"Static Mesh (triangle)", "model", "NewMesh.obj"},
                                       {"Audio (silence)", "audio", "NewAudio.wav"},
                                       {"Custom Shader (GLSL)", "shader", "NewShader.glsl"},
                                       {"Localization", "localization", "NewStrings.zloc"},
                                       {"Sprite Atlas", "atlas", "NewAtlas.zatlas"},
                                       {"Skeleton 2D", "skeleton", "NewSkeleton.zskel2d"},
                                       {"Actor Class", "actor", "NewActor.zactor"},
                                       {"Audio Event", "audio_event", "NewEvent.zaudioevent"},
                                       {"Font (from imported face)", "font", "NewFont.zfont"},
                                       {"LUT (identity)", "lut", "NewLUT.cube"},
                                       {"Data file", "data", "NewData.txt"}};
    for (const auto &c : creators)
        if (ImGui::MenuItem(c.label)) {
            request_operation("create", c.kind);
            snprintf(destination, sizeof destination, "%s", unique_path(ed.content_dir + "/" + c.file).c_str());
        }
    if (ImGui::BeginMenu("Project templates (all asset types)")) {
        std::error_code ec;
        bool any = false;
        for (fs::directory_iterator it("Editor/ContentTemplates", ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file()) {
                any = true;
                std::string p = it->path().generic_string();
                if (ImGui::MenuItem(it->path().filename().string().c_str())) {
                    request_operation("template", p);
                    snprintf(destination, sizeof destination, "%s",
                             unique_path(ed.content_dir + "/" + it->path().filename().string()).c_str());
                }
            }
        if (!any)
            ImGui::TextDisabled("Place valid assets in Editor/ContentTemplates to register templates.");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Import file (any registered type)...")) {
        request_operation("copy-in", "");
        snprintf(destination, sizeof destination, "%s/", ed.content_dir.c_str());
        import_source[0] = 0;
    }
    ImGui::TextDisabled("Texture, model, audio, font, localization, atlas, skeleton, navmesh, LUT, etc.");
    ImGui::EndDisabled();
    if (native_created)
        asset_import_request();
}

void apply_content_result(const std::vector<std::string> &args) {
            index_needed = true;
            ed_rescan_assets(true);
            if (args[1] != "tags") {
                if (args[1] == "move" || args[1] == "delete")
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
                editor_scenes_content_changed((args[1]=="move" || args[1]=="delete") ? args[2] : "", args[1]=="move" ? args.back() : "");
                asset_import_request();
            }

}
} // namespace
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
        auto args = result.args;
        if (!result.log.empty())
            Z_INFO("[Content] %s", result.log.c_str());
        if (args[1] == "list") {
            if (result.ok)
                read_index();
            else
                status = result.log;
            return;
        }
        status = result.ok ? "Content operation completed." : result.log;
        if (result.ok) {
            apply_content_result(args);
            auto marker=result.log.find("CONTENT_HISTORY ");
            if(marker!=std::string::npos) {
                std::string revision=result.log.substr(marker+16,32);
                size_t bytes=0; std::error_code ec;
                for(auto &entry:fs::directory_iterator("Library/content-history/"+revision,ec)) if(entry.is_regular_file()) bytes+=(size_t)entry.file_size();
                ed_history_external_end("Content "+args[1],bytes,[args,revision](bool forward) {
                    if(ed.play!=PlayState::Edit || ed.build_running || asset_import_busy() || command_job.valid()) return false;
                    std::string log;
                    bool ok=asset_pipeline_command({"browser",forward?"history-redo":"history-undo",revision},command_output,&log);
                    if(!ok) { status=log; Z_WARN("[Undo] %s",log.c_str()); return false; }
                    auto refresh=args;
                    if(!forward && args[1]=="move") { refresh[2]=args.back(); refresh.back()=args[2]; }
                    apply_content_result(refresh); return true;
                });
            } else { ed_history_external_cancel(); ed_history_reset(); status="Operation completed; document history cleared (no reversible file changes)."; }
        } else ed_history_external_cancel();
    }
    if (!pending.empty()) {
        auto args = pending;
        pending.clear();
        if (!documents_clean()) {
            status = "Save all documents and wait for Play/build/import to stop.";
            return;
        }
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
        asset_menu(gp, true);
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
    if (ImGui::Button("+ Add"))
        ImGui::OpenPopup("##add");
    if (ImGui::BeginPopup("##add")) {
        create_menu();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        ed_rescan_assets(true);
        asset_import_request();
        index_needed = true;
    }
    ImGui::SameLine();
    draw_breadcrumbs();
    ImGui::SameLine(ImGui::GetWindowWidth() - 330);
    ImGui::SetNextItemWidth(150);
    ImGui::InputTextWithHint("##filter", "Search...", g_filter, sizeof g_filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderFloat("##size", &g_thumb, 56, 160, "Size %.0f");
    ImGui::Separator();

    ImGui::SetNextItemWidth(130);
    ImGui::InputTextWithHint("##type", "Exact type (model...)", type_filter, sizeof type_filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160);
    ImGui::InputTextWithHint("##tag", "Tag filter", tag_filter, sizeof tag_filter);
    ImGui::SameLine();
    ImGui::Checkbox("Recursive", &recursive);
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
    struct Item {
        fs::path path;
        bool dir;
    };
    std::vector<Item> items;
    for (fs::recursive_directory_iterator
             it((g_filter[0] || type_filter[0] || tag_filter[0] || recursive) ? "Assets" : ed.content_dir, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        if (!g_filter[0] && !type_filter[0] && !tag_filter[0] && !recursive && it->is_directory())
            it.disable_recursion_pending();
        if (it->is_symlink()) {
            it.disable_recursion_pending();
            continue;
        }
        std::string n = it->path().filename().string();
        // Import metadata and generated manifests are internal files, not user assets.
        if ((!n.empty() && n[0] == '.') || it->path().extension() == ".zmeta" || it->path().extension() == ".zimport")
            continue;
        if (!matches(it->path().generic_string(), it->is_directory()))
            continue;
        items.push_back({it->path(), it->is_directory()});
    }
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.dir != b.dir)
            return a.dir;
        return a.path.filename() < b.path.filename();
    });

    float cell = g_thumb, pad = 10, label_h = ImGui::GetFontSize() + 6;
    int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + pad) / (cell + pad)));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    int idx = 0;
    for (const Item &it : items) {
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
            else if(extension==".zactor"||extension==".zanim3d"||extension==".zskel2d")panel_authoring_open(gp);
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
            asset_menu(gp, it.dir);
            if (!it.dir && (icon == Icon::Prefab || extension==".zactor") && ImGui::MenuItem("Instantiate in Scene")) {
                ZEntity n = ed_instantiate_prefab(gp, Z_NULL_ENTITY, nullptr);
                if (n)
                    ed_select(n);
            }
            if (!it.dir &&
                (icon == Icon::Image || extension == ".ico" || extension == ".ttf" || extension == ".otf" ||
                 extension == ".zfont") &&
                ImGui::MenuItem("Preview"))
                content_preview_open(gp);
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
    if (ImGui::BeginPopupContextWindow("##contentblank",
                                       ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        create_menu();
        ImGui::EndPopup();
    }
    if (items.empty())
        ImGui::TextDisabled("No matching assets");
    // Dropping a hierarchy entity here turns it into a prefab.
    ImGui::NewLine();
    ImVec2 rest = ImGui::GetContentRegionAvail();
    if (rest.x > 4 && rest.y > 4) {
        ImGui::InvisibleButton("##dropzone", rest);
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ENTITY"))
                ed_create_prefab(*(const ZEntity *)pl->Data);
            ImGui::EndDragDropTarget();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}
