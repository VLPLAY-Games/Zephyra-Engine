#include "save_review.h"
#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"
#include <set>
#include <filesystem>

namespace {
bool requested;
std::vector<PendingSave> rows;
std::string error;
void collect() {
    rows.clear();
    error.clear();
    if (ed.dirty) rows.push_back({ed.scene_path, []{return ed_save_scene(ed.scene_path);}});
    append_scene_saves(rows);
    if (ed.graph_open && ed.graph_dirty) rows.push_back({ed.graph.path, ed_save_graph});
    if (ed.timeline_open && ed.timeline_dirty) rows.push_back({ed.timeline->path, ed_save_timeline});
    if (ed.clip_open && ed.clip_dirty) rows.push_back({ed.clip.path, ed_save_clip});
    if (ed.ctrl_open && ed.ctrl_dirty) rows.push_back({ed.ctrl.path, ed_save_ctrl});
    if (ed.settings_dirty) rows.push_back({ed.settings_path, ed_save_settings});
    if (ed.actions_dirty) rows.push_back({"Assets/input.zinput", ed_save_actions});
    append_actor_saves(rows);
    append_material_save(rows);
}
bool save_selected() {
    error.clear();
    std::set<std::filesystem::path> destinations;
    for (auto &row : rows) {
        for (auto &name : {row.path, row.companion}) {
            if (name.empty()) continue;
            auto path = std::filesystem::u8path(name).lexically_normal();
            if (!destinations.insert(path).second) {
                error = "Conflicting open documents. Resolve shared file first: " + name;
                return false;
            }
        }
    }
    for (auto it=rows.begin(); it!=rows.end();) {
        if (!it->selected) { ++it; continue; }
        if (!it->save()) {
            error = "Could not save " + it->path + ". Check the console and try again.";
            return false;
        }
        it = rows.erase(it);
    }
    return true;
}
}
void request_save_review() { requested = true; }
void draw_save_review() {
    if (requested) {
        requested = false;
        collect();
        ImGui::OpenPopup("Save All");
    }
    ImGui::SetNextWindowSize(ImVec2(610,390), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Save All", nullptr)) return;
    if (rows.empty()) ImGui::TextDisabled("No unsaved documents.");
    else {
        if (ImGui::Button("Select all")) for (auto &row : rows) row.selected = true;
        ImGui::SameLine();
        if (ImGui::Button("Select none")) for (auto &row : rows) row.selected = false;
    }
    int selected = 0;
    ImGui::BeginChild("##save-files", ImVec2(0,-88), ImGuiChildFlags_Borders);
    for (int i=0; i<(int)rows.size(); ++i) {
        auto &row = rows[i];
        ImGui::PushID(i);
        ImGui::Checkbox("##selected", &row.selected);
        ImGui::SameLine();
        ImGui::TextUnformatted(row.path.c_str());
        if (!row.companion.empty()) ImGui::TextDisabled("    Includes %s", row.companion.c_str());
        ImGui::PopID();
        selected += row.selected;
    }
    ImGui::EndChild();
    ImGui::TextWrapped("%s", error.empty() ? "Unchecked documents stay open with unsaved changes." : error.c_str());
    ImGui::BeginDisabled(!selected || ed.play != PlayState::Edit || ed.build_running ||
                         asset_import_busy() || content_browser_working());
    if (ImGui::Button("Save selected") && save_selected()) ImGui::CloseCurrentPopup();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
