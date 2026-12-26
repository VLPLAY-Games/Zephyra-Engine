#include "save_review.h"
// A class document owns its scene and graph; opening never edits the level.
#include "editor.h"
#include "value_widget.h"
#include <filesystem>
#include <memory>
#include <algorithm>
namespace {
struct GraphSnapshot {
    ZGraph header{};
    std::vector<ZGraphNode> nodes;
    std::vector<ZGraphLink> links;
    GraphSnapshot() = default;
    explicit GraphSnapshot(const ZGraph &g) : header(g) {
        if (g.node_count)
            nodes.assign(g.nodes, g.nodes + g.node_count);
        if (g.link_count)
            links.assign(g.links, g.links + g.link_count);
        header.nodes = nullptr;
        header.links = nullptr;
    }
    void restore(ZGraph &g) const {
        z_graph_free(&g);
        g = header;
        g.node_cap = g.node_count;
        g.link_cap = g.link_count;
        g.nodes = (ZGraphNode *)z_alloc(nodes.size() * sizeof(ZGraphNode));
        g.links = (ZGraphLink *)z_alloc(links.size() * sizeof(ZGraphLink));
        if (!nodes.empty())
            memcpy(g.nodes, nodes.data(), nodes.size() * sizeof(ZGraphNode));
        if (!links.empty())
            memcpy(g.links, links.data(), links.size() * sizeof(ZGraphLink));
    }
    bool equals(const ZGraph &g) const {
        return header.node_count == g.node_count && header.link_count == g.link_count &&
               header.var_count == g.var_count && header.next_id == g.next_id && !strcmp(header.parent, g.parent) &&
               !memcmp(header.vars, g.vars, sizeof g.vars) &&
               (nodes.empty() || !memcmp(nodes.data(), g.nodes, nodes.size() * sizeof(ZGraphNode))) &&
               (links.empty() || !memcmp(links.data(), g.links, links.size() * sizeof(ZGraphLink)));
    }
};
struct Document {
    std::string path, parent, inherited_graph;
    ZScene scene{};
    ZEntity root = 0, selected = 0;
    ZGraph graph{};
    bool graph_open = false, dirty = false;
    ZRenderTarget preview{};
    std::vector<ZScene> undo, redo;
    ZScene before{};
    std::vector<GraphSnapshot> graph_undo, graph_redo;
    GraphSnapshot pending_graph;
    bool graph_pending = false;
    int graph_selected = -1;
    Document() {
        z_scene_init(&scene, "Actor");
        z_graph_init(&graph, "Actor");
    }
    ~Document() {
        z_scene_free(&before);
        for (auto &s : undo)
            z_scene_free(&s);
        for (auto &s : redo)
            z_scene_free(&s);
        z_scene_free(&scene);
        z_graph_free(&graph);
        z_rt_destroy(&preview);
    }
    void checkpoint() {
        ZScene s{};
        z_scene_copy(&s, before.slots ? &before : &scene);
        undo.push_back(s);
        if (undo.size() > 32) {
            z_scene_free(&undo.front());
            undo.erase(undo.begin());
        }
        for (auto &r : redo)
            z_scene_free(&r);
        redo.clear();
        dirty = true;
    }
};
std::vector<std::unique_ptr<Document>> docs;
int active = 0;int select_document=-1;
bool focused = false;
bool quit_confirm = false;
void tree(Document &d, ZEntity e) {
    auto *n = z_entity_get(&d.scene, e);
    if (!n)
        return;
    ImGui::PushID((int)e);
    bool open = ImGui::TreeNodeEx(n->name,
                                  ImGuiTreeNodeFlags_OpenOnArrow | (e == d.selected ? ImGuiTreeNodeFlags_Selected : 0));
    if (ImGui::IsItemClicked())
        d.selected = e;
    if (open) {
        for (auto c = n->first_child; c;) {
            auto *cd = z_entity_get(&d.scene, c);
            auto next = cd ? cd->next_sibling : 0;
            tree(d, c);
            c = next;
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}
void graph(Document &d) {
    auto *r = z_entity_get(&d.scene, d.root);
    if (!r)
        return;
    bool inherited =
        !d.inherited_graph.empty() && d.inherited_graph==r->script.graph;
    if (!(r->mask & Z_COMP_SCRIPT) || !r->script.graph[0] || inherited) {
        ImGui::TextWrapped("Actor owns a graph with named typed variables and functions. A child overrides its "
                           "parent's graph explicitly.");
        if (inherited)
            ImGui::Text("Inherited graph: %s", r->script.graph);
        if (ImGui::Button(inherited ? "Create child graph (inherit parent)" : "Create Actor visual script")) {
            d.checkpoint();
            std::string path = std::filesystem::path(d.path).replace_extension(".zgraph").generic_string();
            if (std::filesystem::exists(path)) {
                Z_ERROR("Graph already exists: %s. Assign it explicitly instead of overwriting.", path.c_str());
                return;
            }
            ZGraph g{};
            z_graph_init(&g, r->name);
            if (inherited)
                snprintf(g.parent, 256, "%s", r->script.graph);
            else
                z_graph_add_node(&g, ZN_ON_START, 40, 40);
            if (z_graph_save(&g, path.c_str())) {
                r->mask |= Z_COMP_SCRIPT;
                snprintf(r->script.graph, 256, "%s", path.c_str());
            }
            z_graph_free(&g);
        }
        return;
    }

    if (!d.graph_open) {
        if (!z_graph_load(&d.graph, r->script.graph))
            return;
        d.graph_open = true;
    }
    if (ImGui::Button("Undo Graph") && !d.graph_undo.empty()) {
        d.graph_redo.emplace_back(d.graph);
        d.graph_undo.back().restore(d.graph);
        d.graph_undo.pop_back();
        d.dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Redo Graph") && !d.graph_redo.empty()) {
        d.graph_undo.emplace_back(d.graph);
        d.graph_redo.back().restore(d.graph);
        d.graph_redo.pop_back();
        d.dirty = true;
    }

    std::swap(ed.graph, d.graph);
    bool op = ed.graph_open, dirty = ed.graph_dirty, show = ed.show_graph;
    ed.graph_open = true;
    ed.graph_dirty = d.dirty;
    ed.show_graph = true;
    int selected = ed.graph_selected;
    ed.graph_selected = d.graph_selected;
    GraphSnapshot before(ed.graph);
    panel_graph(true);
    if (!before.equals(ed.graph)) {
        if (!d.graph_pending) {
            d.pending_graph = std::move(before);
            d.graph_pending = true;
        }
        d.graph_redo.clear();
    }
    if (d.graph_pending && !ImGui::IsAnyItemActive()) {
        d.graph_undo.push_back(std::move(d.pending_graph));
        if (d.graph_undo.size() > 64)
            d.graph_undo.erase(d.graph_undo.begin());
        d.graph_pending = false;
    }
    d.graph_selected = ed.graph_selected;
    ed.graph_selected = selected;
    d.dirty |= ed.graph_dirty;
    std::swap(ed.graph, d.graph);
    ed.graph_open = op;
    ed.graph_dirty = dirty;
    ed.show_graph = show;
}
bool save_actor(Document &d) {
    if ((d.graph_open && !z_graph_save(&d.graph, d.graph.path)) ||
        !z_actor_class_save(&d.scene, d.root, d.path.c_str(), d.parent.c_str())) {
        Z_ERROR("Cannot save Actor %s", d.path.c_str());
        return false;
    }
    d.dirty = false;
    z_prefab_cache_clear();
    z_script_cache_clear();
    Z_INFO("Saved Actor %s", d.path.c_str());
    return true;
}
} // namespace

void append_actor_saves(std::vector<PendingSave> &rows) {
    for (auto &doc : docs) {
        if (!doc->dirty) continue;
        rows.push_back({doc->path, [name=doc->path] {
            for (auto &current : docs)
                if (current->path == name) return save_actor(*current);
            return false;
        }, doc->graph_open ? doc->graph.path : ""});
    }
}
void actor_editor_open(const std::string &p) {
    if (ed.play != PlayState::Edit)
        return;
    for (size_t i = 0; i < docs.size(); i++)
        if (docs[i]->path == p) {
            active = (int)i;select_document=active;
            return;
        }
    auto d = std::make_unique<Document>();
    d->path = p;
    ZScene raw{};
    z_scene_init(&raw, "");
    if (z_scene_load(&raw, p.c_str()) && raw.root_first)
        d->parent = z_entity_get(&raw, raw.root_first)->prefab;
    z_scene_free(&raw);
    if(!d->parent.empty()){ZScene base{};z_scene_init(&base,"");auto e=z_actor_instantiate(&base,d->parent.c_str(),0);auto*b=z_entity_get(&base,e);if(b&&(b->mask&Z_COMP_SCRIPT))d->inherited_graph=b->script.graph;z_scene_free(&base);}
    d->root = z_actor_instantiate(&d->scene, p.c_str(), 0);
    if (!d->root) {
        d->root = z_entity_create(&d->scene, std::filesystem::path(p).stem().string().c_str(), 0);
        d->dirty = true;
    }
    d->selected = d->root;
    docs.push_back(std::move(d));
    active = (int)docs.size() - 1;select_document=active;
}
void actor_editor_panel() {
    focused = false;
    if (docs.empty())
        return;
    ImGui::SetNextWindowSize(ImVec2(1050, 750), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Actor Editor")) {
        ImGui::End();
        return;
    }
    focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (ImGui::BeginTabBar("Documents")) {
        for (int i = 0; i < (int)docs.size(); i++) {
            auto &d = *docs[i];
            std::string label = d.path + (d.dirty ? " *" : "")+"###"+d.path;
            if (ImGui::BeginTabItem(label.c_str(),nullptr,i==select_document?ImGuiTabItemFlags_SetSelected:0)) {
                active = i;
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();select_document=-1;
    }
    auto &d = *docs[active];
    if (ImGui::IsMouseClicked(0) || ImGui::IsKeyPressed(ImGuiKey_Tab))
        z_scene_copy(&d.before, &d.scene);
    ImGui::BeginDisabled(ed.play != PlayState::Edit);
    if (ImGui::Button("Save Class + Graph") ||
        (focused && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt && !ImGui::GetIO().WantTextInput &&
         ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A + editor_preferences.shortcuts[0]), false))) {
        save_actor(d);
    }
    ImGui::SameLine();
    if (ImGui::Button("Undo") && !d.undo.empty()) {
        ZScene s{};
        z_scene_copy(&s, &d.scene);
        d.redo.push_back(s);
        z_scene_free(&d.scene);
        d.scene = d.undo.back();
        d.undo.pop_back();
        d.selected = d.root;
        d.dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Redo") && !d.redo.empty()) {
        ZScene s{};
        z_scene_copy(&s, &d.scene);
        d.undo.push_back(s);
        z_scene_free(&d.scene);
        d.scene = d.redo.back();
        d.redo.pop_back();
        d.selected = d.root;
        d.dirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Close")) {
        if (d.dirty)
            ImGui::OpenPopup("Unsaved Actor");
        else {
            docs.erase(docs.begin() + active);
            active = 0;
            ImGui::EndDisabled();
            ImGui::End();
            return;
        }
    }
    bool discard = false;
    if (ImGui::BeginPopupModal("Unsaved Actor", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Save before closing, or discard this document?");
        if (ImGui::Button("Keep editing"))
            ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button("Discard")) {
            discard = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (discard) {
        docs.erase(docs.begin() + active);
        active = 0;
        ImGui::EndDisabled();
        ImGui::End();
        return;
    }
    static char child_path[256] = "Assets/Actors/Child.zactor";
    ImGui::InputText("Child class path", child_path, sizeof child_path);
    ImGui::SameLine();
    if (ImGui::Button("Create Child Class")) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(child_path).parent_path(), ec);
        if (!d.dirty && !std::filesystem::exists(child_path) &&
            z_actor_class_save(&d.scene, d.root, child_path, d.path.c_str()))
            actor_editor_open(child_path);
        else
            Z_WARN("Save the parent first; child path must be new");
    }
    ImGui::TextDisabled("Class document. Level is unchanged. Parent: %s", d.parent.empty() ? "none" : d.parent.c_str());
    if (ImGui::BeginTabBar("Workspace")) {
        if (ImGui::BeginTabItem("Components / Preview")) {
            ImGui::BeginChild("Components", ImVec2(290, 0), ImGuiChildFlags_Borders);
            tree(d, d.root);
            static int kind = 0;
            ImGui::Combo("Add", &kind, "Transform\0Static Mesh\0Skeletal Mesh\0Box Collider\0Audio\0Light\0Camera\0");
            if (ImGui::Button("Add Component")) {
                d.checkpoint();
                auto e = z_entity_create(&d.scene, "Component", d.selected);
                auto *c = z_entity_get(&d.scene, e);
                if (kind == 1 || kind == 2)
                    z_entity_add_mesh(c, "primitive:cube");
                if (kind == 3)
                    z_entity_add_collider3d(c, Z_SHAPE3_BOX);
                if (kind == 4)
                    z_entity_add_audio(c);
                if (kind == 5)
                    z_entity_add_light(c, Z_LIGHT_POINT);
                if (kind == 6)
                    (c->mask |= Z_COMP_CAMERA, z_camera_defaults(&c->camera));
                d.selected = e;
            }
            auto *c = z_entity_get(&d.scene, d.selected);
            if (c) { // checkpoints on field activation
                auto before = [&]() {
                    if (ImGui::IsItemActivated())
                        d.checkpoint();
                };
                ImGui::InputText("Name", c->name, 64);
                before();
                float p[3] = {c->transform.position.x, c->transform.position.y, c->transform.z};
                if (ImGui::DragFloat3("Position", p, .05f)) {
                    c->transform.position = {p[0], p[1]};
                    c->transform.z = p[2];
                    d.dirty = true;
                }
                before();
                float r[3] = {c->transform.rot_x, c->transform.rot_y, c->transform.rotation};
                if (ImGui::DragFloat3("Rotation", r, .5f)) {
                    c->transform.rot_x = r[0];
                    c->transform.rot_y = r[1];
                    c->transform.rotation = r[2];
                    d.dirty = true;
                }
                before();
                float sc[3] = {c->transform.scale.x, c->transform.scale.y, c->transform.scale_z};
                if (ImGui::DragFloat3("Scale", sc, .02f)) {
                    c->transform.scale = {sc[0], sc[1]};
                    c->transform.scale_z = sc[2];
                    d.dirty = true;
                }
                before();
                if (c->mask & Z_COMP_MESH) {
                    ImGui::InputText("Mesh", c->mesh.mesh, 256);
                    before();
                    if (ImGui::BeginDragDropTarget()) {
                        if (auto *p = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                            d.checkpoint();
                            snprintf(c->mesh.mesh, 256, "%s", (const char *)p->Data);
                        }
                        ImGui::EndDragDropTarget();
                    }
                }
                if (c->mask & Z_COMP_LIGHT) {
                    ImGui::ColorEdit3("Light color", &c->light.color.r);
                    before();
                    ImGui::DragFloat("Intensity", &c->light.intensity, .05f, 0, 1000);
                    before();
                    ImGui::DragFloat("Radius", &c->light.radius, .1f, .01f, 1000);
                    before();
                }
                if (c->mask & Z_COMP_AUDIO) {
                    ImGui::InputText("Sound", c->audio.clip, 256);
                    before();
                    ImGui::SliderFloat("Volume", &c->audio.volume, 0, 1);
                    before();
                    ImGui::Checkbox("Loop", &c->audio.loop);
                    before();
                }
                if (c->mask & Z_COMP_COLLIDER3D) {
                    ImGui::DragFloat3("Collider size", &c->collider3d.size.x, .05f, .01f, 1000);
                    before();
                    ImGui::Checkbox("Trigger", &c->collider3d.is_trigger);
                    before();
                }
                if (c->mask & Z_COMP_CAMERA) {
                    ImGui::SliderFloat("FOV", &c->camera.fov, 10, 150);
                    before();
                }
                if (c->mask & Z_COMP_MESH) {
                    ImGui::ColorEdit4("Tint", &c->mesh.color.r);
                    before();
                }
                if (d.selected != d.root && ImGui::Button("Remove component")) {
                    if (z_actor_inherited(&d.scene, d.selected, 0))
                        Z_WARN("Remove inherited component in parent class");
                    else {
                        d.checkpoint();
                        z_entity_destroy(&d.scene, d.selected);
                        d.selected = d.root;
                    }
                }
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("Preview", ImVec2(0, 0), ImGuiChildFlags_Borders);
            static float yaw = .6f, pitch = .35f, dist = 5;
            ImGui::SliderFloat("Orbit", &yaw, -3.14f, 3.14f);
            ImGui::SliderFloat("Elevation", &pitch, -1.4f, 1.4f);
            ImGui::SliderFloat("Distance", &dist, .2f, 100);
            ImVec2 size = ImGui::GetContentRegionAvail();
            int w = (int)size.x, h = (int)size.y;
            if (w > 8 && h > 8) {
                z_rt_set_depth(&d.preview, true);
                z_rt_resize(&d.preview, w, h);
                z_rt_bind(&d.preview, w, h);
                ZRenderView3D v{};
                v.eye = z_v3(dist * cosf(pitch) * sinf(yaw), dist * sinf(pitch), dist * cosf(pitch) * cosf(yaw));
                v.view = z_mat4_look_at(v.eye, z_v3(0, 0, 0), z_v3(0, 1, 0));
                v.proj = z_mat4_perspective(60 * Z_DEG2RAD, (float)w / h, .01f, 1000);
                v.default_light = true;
                v.sky = true;
                v.clear = {.35f, .45f, .55f, 1};
                z_render3d_scene(&d.scene, &v, w, h);
                int ww, hh;
                z_window_size(ed.window, &ww, &hh);
                z_rt_bind(nullptr, ww, hh);
                ImVec2 origin = ImGui::GetCursorScreenPos();
                ImGui::Image(tex_id(d.preview.color), size, ImVec2(0, 1), ImVec2(1, 0));
                if (editor_preferences.preview_grid) {
                    ZMat4 vp = z_mat4_mul(v.proj, v.view);
                    auto project = [&](ZVec3 p, ImVec2 &out) {
                        float clip = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
                        if (clip < .01f)
                            return false;
                        out = {
                            origin.x + ((vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12]) / clip * .5f + .5f) *
                                           size.x,
                            origin.y + (.5f - (vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13]) / clip * .5f) *
                                           size.y};
                        return true;
                    };
                    auto *draw = ImGui::GetWindowDrawList();
                    draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
                    for (int i = -5; i <= 5; i++) {
                        ImVec2 a, b;
                        if (project(z_v3(i, 0, -5), a) && project(z_v3(i, 0, 5), b))
                            draw->AddLine(a, b, IM_COL32(120, 130, 145, 80));
                        if (project(z_v3(-5, 0, i), a) && project(z_v3(5, 0, i), b))
                            draw->AddLine(a, b, IM_COL32(120, 130, 145, 80));
                    }
                    draw->PopClipRect();
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Visual Script / Variables")) {
            graph(d);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndDisabled();
    ImGui::End();
}
void actor_editor_shutdown() { docs.clear(); }

bool actor_editor_focused() { return focused; }
void actor_editor_guard_quit() {
    bool dirty = false;
    for (auto &d : docs)
        dirty |= d->dirty;
    if (ed.want_quit && dirty) {
        ed.want_quit = false;
        quit_confirm = true;
    }
    if (quit_confirm)
        ImGui::OpenPopup("Unsaved Actor documents");
    if (ImGui::BeginPopupModal("Unsaved Actor documents", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Actor documents have unsaved changes.");
        if (ImGui::Button("Keep editing")) {
            quit_confirm = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard and Exit")) {
            quit_confirm = false;
            for (auto &d : docs)
                d->dirty = false;
            ed.want_quit = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

extern void editor_preferences_smoke();
extern void build_backend_smoke();
void actor_editor_smoke(int step) {
    auto require = [](bool ok, const char *name) {
        if (!ok) {
            Z_ERROR("Actor workspace smoke failed: %s", name);
            abort();
        }
        Z_INFO("Actor workspace smoke passed: %s", name);
    };
    if (step == 0) {
        int count = ed.scene.count;
        bool dirty = ed.dirty;
        actor_editor_open("Assets/Actors/Derived.zactor");
        require(!docs.empty() && ed.scene.count == count && ed.dirty == dirty,
                "double click opens isolated document without level mutation");
    }
    if (step == 1) {
        auto &d = *docs[active];
        int count = d.scene.count;
        z_scene_copy(&d.before, &d.scene);
        d.checkpoint();
        auto e = z_entity_create(&d.scene, "PreviewMesh", d.root);
        z_entity_add_mesh(z_entity_get(&d.scene, e), "primitive:cube");
        require(d.scene.count == count + 1, "add private component");
        ZScene redo{};
        z_scene_copy(&redo, &d.scene);
        z_scene_free(&d.scene);
        d.scene = d.undo.back();
        d.undo.pop_back();
        require(d.scene.count == count, "component undo");
        z_scene_free(&d.scene);
        d.scene = redo;
        require(d.scene.count == count + 1, "component redo");
        require(z_actor_class_save(&d.scene, d.root, d.path.c_str(), d.parent.c_str()), "save class");
        d.dirty = false;
    }
    if(step==3){ed.show_profiler=false;ed.show_editor_settings=false;ed.show_build=false;ImGui::SetWindowFocus("Actor Editor");}
    if (step == 2) {
        editor_preferences_smoke();build_backend_smoke();
        ed.show_profiler = true;
        ed.show_editor_settings = true;
        ed.show_build = true;
    }
}

bool actor_editor_documents_clean() {
    for (auto &d : docs)
        if (d->dirty)
            return false;
    return true;
}
