#include "save_review.h"
#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"
#include "asset_properties.h"
#include <filesystem>
#include <fstream>

namespace {
bool requested, visible;
bool exiting, switching, confirm;
std::vector<PendingSave> rows;
std::string error;
struct SaveSmoke {
    bool enabled=getenv("ZEPHYRA_AUTOTEST")&&!strcmp(getenv("ZEPHYRA_AUTOTEST"),"saveclose");
    int frame=0,step=0,click=0;
    ImVec2 target;
    std::string original_scene;
    void require(bool ok,const char *why){if(!ok){Z_ERROR("Save/close smoke: %s",why);std::exit(2);}}
    bool button(const char *label) {
        bool result=ImGui::Button(ed_text(label));
        const char *desired=step==1||step==4?"Cancel":step==2?"Save Selected":step==3||step==7?"Back":step==5||step==8?"Save All":step==6?"Don't Save":"";
        if(enabled && !click && !strcmp(label,desired)) {
            auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();target={(a.x+b.x)*.5f,(a.y+b.y)*.5f};click=1;
        }
        return result;
    }
} smoke;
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
    append_asset_property_saves(rows);
}

}
void save_review_smoke_input() {
    if(!smoke.enabled||!smoke.click)return;
    auto &io=ImGui::GetIO();io.AddFocusEvent(true);io.AddMousePosEvent(smoke.target.x,smoke.target.y);
    if(smoke.click==2)io.AddMouseButtonEvent(0,true);
    if(smoke.click==3)io.AddMouseButtonEvent(0,false);
    if(++smoke.click==6)smoke.click=0;
}
void request_save_review() { requested = true; }
bool save_review_active() { return requested || visible; }
void draw_save_review() {
    if(smoke.enabled) {
        ++smoke.frame;
        smoke.require(smoke.frame<1200,"timeout");
        if(!smoke.step && smoke.frame>20 && !asset_import_busy()) {
            namespace fs=std::filesystem;
            smoke.original_scene=ed.scene_path;
            fs::create_directories("Assets/SaveReview");
            std::ofstream("Assets/SaveReview/block")<<"blocker";
            z_graph_free(&ed.graph);z_graph_init(&ed.graph,"Scene lifecycle");
            z_graph_add_node(&ed.graph,ZN_ON_START,0,0);
            snprintf(ed.graph.path,sizeof ed.graph.path,"Assets/SaveReview/block/Scene.zgraph");
            snprintf(ed.scene.scene_script,sizeof ed.scene.scene_script,"%s",ed.graph.path);
            ed.graph_open=ed.graph_dirty=ed.dirty=true;
            smoke.step=1;ed.want_quit=true;
        } else if(smoke.step==1 && !visible && !requested && smoke.frame>25) {
            smoke.require(ed.dirty&&ed.graph_dirty&&!ed.want_quit,"Cancel preserves all dirty state and keeps editor open");
            smoke.step=2;ed.want_quit=true;
        } else if(smoke.step==2 && visible && !confirm) {
            for(auto &r:rows)r.selected=r.path==smoke.original_scene;
        } else if(smoke.step==3 && !confirm)smoke.step=4;
        else if(smoke.step==4 && !visible && !requested) {
            smoke.require(!ed.dirty&&ed.graph_dirty&&!ed.want_quit,"selected scene saved, graph retained after Back/Cancel");
            ed.dirty=true;smoke.step=5;ed.want_quit=true;
        } else if(smoke.step==5 && !error.empty()) {
            smoke.require(!ed.dirty&&ed.graph_dirty&&!ed.want_quit&&rows.size()==1,"partial save failure retains only the failed graph");
            smoke.step=6;
        } else if(smoke.step==7 && !confirm) {
            std::filesystem::remove("Assets/SaveReview/block");std::filesystem::create_directory("Assets/SaveReview/block");
            smoke.step=8;
        }
    }
    if (ed.want_quit) {
        if (ed.play != PlayState::Edit) ed_stop();
        ed.want_quit = false;
        switching = switching || ed.relaunch;
        ed.relaunch = false;
        exiting = requested = true;
    }
    if (requested) {
        requested = false;
        confirm = false;
        collect();
        if (exiting && rows.empty()) { ed.want_quit = true; ed.relaunch = switching; return; }
        ImGui::OpenPopup(ed_label("Save All"));
    }
    ImGui::SetNextWindowSize(ImVec2(610,390), ImGuiCond_Appearing);
    visible = ImGui::BeginPopupModal(ed_label("Save All"), nullptr);
    if (!visible) return;
    if (confirm) {
        ImGui::Text(ed_text("Discard remaining changes to %d documents and leave?"), (int)rows.size());
        if (ImGui::Button(ed_label("Discard and leave"))) {
            ed.want_quit = true; ed.relaunch = switching; ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (smoke.button("Back") || ImGui::IsKeyPressed(ImGuiKey_Escape)) confirm = false;
        ImGui::EndPopup();
        return;
    }
    if (rows.empty()) ImGui::TextDisabled(ed_text("%s"), ed_text("No unsaved documents."));
    else {
        if (ImGui::Button(ed_label("Select all"))) for (auto &row : rows) row.selected = true;
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Select none"))) for (auto &row : rows) row.selected = false;
    }
    int selected = 0;
    ImGui::BeginChild("##save-files", ImVec2(0,-88), ImGuiChildFlags_Borders);
    for (int i=0; i<(int)rows.size(); ++i) {
        auto &row = rows[i];
        ImGui::PushID(i);
        ImGui::Checkbox("##selected", &row.selected);
        ImGui::SameLine();
        ImGui::TextUnformatted(row.path.c_str());
        if (!row.companion.empty()) ImGui::TextDisabled(ed_text("    Includes %s"), row.companion.c_str());
        ImGui::PopID();
        selected += row.selected;
    }
    ImGui::EndChild();
    ImGui::TextWrapped(ed_text("%s"), error.empty() ? ed_text(exiting ? "Review changes before leaving." : "Unchecked documents stay open with unsaved changes.") : error.c_str());
    ImGui::BeginDisabled(ed.play != PlayState::Edit || ed.build_running ||
                         asset_import_busy() || content_browser_working());
    ImGui::BeginDisabled(!selected);
    bool save = smoke.button("Save Selected");
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (!rows.empty() && smoke.button("Save All")) {
        for (auto &row : rows) row.selected = true;
        save = true;
    }
    if (save && save_selected(rows, error)) {
        if (exiting && !rows.empty()) {confirm = true;if(smoke.enabled&&smoke.step==2)smoke.step=3;}
        else {
            if(smoke.enabled&&smoke.step==8) {
                ZGraph graph;z_graph_init(&graph,"");ZScene scene;z_scene_init(&scene,"");
                smoke.require(z_graph_load(&graph,ed.graph.path)&&z_scene_load(&scene,ed.scene_path.c_str())&&!strcmp(scene.scene_script,ed.graph.path),"saved scene/script reopen with lifecycle reference");
                z_graph_free(&graph);z_scene_free(&scene);
                std::ofstream("saveclose-smoke.txt")<<"PASS saveclose: Cancel, selected save, discard confirmation, partial failure, retry, scene script reopen\n";
            }
            ed.want_quit = exiting;
            ed.relaunch = switching;
            ImGui::CloseCurrentPopup();
        }
    }
    if (exiting) {
        ImGui::SameLine();
        if (smoke.button("Don't Save")) {confirm = true;if(smoke.enabled&&smoke.step==6)smoke.step=7;}
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (smoke.button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        exiting = switching = false;
        visible=false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
