// Content browser: folder tree + thumbnail grid for the project's Assets folder.
#include "editor.h"

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

static float g_thumb = 84.0f;
static char g_filter[64];
static std::string g_selected;

static void draw_folder_tree(const fs::path &dir) {
    std::error_code ec;
    std::vector<fs::path> subs;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory()) subs.push_back(it->path());
    std::sort(subs.begin(), subs.end());

    std::string gp = dir.generic_string();
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
    if (subs.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
    if (gp == ed.content_dir) flags |= ImGuiTreeNodeFlags_Selected;
    ImGui::PushID(gp.c_str());
    bool open = ImGui::TreeNodeEx("##n", flags, "      %s", dir.filename().string().c_str());
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    draw_icon(ImGui::GetWindowDrawList(), Icon::Folder, ImVec2(mn.x + ImGui::GetTreeNodeToLabelSpacing() + 4, (mn.y + mx.y) * 0.5f), 13, IM_COL32(230, 190, 90, 255));
    if (ImGui::IsItemClicked(0) && !ImGui::IsItemToggledOpen()) ed.content_dir = gp;
    if (open) {
        for (auto &s : subs) draw_folder_tree(s);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

static void draw_breadcrumbs() {
    fs::path p = ed.content_dir, acc;
    bool first = true;
    for (auto &part : p) {
        acc /= part;
        if (!first) { ImGui::SameLine(0, 2); ImGui::TextDisabled("/"); ImGui::SameLine(0, 2); }
        first = false;
        ImGui::PushID(acc.string().c_str());
        if (ImGui::SmallButton(part.string().c_str())) ed.content_dir = acc.generic_string();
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
    if (!ed.show_content) return;
    if (!ImGui::Begin("Content Browser", &ed.show_content)) { ImGui::End(); return; }
    ed_rescan_assets(false);

    // Top bar.
    if (ImGui::Button("+ Add")) ImGui::OpenPopup("##add");
    if (ImGui::BeginPopup("##add")) {
        if (ImGui::MenuItem("Folder")) {
            std::error_code ec;
            fs::create_directories(fs::path(ed.content_dir) / "New Folder", ec);
        }
        if (ImGui::MenuItem("Timeline")) ed_create_timeline(ed.content_dir + "/NewTimeline.ztimeline");
        if (ImGui::MenuItem("Animation Clip")) ed_create_clip(ed.content_dir + "/NewAnimation.zanim");
        if (ImGui::MenuItem("Animator Controller")) ed_create_ctrl(ed.content_dir + "/NewController.zctrl");
        if (ImGui::MenuItem("Material / Shader Graph")) {
            std::string shader=ed.content_dir+"/NewShader.zshadergraph",path=ed.content_dir+"/NewMaterial.zmat";
            if(!fs::exists(shader)&&!fs::exists(path)) { ZMaterialGraph graph; z_material_graph_init(&graph,"New Shader"); ZMaterial material; z_material_defaults(&material); material.shader_kind=Z_MATERIAL_GRAPH; snprintf(material.shader,256,"%s",shader.c_str()); if(z_material_graph_save(&graph,shader.c_str())&&z_material_save(&material,path.c_str())) { ed_open_material(path); ed_rescan_assets(true); } }
            else ed_open_material(path);
        }
        if (ImGui::MenuItem("Visual Script")) ed_create_graph(ed.content_dir + "/NewScript.zgraph");
        if (ImGui::MenuItem("Scene")) {
            std::string path = ed.content_dir + "/NewScene.zscene";
            ZScene s;
            z_scene_init(&s, "NewScene");
            z_scene_save(&s, path.c_str());
            z_scene_free(&s);
            Z_INFO("Created %s", path.c_str());
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) ed_rescan_assets(true);
    ImGui::SameLine();
    draw_breadcrumbs();
    ImGui::SameLine(ImGui::GetWindowWidth() - 330);
    ImGui::SetNextItemWidth(150);
    ImGui::InputTextWithHint("##filter", "Search...", g_filter, sizeof g_filter);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderFloat("##size", &g_thumb, 56, 160, "Size %.0f");
    ImGui::Separator();

    // Left: folder tree.
    float tree_w = 190;
    ImGui::BeginChild("##folders", ImVec2(tree_w, 0), ImGuiChildFlags_ResizeX);
    draw_folder_tree("Assets");
    ImGui::EndChild();
    ImGui::SameLine();

    // Right: grid.
    ImGui::BeginChild("##grid", ImVec2(0, 0));
    std::error_code ec;
    struct Item { fs::path path; bool dir; };
    std::vector<Item> items;
    std::string filter = g_filter;
    for (auto &c : filter) c = (char)tolower((unsigned char)c);
    for (fs::directory_iterator it(ed.content_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().string();
        // Import metadata and generated manifests are internal files, not user assets.
        if ((!n.empty() && n[0] == '.') || it->path().extension() == ".zmeta" || it->path().extension() == ".zimport") continue;
        std::string ln = n;
        for (auto &c : ln) c = (char)tolower((unsigned char)c);
        if (!filter.empty() && ln.find(filter) == std::string::npos) continue;
        items.push_back({it->path(), it->is_directory()});
    }
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.dir != b.dir) return a.dir;
        return a.path.filename() < b.path.filename();
    });

    float cell = g_thumb, pad = 10, label_h = ImGui::GetFontSize() + 6;
    int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + pad) / (cell + pad)));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    int idx = 0;
    for (const Item &it : items) {
        std::string gp = it.path.generic_string(), name = it.path.filename().string();
        Icon icon = icon_for_path(gp, it.dir);
        ImGui::PushID(idx);
        if (idx % cols != 0) ImGui::SameLine(0, pad);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 size(cell, cell + label_h);
        ImGui::InvisibleButton("##item", size);
        bool hov = ImGui::IsItemHovered(), sel = g_selected == gp;
        if (ImGui::IsItemClicked(0)) g_selected = gp;
        if (sel || hov) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), sel ? IM_COL32(61, 139, 255, 70) : IM_COL32(255, 255, 255, 18), 5);
        if (sel) dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(61, 139, 255, 200), 5);

        ImVec2 tp(p.x + 4, p.y + 4);
        float ts = cell - 8;
        dl->AddRectFilled(tp, ImVec2(tp.x + ts, tp.y + ts), IM_COL32(32, 33, 37, 255), 4);
        const ZTexture *tex = (icon == Icon::Image && ImGui::IsRectVisible(p, ImVec2(p.x + size.x, p.y + size.y))) ? z_texture_cache_get(gp.c_str()) : nullptr;
        if (tex) {
            float s = fminf(ts / (float)tex->width, ts / (float)tex->height);
            ImVec2 isz((float)tex->width * s * 0.9f, (float)tex->height * s * 0.9f);
            ImVec2 o(tp.x + (ts - isz.x) * 0.5f, tp.y + (ts - isz.y) * 0.5f);
            dl->AddImage(tex_id(*tex), o, ImVec2(o.x + isz.x, o.y + isz.y));
        } else {
            ImU32 col = it.dir ? IM_COL32(230, 190, 90, 255) : icon == Icon::Scene ? IM_COL32(120, 190, 255, 255) : icon == Icon::Timeline ? IM_COL32(255, 200, 90, 255) : icon == Icon::Prefab ? IM_COL32(110, 170, 255, 255) : icon == Icon::Graph ? IM_COL32(255, 150, 110, 255) : icon == Icon::Audio ? IM_COL32(120, 220, 160, 255) : icon == Icon::Animation ? IM_COL32(230, 130, 220, 255) : IM_COL32(170, 172, 180, 255);
            draw_icon(dl, icon, ImVec2(tp.x + ts * 0.5f, tp.y + ts * 0.5f), ts * 0.5f, col);
        }
        clipped_label(dl, ImVec2(p.x + 4, p.y + cell + 1), cell - 8, name, ImGui::GetColorU32(ImGuiCol_Text));

        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
            if (it.dir) ed.content_dir = gp;
            else if (icon == Icon::Scene) { ed_stop(); ed_open_scene(gp); }
            else if (it.path.extension()==".zmat"||it.path.extension()==".zshadergraph") ed_open_material(gp);
            else if (icon == Icon::Graph) ed_open_graph(gp);
            else if (icon == Icon::Animation) { if (gp.size() > 6 && gp.compare(gp.size() - 6, 6, ".zctrl") == 0) ed_open_ctrl(gp); else ed_open_clip(gp); }
            else if (icon == Icon::Timeline) ed_open_timeline(gp);
            else if (icon == Icon::Audio) z_audio_play(z_audio_clip_get(gp.c_str()), 1.0f, 1.0f, false);   // preview
        }
        if (!it.dir && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            char buf[512];
            snprintf(buf, sizeof buf, "%s", gp.c_str());
            ImGui::SetDragDropPayload("ASSET_PATH", buf, strlen(buf) + 1);
            ImGui::Text("%s", name.c_str());
            ImGui::EndDragDropSource();
        }
        if (!it.dir && icon == Icon::Image && ImGui::BeginPopupContextItem("##ctx")) {
            ZTextureImport st = z_texture_import_get(gp.c_str());
            bool changed = false;
            ImGui::TextDisabled("Import settings");
            changed |= ImGui::Checkbox("Smooth (linear filter)", &st.linear);
            changed |= ImGui::Checkbox("Repeat (tiling)", &st.repeat);
            changed |= ImGui::Checkbox("Mipmaps", &st.mipmaps);
            if (changed) { z_texture_import_save(gp.c_str(), &st); z_texture_cache_invalidate(gp.c_str()); }
            ImGui::EndPopup();
        }
        if (!it.dir && icon == Icon::Prefab && ImGui::BeginPopupContextItem("##ctx")) {
            if (ImGui::MenuItem("Instantiate in Scene")) { ZEntity n = ed_instantiate_prefab(gp, Z_NULL_ENTITY, nullptr); if (n) ed_select(n); }
            ImGui::EndPopup();
        }
        if (ImGui::IsItemHovered()) ImGui::SetItemTooltip("%s", gp.c_str());
        ImGui::PopID();
        idx++;
    }
    if (items.empty()) ImGui::TextDisabled("This folder is empty");
    // Dropping a hierarchy entity here turns it into a prefab.
    ImGui::NewLine();
    ImVec2 rest = ImGui::GetContentRegionAvail();
    if (rest.x > 4 && rest.y > 4) {
        ImGui::InvisibleButton("##dropzone", rest);
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ENTITY")) ed_create_prefab(*(const ZEntity *)pl->Data);
            ImGui::EndDragDropTarget();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}
