#include "save_review.h"
#include "editor.h"
#include "editor_history.h"
#include "zephyra/scene_stream.h"
#include <map>
#include <string>
#include <filesystem>
#include <fstream>
#include <iomanip>
namespace {
ZSceneSet *scenes = nullptr;
ZScene primary{}, composite{};
uint64_t composite_stamp = UINT64_MAX;
std::string primary_path;
bool primary_dirty = false;
struct Document {
    std::string path;
    bool dirty = false;
};
std::map<ZSceneInstance, Document> documents;
ZSceneInstance active = 0;
char path[1024] = "Assets/Scenes/Main.zscene";
int priority = 0;
uint64_t synced_revision = UINT64_MAX;
void sync() {
    if (!active)
        return;
    documents[active].path = ed.scene_path;
    documents[active].dirty = ed.dirty;
    if (synced_revision == ed.edit_revision)
        return;
    synced_revision = ed.edit_revision;
    if (auto *s = z_scene_set_get(scenes, active))
        z_scene_copy(s, &ed.scene);
    documents[active].dirty = ed.dirty;
}
void activate(ZSceneInstance id) {
    if (id == active)
        return;
    if (active)
        sync();
    else {
        z_scene_copy(&primary, &ed.scene);
        primary_path = ed.scene_path;
        primary_dirty = ed.dirty;
    }
    if (id) {
        auto *s = z_scene_set_get(scenes, id);
        if (!s)
            return;
        z_scene_copy(&ed.scene, s);
        ed.scene_path = documents[id].path;
        ed.dirty = documents[id].dirty;
    } else {
        z_scene_copy(&ed.scene, &primary);
        ed.scene_path = primary_path;
        ed.dirty = primary_dirty;
    }
    active = id;
    synced_revision = ed.edit_revision;
    ed.selected = 0;
    ed.multi.clear();
    z_scene_copy(&ed.baseline, &ed.scene);
    ed.edit_pending = false;
}
} // namespace
uint64_t editor_scenes_active() { return active; }
void editor_scenes_activate(uint64_t id) { activate(id); }
void editor_scenes_sync() { sync(); }
void editor_scenes_shutdown() {
    z_scene_set_destroy(scenes);
    scenes = nullptr;
    z_scene_free(&primary);
    z_scene_free(&composite);
    documents.clear();
    active = 0;
}
const ZScene *editor_scenes_view() {
    if(ed.play!=PlayState::Edit)return &ed.scene;
    if (!scenes)
        return &ed.scene;
    uint64_t stamp = ed.edit_revision * 1099511628211ull + active;
    int others = 0;
    for (auto &entry : documents) {
        auto state = z_scene_set_state(scenes, entry.first);
        stamp = (stamp ^ (entry.first * 8 + (uint64_t)state)) * 1099511628211ull;
        if (state == Z_SCENE_ACTIVE && entry.first != active)
            ++others;
    }
    if (active && primary.slots)
        ++others;
    if (!others)
        return &ed.scene;
    if (stamp != composite_stamp) {
        z_scene_copy(&composite, &ed.scene);
        auto append = [&](const ZScene *source) {
            if (!source)
                return;
            z_scene_mount(&composite,source);
        };
        if (active)
            append(&primary);
        for (auto &entry : documents)
            if (entry.first != active)
                append(z_scene_set_get(scenes, entry.first));
        composite_stamp = stamp;
    }
    return &composite;
}

bool editor_scenes_documents_clean() {
    if(active && primary_dirty)return false;
    for(auto &entry:documents)if(entry.first!=active && entry.second.dirty)return false;
    return true;
}
void editor_scenes_content_changed(const std::string &from,const std::string &to) {
    auto remap=[&](std::string &name) {
        if(!from.empty() && (name==from || name.find(from+"/")==0))name=to.empty()?"":to+name.substr(from.size());
    };
    remap(primary_path);
    if(active && !primary_path.empty())z_scene_load(&primary,primary_path.c_str());
    for(auto &entry:documents) {
        remap(entry.second.path);
        auto *scene=z_scene_set_get(scenes,entry.first);if(!scene)continue;
        if(entry.first==active) {z_scene_copy(scene,&ed.scene);entry.second.path=ed.scene_path;}
        else if(entry.second.path.empty())z_scene_set_unload(scenes,entry.first);
        else z_scene_load(scene,entry.second.path.c_str());
    }
    composite_stamp=UINT64_MAX;
}

void panel_scenes() {
    if (!scenes)
        scenes = z_scene_set_create(256u * 1024 * 1024, nullptr, nullptr);
    if(ed.play==PlayState::Edit)z_scene_set_update(scenes, 1);
    if (!ed.show_scenes)
        return;
    if (!ImGui::Begin(ed_label("Scenes"), &ed.show_scenes)) {
        ImGui::End();
        return;
    }
    ImGui::BeginDisabled(ed.play != PlayState::Edit || ed.timeline_preview);
    if(ImGui::CollapsingHeader(ed_label("Scene visual script"),ImGuiTreeNodeFlags_DefaultOpen)) {
        if(ImGui::InputText(ed_label("Graph asset"),ed.scene.scene_script,sizeof ed.scene.scene_script))ed_mark_edited();
        ImGui::BeginDisabled(!ed.scene.scene_script[0] || ed.play!=PlayState::Edit);
        if(ImGui::Button(ed_label("Compile Scene Script"))) {
            ed_open_graph(ed.scene.scene_script);
            if(ed.graph_open && !strcmp(ed.graph.path,ed.scene.scene_script))ed_compile_open_graph();
        }
        ImGui::EndDisabled();
        bool can_create=ed.scene.scene_script[0] || (ed.scene_path.rfind("Assets/",0)==0);
        ImGui::BeginDisabled(!can_create);
        if(ImGui::Button(ed_label("Create / Open Scene Script"))) {
            if(!ed.scene.scene_script[0]) {
                auto script=std::filesystem::path(ed.scene_path).replace_extension(".scene.zgraph").generic_string();
                if(!std::filesystem::exists(script)) {
                    ZGraph graph;z_graph_init(&graph,"Scene Script");
                    z_graph_add_node(&graph,ZN_ON_START,0,0);z_graph_add_node(&graph,ZN_ON_UPDATE,0,120);z_graph_add_node(&graph,ZN_ON_SCENE_END,0,240);
                    if(z_graph_save(&graph,script.c_str())) { snprintf(ed.scene.scene_script,sizeof ed.scene.scene_script,"%s",script.c_str());ed_mark_edited(); }
                    z_graph_free(&graph);
                } else { snprintf(ed.scene.scene_script,sizeof ed.scene.scene_script,"%s",script.c_str());ed_mark_edited(); }
            }
            if(ed.scene.scene_script[0])ed_open_graph(ed.scene.scene_script);
        }
        ImGui::EndDisabled();
        if(!can_create)ImGui::TextDisabled(ed_text("%s"),ed_text("Save the scene under Assets/ before creating its script."));
        ImGui::TextWrapped(ed_text("%s"),ed_text("On Start = Scene Begin; On Update = Scene Update; On Scene End runs before unload/Stop. Scene Object references an object in its own scene instance; references expire on unload."));
    }
    ImGui::InputText(ed_label("Scene path"), path, sizeof path);
    ImGui::InputInt(ed_label("Priority"), &priority);
    if (ImGui::Button(ed_label("Load additive"))) {
        auto id = z_scene_set_request(scenes, path, priority, 0);
        if (id)
            documents[id] = {path, false};
    }
    ImGui::TextDisabled(ed_text("CPU scenes: %.1f MiB / 256 MiB"), z_scene_set_memory(scenes) / (1024.0 * 1024.0));
    if (ImGui::Selectable(ed_label("Primary scene"), active == 0))
        activate(0);
    const char *states[] = {"Queued", "Preparing", "Ready", "Active", "Failed", "Cancelled", "Unloaded"};
    for (auto &entry : documents) {
        auto id = entry.first;
        auto state = z_scene_set_state(scenes, id);
        ImGui::PushID((int)id);
        ImGui::Text(ed_text("%llu: %s [%s]"), (unsigned long long)id, entry.second.path.c_str(), states[state]);
        if (state == Z_SCENE_ACTIVE) {
            if (ImGui::SmallButton(active == id ? "Editing" : "Edit"))
                activate(id);
            ImGui::SameLine();
            bool dirty = active == id ? ed.dirty : entry.second.dirty;
            ImGui::BeginDisabled(dirty);
            if (ImGui::SmallButton(ed_label("Unload"))) {
                if (active == id)
                    activate(0);
                z_scene_set_unload(scenes, id);
                // Closing a document releases its editing history; unsaved documents cannot be closed.
                ed_history_reset();
            }
            ImGui::EndDisabled();
        } else if (state == Z_SCENE_QUEUED || state == Z_SCENE_PREPARING || state == Z_SCENE_READY) {
            if (ImGui::SmallButton(ed_label("Cancel")))
                z_scene_set_cancel(scenes, id);
        }
        ImGui::PopID();
    }
    if (ImGui::Button(ed_label("Save scene set"))) {
        std::filesystem::create_directories("Assets/Scenes");
        if (!z_scene_set_save(scenes, "Assets/Scenes/Workspace.zscenes"))
            Z_WARN("Cannot save scene set");
    }
    ImGui::SameLine();
    bool unsaved = ed.dirty;
    for (auto &entry : documents)
        unsaved |= entry.second.dirty;
    ImGui::BeginDisabled(unsaved);
    if (ImGui::Button(ed_label("Load scene set"))) {
        auto *fresh = z_scene_set_create(256u * 1024 * 1024, nullptr, nullptr);
        if (z_scene_set_load(fresh, "Assets/Scenes/Workspace.zscenes")) {
            if (active)
                activate(0);
            z_scene_set_destroy(scenes);
            scenes = fresh;
            documents.clear();
            ed_history_reset();
            std::ifstream input("Assets/Scenes/Workspace.zscenes");
            std::string header;
            std::getline(input, header);
            uint64_t id;
            int p;
            std::string name;
            while (input >> id >> p >> std::quoted(name))
                documents[id] = {name, false};
        } else {
            z_scene_set_destroy(fresh);
            Z_WARN("Cannot load scene set");
        }
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled(ed_text("%s"),ed_text("Scene-set files preserve instance namespaces; save edited scenes with Ctrl+S."));
    ImGui::EndDisabled();
    ImGui::End();
}

void append_scene_saves(std::vector<PendingSave> &rows) {
    if (active && primary_dirty)
        rows.push_back({primary_path, [] {
            if (!z_scene_save(&primary, primary_path.c_str())) return false;
            primary_dirty = false;
            return true;
        }});
    for (auto &entry : documents) {
        auto id = entry.first;
        if (id == active || !entry.second.dirty) continue;
        rows.push_back({entry.second.path, [id] {
            auto it = documents.find(id);
            if (it == documents.end() || !scenes || id == active) return false;
            auto *scene = z_scene_set_get(scenes, id);
            if (!scene || !z_scene_save(scene, it->second.path.c_str())) return false;
            it->second.dirty = false;
            return true;
        }});
    }
}
