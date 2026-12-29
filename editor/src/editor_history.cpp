bool auxiliary_workspace_editing();
#include "editor.h"
#include "editor_history.h"
#include "command_history.h"
#include <memory>
#include <cstring>
namespace {
CommandHistory history;
int replay_requested = 0;
struct Documents {
    ZScene scene{};
    std::string scene_path;
    ZGraph graph{};
    ZAnimClip clip{};
    ZAnimController controller{};
    ZProjectSettings settings{};
    ZInputMap actions{};
    std::string settings_path;
    std::unique_ptr<ZTimeline> timeline;
    std::vector<unsigned char> material,authoring;
    bool graph_open, clip_open, ctrl_open, timeline_open;
    uint64_t selected = 0, workspace_id = 0;
    std::vector<uint64_t> multi;
    Documents() {
        workspace_id = editor_scenes_active();
        z_scene_copy(&scene, &ed.scene);
        scene_path = ed.scene_path;
        graph = ed.graph;
        graph.nodes = (ZGraphNode *)z_alloc(sizeof(ZGraphNode) * (size_t)graph.node_count);
        graph.links = (ZGraphLink *)z_alloc(sizeof(ZGraphLink) * (size_t)graph.link_count);
        if (graph.node_count)
            memcpy(graph.nodes, ed.graph.nodes, sizeof(ZGraphNode) * (size_t)graph.node_count);
        if (graph.link_count)
            memcpy(graph.links, ed.graph.links, sizeof(ZGraphLink) * (size_t)graph.link_count);
        graph.node_cap = graph.node_count;
        graph.link_cap = graph.link_count;
        clip = ed.clip;
        controller = ed.ctrl;
        settings = ed.settings;
        actions = ed.actions;
        settings_path = ed.settings_path;
        graph_open = ed.graph_open;
        clip_open = ed.clip_open;
        ctrl_open = ed.ctrl_open;
        timeline_open = ed.timeline_open;
        if (ed.timeline)
            timeline = std::make_unique<ZTimeline>(*ed.timeline);
        material = panel_material_capture();
        authoring = panel_authoring_capture();
        if (auto *d = z_entity_get(&ed.scene, ed.selected))
            selected = d->persistent_id;
        for (auto e : ed.multi)
            if (auto *d = z_entity_get(&ed.scene, e))
                multi.push_back(d->persistent_id);
    }
    ~Documents() {
        z_scene_free(&scene);
        z_graph_free(&graph);
    }
    size_t bytes() const {
        return sizeof(*this) + z_scene_memory_usage(&scene) + sizeof(ZGraphNode) * (size_t)graph.node_count +
               sizeof(ZGraphLink) * (size_t)graph.link_count + (timeline ? sizeof(ZTimeline) : 0) + material.size()+authoring.size();
    }
    void restore() const {
        editor_scenes_activate(workspace_id);
        ++ed.edit_revision;
        z_scene_copy(&ed.scene, &scene);
        ed.scene_path = scene_path;
        ed.selected = z_scene_find_id(&ed.scene, selected);
        ed.multi.clear();
        ed.multi_for=ed.selected;
        for (auto id : multi)
            if (auto e = z_scene_find_id(&ed.scene, id))
                ed.multi.push_back(e);
        z_graph_free(&ed.graph);
        ed.graph = graph;
        ed.graph.nodes = (ZGraphNode *)z_alloc(sizeof(ZGraphNode) * (size_t)graph.node_count);
        ed.graph.links = (ZGraphLink *)z_alloc(sizeof(ZGraphLink) * (size_t)graph.link_count);
        if (graph.node_count)
            memcpy(ed.graph.nodes, graph.nodes, sizeof(ZGraphNode) * (size_t)graph.node_count);
        if (graph.link_count)
            memcpy(ed.graph.links, graph.links, sizeof(ZGraphLink) * (size_t)graph.link_count);
        ed.clip = clip;
        ed.ctrl = controller;
        ed.settings = settings;
        ed.actions = actions;
        ed.settings_path = settings_path;
        ed.settings_dirty = ed.actions_dirty = true;
        if (timeline) {
            if (!ed.timeline)
                ed.timeline = (ZTimeline *)z_alloc(sizeof(ZTimeline));
            *ed.timeline = *timeline;
        }
        ed.graph_open = graph_open;
        ed.clip_open = clip_open;
        ed.ctrl_open = ctrl_open;
        ed.timeline_open = timeline_open;
        ed.dirty = true;
        ed.graph_dirty = graph_open;
        ed.clip_dirty = clip_open;
        ed.ctrl_dirty = ctrl_open;
        ed.timeline_dirty = timeline_open;
        panel_material_restore(material);
        panel_authoring_restore(authoring);
        z_scene_copy(&ed.baseline, &ed.scene);
        ed.edit_pending = false;
    }
};
std::shared_ptr<Documents> before, external_before;
bool scene_changed(const ZScene &a, const ZScene &b) {
    if (a.count != b.count || a.next_persistent_id != b.next_persistent_id || a.root_first != b.root_first)
        return true;
    if (memcmp(&a.lighting3d, &b.lighting3d, sizeof a.lighting3d) ||
        memcmp(&a.render_settings, &b.render_settings, sizeof a.render_settings) ||
        strcmp(a.render_pipeline, b.render_pipeline) || strcmp(a.scene_script,b.scene_script))
        return true;
    for (int i = 0; i < a.count; ++i) {
        auto x = a.slots[i], y = b.slots[i];
        auto *xt = x.tilemap.tiles, *yt = y.tilemap.tiles;
        x.tilemap.tiles = y.tilemap.tiles = nullptr;
        if (memcmp(&x, &y, sizeof x))
            return true;
        if (bool(xt) != bool(yt))
            return true;
        if (xt && yt && memcmp(xt, yt, sizeof(int16_t) * (size_t)x.tilemap.width * (size_t)x.tilemap.height))
            return true;
    }
    return false;
}
bool different(const Documents &a, const Documents &b) {
    // Opening/switching a document is navigation, not an editing command.
    if (a.scene_path != b.scene_path || strcmp(a.graph.path, b.graph.path) || strcmp(a.clip.path, b.clip.path) ||
        strcmp(a.controller.path, b.controller.path))
        return false;
    if (memcmp(&a.settings, &b.settings, sizeof a.settings) || memcmp(&a.actions, &b.actions, sizeof a.actions) ||
        (ed.edit_pending && scene_changed(a.scene, b.scene)) || memcmp(&a.clip, &b.clip, sizeof a.clip) ||
        memcmp(&a.controller, &b.controller, sizeof a.controller) || a.material != b.material || a.authoring != b.authoring)
        return true;
    if (a.graph.node_count != b.graph.node_count || a.graph.link_count != b.graph.link_count ||
        strcmp(a.graph.parent,b.graph.parent) || a.graph.var_count != b.graph.var_count || a.graph.next_id != b.graph.next_id ||
        memcmp(a.graph.vars, b.graph.vars, sizeof a.graph.vars))
        return true;
    if (a.graph.node_count && memcmp(a.graph.nodes, b.graph.nodes, sizeof(ZGraphNode) * (size_t)a.graph.node_count))
        return true;
    if (a.graph.link_count && memcmp(a.graph.links, b.graph.links, sizeof(ZGraphLink) * (size_t)a.graph.link_count))
        return true;
    return a.timeline && b.timeline && !strcmp(a.timeline->path, b.timeline->path) &&
           memcmp(a.timeline.get(), b.timeline.get(), sizeof(ZTimeline));
}
} // namespace
void ed_history_begin_frame() {
    if (replay_requested) {
        before.reset();
        if (replay_requested < 0)
            history.undo();
        else
            history.redo();
        replay_requested = 0;
    }
    if (!before && ed.play == PlayState::Edit && !ed.timeline_preview)
        before = std::make_shared<Documents>();
}
void ed_history_reset() {
    if (!external_before) {
        history.clear();
        replay_requested = 0;
    }
    before.reset();
}
void ed_history_commit() {
    if (!before || ed.play != PlayState::Edit || ed.timeline_preview) {
        before.reset();
        return;
    }
    if (auxiliary_workspace_editing() || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0))
        return;
    auto after = std::make_shared<Documents>();
    if (different(*before, *after)) {
        auto previous = before;
        history.push({"Edit documents", previous->bytes() + after->bytes(), [previous, after](bool forward) {
                          (forward ? after : previous)->restore();
                          return true;
                      }});
    }
    before.reset();
}
bool ed_history_can_undo() { return history.can_undo(); }
bool ed_history_can_redo() { return history.can_redo(); }
void ed_history_undo() { replay_requested = -1; }
void ed_history_redo() { replay_requested = 1; }

void ed_history_record(const std::string &label, size_t bytes, std::function<bool(bool)> replay) {
    before.reset();
    history.push({label, bytes, std::move(replay)});
}

void ed_history_external_begin() {
    before.reset();
    external_before = std::make_shared<Documents>();
}
void ed_history_external_cancel() { external_before.reset(); }
void ed_history_external_end(const std::string &label, size_t bytes, std::function<bool(bool)> replay) {
    if (!external_before)
        return;
    auto previous = external_before, after = std::make_shared<Documents>();
    external_before.reset();
    history.push({label, bytes + previous->bytes() + after->bytes(), [previous, after, replay](bool forward) {
                      // Preserve this command list while the content layer reloads clean documents/caches.
                      external_before = previous;
                      bool ok = replay(forward);
                      external_before.reset();
                      if (ok)
                          (forward ? after : previous)->restore();
                      return ok;
                  }});
}
