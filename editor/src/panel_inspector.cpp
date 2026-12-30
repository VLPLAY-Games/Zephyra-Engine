// Inspector panel: name/active, transform and component editors.
#include "editor.h"
#include "value_widget.h"
#include "zephyra/nav_poly.h"

#include <algorithm>
#include <filesystem>

static bool begin_row(const char *label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(ed_text(label));
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
    return true;
}

// Unity-style vector row: coloured axis buttons reset the component to `reset`.
static bool vec2_row(const char *label, float *v, float speed, float reset, const char *fmt = "%.3f") {
    begin_row(label);
    ImGui::PushID(label);
    bool changed = false;
    float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const char *axes[2] = {"X", "Y"};
    ImVec4 cols[2] = {ImVec4(0.75f, 0.25f, 0.25f, 1), ImVec4(0.35f, 0.65f, 0.25f, 1)};
    for (int i = 0; i < 2; i++) {
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Button, cols[i]);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(cols[i].x + 0.1f, cols[i].y + 0.1f, cols[i].z + 0.1f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, cols[i]);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, ImGui::GetStyle().FramePadding.y));
        if (ImGui::Button(axes[i])) { v[i] = reset; changed = true; }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::SameLine(0, 2);
        ImGui::SetNextItemWidth(w - ImGui::GetItemRectSize().x - 2);
        changed |= ImGui::DragFloat("##v", &v[i], speed, 0, 0, fmt);
        if (i == 0) ImGui::SameLine();
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

static const ZEntityData *g_insp = nullptr;   // entity being inspected (for override markers)

static bool component_header(const char *label, bool *removed, Icon icon, uint32_t ovr_bit = 0) {
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.17f, 0.18f, 0.2f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 5));
    bool open = ImGui::CollapsingHeader("##hdr", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_Framed);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float cy = (mn.y + mx.y) * 0.5f;
    draw_icon(dl, icon, ImVec2(mn.x + 34, cy), 13, IM_COL32(150, 190, 255, 255));
    dl->AddText(ImVec2(mn.x + 48, cy - ImGui::GetFontSize() * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), ed_text(label));
    bool ovr = g_insp && ovr_bit && (g_insp->override_mask & ovr_bit);
    if (ovr) {   // orange bar: this part differs from the prefab
        dl->AddRectFilled(ImVec2(mn.x, mn.y), ImVec2(mn.x + 3, mx.y), IM_COL32(255, 170, 60, 255));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",ed_text("Overridden: differs from the prefab (right-click to revert)"));
    }
    if (removed || ovr) {
        if (ImGui::BeginPopupContextItem("##ctx")) {
            if (ovr && ImGui::MenuItem(ed_label("Revert to Prefab"))) { if (z_prefab_revert_part(&ed.scene, ed.selected, ovr_bit)) ed_mark_edited(); }
            bool inherited=z_actor_inherited(&ed.scene,ed.selected,ovr_bit);
            if (removed && ImGui::MenuItem(ed_label(inherited?"Inherited: remove in base class":"Remove Component"),nullptr,false,!inherited)) *removed = true;
            ImGui::EndPopup();
        }
    }
    ImGui::PopID();
    return open;
}

static bool begin_props(const char *id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings)) return false;
    ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthFixed, ImGui::GetContentRegionAvail().x * 0.34f);
    ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

static bool sprite_asset_row(const char *label,char *path,size_t capacity) {
    begin_row(label);ImGui::PushID(label);bool changed=ImGui::InputText("##path",path,capacity);
    if(ImGui::BeginDragDropTarget()) {
        if(const ImGuiPayload *p=ImGui::AcceptDragDropPayload("ASSET_PATH")){snprintf(path,capacity,"%s",(const char*)p->Data);changed=true;}
        ImGui::EndDragDropTarget();
    }
    ImGui::PopID();return changed;
}

static void texture_picker(ZSprite *sp) {
    begin_row("Texture");
    const ZTexture *t = z_texture_cache_get(sp->texture);
    ImVec2 box(54, 54);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + box.x, p.y + box.y), IM_COL32(40, 42, 46, 255), 4);
    if (t) {
        float s = fminf(box.x / (float)t->width, box.y / (float)t->height);
        ImVec2 sz((float)t->width * s, (float)t->height * s);
        ImVec2 o(p.x + (box.x - sz.x) * 0.5f, p.y + (box.y - sz.y) * 0.5f);
        dl->AddImage(tex_id(*t), o, ImVec2(o.x + sz.x, o.y + sz.y));
    } else {
        draw_icon(dl, Icon::Image, ImVec2(p.x + box.x * 0.5f, p.y + box.y * 0.5f), 22, IM_COL32(110, 112, 118, 255));
    }
    ImGui::InvisibleButton("##tex", box);
    if (ImGui::IsItemClicked(0)) ImGui::OpenPopup("##pick");
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            const char *path = (const char *)pl->Data;
            if (icon_for_path(path, false) == Icon::Image) {
                snprintf(sp->texture, sizeof sp->texture, "%s", path);
                ed_mark_edited();
            }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::SameLine();
    ImGui::BeginGroup();
    std::string name = sp->texture[0] ? std::filesystem::path(sp->texture).filename().string() : "None (white)";
    ImGui::TextUnformatted(name.c_str());
    if (t) ImGui::TextDisabled(ed_text("%d x %d"), t->width, t->height);
    else if (sp->texture[0]) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Missing file");
    if (ImGui::SmallButton(ed_label("Select"))) ImGui::OpenPopup("##pick");
    ImGui::SameLine();
    if (ImGui::SmallButton(ed_label("Clear"))) { sp->texture[0] = 0; ed_mark_edited(); }
    ImGui::EndGroup();

    ed_rescan_assets(false);
    ImGui::SetNextWindowSize(ImVec2(300, 340), ImGuiCond_Appearing);
    if (ImGui::BeginPopup("##pick")) {
        for (const std::string &a : ed.image_assets) {
            ImGui::PushID(a.c_str());
            const ZTexture *th = z_texture_cache_get(a.c_str());
            if (ImGui::Selectable("##s", a == sp->texture, 0, ImVec2(0, 34))) {
                snprintf(sp->texture, sizeof sp->texture, "%s", a.c_str());
                ed_mark_edited();
                ImGui::CloseCurrentPopup();
            }
            ImVec2 mn = ImGui::GetItemRectMin();
            if (th) ImGui::GetWindowDrawList()->AddImage(tex_id(*th), ImVec2(mn.x + 2, mn.y + 1), ImVec2(mn.x + 32, mn.y + 31));
            ImGui::GetWindowDrawList()->AddText(ImVec2(mn.x + 42, mn.y + 9), ImGui::GetColorU32(ImGuiCol_Text), a.c_str());
            ImGui::PopID();
        }
        if (ed.image_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No images in Assets/"));
        ImGui::EndPopup();
    }
    ImGui::Dummy(ImVec2(0, 2));
}

// Multi-edit assigns only the field the user changes; mixed values never overwrite peers on selection.
static bool multi_inspector() {
    auto entities = ed_selection();
    std::vector<ZEntityData *> values;
    for (auto e : entities) if (auto *d = z_entity_get(&ed.scene,e); d && !(d->mask & Z_COMP_FOLDER)) values.push_back(d);
    if (values.size() < 2) return false;
    ImGui::Text(ed_text("%zu selected objects"), values.size());
    auto field = [&](const char *label, auto address, float step) {
        float value = *address(values[0]); bool mixed=false;
        for (auto *d : values) mixed |= *address(d) != value;
        if (mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
        if (ImGui::DragFloat(label,&value,step,0,0,"%.3f")) {
            for (auto *d : values) *address(d)=value;
            ed_mark_edited();
        }
        if (mixed && ImGui::IsItemHovered()) ImGui::SetTooltip("%s",ed_text("Mixed values"));
        if (mixed) ImGui::PopItemFlag();
    };
    bool active=values[0]->active,mixed=false;
    for(auto *d:values) mixed|=d->active!=active;
    if(mixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
    if(ImGui::Checkbox(ed_label("Active"),&active)) { for(auto *d:values)d->active=active; ed_mark_edited(); }
    if(mixed)ImGui::PopItemFlag();
    if(ImGui::CollapsingHeader(ed_label("Transform"),ImGuiTreeNodeFlags_DefaultOpen)) {
        field("Position X",[](ZEntityData*d){return &d->transform.position.x;},.02f);
        field("Position Y",[](ZEntityData*d){return &d->transform.position.y;},.02f);
        field("Position Z",[](ZEntityData*d){return &d->transform.z;},.02f);
        field("Rotation X",[](ZEntityData*d){return &d->transform.rot_x;},.5f);
        field("Rotation Y",[](ZEntityData*d){return &d->transform.rot_y;},.5f);
        field("Rotation Z",[](ZEntityData*d){return &d->transform.rotation;},.5f);
        field("Scale X",[](ZEntityData*d){return &d->transform.scale.x;},.01f);
        field("Scale Y",[](ZEntityData*d){return &d->transform.scale.y;},.01f);
        field("Scale Z",[](ZEntityData*d){return &d->transform.scale_z;},.01f);
    }
    uint32_t common=~0u; for(auto*d:values)common&=d->mask;
    if(common&Z_COMP_MESH) {
        field("Metallic",[](ZEntityData*d){return &d->mesh.metallic;},.01f);
        field("Roughness",[](ZEntityData*d){return &d->mesh.roughness;},.01f);
    }
    ImGui::TextDisabled(ed_text("Shared components: 0x%08x"),common);
    return true;
}

void panel_inspector() {
    if (!ed.show_inspector) return;
    if (!ImGui::Begin(ed_label("Inspector"), &ed.show_inspector)) { ImGui::End(); return; }

    if (multi_inspector()) { ImGui::End(); return; }
    ZEntityData *d = z_entity_get(&ed.scene, ed.selected);
    if (!d) {
        ImVec2 sz = ImGui::GetContentRegionAvail();
        const char *msg = ed_text("Select an entity to inspect it");
        ImGui::SetCursorPos(ImVec2((ImGui::GetWindowWidth() - ImGui::CalcTextSize(msg).x) * 0.5f, sz.y * 0.4f));
        ImGui::TextDisabled(ed_text("%s"), msg);
        ImGui::End();
        return;
    }

    // Header: active toggle + name.
    ImGui::Checkbox("##active", &d->active);
    if (ImGui::IsItemEdited()) ed_mark_edited();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##name", d->name, sizeof d->name);
    if (ImGui::IsItemEdited()) ed_mark_edited();
    ImGui::TextDisabled(ed_text("ID %llu"), (unsigned long long)d->persistent_id);
    if (d->mask & Z_COMP_FOLDER) {
        ImGui::TextWrapped(ed_text("%s"),ed_text("Hierarchy folder. Drag objects or folders here to organize the scene. Moving items preserves their world transforms."));
        ImGui::End();
        return;
    }
    g_insp = d;
    ZEntity inst_root = z_prefab_root_of(&ed.scene, ed.selected);
    if (inst_root) {
        const ZEntityData *rd = z_entity_get_const(&ed.scene, inst_root);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.7f, 1.0f, 1));
        ImGui::Text(ed_text("%s: %s"), inst_root == ed.selected ? "Prefab" : "Part of prefab", std::filesystem::path(rd->prefab).filename().string().c_str());
        ImGui::PopStyleColor();
        if (d->override_mask & ~(uint32_t)Z_OVR_TRANSFORM) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.67f, 0.24f, 1), "(overridden)"); }
        if (ImGui::SmallButton(ed_label("Apply"))) ed_apply_prefab(ed.selected);
        ImGui::SameLine();
        if (ImGui::SmallButton(ed_label("Revert"))) { ed_revert_prefab(ed.selected); ImGui::End(); return; }
        ImGui::SameLine();
        if (ImGui::SmallButton(ed_label("Unpack"))) ed_unpack_prefab(ed.selected);
        ImGui::SameLine();
        if (ImGui::SmallButton(ed_label("Select Asset"))) { ed.content_dir = std::filesystem::path(d->prefab).parent_path().generic_string(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",ed_text("Apply writes this object to the prefab and updates all other instances in the scene.\nRevert reloads it from the prefab file."));
    }
    ImGui::Spacing();

    // Transform
    if (component_header("Transform", nullptr, Icon::Move, Z_OVR_TRANSFORM) && begin_props("##transform")) {
        ZTransform &t = d->transform;
        bool three = ed.view3d || t.z != 0 || t.rot_x != 0 || t.rot_y != 0 || (t.scale_z != 1 && t.scale_z != 0) || (d->mask & (Z_COMP_MESH | Z_COMP_LIGHT)) || ((d->mask & Z_COMP_CAMERA) && d->camera.perspective);
        if (three) {
            float pos[3] = {t.position.x, t.position.y, t.z}, rot[3] = {t.rot_x, t.rot_y, t.rotation}, sc[3] = {t.scale.x, t.scale.y, t.scale_z};
            begin_row("Position");
            if (ImGui::DragFloat3("##pos3", pos, 0.02f)) { t.position = {pos[0], pos[1]}; t.z = pos[2]; ed_mark_edited(); }
            begin_row("Rotation");
            if (ImGui::DragFloat3("##rot3", rot, 0.5f, 0, 0, "%.1f")) { t.rot_x = rot[0]; t.rot_y = rot[1]; t.rotation = rot[2]; ed_mark_edited(); }
            begin_row("Scale");
            if (ImGui::DragFloat3("##sc3", sc, 0.01f)) { t.scale = {sc[0], sc[1]}; t.scale_z = sc[2]; ed_mark_edited(); }
        } else {
            if (vec2_row("Position", &t.position.x, 0.02f, 0)) ed_mark_edited();
            begin_row("Rotation");
            if (ImGui::DragFloat("##rot", &t.rotation, 0.5f, 0, 0, "%.2f deg")) ed_mark_edited();
            if (vec2_row("Scale", &t.scale.x, 0.01f, 1)) ed_mark_edited();
        }
        ImGui::EndTable();
    }

    bool remove_sprite = false, remove_camera = false, remove_mesh = false;
    if (d->mask & Z_COMP_MESH) {
        if (component_header("Mesh Renderer", &remove_mesh, Icon::Sprite, Z_COMP_MESH) && begin_props("##mesh")) {
            ZMeshRenderer &m = d->mesh;
            begin_row("Material Asset");
            ed_rescan_assets(false);
            if(ImGui::BeginCombo("##materialasset",m.material[0]?m.material:"Inline PBR")) {
                if(ImGui::Selectable(ed_label("Inline PBR"),!m.material[0])) { m.material[0]=0; ed_mark_edited(); }
                for(const auto &path:ed.material_assets) if(ImGui::Selectable(path.c_str(),path==m.material)) { snprintf(m.material,256,"%s",path.c_str()); ed_mark_edited(); }
                ImGui::EndCombo();
            }
            if(ImGui::BeginDragDropTarget()) {
                if(const ImGuiPayload *pl=ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    std::string path=(const char *)pl->Data; if(std::filesystem::path(path).extension()==".zmat") { snprintf(m.material,256,"%s",path.c_str()); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            if(m.material[0]) {
                begin_row("Edit Material"); if(ImGui::Button(ed_label("Open Material / Shader Graph"))) ed_open_material(m.material);
                const char *error=z_render3d_material_error(m.material); if(error[0]) ImGui::TextWrapped(ed_text("%s"),error);
                if(ImGui::TreeNode(ed_label("Per-Renderer Parameters"))) {
                    ZMaterial asset; ZMaterialSource source={}; char diagnostic[Z_MATERIAL_ERROR]={0};
                    if(z_material_load(&asset,m.material,diagnostic)&&z_material_source_load(&asset,&source,diagnostic)) for(int i=0;i<16;i++) {
                        ImGui::PushID(i); bool enabled=(m.material_overrides&(1u<<i))!=0;
                        std::string label=source.names[i][0]?source.names[i]:"Parameter "+std::to_string(i);
                        if(ImGui::Checkbox(label.c_str(),&enabled)) { if(enabled) { m.material_overrides|=1u<<i; memcpy(m.material_parameters[i],(asset.parameter_overrides&(1u<<i))?asset.parameters[i]:source.defaults[i],sizeof m.material_parameters[i]); } else m.material_overrides&=~(1u<<i); ed_mark_edited(); }
                        if(enabled&&ImGui::DragFloat4("##value",m.material_parameters[i],0.01f)) ed_mark_edited();
                        ImGui::PopID();
                    }
                    if(diagnostic[0]) ImGui::TextWrapped(ed_text("%s"),diagnostic);
                    z_material_source_free(&source); ImGui::TreePop();
                }
            }
            begin_row(ed_text("Static Batching")); if(ImGui::Checkbox("##staticbatch",&m.static_batch)) ed_mark_edited();
            begin_row("Scene Optimization");
            if(ImGui::TreeNode(ed_label("Culling / LOD / Vegetation"))) {
                ZSceneOptimization &o=m.optimization;
                if(ImGui::Checkbox(ed_label("Disable Frustum Culling"),&o.disable_frustum))ed_mark_edited();
                if(ImGui::Checkbox(ed_label("GPU Occlusion Queries"),&o.occlusion))ed_mark_edited();
                ImGui::TextDisabled(ed_text("%s"),ed_text("Occlusion requires the depth prepass."));
                if(ImGui::DragFloat(ed_label("Max Distance (0 = unlimited)"),&o.max_distance,1,0,100000))ed_mark_edited();
                for(int l=0;l<Z_SCENE_LODS;l++) {
                    ImGui::PushID(l);ImGui::Text(ed_text("LOD %d (OBJ / primitive)"),l+1);
                    if(ImGui::InputText(ed_label("Mesh"),o.lod_mesh[l],256))ed_mark_edited();
                    if(ImGui::DragFloat(ed_label("Distance"),&o.lod_distance[l],1,0,100000))ed_mark_edited();
                    ImGui::PopID();
                }
                if(ImGui::InputText(ed_label("Impostor RGBA"),o.impostor,256))ed_mark_edited();
                if(ImGui::DragFloat(ed_label("Impostor Distance"),&o.impostor_distance,1,0,100000))ed_mark_edited();
                if(ImGui::DragFloat(ed_label("Impostor Width (0 = auto)"),&o.impostor_width,.1f,0,10000))ed_mark_edited();
                if(ImGui::DragFloat(ed_label("Impostor Height (0 = auto)"),&o.impostor_height,.1f,0,10000))ed_mark_edited();
                ImGui::TextDisabled(ed_text("%s"),ed_text("Upright baked image; distant impostors cast no shadows."));
                if(ImGui::DragInt(ed_label("Vegetation Instances"),&o.vegetation_count,1,0,Z_VEGETATION_MAX))ed_mark_edited();
                if(ImGui::InputScalar(ed_label("Placement Seed"),ImGuiDataType_U32,&o.vegetation_seed))ed_mark_edited();
                if(ImGui::DragFloat2(ed_label("Local XZ Area"),&o.vegetation_area.x,.5f,0,100000))ed_mark_edited();
                if(ImGui::DragFloat(ed_label("Scale Min (0 = 1)"),&o.vegetation_scale_min,.01f,0,100))ed_mark_edited();
                if(ImGui::DragFloat(ed_label("Scale Max (0 = min)"),&o.vegetation_scale_max,.01f,0,100))ed_mark_edited();
                ImGui::TextDisabled(ed_text("%s"),ed_text("Rigid OBJ / primitives; enable SRP Instancing."));
                if(ImGui::Checkbox(ed_label("Stream External Textures"),&o.stream_textures))ed_mark_edited();
                ZTextureStreamStats ts=z_texture_stream_stats();
                ImGui::Text(ed_text("Streaming: %.1f / %.1f MiB, %d pending"),ts.resident_bytes/1048576.0,ts.budget_bytes/1048576.0,ts.pending);
                int budget_mib=(int)(ts.budget_bytes/1048576);
                if(ImGui::DragInt(ed_label("Runtime Texture Budget (MiB)"),&budget_mib,16,32,4096))z_texture_stream_budget((size_t)std::max(32,budget_mib)*1048576);
                if(ImGui::Button(ed_label("Reload Streamed Textures")))z_texture_stream_clear();
                ImGui::TreePop();
            }


            begin_row("Mesh");
            if (ImGui::BeginCombo("##meshsel", m.mesh)) {
                for (int i = 0; i < z_mesh_primitive_count(); i++) {
                    std::string key = std::string("primitive:") + z_mesh_primitive_name(i);
                    if (ImGui::Selectable(key.c_str(), key == m.mesh)) { snprintf(m.mesh, sizeof m.mesh, "%s", key.c_str()); ed_mark_edited(); }
                }
                ed_rescan_assets(false);
                for (auto &a : ed.model_assets) if (ImGui::Selectable(a.c_str(), a == m.mesh)) { snprintf(m.mesh, sizeof m.mesh, "%s", a.c_str()); ed_mark_edited(); }
                ImGui::EndCombo();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    std::string path = (const char *)pl->Data;
                    if (z_model_is_path(path.c_str()) || (path.size() > 4 && path.compare(path.size() - 4, 4, ".obj") == 0)) { snprintf(m.mesh, sizeof m.mesh, "%s", path.c_str()); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            auto tex_row = [&](const char *label, char *buf, const char *id) {
                begin_row(label);
                std::string nm = buf[0] ? std::filesystem::path(buf).filename().string() : "None";
                if (ImGui::Button((nm + std::string("##") + id).c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup(id);
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        if (icon_for_path((const char *)pl->Data, false) == Icon::Image) { snprintf(buf, 256, "%s", (const char *)pl->Data); ed_mark_edited(); }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::BeginPopup(id)) {
                    if (ImGui::Selectable(ed_label("None"))) { buf[0] = 0; ed_mark_edited(); }
                    for (auto &a : ed.image_assets) if (ImGui::Selectable(a.c_str(), a == buf)) { snprintf(buf, 256, "%s", a.c_str()); ed_mark_edited(); }
                    ImGui::EndPopup();
                }
            };
            if (z_model_is_path(m.mesh)) {
                const ZModel *md = z_model_get(m.mesh);
                begin_row("3D Controller");
                if (ImGui::InputText("##a3ctrl", m.animator3d.controller, sizeof m.animator3d.controller)) {
                    z_anim3d_cache_clear();
                    ed_mark_edited();
                }
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        snprintf(m.animator3d.controller, 256, "%s", (const char *)pl->Data);
                        z_anim3d_cache_clear();
                        ed_mark_edited();
                    }
                    ImGui::EndDragDropTarget();
                }
                if (m.animator3d.controller[0]) {
                    begin_row("Controller paused");
                    if (ImGui::Checkbox("##a3pause", &m.animator3d.paused))
                        ed_mark_edited();
                    begin_row("Root motion");
                    if (ed_combo("##a3root", &m.animator3d.root_mode,
                                     "In place\0Extract for controller\0Apply to entity\0"))
                        ed_mark_edited();
                    const ZAnim3DAsset *a = z_anim3d_asset_get(m.animator3d.controller);
                    if (a)
                        for (int p = 0; p < a->parameter_count; p++) {
                            begin_row(a->parameters[p]);
                            ImGui::PushID(p);
                            float value = (m.animator3d.parameter_overrides & (1u << p))
                                              ? m.animator3d.parameters[p]
                                              : a->defaults[p];
                            if (ImGui::DragFloat("##a3param", &value, .01f)) {
                                m.animator3d.parameters[p] = value;
                                m.animator3d.parameter_overrides |= 1u << p;
                                ed_mark_edited();
                            }
                            ImGui::PopID();
                        }
                    if (a)
                        for (int k = 0; k < a->ik_count; k++) {
                            ImGui::PushID(k + 100);
                            begin_row("IK weight");
                            if (ImGui::SliderFloat("##a3ikw", &m.animator3d.ik_weights[k], 0, 1))
                                ed_mark_edited();
                            begin_row("IK target (model)");
                            if (ImGui::DragFloat3("##a3ikt", &m.animator3d.ik_targets[k].x, .01f))
                                ed_mark_edited();
                            begin_row("IK pole (model)");
                            if (ImGui::DragFloat3("##a3ikp", &m.animator3d.ik_poles[k].x, .01f))
                                ed_mark_edited();
                            ImGui::PopID();
                        }
                }
                begin_row("Animation");
                if (ImGui::BeginCombo("##manim", m.anim[0] ? m.anim : "(bind pose)")) {
                    if (ImGui::Selectable(ed_label("(bind pose)"), !m.anim[0])) { m.anim[0] = 0; ed_mark_edited(); }
                    for (int i = 0; md && i < md->anim_count; i++) if (ImGui::Selectable(md->anims[i].name, !strcmp(md->anims[i].name, m.anim))) { snprintf(m.anim, sizeof m.anim, "%s", md->anims[i].name); m.anim_time = 0; ed_mark_edited(); }
                    ImGui::EndCombo();
                }
                if (m.anim[0]) {
                    begin_row("  Playing / Loop");
                    if (ImGui::Checkbox("##mapl", &m.anim_playing)) ed_mark_edited();
                    ImGui::SameLine();
                    if (ImGui::Checkbox("##mal", &m.anim_loop)) ed_mark_edited();
                    begin_row("  Speed");
                    if (ImGui::DragFloat("##masp", &m.anim_speed, 0.02f, -4, 4)) ed_mark_edited();
                }
            }
            tex_row("Albedo Texture", m.texture, "##alb");
            tex_row("Normal Map", m.normal_map, "##nrm");
            begin_row("Color");
            if (ImGui::ColorEdit4("##mcol", &m.color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            ImGui::BeginDisabled(m.material[0]!=0);
            begin_row("Metallic");
            if (ImGui::SliderFloat("##mmet", &m.metallic, 0, 1)) ed_mark_edited();
            begin_row("Roughness");
            if (ImGui::SliderFloat("##mrou", &m.roughness, 0, 1)) ed_mark_edited();
            ImGui::EndDisabled();
            begin_row("Emission");
            if (ImGui::ColorEdit3("##memi", &m.emissive.r)) ed_mark_edited();
            begin_row("Emission Strength");
            if (ImGui::DragFloat("##memk", &m.emissive.a, 0.02f, 0, 50)) ed_mark_edited();
            begin_row("UV Tiling");
            if (ImGui::DragFloat2("##muv", &m.uv_scale.x, 0.02f, 0.01f, 1000)) ed_mark_edited();
            begin_row("Cast Shadows");
            if (ImGui::Checkbox("##mcs", &m.cast_shadow)) ed_mark_edited();
            begin_row("Receive Shadows");
            if (ImGui::Checkbox("##mrs", &m.receive_shadow)) ed_mark_edited();
            begin_row("Double Sided");
            if (ImGui::Checkbox("##mds", &m.double_sided)) ed_mark_edited();
            begin_row("Unlit");
            if (ImGui::Checkbox("##mun", &m.unlit)) ed_mark_edited();
            begin_row("Baked Lightmap");
            if (ImGui::InputText("##mlmap", m.lightmap, sizeof m.lightmap)) { ed_mark_edited(); z_render3d_invalidate_lighting(); }
            begin_row("Bake Quality");
            static int lightmap_size = 256, lightmap_samples = 128;
            ImGui::InputInt(ed_label("Atlas Size"), &lightmap_size); ImGui::InputInt(ed_label("Samples"), &lightmap_samples);
            lightmap_samples = std::clamp(lightmap_samples, 16, 4096);
            const bool can_bake = !m.anim[0] && !m.anim_playing && m.color.a >= 0.99f && (!(d->mask & Z_COMP_BODY3D) || d->body3d.type == Z_BODY_STATIC);
            ImGui::BeginDisabled(!can_bake);
            static std::string bake_result;
            if (ImGui::Button(ed_label("Bake Lightmap"), ImVec2(-FLT_MIN, 0))) {
                ZLightingBakeOptions options; z_lighting_bake_defaults(&options); options.atlas_size = lightmap_size; options.samples = lightmap_samples;
                std::string path = m.lightmap[0] ? m.lightmap : "Assets/Lighting/mesh_" + std::to_string(ed.selected) + ".zlm";
                std::error_code error; auto parent = std::filesystem::path(path).parent_path();
                if (!parent.empty()) std::filesystem::create_directories(parent, error);
                if (!error && z_lighting_bake_lightmap(&ed.scene, ed.selected, path.c_str(), &options)) {
                    bake_result = "Baked. Save the scene to keep the lightmap assignment."; ed_mark_edited(); z_render3d_invalidate_lighting();
                } else bake_result = "Bake failed. Use a power-of-two atlas (32..2048); increase its size for dense meshes. Check the log.";
            }
            ImGui::EndDisabled();
            if (!bake_result.empty()) ImGui::TextWrapped(ed_text("%s"), bake_result.c_str());
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_SPRITE) {
        if (component_header("Sprite Renderer", &remove_sprite, Icon::Sprite, Z_COMP_SPRITE) && begin_props("##sprite")) {
            ZSprite &sp = d->sprite;
            ImGui::TableNextRow();  // texture picker spans its own row
            ImGui::TableSetColumnIndex(0);
            ImGui::TableSetColumnIndex(1);
            ImGui::PushID("tex");
            texture_picker(&sp);
            ImGui::PopID();
            begin_row("Color");
            if (ImGui::ColorEdit4("##col", &sp.color.r, ImGuiColorEditFlags_AlphaPreviewHalf | ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            if (vec2_row("Size", &sp.size.x, 0.02f, 0)) ed_mark_edited();
            begin_row("Normal Map");
            {
                std::string nn = sp.normal_map[0] ? std::filesystem::path(sp.normal_map).filename().string() : "None";
                if (ImGui::Button(nn.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##nmap");
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        const char *path = (const char *)pl->Data;
                        if (icon_for_path(path, false) == Icon::Image) { snprintf(sp.normal_map, sizeof sp.normal_map, "%s", path); ed_mark_edited(); }
                    }
                    ImGui::EndDragDropTarget();
                }
                ed_rescan_assets(false);
                if (ImGui::BeginPopup("##nmap")) {
                    if (ImGui::Selectable(ed_label("None"))) { sp.normal_map[0] = 0; ed_mark_edited(); }
                    for (auto &a : ed.image_assets) if (ImGui::Selectable(a.c_str(), a == sp.normal_map)) { snprintf(sp.normal_map, sizeof sp.normal_map, "%s", a.c_str()); ed_mark_edited(); }
                    ImGui::EndPopup();
                }
            }
            ZSprite2D &a=sp.advanced;
            if(sprite_asset_row("Atlas (.zatlas)",a.atlas,sizeof a.atlas))ed_mark_edited();
            const ZSpriteAtlas *atlas=z_sprite_atlas_get(a.atlas);
            begin_row("Atlas Region");
            if(atlas) {
                if(ImGui::BeginCombo("##region",a.region)) {
                    for(int i=0;i<atlas->count;i++)if(ImGui::Selectable(atlas->regions[i].name,!strcmp(a.region,atlas->regions[i].name))){snprintf(a.region,sizeof a.region,"%s",atlas->regions[i].name);ed_mark_edited();}
                    ImGui::EndCombo();
                }
            } else if(ImGui::InputText("##region",a.region,sizeof a.region))ed_mark_edited();
            begin_row("9-Slice L/R/T/B");
            float borders[4]={a.slice.left,a.slice.right,a.slice.top,a.slice.bottom};
            if(ImGui::DragFloat4("##slice",borders,.25f,0,4096,"%.1f px")){a.slice={borders[0],borders[1],borders[2],borders[3]};ed_mark_edited();}
            if(sprite_asset_row("Skeleton (.zskel2d)",a.skeleton,sizeof a.skeleton))ed_mark_edited();
            if(a.skeleton[0]) {
                const ZSkeleton2D *rig=z_skeleton2d_get(a.skeleton);
                begin_row(ed_text("Animation Clip"));
                if(rig&&ImGui::BeginCombo("##rigclip",a.clip[0]?a.clip:"Bind pose")) {
                    if(ImGui::Selectable(ed_label("Bind pose"),!a.clip[0])){z_sprite2d_play(&a,"",.2f);ed_mark_edited();}
                    for(int i=0;i<rig->clip_count;i++)if(ImGui::Selectable(rig->clips[i].name,!strcmp(a.clip,rig->clips[i].name))){z_sprite2d_play(&a,rig->clips[i].name,.2f);ed_mark_edited();}
                    ImGui::EndCombo();
                }
                begin_row("Skin");if(ImGui::InputText("##rigskin",a.skin,sizeof a.skin))ed_mark_edited();
                begin_row("Pose Time");if(ImGui::DragFloat("##rigtime",&a.time,.01f,0,3600,"%.2f s")){a.fade_duration=0;ed_mark_edited();}
                begin_row("Playback Speed");float speed=a.speed!=0?a.speed:1;
                if(ImGui::DragFloat("##rigspeed",&speed,.01f,-10,10)){a.speed=speed;ed_mark_edited();}
                begin_row("Paused");if(ImGui::Checkbox("##rigpaused",&a.paused))ed_mark_edited();
                begin_row("Rig Info");if(rig)ImGui::Text(ed_text("%d bones / %d meshes"),rig->bone_count,rig->mesh_count);else ImGui::TextUnformatted(ed_text("Invalid / missing asset"));
            }
            if(sprite_asset_row("Effect (.spriteglsl)",a.effect.shader,sizeof a.effect.shader))ed_mark_edited();
            if(a.effect.shader[0]) {
                begin_row("Effect Parameters");if(ImGui::DragFloat4("##effectparams",a.effect.params,.01f))ed_mark_edited();
                begin_row("Effect Time");if(ImGui::DragFloat("##effecttime",&a.effect.time,.02f))ed_mark_edited();
            }
            if(a.atlas[0]||a.skeleton[0]||a.effect.shader[0]) {
                begin_row("Reload 2D Assets");if(ImGui::Button(ed_label("Reload"))){z_sprite2d_cache_clear();if(a.effect.shader[0])z_sprite_effect_reload(a.effect.shader);}
            }
            begin_row("Pixels / Unit");
            if (ImGui::DragFloat("##ppu", &sp.pixels_per_unit, 0.5f, 1, 4096, "%.1f")) ed_mark_edited();
            begin_row("Sorting Layer");
            if (ImGui::DragInt("##layer", &sp.layer, 0.2f, -1000, 1000)) ed_mark_edited();
            begin_row("Unlit (glows)");
            if (ImGui::Checkbox("##unlit", &sp.unlit)) ed_mark_edited();
            begin_row("Flip");
            if (ImGui::Checkbox(ed_label("X##fx"), &sp.flip_x)) ed_mark_edited();
            ImGui::SameLine();
            if (ImGui::Checkbox(ed_label("Y##fy"), &sp.flip_y)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_CAMERA) {
        if (component_header("Camera", &remove_camera, Icon::Camera, Z_COMP_CAMERA) && begin_props("##camera")) {
            ZCamera &c = d->camera;
            if(c.perspective){
                if(ImGui::InputText(ed_label("Look at target"),c.look_at,sizeof c.look_at)|ImGui::DragFloat(ed_label("Follow Z offset"),&c.follow_z,.05f)|ImGui::DragFloat(ed_label("Look damping"),&c.look_speed,.05f,0,50)|ImGui::DragFloat(ed_label("Collision clearance"),&c.collision_radius,.01f,0,5))ed_mark_edited();
            }
            begin_row("Projection");
            { const char *pr[] = {"Orthographic (2D)", "Perspective (3D)"}; int pi = c.perspective; if (ed_combo("##proj", &pi, pr, 2)) { c.perspective = pi == 1; ed_mark_edited(); } }
            if (c.perspective) {
                begin_row("Field Of View");
                if (ImGui::SliderFloat("##fov", &c.fov, 10, 140, "%.0f deg")) ed_mark_edited();
                begin_row("Near / Far");
                float nf[2] = {c.near_clip, c.far_clip};
                if (ImGui::DragFloat2("##nf", nf, 0.05f, 0.01f, 10000)) { c.near_clip = nf[0]; c.far_clip = nf[1]; ed_mark_edited(); }
            } else {
                begin_row("Orthographic Size");
                if (ImGui::DragFloat("##os", &c.ortho_size, 0.05f, 0.05f, 1000.0f, "%.2f")) ed_mark_edited();
            }
            begin_row("Background");
            if (ImGui::ColorEdit4("##bg", &c.clear_color.r, ImGuiColorEditFlags_NoAlpha)) ed_mark_edited();
            begin_row("Primary");
            if (ImGui::Checkbox("##primary", &c.primary)) {
                if (c.primary)
                    Z_SCENE_FOREACH(&ed.scene, other)
                        if (other != ed.selected) z_entity_get(&ed.scene, other)->camera.primary = false;
                ed_mark_edited();
            }
            begin_row("Follow");
            {
                if (ImGui::BeginCombo("##follow", c.follow[0] ? c.follow : "(none)")) {
                    if (ImGui::Selectable(ed_label("(none)"))) { c.follow[0] = 0; ed_mark_edited(); }
                    Z_SCENE_FOREACH(&ed.scene, fe)
                        if (fe != ed.selected && ImGui::Selectable(z_entity_get(&ed.scene, fe)->name, !strcmp(c.follow, z_entity_get(&ed.scene, fe)->name))) {
                            snprintf(c.follow, sizeof c.follow, "%s", z_entity_get(&ed.scene, fe)->name);
                            ed_mark_edited();
                        }
                    ImGui::EndCombo();
                }
            }
            if (c.follow[0]) {
                if (vec2_row("Follow Offset", &c.follow_offset.x, 0.02f, 0)) ed_mark_edited();
                begin_row("Follow Speed");
                if (ImGui::DragFloat("##fsp", &c.follow_speed, 0.05f, 0, 100, c.follow_speed > 0 ? "%.1f /s" : "snap")) ed_mark_edited();
                if (vec2_row("Dead Zone", &c.dead_zone.x, 0.02f, 0)) ed_mark_edited();
            }
            begin_row("Limit To Bounds");
            if (ImGui::Checkbox("##ub", &c.use_bounds)) ed_mark_edited();
            if (c.use_bounds) {
                begin_row("Bounds Origin");
                if (ImGui::DragFloat2("##bo", &c.bounds.x, 0.1f)) ed_mark_edited();
                begin_row("Bounds Size");
                if (ImGui::DragFloat2("##bs", &c.bounds.w, 0.1f, 0.1f, 10000)) ed_mark_edited();
            }
            begin_row("Zoom Speed");
            if (ImGui::DragFloat("##zs", &c.zoom_speed, 0.05f, 0, 100, "%.1f /s")) ed_mark_edited();
            begin_row("Shake Strength");
            if (ImGui::DragFloat("##sm", &c.shake_max, 0.01f, 0, 10, "%.2f units")) ed_mark_edited();
            begin_row("Shake Decay");
            if (ImGui::DragFloat("##sd", &c.shake_decay, 0.02f, 0.05f, 20, "%.2f /s")) ed_mark_edited();
            begin_row("Test Shake");
            if (ImGui::Button(ed_label("Shake"), ImVec2(-FLT_MIN, 0))) z_camera_shake(&ed.scene, ed.selected, 0.8f);
            begin_row("Extra View");
            if (ImGui::Checkbox("##cvon", &c.viewport_enabled)) { if (c.viewport.w <= 0) c.viewport = {0.7f, 0.7f, 0.28f, 0.28f}; ed_mark_edited(); }
            ImGui::SetItemTooltip(ed_text("%s"),ed_text("Draw this camera into a part of the screen (minimap, split-screen)"));
            if (c.viewport_enabled) {
                begin_row("  Position");
                if (ImGui::SliderFloat2("##cvp", &c.viewport.x, 0, 1)) ed_mark_edited();
                begin_row("  Size");
                if (ImGui::SliderFloat2("##cvs", &c.viewport.w, 0.05f, 1)) ed_mark_edited();
                begin_row("  Depth");
                if (ImGui::DragInt("##cvd", &c.depth, 0.1f, -20, 20)) ed_mark_edited();
                begin_row("  Border");
                if (ImGui::Checkbox("##cvb", &c.border)) ed_mark_edited();
            }
            begin_row("Post-Processing");
            if (ImGui::Checkbox("##fxon", &c.fx.enabled)) {
                if (c.fx.enabled && c.fx.saturation == 0 && c.fx.contrast == 0) z_postfx_defaults(&c.fx), c.fx.enabled = true;
                ed_mark_edited();
            }
            if (c.fx.enabled) {
                ZPostFX &f = c.fx;
                begin_row("  Bloom");
                if (ImGui::Checkbox("##fxb", &f.bloom)) ed_mark_edited();
                if (f.bloom) {
                    begin_row("  Threshold");
                    if (ImGui::SliderFloat("##fxt", &f.bloom_threshold, 0, 1.5f)) ed_mark_edited();
                    begin_row("  Intensity");
                    if (ImGui::SliderFloat("##fxi", &f.bloom_intensity, 0, 3)) ed_mark_edited();
                }
                begin_row("  Vignette");
                if (ImGui::SliderFloat("##fxv", &f.vignette, 0, 1)) ed_mark_edited();
                begin_row("  Saturation");
                if (ImGui::SliderFloat("##fxs", &f.saturation, 0, 2)) ed_mark_edited();
                begin_row("  Contrast");
                if (ImGui::SliderFloat("##fxc", &f.contrast, 0.3f, 2)) ed_mark_edited();
                begin_row("  Brightness");
                if (ImGui::SliderFloat("##fxbr", &f.brightness, -0.5f, 0.5f)) ed_mark_edited();
                begin_row("  Tint");
                if (ImGui::ColorEdit3("##fxtint", &f.tint.r)) ed_mark_edited();
                begin_row("  Scanlines");
                if (ImGui::SliderFloat("##fxsc", &f.scanlines, 0, 1)) ed_mark_edited();
                begin_row("  Chromatic Aberr.");
                if (ImGui::SliderFloat("##fxab", &f.aberration, 0, 0.02f, "%.4f")) ed_mark_edited();
                begin_row("  Pixelate (px)");
                if (ImGui::SliderFloat("##fxpx", &f.pixelate, 0, 16, "%.0f")) ed_mark_edited();
            }
            ImGui::EndTable();
        }
    }
    bool remove_ui = false, remove_particles = false, remove_tilemap = false, remove_timeline = false, remove_light = false;
    bool remove_c3d = false, remove_b3d = false, remove_terrain = false, remove_nav = false;
    bool remove_joint = false, remove_body = false, remove_collider = false, remove_script = false, remove_audio = false, remove_anim = false;
    if (d->mask & Z_COMP_RIGIDBODY) {
        if (component_header("Rigidbody 2D", &remove_body, Icon::Body, Z_COMP_RIGIDBODY) && begin_props("##body")) {
            ZRigidbody &b = d->body;
            begin_row("Body Type");
            const char *types[] = {"Static", "Dynamic", "Kinematic"};
            int t = (int)b.type;
            if (ed_combo("##type", &t, types, 3)) { b.type = (ZBodyType)t; ed_mark_edited(); }
            if (b.type == Z_BODY_DYNAMIC) {
                begin_row("Mass");
                if (ImGui::DragFloat("##mass", &b.mass, 0.05f, 0.001f, 10000.0f, "%.3f")) ed_mark_edited();
                begin_row("Gravity Scale");
                if (ImGui::DragFloat("##gs", &b.gravity_scale, 0.02f, -10, 10, "%.2f")) ed_mark_edited();
                begin_row("Linear Drag");
                if (ImGui::DragFloat("##ld", &b.linear_drag, 0.02f, 0, 100, "%.2f")) ed_mark_edited();
                begin_row("Angular Drag");
                if (ImGui::DragFloat("##ad", &b.angular_drag, 0.02f, 0, 100, "%.2f")) ed_mark_edited();
                begin_row("Can Sleep");
            if (ImGui::Checkbox("##csl", &b.can_sleep)) ed_mark_edited();
            begin_row("Continuous Collision");
            if (ImGui::Checkbox("##ccd", &b.continuous)) ed_mark_edited();
            begin_row("Fixed Rotation");
                if (ImGui::Checkbox("##fr", &b.fixed_rotation)) ed_mark_edited();
            }
            if (ed.play != PlayState::Edit) {
                begin_row("Velocity");
                ImGui::TextDisabled(ed_text("%.2f, %.2f"), b.velocity.x, b.velocity.y);
            }
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_COLLIDER) {
        if (component_header("Collider 2D", &remove_collider, Icon::Collider, Z_COMP_COLLIDER) && begin_props("##collider")) {
            ZCollider &c = d->collider;
            begin_row("Shape");
            const char *shapes[] = {"Box", "Circle"};
            int sh = (int)c.shape;
            if (ed_combo("##shape", &sh, shapes, 2)) { c.shape = (ZShapeType)sh; ed_mark_edited(); }
            if (c.shape == Z_SHAPE_BOX) {
                if (vec2_row("Size", &c.size.x, 0.02f, 1)) ed_mark_edited();
            } else {
                begin_row("Radius");
                if (ImGui::DragFloat("##r", &c.radius, 0.01f, 0.01f, 1000, "%.3f")) ed_mark_edited();
            }
            if (vec2_row("Offset", &c.offset.x, 0.02f, 0)) ed_mark_edited();
            begin_row("Casts Shadow");
            if (ImGui::Checkbox("##cshadow", &c.casts_shadow)) ed_mark_edited();
            begin_row("Is Trigger");
            if (ImGui::Checkbox("##trig", &c.is_trigger)) ed_mark_edited();
            begin_row("Friction");
            if (ImGui::DragFloat("##fr", &c.friction, 0.01f, 0, 2, "%.2f")) ed_mark_edited();
            begin_row("Bounciness");
            if (ImGui::DragFloat("##rest", &c.restitution, 0.01f, 0, 1.5f, "%.2f")) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_UI) {
        if (component_header("UI Element", &remove_ui, Icon::UIElement, Z_COMP_UI) && begin_props("##ui")) {
            ZUI &u = d->ui;
            begin_row("Type");
            int t = (int)u.type;
            if (ed_combo("##uitype", &t, ui_names, IM_ARRAYSIZE(ui_names))) { u.type = (ZUIType)t; ed_mark_edited(); }
            bool laid_out = false;
            for (ZEntity pe = d->parent; pe && !laid_out; pe = z_entity_get(&ed.scene, pe)->parent) {
                const ZEntityData *pd = z_entity_get_const(&ed.scene, pe);
                if (pd && (pd->mask & Z_COMP_UI)) { laid_out = pe == d->parent && pd->ui.layout != Z_LAYOUT_NONE; break; }
            }
            if (laid_out) {
                begin_row("Placement");
                ImGui::TextDisabled(ed_text("%s"),ed_text("Arranged by the parent layout"));
                if (vec2_row("Size (px)", &u.size.x, 0.5f, 100, "%.0f")) ed_mark_edited();
            }
            if (!laid_out) {
            begin_row("Anchor");
            {
                static const char *labels[] = {"TL", "T", "TR", "L", "C", "R", "BL", "B", "BR"};
                for (int i = 0; i < 9; i++) {
                    ImGui::PushID(i);
                    bool on = u.anchor == i;
                    if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 1.0f, 1));
                    if (ImGui::Button(labels[i], ImVec2(30, 22))) { u.anchor = i; ed_mark_edited(); }
                    if (on) ImGui::PopStyleColor();
                    ImGui::PopID();
                    if (i % 3 != 2) ImGui::SameLine(0, 2);
                }
                bool st = u.anchor == Z_ANCHOR_STRETCH;
                if (st) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 1.0f, 1));
                if (ImGui::Button(ed_label("Stretch"), ImVec2(96, 22))) { u.anchor = Z_ANCHOR_STRETCH; ed_mark_edited(); }
                if (st) ImGui::PopStyleColor();
            }
            if (u.anchor == Z_ANCHOR_STRETCH) {
                if (vec2_row("Margin", &u.offset.x, 0.5f, 0, "%.0f")) ed_mark_edited();
            } else {
                if (vec2_row("Offset (px)", &u.offset.x, 0.5f, 0, "%.0f")) ed_mark_edited();
                if (vec2_row("Size (px)", &u.size.x, 0.5f, 100, "%.0f")) ed_mark_edited();
                if (vec2_row("Pivot", &u.pivot.x, 0.01f, 0.5f, "%.2f")) ed_mark_edited();
            }
            }   // !laid_out
            {   // layout of this element's children
                begin_row("Child Layout");
                const char *layouts[] = {"None", "Vertical", "Horizontal", "Grid", "Flex Row", "Flex Column"};
                if (ed_combo("##uilay", &u.layout, layouts, 6)) ed_mark_edited();
                if (u.layout != Z_LAYOUT_NONE) {
                    begin_row("Spacing");
                    if (ImGui::DragFloat("##uisp", &u.spacing, 0.2f, 0, 200, "%.0f px")) ed_mark_edited();
                    if (vec2_row("Padding", &u.padding.x, 0.2f, 8, "%.0f")) ed_mark_edited();
                    if (u.layout == Z_LAYOUT_GRID) {
                        if (vec2_row("Cell Size", &u.cell.x, 0.5f, 80, "%.0f")) ed_mark_edited();
                        begin_row("Columns (0 = auto)");
                        if (ImGui::DragInt("##uicol", &u.columns, 0.1f, 0, 32)) ed_mark_edited();
                    } else if (u.layout >= Z_LAYOUT_FLEX_ROW) {
                        begin_row("Flex Wrap"); if(ImGui::Checkbox("##uifwrap",&u.flex_wrap)) ed_mark_edited();
                        const char *justify[]={"Start","Center","End","Space Between","Space Around"};
                        begin_row("Justify"); if(ed_combo("##uijustify",&u.justify,justify,5)) ed_mark_edited();
                        const char *align[]={"Start","Center","End","Stretch"};
                        begin_row("Align"); if(ed_combo("##uialign",&u.cross_align,align,4)) ed_mark_edited();
                    } else {
                        begin_row("Children Fill Width");
                        if (ImGui::Checkbox("##uifit", &u.fit_children)) ed_mark_edited();
                    }
                }
                if (u.type == Z_UI_SCROLL) {
                    if (vec2_row("Scroll Preview", &u.scroll_x, 1.0f, 0, "%.0f")) ed_mark_edited();
                }
            }
            if(vec2_row("Flex Min Size",&u.min_size.x,.5f,0,"%.0f")) ed_mark_edited();
            if(vec2_row("Flex Max (0=none)",&u.max_size.x,.5f,0,"%.0f")) ed_mark_edited();
            if(vec2_row("Flex Margin",&u.margin.x,.5f,0,"%.0f")) ed_mark_edited();
            begin_row("Flex Grow / Shrink"); float weights[]={u.flex_grow,u.flex_shrink};
            if(ImGui::DragFloat2("##uifweights",weights,.05f,0,100)){u.flex_grow=weights[0];u.flex_shrink=weights[1];ed_mark_edited();}
            begin_row("Flex Basis (0=auto)"); if(ImGui::DragFloat("##uifbasis",&u.flex_basis,.5f,0,10000)) ed_mark_edited();
            begin_row(u.type == Z_UI_TEXT ? "Text Color" : "Color");
            if (ImGui::ColorEdit4("##uicol", &u.color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            if (u.type >= Z_UI_SLIDER) {
                begin_row("Value");
                if (u.type == Z_UI_TOGGLE) { if (ImGui::Checkbox("##uick", &u.checked)) ed_mark_edited(); }
                else if (ImGui::SliderFloat("##uival", &u.value, u.min_value, u.max_value)) ed_mark_edited();
                if (u.type != Z_UI_TOGGLE) {
                    begin_row("Min / Max");
                    float mm[2] = {u.min_value, u.max_value};
                    if (ImGui::DragFloat2("##uimm", mm, 0.05f)) { u.min_value = mm[0]; u.max_value = mm[1]; ed_mark_edited(); }
                }
                begin_row(u.type == Z_UI_TOGGLE ? "Check Color" : "Fill Color");
                if (ImGui::ColorEdit4("##uifill", &u.fill_color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            }
            if (u.type == Z_UI_INPUT) {
                begin_row("Hint");
                if (ImGui::InputText("##uihint", u.hint, sizeof u.hint)) ed_mark_edited();
                begin_row("Max Characters");
                if (ImGui::DragInt("##uimax", &u.max_chars, 0.2f, 0, 120)) ed_mark_edited();
                begin_row("Initial Text");
                if (ImGui::InputText("##uiinit", u.text, sizeof u.text)) ed_mark_edited();
                begin_row("Font Size");
                if (ImGui::DragFloat("##uifsi", &u.font_size, 0.2f, 6, 64, "%.0f px")) ed_mark_edited();
                begin_row("Focus Color");
                if (ImGui::ColorEdit4("##uifc", &u.fill_color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            }
            if (u.type == Z_UI_TEXT || u.type == Z_UI_BUTTON || u.type == Z_UI_TOGGLE || u.type == Z_UI_PROGRESS) {
                begin_row("Wrap Text");
                if (ImGui::Checkbox("##uiwrap", &u.wrap)) ed_mark_edited();
                begin_row("Text");
                if (ImGui::InputTextMultiline("##uitext", u.text, sizeof u.text, ImVec2(-FLT_MIN, 54))) ed_mark_edited();
                begin_row("Font Size");
                if (ImGui::DragFloat("##uifs", &u.font_size, 0.2f, 6, 64, "%.0f px")) ed_mark_edited();
                begin_row("Align");
                const char *aligns[] = {"Left", "Center", "Right"};
                if (ed_combo("##uialign", &u.align, aligns, 3)) ed_mark_edited();
            }
            if (u.type == Z_UI_IMAGE || u.type == Z_UI_PANEL || u.type == Z_UI_BUTTON) {
                begin_row("Image");
                std::string nm = u.image[0] ? std::filesystem::path(u.image).filename().string() : "None";
                if (ImGui::Button(nm.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##uiimg");
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        const char *path = (const char *)pl->Data;
                        if (icon_for_path(path, false) == Icon::Image) { snprintf(u.image, sizeof u.image, "%s", path); ed_mark_edited(); }
                    }
                    ImGui::EndDragDropTarget();
                }
                ed_rescan_assets(false);
                if (ImGui::BeginPopup("##uiimg")) {
                    for (auto &a : ed.image_assets)
                        if (ImGui::Selectable(a.c_str(), a == u.image)) { snprintf(u.image, sizeof u.image, "%s", a.c_str()); ed_mark_edited(); }
                    ImGui::EndPopup();
                }
            }
            if (u.type == Z_UI_IMAGE || u.type == Z_UI_PANEL || u.type == Z_UI_BUTTON) {
                begin_row("9-Slice Border");
                if (ImGui::DragFloat("##uib", &u.border, 0.2f, 0, 256, "%.0f px")) ed_mark_edited();
            }
            if (u.type == Z_UI_BUTTON || u.type == Z_UI_SLIDER || u.type == Z_UI_TOGGLE || u.type == Z_UI_INPUT) {
                begin_row("Hover");
                if (ImGui::ColorEdit4("##uih", &u.hover_color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
                begin_row("Pressed");
                if (ImGui::ColorEdit4("##uip", &u.pressed_color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
                begin_row("Interactable");
                if (ImGui::Checkbox("##uiint", &u.interactable)) ed_mark_edited();
            }
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_TILEMAP) {
        if (component_header("Tilemap", &remove_tilemap, Icon::Tilemap, Z_COMP_TILEMAP) && begin_props("##tilemap")) {
            ZTilemap &tm = d->tilemap;
            begin_row("Projection");
            { const char *pr[] = {"Orthogonal", "Isometric (2:1)", "Hexagonal"}; if (ed_combo("##tmproj", &tm.projection, pr, 3)) ed_mark_edited(); }
            begin_row("Tileset");
            std::string nm = tm.tileset[0] ? std::filesystem::path(tm.tileset).filename().string() : "None";
            if (ImGui::Button(nm.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##tileset");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Image) { snprintf(tm.tileset, sizeof tm.tileset, "%s", path); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##tileset")) {
                for (auto &a : ed.image_assets)
                    if (ImGui::Selectable(a.c_str(), a == tm.tileset)) { snprintf(tm.tileset, sizeof tm.tileset, "%s", a.c_str()); ed_mark_edited(); }
                ImGui::EndPopup();
            }
            begin_row("Tile Size (px)");
            int ts = tm.tile_w;
            if (ImGui::DragInt("##tsz", &ts, 0.2f, 4, 512)) { tm.tile_w = tm.tile_h = ts < 4 ? 4 : ts; ed_mark_edited(); }
            begin_row("Cell Size");
            if (ImGui::DragFloat("##cs", &tm.cell_size, 0.01f, 0.05f, 100, "%.2f units")) ed_mark_edited();
            begin_row("Map Size");
            static int new_w = 0, new_h = 0;
            static ZEntity size_for = Z_NULL_ENTITY;
            if (size_for != ed.selected) { size_for = ed.selected; new_w = tm.width; new_h = tm.height; }
            float half = (ImGui::GetContentRegionAvail().x - 70) * 0.5f;
            ImGui::SetNextItemWidth(half);
            ImGui::DragInt("##mw", &new_w, 0.2f, 1, 1024, "W %d");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(half);
            ImGui::DragInt("##mh", &new_h, 0.2f, 1, 1024, "H %d");
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Resize")) && (new_w != tm.width || new_h != tm.height)) { z_tilemap_resize(&tm, new_w, new_h); ed_mark_edited(); }
            begin_row("Layer");
            if (ImGui::DragInt("##tl", &tm.layer, 0.2f, -1000, 1000)) ed_mark_edited();
            begin_row("Collide");
            if (ImGui::Checkbox("##tc", &tm.collide)) ed_mark_edited();
            begin_row("Casts Shadows");
            if (ImGui::Checkbox("##tsh", &tm.casts_shadow)) ed_mark_edited();
            ImGui::EndTable();

            // palette
            const ZTexture *tex = z_texture_cache_get(tm.tileset);
            if (!tex || tm.tile_w <= 0) {
                ImGui::TextDisabled(ed_text("%s"),ed_text("Pick a tileset image to paint with."));
            } else {
                int cols = tex->width / tm.tile_w, rows = tex->height / tm.tile_h;
                if (cols < 1) cols = 1;
                if (rows < 1) rows = 1;
                float avail = ImGui::GetContentRegionAvail().x;
                float cell = std::min(40.0f, avail / (float)cols);
                ImGui::TextDisabled(ed_text("%s"),ed_text("PALETTE - click a tile, then paint in the Scene view (T)"));
                ImVec2 o = ImGui::GetCursorScreenPos();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(o, ImVec2(o.x + cell * (float)cols, o.y + cell * (float)rows), IM_COL32(30, 31, 35, 255));
                dl->AddImage(tex_id(*tex), o, ImVec2(o.x + cell * (float)cols, o.y + cell * (float)rows));
                ImGui::InvisibleButton("##palette", ImVec2(cell * (float)cols, cell * (float)rows));
                if (ImGui::IsItemClicked(0)) {
                    ImVec2 m = ImGui::GetIO().MousePos;
                    int c = (int)((m.x - o.x) / cell), r = (int)((m.y - o.y) / cell);
                    ed.tile_selected = std::max(0, std::min(rows - 1, r)) * cols + std::max(0, std::min(cols - 1, c));
                    ed.tool = Tool::Paint;
                }
                for (int i = 0; i < cols * rows; i++) {
                    if (!z_tilemap_is_solid(&tm, i)) continue;
                    ImVec2 a(o.x + (float)(i % cols) * cell, o.y + (float)(i / cols) * cell);
                    dl->AddRect(ImVec2(a.x + 2, a.y + 2), ImVec2(a.x + cell - 2, a.y + cell - 2), IM_COL32(90, 255, 110, 160), 0.0f, 1.0f);
                }
                int sel = std::max(0, std::min(ed.tile_selected, cols * rows - 1));
                ImVec2 a(o.x + (float)(sel % cols) * cell, o.y + (float)(sel / cols) * cell);
                dl->AddRect(a, ImVec2(a.x + cell, a.y + cell), IM_COL32(255, 220, 70, 255), 0.0f, 2.0f);
                bool solid = z_tilemap_is_solid(&tm, sel);
                if (ImGui::Checkbox(ed_label("Selected tile is solid (green outline)"), &solid)) { z_tilemap_set_solid(&tm, sel, solid); ed_mark_edited(); }
            }
            if (tex && ImGui::TreeNode(ed_label("Auto-tiling terrains"))) {
                int cols = std::max(1, tex->width / std::max(1, tm.tile_w));
                ImGui::TextWrapped(ed_text("%s"),ed_text("A terrain picks one of 16 tiles per cell from its neighbours (N=1, E=2, S=4, W=8). Select the top-left tile of a 4x4 block in the palette and press Assign; the 16 tiles are read row by row in mask order 0..15."));
                for (int k = 0; k < Z_TERRAIN_COUNT; k++) {
                    ZTerrain &tr = tm.terrains[k];
                    ImGui::PushID(k);
                    if (ImGui::Checkbox("##en", &tr.enabled)) ed_mark_edited();
                    ImGui::SameLine();
                    if (!tr.name[0]) snprintf(tr.name, sizeof tr.name, "Terrain %d", k + 1);
                    ImGui::SetNextItemWidth(110);
                    if (ImGui::InputText("##nm", tr.name, sizeof tr.name)) ed_mark_edited();
                    ImGui::SameLine();
                    bool sel_t = ed.terrain_selected == k && ed.tile_tool == TileTool::Terrain;
                    if (sel_t) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 1.0f, 1));
                    if (ImGui::SmallButton(ed_label("Paint"))) { ed.terrain_selected = k; ed.tile_tool = TileTool::Terrain; ed.tool = Tool::Paint; }
                    if (sel_t) ImGui::PopStyleColor();
                    ImGui::SameLine();
                    if (ImGui::SmallButton(ed_label("Assign"))) {
                        int sx = ed.tile_selected % cols, sy = ed.tile_selected / cols;
                        for (int i = 0; i < 16; i++) tr.tiles[i] = (int16_t)((sy + i / 4) * cols + sx + i % 4);
                        tr.enabled = true;
                        ed_mark_edited();
                    }
                    if (tr.enabled) {
                        ImDrawList *dl2 = ImGui::GetWindowDrawList();
                        ImVec2 o2 = ImGui::GetCursorScreenPos();
                        float c2 = 22;
                        int rows2 = std::max(1, tex->height / std::max(1, tm.tile_h));
                        for (int i = 0; i < 16; i++) {
                            ImVec2 a(o2.x + (float)(i % 4) * c2, o2.y + (float)(i / 4) * c2);
                            int tl = tr.tiles[i];
                            float uw = (float)tm.tile_w / (float)tex->width, uh = (float)tm.tile_h / (float)tex->height;
                            ImVec2 uv0((float)(tl % cols) * uw, (float)((tl / cols) % rows2) * uh);
                            dl2->AddImage(tex_id(*tex), a, ImVec2(a.x + c2, a.y + c2), uv0, ImVec2(uv0.x + uw, uv0.y + uh));
                            dl2->AddRect(a, ImVec2(a.x + c2, a.y + c2), IM_COL32(255, 255, 255, 40));
                        }
                        ImGui::Dummy(ImVec2(c2 * 4, c2 * 4));
                    }
                    ImGui::PopID();
                }
                if (ImGui::Button(ed_label("Re-tile whole map"), ImVec2(-FLT_MIN, 0))) { z_tilemap_refresh_terrains(&tm); ed_mark_edited(); }
                ImGui::TreePop();
            }
            if (ImGui::Button(ed_label("Clear Map"), ImVec2(-FLT_MIN, 0))) {
                for (int i = 0; i < tm.width * tm.height; i++) tm.tiles[i] = Z_TILE_EMPTY;
                ed_mark_edited();
            }
        }
    }
    if (d->mask & Z_COMP_PARTICLES) {
        if (component_header("Particle System", &remove_particles, Icon::Particles, Z_COMP_PARTICLES) && begin_props("##particles")) {
            ZParticles &ps = d->particles;
            begin_row("Preset");
            if (ImGui::BeginCombo("##preset", "Apply preset...")) {
                for (int i = 0; i < Z_PARTICLES_PRESET_COUNT; i++)
                    if (ImGui::Selectable(z_particles_preset_name((ZParticlePreset)i))) { z_particles_apply_preset(&ps, (ZParticlePreset)i); ed_mark_edited(); }
                ImGui::EndCombo();
            }
            begin_row("Preview");
            if (ImGui::Button(ed_label("Restart"))) z_particles_restart(&ed.scene, ed.selected);
            ImGui::SameLine();
            if (ImGui::Button(ed_label(ps.playing ? "Stop" : "Play"))) { ps.playing = !ps.playing; ed_mark_edited(); }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Burst"))) z_particles_burst(&ed.scene, ed.selected, std::max(1, ps.burst ? ps.burst : 30));
            ImGui::SameLine();
            ImGui::TextDisabled(ed_text("%d alive"), z_particles_count(ed.selected));
            begin_row("Playing");
            if (ImGui::Checkbox("##pl", &ps.playing)) ed_mark_edited();
            begin_row(ed_text("Loop"));
            if (ImGui::Checkbox("##lp", &ps.loop)) ed_mark_edited();
            begin_row("Duration");
            if (ImGui::DragFloat("##du", &ps.duration, 0.05f, 0.05f, 600, "%.2f s")) ed_mark_edited();
            begin_row("Rate (per s)");
            if (ImGui::DragFloat("##ra", &ps.rate, 0.5f, 0, 5000, "%.1f")) ed_mark_edited();
            begin_row("Burst Count");
            if (ImGui::DragInt("##bu", &ps.burst, 0.5f, 0, 5000)) ed_mark_edited();
            begin_row("3D Emitter");
            if (ImGui::Checkbox("##p3d", &ps.mode3d)) ed_mark_edited();
            if (ps.mode3d) {
                begin_row("  Gravity Z");
                if (ImGui::DragFloat("##pgz", &ps.gravity_z, 0.05f, -50, 50)) ed_mark_edited();
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(1);
                ImGui::TextDisabled(ed_text("%s"),ed_text("Cone around the entity's local +Y axis; billboards in the 3D view."));
            }
            begin_row("Sub-Emitter On Death");
            if (ImGui::BeginCombo("##psub", ps.sub_emitter[0] ? ps.sub_emitter : "None")) {
                if (ImGui::Selectable(ed_label("None"), !ps.sub_emitter[0])) { ps.sub_emitter[0] = 0; ed_mark_edited(); }
                Z_SCENE_FOREACH(&ed.scene, se) {
                    const ZEntityData *sd = z_entity_get_const(&ed.scene, se);
                    if ((sd->mask & Z_COMP_PARTICLES) && se != ed.selected && ImGui::Selectable(sd->name, !strcmp(sd->name, ps.sub_emitter))) { snprintf(ps.sub_emitter, sizeof ps.sub_emitter, "%s", sd->name); ed_mark_edited(); }
                }
                ImGui::EndCombo();
            }
            if (ps.sub_emitter[0]) {
                begin_row("  Particles Per Death");
                if (ImGui::DragInt("##psubn", &ps.sub_count, 0.2f, 1, 100)) ed_mark_edited();
            }
            begin_row("Floor Bounce");
            if (ImGui::Checkbox("##pfl", &ps.floor_enabled)) ed_mark_edited();
            if (ps.floor_enabled) {
                begin_row("  Floor Y / Bounce");
                float fb[2] = {ps.floor_y, ps.bounce};
                if (ImGui::DragFloat2("##pfy", fb, 0.02f)) { ps.floor_y = fb[0]; ps.bounce = fb[1]; ed_mark_edited(); }
            }
            begin_row("Max Particles");
            if (ImGui::DragInt("##mp", &ps.max_particles, 1, 1, 5000)) ed_mark_edited();
            begin_row("Lifetime");
            {
                float lt[2] = {ps.life_min, ps.life_max};
                if (ImGui::DragFloat2("##lt", lt, 0.02f, 0.01f, 60, "%.2f")) { ps.life_min = lt[0]; ps.life_max = std::max(lt[0], lt[1]); ed_mark_edited(); }
            }
            begin_row("Speed");
            {
                float sp[2] = {ps.speed_min, ps.speed_max};
                if (ImGui::DragFloat2("##sp", sp, 0.05f, 0, 100, "%.2f")) { ps.speed_min = sp[0]; ps.speed_max = std::max(sp[0], sp[1]); ed_mark_edited(); }
            }
            begin_row("Direction");
            if (ImGui::DragFloat("##an", &ps.angle, 0.5f, -360, 360, "%.0f deg")) ed_mark_edited();
            begin_row("Spread");
            if (ImGui::DragFloat("##spr", &ps.spread, 0.5f, 0, 360, "%.0f deg")) ed_mark_edited();
            begin_row("Spawn Radius");
            if (ImGui::DragFloat("##rad", &ps.radius, 0.01f, 0, 100, "%.2f")) ed_mark_edited();
            if (vec2_row(ed_text("Gravity"), &ps.gravity.x, 0.05f, 0)) ed_mark_edited();
            begin_row("Size Start / End");
            {
                float sz[2] = {ps.size_start, ps.size_end};
                if (ImGui::DragFloat2("##sz", sz, 0.01f, 0, 50, "%.2f")) { ps.size_start = sz[0]; ps.size_end = sz[1]; ed_mark_edited(); }
            }
            begin_row("Start Color");
            if (ImGui::ColorEdit4("##c0", &ps.color_start.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            begin_row("End Color");
            if (ImGui::ColorEdit4("##c1", &ps.color_end.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            begin_row("Spin (deg/s)");
            if (ImGui::DragFloat("##rs", &ps.rot_speed, 0.5f, -2000, 2000, "%.0f")) ed_mark_edited();
            begin_row("Unlit (glows)");
            if (ImGui::Checkbox("##pun", &ps.unlit)) ed_mark_edited();
            begin_row("Additive Blend");
            if (ImGui::Checkbox("##ad", &ps.additive)) ed_mark_edited();
            begin_row("World Space");
            if (ImGui::Checkbox("##ws", &ps.world_space)) ed_mark_edited();
            begin_row("Destroy When Done");
            if (ImGui::Checkbox("##adq", &ps.auto_destroy)) ed_mark_edited();
            begin_row("Layer");
            if (ImGui::DragInt("##ly", &ps.layer, 0.2f, -1000, 1000)) ed_mark_edited();
            begin_row("Texture");
            {
                std::string tn = ps.texture[0] ? std::filesystem::path(ps.texture).filename().string() : "None (square)";
                if (ImGui::Button(tn.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##ptex");
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        const char *path = (const char *)pl->Data;
                        if (icon_for_path(path, false) == Icon::Image) { snprintf(ps.texture, sizeof ps.texture, "%s", path); ed_mark_edited(); }
                    }
                    ImGui::EndDragDropTarget();
                }
                ed_rescan_assets(false);
                if (ImGui::BeginPopup("##ptex")) {
                    if (ImGui::Selectable(ed_label("None (square)"))) { ps.texture[0] = 0; ed_mark_edited(); }
                    for (auto &a : ed.image_assets)
                        if (ImGui::Selectable(a.c_str(), a == ps.texture)) { snprintf(ps.texture, sizeof ps.texture, "%s", a.c_str()); ed_mark_edited(); }
                    ImGui::EndPopup();
                }
            }
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_JOINT) {
        if (component_header("Joint 2D", &remove_joint, Icon::Body, Z_COMP_JOINT) && begin_props("##joint")) {
            ZJoint &j = d->joint;
            begin_row("Type");
            const char *types[] = {"Distance / Spring", "Rope", "Pin (hinge)"};
            if (ed_combo("##jt", &j.type, types, 3)) ed_mark_edited();
            begin_row("Connected To");
            if (ImGui::BeginCombo("##jtarget", j.target[0] ? j.target : "World point")) {
                if (ImGui::Selectable(ed_label("World point"), !j.target[0])) { j.target[0] = 0; ed_mark_edited(); }
                Z_SCENE_FOREACH(&ed.scene, te) {
                    const ZEntityData *td = z_entity_get_const(&ed.scene, te);
                    if (te != ed.selected && ImGui::Selectable(td->name, !strcmp(td->name, j.target))) { snprintf(j.target, sizeof j.target, "%s", td->name); ed_mark_edited(); }
                }
                ImGui::EndCombo();
            }
            begin_row("Anchor (this)");
            if (ImGui::DragFloat2("##ja", &j.anchor.x, 0.01f)) ed_mark_edited();
            begin_row(j.target[0] ? "Anchor (target)" : "World Point");
            if (ImGui::DragFloat2("##jb", &j.target_anchor.x, 0.01f)) ed_mark_edited();
            if (j.type != Z_JOINT_PIN) {
                begin_row("Length");
                if (ImGui::DragFloat("##jl", &j.length, 0.02f, 0, 1000)) ed_mark_edited();
            }
            if (j.type == Z_JOINT_DISTANCE) {
                begin_row("Spring Frequency");
                if (ImGui::DragFloat("##jf", &j.frequency, 0.05f, 0, 60, "%.2f Hz")) ed_mark_edited();
                begin_row("Damping");
                if (ImGui::SliderFloat("##jd", &j.damping, 0, 1)) ed_mark_edited();
            }
            if (j.type == Z_JOINT_PIN) {
                begin_row("Motor");
                if (ImGui::Checkbox("##jm", &j.motor)) ed_mark_edited();
                if (j.motor) {
                    begin_row("  Speed (deg/s)");
                    if (ImGui::DragFloat("##jms", &j.motor_speed, 1.0f, -3600, 3600)) ed_mark_edited();
                    begin_row("  Max Torque (0 = any)");
                    if (ImGui::DragFloat("##jmt", &j.max_torque, 0.1f, 0, 10000)) ed_mark_edited();
                }
                begin_row("Angle Limit");
                if (ImGui::Checkbox("##jli", &j.limit)) ed_mark_edited();
                if (j.limit) {
                    begin_row("  Lower / Upper (deg)");
                    float lu[2] = {j.lower, j.upper};
                    if (ImGui::DragFloat2("##jlu", lu, 0.5f, -360, 360)) { j.lower = lu[0]; j.upper = lu[1]; ed_mark_edited(); }
                }
            }
            begin_row("Collide Connected");
            if (ImGui::Checkbox("##jc", &j.collide_connected)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_COLLIDER3D) {
        if (component_header("Collider 3D", &remove_c3d, Icon::Body, Z_COMP_COLLIDER3D) && begin_props("##c3d")) {
            ZCollider3D &c = d->collider3d;
            begin_row("Shape");
            const char *shapes[] = {"Box", "Sphere", "Capsule"};
            if (ed_combo("##c3shape", &c.shape, shapes, 3)) ed_mark_edited();
            if (c.shape == Z_SHAPE3_BOX) { begin_row("Size"); if (ImGui::DragFloat3("##c3size", &c.size.x, 0.02f, 0.01f, 1000)) ed_mark_edited(); }
            else {
                begin_row("Radius"); if (ImGui::DragFloat("##c3rad", &c.radius, 0.01f, 0.01f, 1000)) ed_mark_edited();
                if (c.shape == Z_SHAPE3_CAPSULE) { begin_row("Height"); if (ImGui::DragFloat("##c3h", &c.height, 0.02f, 0.02f, 1000)) ed_mark_edited(); }
            }
            begin_row("Offset");
            if (ImGui::DragFloat3("##c3off", &c.offset.x, 0.02f)) ed_mark_edited();
            begin_row("Is Trigger");
            if (ImGui::Checkbox("##c3trig", &c.is_trigger)) ed_mark_edited();
            begin_row("Friction");
            if (ImGui::SliderFloat("##c3fr", &c.friction, 0, 2)) ed_mark_edited();
            begin_row("Bounciness");
            if (ImGui::SliderFloat("##c3re", &c.restitution, 0, 1.2f)) ed_mark_edited();
            begin_row("Layer");
            if (ImGui::DragInt("##c3layer", &c.layer, 0.1f, 0, 31)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_BODY3D) {
        if (component_header("Rigidbody 3D", &remove_b3d, Icon::Body, Z_COMP_BODY3D) && begin_props("##b3d")) {
            ZBody3D &bd = d->body3d;
            begin_row("Body Type");
            const char *types[] = {"Static", "Dynamic", "Kinematic"};
            int t = (int)bd.type;
            if (ed_combo("##b3type", &t, types, 3)) { bd.type = (ZBodyType)t; ed_mark_edited(); }
            begin_row("Mass");
            if (ImGui::DragFloat("##b3m", &bd.mass, 0.05f, 0.01f, 10000)) ed_mark_edited();
            begin_row("Gravity Scale");
            if (ImGui::DragFloat("##b3g", &bd.gravity_scale, 0.02f, -10, 10)) ed_mark_edited();
            begin_row("Linear / Angular Drag");
            float dr[2] = {bd.linear_drag, bd.angular_drag};
            if (ImGui::DragFloat2("##b3d", dr, 0.01f, 0, 50)) { bd.linear_drag = dr[0]; bd.angular_drag = dr[1]; ed_mark_edited(); }
            begin_row("Freeze Rotation");
            if (ImGui::Checkbox(ed_label("X##b3fx"), &bd.freeze_rot[0])) ed_mark_edited();
            ImGui::SameLine(); if (ImGui::Checkbox(ed_label("Y##b3fy"), &bd.freeze_rot[1])) ed_mark_edited();
            ImGui::SameLine(); if (ImGui::Checkbox(ed_label("Z##b3fz"), &bd.freeze_rot[2])) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_TERRAIN) {
        if (component_header("Terrain", &remove_terrain, Icon::Tilemap, Z_COMP_TERRAIN) && begin_props("##terrain")) {
            ZTerrain3D &t = d->terrain;
            bool regen = false;
            begin_row("Size (x, z)");
            if (ImGui::DragFloat2("##tsz", &t.size.x, 0.5f, 2, 5000)) ed_mark_edited();
            begin_row("Height");
            if (ImGui::DragFloat("##th", &t.height, 0.1f, 0.1f, 1000)) ed_mark_edited();
            begin_row("Resolution");
            { const char *rs[] = {"33", "65", "129", "257", "513"}; int vals[] = {33, 65, 129, 257, 513}; int ri = 2; for (int i = 0; i < 5; i++) if (t.res == vals[i]) ri = i;
              if (!t.heightmap[0] && ed_combo("##tres", &ri, rs, 5)) { t.res = vals[ri]; ed_mark_edited(); } else if (t.heightmap[0]) ImGui::TextDisabled(ed_text("%d (from file)"), t.res); }
            begin_row("Heightmap File");
            ImGui::TextDisabled(ed_text("%s"), t.heightmap[0] ? t.heightmap : "procedural noise");
            if (!t.heightmap[0]) {
                begin_row("Seed / Octaves");
                int so[2] = {t.seed, t.octaves};
                if (ImGui::DragInt2("##tseed", so, 0.2f, 0, 100000)) { t.seed = so[0]; t.octaves = so[1] < 1 ? 1 : so[1]; regen = true; }
                begin_row("Noise Scale / Persistence");
                float np[2] = {t.noise_scale, t.persistence};
                if (ImGui::DragFloat2("##tnoise", np, 0.02f, 0.1f, 50)) { t.noise_scale = np[0]; t.persistence = np[1]; regen = true; }
            } else {
                begin_row("Detach");
                if (ImGui::Button(ed_label("Back To Noise"), ImVec2(-FLT_MIN, 0))) { t.heightmap[0] = 0; ed_mark_edited(); }
            }
            begin_row("Sand / Grass");
            if (ImGui::ColorEdit3("##tcs", &t.color_sand.r) | ImGui::ColorEdit3("##tcg", &t.color_grass.r)) ed_mark_edited();
            begin_row("Rock / Snow");
            if (ImGui::ColorEdit3("##tcr", &t.color_rock.r) | ImGui::ColorEdit3("##tcn", &t.color_snow.r)) ed_mark_edited();
            begin_row("Sand Level / Snow Level");
            float lv[2] = {t.sand_level, t.snow_level};
            if (ImGui::SliderFloat2("##tlv", lv, 0, 1)) { t.sand_level = lv[0]; t.snow_level = lv[1]; ed_mark_edited(); }
            begin_row("Rock Slope");
            if (ImGui::SliderFloat("##trs", &t.rock_slope, 0, 1)) ed_mark_edited();
            begin_row("Roughness");
            if (ImGui::SliderFloat("##tro", &t.roughness, 0, 1)) ed_mark_edited();
            begin_row("Detail Texture");
            ImGui::TextDisabled(ed_text("%s"), t.texture[0] ? t.texture : "none");
            if (ImGui::BeginPopupContextItem("##tdet")) { for (auto &a : ed.image_assets) if (ImGui::Selectable(a.c_str())) { snprintf(t.texture, sizeof t.texture, "%s", a.c_str()); ed_mark_edited(); } if (ImGui::Selectable(ed_label("None"))) { t.texture[0] = 0; ed_mark_edited(); } ImGui::EndPopup(); }
            begin_row("Baked Lightmap");
            if (ImGui::InputText("##tlmap", t.lightmap, sizeof t.lightmap)) { ed_mark_edited(); z_render3d_invalidate_lighting(); }
            begin_row("Bake Terrain");
            static int terrain_atlas = 256, terrain_samples = 64;
            ImGui::InputInt(ed_label("Atlas Size##terrain"), &terrain_atlas); ImGui::InputInt(ed_label("Samples##terrain"), &terrain_samples);
            terrain_samples = std::clamp(terrain_samples, 16, 4096);
            static std::string terrain_bake_result;
            if (ImGui::Button(ed_label("Bake Terrain Lightmap"), ImVec2(-FLT_MIN, 0))) {
                ZLightingBakeOptions options; z_lighting_bake_defaults(&options); options.atlas_size = terrain_atlas; options.samples = terrain_samples;
                std::string path = t.lightmap[0] ? t.lightmap : "Assets/Lighting/terrain_" + std::to_string(ed.selected) + ".zlm";
                std::error_code error; auto parent = std::filesystem::path(path).parent_path();
                if (!parent.empty()) std::filesystem::create_directories(parent, error);
                if (!error && z_lighting_bake_lightmap(&ed.scene, ed.selected, path.c_str(), &options)) {
                    terrain_bake_result = "Terrain lightmap baked. Save the scene."; ed_mark_edited(); z_render3d_invalidate_lighting();
                } else terrain_bake_result = "Bake failed. Use a power-of-two atlas (32..2048); check the log.";
            }
            if (!terrain_bake_result.empty()) ImGui::TextWrapped(ed_text("%s"), terrain_bake_result.c_str());
            begin_row("Sculpt");
            ImGui::TextDisabled(ed_text("%s"),ed_text("Paint tool (T) in the 3D view: LMB raise, Shift+LMB lower"));
            begin_row("Brush Radius / Strength");
            if (ImGui::DragFloat2("##tbrush", &ed.brush3_radius, 0.05f, 0.1f, 100)) {}
            ImGui::EndTable();
            if (regen) ed_mark_edited();
        }
    }
    if(d->mask&Z_COMP_AI){
        bool remove=false;
        if(component_header("AI Agent",&remove,Icon::Move,Z_COMP_AI)&&begin_props("##aiagent")){
            ZAISettings &a=d->ai;
            begin_row("Enabled");if(ImGui::Checkbox("##aienabled",&a.enabled))ed_mark_edited();
            begin_row("Behavior .zbt");if(ImGui::InputText("##aitree",a.behavior,sizeof a.behavior))ed_mark_edited();
            begin_row("Navmesh .znav");if(ImGui::InputText("##ainav",a.navigation,sizeof a.navigation))ed_mark_edited();
            begin_row("Target entity");if(ImGui::InputText("##aitarget",a.target,sizeof a.target))ed_mark_edited();
            begin_row("Destination");if(ImGui::DragFloat3("##aigoal",&a.destination.x,0.1f))ed_mark_edited();
            begin_row("Speed");if(ImGui::DragFloat("##aispeed",&a.speed,0.1f,0,100))ed_mark_edited();
            begin_row("Radius / Height");float dims[]={a.radius,a.height};if(ImGui::DragFloat2("##aidims",dims,0.01f,0.05f,4)){a.radius=dims[0];a.height=dims[1];ed_mark_edited();}
            begin_row("Acceleration");if(ImGui::DragFloat("##aiaccel",&a.acceleration,0.1f,0.1f,100))ed_mark_edited();
            begin_row("Sight range / angle");float sight[]={a.sight_range,a.sight_half_angle};if(ImGui::DragFloat2("##aisight",sight,0.1f,0,180)){a.sight_range=sight[0];a.sight_half_angle=sight[1];ed_mark_edited();}
            begin_row("Sensor interval / memory");float timing[]={a.sensor_interval,a.memory};if(ImGui::DragFloat2("##aitiming",timing,0.01f,0.01f,60)){a.sensor_interval=timing[0];a.memory=timing[1];ed_mark_edited();}
            ImGui::EndTable();
        }
        if(remove){d->mask&=~Z_COMP_AI;ed_mark_edited();}
    }
    if (d->mask & Z_COMP_NAVMESH) {
        if (component_header("Navigation Mesh", &remove_nav, Icon::Move, Z_COMP_NAVMESH) && begin_props("##nav")) {
            ZNavMeshSettings &nm = d->navmesh;
            begin_row("Volume Size");
            if (ImGui::DragFloat3("##nvs", &nm.size.x, 0.2f, 1, 2000)) ed_mark_edited();
            begin_row("Cell Size");
            if (ImGui::DragFloat("##nvc", &nm.cell, 0.01f, 0.1f, 5)) ed_mark_edited();
            begin_row("Agent Radius / Height");
            float ah[2] = {nm.agent_radius, nm.agent_height};
            if (ImGui::DragFloat2("##nva", ah, 0.01f, 0.05f, 10)) { nm.agent_radius = ah[0]; nm.agent_height = ah[1]; ed_mark_edited(); }
            begin_row("Max Slope");
            if (ImGui::SliderFloat("##nvsl", &nm.max_slope, 1, 80, "%.0f deg")) ed_mark_edited();
            begin_row("Step Height");
            if (ImGui::DragFloat("##nvst", &nm.step_height, 0.01f, 0, 3)) ed_mark_edited();
            begin_row("Bake");
            if (ImGui::Button(ed_label("Bake Now"), ImVec2(-FLT_MIN, 0))) { z_navmesh_invalidate(); z_navmesh_for(&ed.scene, ed.selected); ed.show_nav = true; }
            ImGui::TextDisabled(ed_text("%s"),ed_text("The mesh is baked from Collider 3D / Terrain shapes; scripts use the Move Along Nav Mesh node."));
            begin_row("Polygon Navmesh Asset");
            static char nav_output[256]="Assets/Navigation.znav";
            ImGui::InputText("##polygonnavfile",nav_output,sizeof nav_output);
            begin_row("Recast Bake");
            static std::string nav_result;
            if(ImGui::Button(ed_label("Bake Polygon Asset"),ImVec2(-FLT_MIN,0))){
                ZNavBuild config=z_poly_nav_defaults();config.cell=nm.cell;config.height=nm.agent_height;config.radius=nm.agent_radius;config.climb=nm.step_height;config.slope=nm.max_slope;
                ZPolyNav *nav=z_poly_nav_build_scene(&ed.scene,config);
                if(nav&&z_poly_nav_save(nav,nav_output))nav_result="Saved "+std::to_string(z_poly_nav_tiles(nav))+" tiles ("+std::to_string(z_poly_nav_bytes(nav))+" bytes)";
                else nav_result="Bake/save failed: check static geometry, settings and output path";
                z_poly_nav_free(nav);
            }
            ImGui::TextWrapped(ed_text("%s"),nav_result.c_str());
            ImGui::TextDisabled(ed_text("%s"),ed_text("Polygon bake uses static world meshes/terrain. Assign the asset to an AI Agent."));
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_LIGHT_PROBE) {
        bool remove_probe = false;
        if (component_header("Light Probe (3D)", &remove_probe, Icon::Light, Z_COMP_LIGHT_PROBE) && begin_props("##probe3d")) {
            begin_row("Radius"); if (ImGui::DragFloat("##prad", &d->light_probe.radius, 0.1f, 0.1f, 1000)) ed_mark_edited();
            begin_row("Intensity"); if (ImGui::DragFloat("##pint", &d->light_probe.intensity, 0.02f, 0, 100)) ed_mark_edited();
            begin_row("Status"); ImGui::TextUnformatted(ed_text(d->light_probe.baked ? "Baked" : "Not baked"));
            ImGui::EndTable(); ImGui::TextWrapped(ed_text("%s"),ed_text("Bake probes in Project Settings > Scene Lighting 3D. Rebake after moving a probe or static geometry."));
        }
        if (remove_probe) { d->mask &= ~Z_COMP_LIGHT_PROBE; ed_mark_edited(); }
    }
    if (d->mask & Z_COMP_LIGHT) {
        if (component_header("Light", &remove_light, Icon::Light, Z_COMP_LIGHT) && begin_props("##light")) {
            ZLight &l = d->light;
            begin_row("Type");
            const char *types[] = {"Point", "Spot", "Global (ambient)", "Directional (3D)"};
            if (ed_combo("##ltype", &l.type, types, 4)) ed_mark_edited();
            begin_row("Color");
            if (ImGui::ColorEdit3("##lcol", &l.color.r)) ed_mark_edited();
            begin_row("Intensity");
            if (ImGui::DragFloat("##lint", &l.intensity, 0.02f, 0, 20, "%.2f")) ed_mark_edited();
            begin_row("Bake Only (3D)");
            if (ImGui::Checkbox("##lbaked", &l.bake_only)) ed_mark_edited();
            if (l.type == Z_LIGHT_DIRECTIONAL) {
                begin_row("Casts Shadows");
                if (ImGui::Checkbox("##ldsh", &l.shadows)) ed_mark_edited();
                ImGui::TableNextRow(); ImGui::TableSetColumnIndex(1);
                ImGui::TextDisabled(ed_text("%s"),ed_text("Shines along its -Z axis (rotate the entity)."));
            } else if (l.type != Z_LIGHT_GLOBAL) {
                begin_row("Radius");
                if (ImGui::DragFloat("##lrad", &l.radius, 0.05f, 0.1f, 200, "%.2f")) ed_mark_edited();
                begin_row("Falloff");
                if (ImGui::DragFloat("##lfo", &l.falloff, 0.02f, 0.1f, 8, "%.2f")) ed_mark_edited();
                if (l.type == Z_LIGHT_SPOT) {
                    begin_row("Direction");
                    if (ImGui::DragFloat("##lang", &l.angle, 0.5f, -360, 360, "%.0f deg")) ed_mark_edited();
                    begin_row("Cone Angle");
                    if (ImGui::DragFloat("##lcone", &l.cone, 0.5f, 1, 360, "%.0f deg")) ed_mark_edited();
                    begin_row("Cone Softness");
                    if (ImGui::DragFloat("##lsoft", &l.cone_soft, 0.5f, 0, 90, "%.0f deg")) ed_mark_edited();
                }
                begin_row("Casts Shadows");
                if (ImGui::Checkbox("##lsh", &l.shadows)) ed_mark_edited();
                if (l.shadows) {
                    begin_row("Shadow Softness");
                    if (ImGui::DragFloat("##lsoft", &l.softness, 0.01f, 0, 3, "%.2f units")) ed_mark_edited();
                }
            }
            ImGui::EndTable();
            if (l.type == Z_LIGHT_GLOBAL) ImGui::TextDisabled(ed_text("%s"),ed_text("Global lights add up to the ambient colour of the scene."));
            else if (l.shadows) ImGui::TextDisabled(ed_text("%s"),ed_text("3D: mesh shadow maps; directional lights use 4 cascades. 2D: collider and tilemap shadows."));
        }
    }
    if (d->mask & Z_COMP_TIMELINE) {
        if (component_header("Timeline Player", &remove_timeline, Icon::Timeline, Z_COMP_TIMELINE) && begin_props("##timeline")) {
            ZTimelinePlayer &tp = d->timeline;
            begin_row(ed_text("Timeline"));
            std::string nm = tp.asset[0] ? std::filesystem::path(tp.asset).filename().string() : "None";
            if (ImGui::Button(nm.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - 52, 0))) ImGui::OpenPopup("##pickTl");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Timeline) { snprintf(tp.asset, sizeof tp.asset, "%s", path); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Edit")) && tp.asset[0]) ed_open_timeline(tp.asset);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickTl")) {
                if (ImGui::Selectable(ed_label("None"))) { tp.asset[0] = 0; ed_mark_edited(); }
                for (auto &a : ed.timeline_assets)
                    if (ImGui::Selectable(a.c_str(), a == tp.asset)) { snprintf(tp.asset, sizeof tp.asset, "%s", a.c_str()); ed_mark_edited(); }
                if (ed.timeline_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No timelines yet: Content Browser > + Add > Timeline"));
                ImGui::EndPopup();
            }
            begin_row("Speed");
            if (ImGui::DragFloat("##tls", &tp.speed, 0.02f, -10, 10, "%.2f")) ed_mark_edited();
            begin_row("Play On Start");
            if (ImGui::Checkbox("##tlp", &tp.play_on_start)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_ANIMATOR) {
        if (component_header("Animator", &remove_anim, Icon::Animation, Z_COMP_ANIMATOR) && begin_props("##animator")) {
            ZAnimator &an = d->animator;
            begin_row("Clip");
            std::string name = an.clip[0] ? std::filesystem::path(an.clip).filename().string() : "None";
            if (ImGui::Button(name.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - 52, 0))) ImGui::OpenPopup("##pickclip");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Animation) { snprintf(an.clip, sizeof an.clip, "%s", path); an.time = 0; ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Edit")) && an.clip[0]) ed_open_clip(an.clip);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickclip")) {
                if (ImGui::Selectable(ed_label("None"))) { an.clip[0] = 0; ed_mark_edited(); }
                for (auto &a : ed.anim_assets)
                    if (ImGui::Selectable(a.c_str(), a == an.clip)) { snprintf(an.clip, sizeof an.clip, "%s", a.c_str()); an.time = 0; ed_mark_edited(); }
                if (ed.anim_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No clips yet: Content Browser > + Add > Animation Clip"));
                ImGui::EndPopup();
            }
            begin_row("Controller");
            {
                std::string cn = an.controller[0] ? std::filesystem::path(an.controller).filename().string() : "None";
                if (ImGui::Button(cn.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - 52, 0))) ImGui::OpenPopup("##pickctrl");
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                        const char *path = (const char *)pl->Data;
                        size_t n = strlen(path);
                        if (n > 6 && !strcmp(path + n - 6, ".zctrl")) { snprintf(an.controller, sizeof an.controller, "%s", path); an.ctrl_init = false; ed_mark_edited(); }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::SameLine();
                if (ImGui::Button(ed_label("Edit##ctrl")) && an.controller[0]) ed_open_ctrl(an.controller);
                if (ImGui::BeginPopup("##pickctrl")) {
                    if (ImGui::Selectable(ed_label("None"))) { an.controller[0] = 0; an.ctrl_init = false; ed_mark_edited(); }
                    for (auto &a : ed.ctrl_assets)
                        if (ImGui::Selectable(a.c_str(), a == an.controller)) { snprintf(an.controller, sizeof an.controller, "%s", a.c_str()); an.ctrl_init = false; ed_mark_edited(); }
                    if (ed.ctrl_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("Content Browser > + Add > Animator Controller"));
                    ImGui::EndPopup();
                }
                if (an.controller[0] && ed.play != PlayState::Edit) { begin_row("State"); ImGui::TextUnformatted(z_animator_state_name(&an)); }
            }
            begin_row("Speed");
            if (ImGui::DragFloat("##aspd", &an.speed, 0.02f, -10, 10, "%.2f")) ed_mark_edited();
            begin_row("Playing");
            if (ImGui::Checkbox("##aplay", &an.playing)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_AUDIO) {
        if (component_header("Audio Source", &remove_audio, Icon::Audio, Z_COMP_AUDIO) && begin_props("##audio")) {
            ZAudioSource &au = d->audio;
            begin_row("Clip");
            std::string name = au.clip[0] ? std::filesystem::path(au.clip).filename().string() : "None";
            if (ImGui::Button(name.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - 52, 0))) ImGui::OpenPopup("##pickaudio");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Audio) { snprintf(au.clip, sizeof au.clip, "%s", path); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Play")) && au.clip[0]) z_audio_play(z_audio_clip_get(au.clip), au.volume, 1.0f, false);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickaudio")) {
                if (ImGui::Selectable(ed_label("None"))) { au.clip[0] = 0; ed_mark_edited(); }
                for (auto &a : ed.audio_assets)
                    if (ImGui::Selectable(a.c_str(), a == au.clip)) { snprintf(au.clip, sizeof au.clip, "%s", a.c_str()); ed_mark_edited(); }
                if (ed.audio_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("Put .wav / .ogg files into Assets/"));
                ImGui::EndPopup();
            }
            begin_row("Inherit clip defaults");
            if(ImGui::Checkbox("##assetdefaults",&au.use_asset_defaults))ed_mark_edited();
            begin_row("Volume multiplier / override");
            if (ImGui::SliderFloat("##vol", &au.volume, 0, 1, "%.2f")) ed_mark_edited();
            ImGui::BeginDisabled(au.use_asset_defaults);
            begin_row("Bus");
            { const char *buses[] = {"SFX", "Music", "UI", "Voice"}; if (ed_combo("##bus", &au.bus, buses, 4)) ed_mark_edited(); }
            begin_row("Streaming WAV/OGG");
            if(ImGui::Checkbox("##streaming",&au.streaming))ed_mark_edited();
            ImGui::EndDisabled();
            begin_row("HRTF (headphones)");
            if(ImGui::Checkbox("##hrtf",&au.hrtf))ed_mark_edited();
            begin_row("Positional");
            if (ImGui::Checkbox("##spatial", &au.spatial)) ed_mark_edited();
            if (au.spatial) {
                begin_row("Min / Max Distance");
                float md[2] = {au.min_dist, au.max_dist};
                if (ImGui::DragFloat2("##md", md, 0.1f, 0, 500)) { au.min_dist = md[0]; au.max_dist = md[1]; ed_mark_edited(); }
            }
            ImGui::BeginDisabled(au.use_asset_defaults);
            begin_row(ed_text("Loop"));
            if (ImGui::Checkbox("##loop", &au.loop)) ed_mark_edited();
            ImGui::EndDisabled();
            begin_row("Play On Start");
            if (ImGui::Checkbox("##pos", &au.play_on_start)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_SCRIPT) {
        if (component_header("Script (Visual)", &remove_script, Icon::Graph, Z_COMP_SCRIPT) && begin_props("##script")) {
            ZScript &sc = d->script;
            begin_row("Graph");
            std::string name = sc.graph[0] ? std::filesystem::path(sc.graph).filename().string() : "None";
            if (ImGui::Button(name.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - 52, 0))) ImGui::OpenPopup("##pickgraph");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Graph) { snprintf(sc.graph, sizeof sc.graph, "%s", path); ed_mark_edited(); }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Edit")) && sc.graph[0]) ed_open_graph(sc.graph);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickgraph")) {
                if (ImGui::Selectable(ed_label("None"))) { sc.graph[0] = 0; ed_mark_edited(); }
                for (auto &g : ed.graph_assets)
                    if (ImGui::Selectable(g.c_str(), g == sc.graph)) { snprintf(sc.graph, sizeof sc.graph, "%s", g.c_str()); ed_mark_edited(); }
                if (ed.graph_assets.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No graphs yet: Content Browser > + Add > Visual Script"));
                ImGui::EndPopup();
            }
            ImGui::EndTable();
            ZGraph local{},resolved{};z_graph_init(&local,"");z_graph_init(&resolved,"");
            if(sc.graph[0]&&z_graph_load(&local,sc.graph)&&z_graph_resolve(&local,&resolved))for(int i=0;i<resolved.var_count;i++){
                ImGui::PushID(i);if(ImGui::TreeNode(resolved.vars[i].name)){
                    ZValue value=resolved.vars[i].value;if(value.type==Z_VALUE_FLOAT)value.number[0]=resolved.vars[i].def;
                    int override=-1;for(int j=0;j<sc.exposed_count;j++)if(!strcmp(sc.exposed[j].name,resolved.vars[i].name)){override=j;if(sc.exposed[j].typed)value=sc.exposed[j].data;else value.number[0]=sc.exposed[j].value;}
                    int type=value.type;if(value_widget(value)){if(value.type!=type)Z_WARN("Instance variable type is defined by Actor class");else if(z_actor_value_override(&ed.scene,ed.selected,resolved.vars[i].name,&value))ed_mark_edited();}
                    if(override>=0&&ImGui::Button(ed_label("Reset to class default"))){memmove(&sc.exposed[override],&sc.exposed[override+1],(--sc.exposed_count-override)*sizeof sc.exposed[0]);ed_mark_edited();}ImGui::TreePop();
                }ImGui::PopID();
            }z_graph_free(&local);z_graph_free(&resolved);
        }
    }
    if (remove_mesh) { d->mask &= ~Z_COMP_MESH; ed_mark_edited(); }
    if (remove_c3d) { d->mask &= ~Z_COMP_COLLIDER3D; ed_mark_edited(); }
    if (remove_b3d) { d->mask &= ~Z_COMP_BODY3D; ed_mark_edited(); }
    if (remove_terrain) { d->mask &= ~Z_COMP_TERRAIN; ed_mark_edited(); }
    if (remove_nav) { d->mask &= ~Z_COMP_NAVMESH; ed_mark_edited(); }
    if (remove_joint) { d->mask &= ~Z_COMP_JOINT; ed_mark_edited(); }
    if (remove_light) { d->mask &= ~Z_COMP_LIGHT; ed_mark_edited(); }
    if (remove_timeline) { d->mask &= ~Z_COMP_TIMELINE; ed_mark_edited(); }
    if (remove_particles) { d->mask &= ~Z_COMP_PARTICLES; ed_mark_edited(); }
    if (remove_tilemap) { z_entity_remove_tilemap(d); ed_mark_edited(); }
    if (remove_ui) { d->mask &= ~Z_COMP_UI; ed_mark_edited(); }
    if (remove_audio) { d->mask &= ~Z_COMP_AUDIO; ed_mark_edited(); }
    if (remove_anim) { d->mask &= ~Z_COMP_ANIMATOR; ed_mark_edited(); }
    if (remove_body) { d->mask &= ~Z_COMP_RIGIDBODY; ed_mark_edited(); }
    if (remove_collider) { d->mask &= ~Z_COMP_COLLIDER; ed_mark_edited(); }
    if (remove_script) { d->mask &= ~Z_COMP_SCRIPT; ed_mark_edited(); }
    if (remove_sprite) { d->mask &= ~Z_COMP_SPRITE; ed_mark_edited(); }
    if (remove_camera) { d->mask &= ~Z_COMP_CAMERA; ed_mark_edited(); }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    float bw = ImGui::GetContentRegionAvail().x;
    if (ImGui::Button(ed_label("Add Component"), ImVec2(bw, 28))) ImGui::OpenPopup("##addcomp");
    ImGui::SetNextWindowSizeConstraints(ImVec2(bw, 0), ImVec2(bw, 400));
    if (ImGui::BeginPopup("##addcomp")) {
        if (ImGui::MenuItem(ed_label("Light Probe (3D)"), nullptr, false, !(d->mask & Z_COMP_LIGHT_PROBE))) { z_entity_add_light_probe(d); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Sprite Renderer"), nullptr, false, !(d->mask & Z_COMP_SPRITE))) {
            d->mask |= Z_COMP_SPRITE;
            d->sprite.color = Z_COLOR_WHITE;
            d->sprite.pixels_per_unit = 64;
            snprintf(d->sprite.texture, sizeof d->sprite.texture, "Assets/Sprites/square.png");
            ed_mark_edited();
        }
        if (ImGui::MenuItem(ed_label("Camera"), nullptr, false, !(d->mask & Z_COMP_CAMERA))) {
            bool first = !z_scene_primary_camera(&ed.scene);
            d->mask |= Z_COMP_CAMERA;
            d->camera = {};
            d->camera.ortho_size = 5.0f;
            d->camera.clear_color = {0.1f, 0.1f, 0.12f, 1};
            d->camera.primary = first;
            z_camera_defaults(&d->camera);
            ed_mark_edited();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ed_label("Rigidbody 2D"), nullptr, false, !(d->mask & Z_COMP_RIGIDBODY))) { z_entity_add_rigidbody(d); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Collider 2D"), nullptr, false, !(d->mask & Z_COMP_COLLIDER))) {
            z_entity_add_collider(d);
            if (d->mask & Z_COMP_SPRITE) d->collider.size = z_sprite_size(&d->sprite);
            ed_mark_edited();
        }
        if (ImGui::MenuItem(ed_label("Script (Visual)"), nullptr, false, !(d->mask & Z_COMP_SCRIPT))) { d->mask |= Z_COMP_SCRIPT; d->script.graph[0] = 0; ed_mark_edited(); }
        if (ImGui::BeginMenu(ed_label("Mesh Renderer (3D)"), !(d->mask & Z_COMP_MESH))) {
            for (int i = 0; i < z_mesh_primitive_count(); i++)
                if (ImGui::MenuItem(z_mesh_primitive_name(i))) { z_entity_add_mesh(d, (std::string("primitive:") + z_mesh_primitive_name(i)).c_str()); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Collider 3D"), !(d->mask & Z_COMP_COLLIDER3D))) {
            if (ImGui::MenuItem(ed_label("Box"))) { z_entity_add_collider3d(d, Z_SHAPE3_BOX); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Sphere"))) { z_entity_add_collider3d(d, Z_SHAPE3_SPHERE); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Capsule"))) { z_entity_add_collider3d(d, Z_SHAPE3_CAPSULE); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(ed_label("Rigidbody 3D"), nullptr, false, !(d->mask & Z_COMP_BODY3D))) { z_entity_add_body3d(d); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Terrain"), nullptr, false, !(d->mask & Z_COMP_TERRAIN))) { z_entity_add_terrain(d); ed_mark_edited(); }
        if(ImGui::MenuItem(ed_label("AI Agent"),nullptr,false,!(d->mask&Z_COMP_AI))){z_entity_add_ai(d);ed_mark_edited();}
        if (ImGui::MenuItem(ed_label("Navigation Mesh"), nullptr, false, !(d->mask & Z_COMP_NAVMESH))) { z_entity_add_navmesh(d); ed_mark_edited(); }
        if (ImGui::BeginMenu(ed_label("Joint 2D"), !(d->mask & Z_COMP_JOINT))) {
            if (ImGui::MenuItem(ed_label("Distance / Spring"))) { z_entity_add_joint(d, Z_JOINT_DISTANCE); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Rope"))) { z_entity_add_joint(d, Z_JOINT_ROPE); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Pin (hinge)"))) { z_entity_add_joint(d, Z_JOINT_PIN); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(ed_label("Light 2D"), !(d->mask & Z_COMP_LIGHT))) {
            if (ImGui::MenuItem(ed_label("Point"))) { z_entity_add_light(d, Z_LIGHT_POINT); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Spot"))) { z_entity_add_light(d, Z_LIGHT_SPOT); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Global (ambient)"))) { z_entity_add_light(d, Z_LIGHT_GLOBAL); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(ed_label("Timeline Player"), nullptr, false, !(d->mask & Z_COMP_TIMELINE))) { z_entity_add_timeline(d); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Tilemap"), nullptr, false, !(d->mask & Z_COMP_TILEMAP))) {
            z_entity_add_tilemap(d, 20, 12);
            snprintf(d->tilemap.tileset, sizeof d->tilemap.tileset, "Assets/Sprites/tileset.png");
            for (int i = 0; i < 7; i++) z_tilemap_set_solid(&d->tilemap, i, true);
            ed_mark_edited();
        }
        if (ImGui::MenuItem(ed_label("Particle System"), nullptr, false, !(d->mask & Z_COMP_PARTICLES))) {
            z_entity_add_particles(d);
            snprintf(d->particles.texture, sizeof d->particles.texture, "Assets/Sprites/particle.png");
            ed_mark_edited();
        }
        if (ImGui::BeginMenu(ed_label("UI Element"), !(d->mask & Z_COMP_UI))) {
            if (ImGui::MenuItem(ed_label("Panel"))) { z_entity_add_ui(d, Z_UI_PANEL); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Text"))) { z_entity_add_ui(d, Z_UI_TEXT); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Button"))) { z_entity_add_ui(d, Z_UI_BUTTON); ed_mark_edited(); }
            if (ImGui::MenuItem(ed_label("Image"))) { z_entity_add_ui(d, Z_UI_IMAGE); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(ed_label("Animator"), nullptr, false, !(d->mask & Z_COMP_ANIMATOR))) { z_entity_add_animator(d); ed_mark_edited(); }
        if (ImGui::MenuItem(ed_label("Audio Source"), nullptr, false, !(d->mask & Z_COMP_AUDIO))) { z_entity_add_audio(d); ed_mark_edited(); }
        ImGui::BeginDisabled();
        ImGui::TextDisabled(ed_text("%s"),ed_text("Coming soon: joints, lights"));
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::End();
}
