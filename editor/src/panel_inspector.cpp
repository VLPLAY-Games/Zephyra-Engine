// Inspector panel: name/active, transform and component editors.
#include "editor.h"

#include <filesystem>

static bool begin_row(const char *label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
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

static bool component_header(const char *label, bool *removed, Icon icon) {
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
    dl->AddText(ImVec2(mn.x + 48, cy - ImGui::GetFontSize() * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), label);
    if (removed) {
        if (ImGui::BeginPopupContextItem("##ctx")) {
            if (ImGui::MenuItem("Remove Component")) *removed = true;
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
    if (t) ImGui::TextDisabled("%d x %d", t->width, t->height);
    else if (sp->texture[0]) ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Missing file");
    if (ImGui::SmallButton("Select")) ImGui::OpenPopup("##pick");
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) { sp->texture[0] = 0; ed_mark_edited(); }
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
        if (ed.image_assets.empty()) ImGui::TextDisabled("No images in Assets/");
        ImGui::EndPopup();
    }
    ImGui::Dummy(ImVec2(0, 2));
}

void panel_inspector() {
    if (!ed.show_inspector) return;
    if (!ImGui::Begin("Inspector", &ed.show_inspector)) { ImGui::End(); return; }

    ZEntityData *d = z_entity_get(&ed.scene, ed.selected);
    if (!d) {
        ImVec2 sz = ImGui::GetContentRegionAvail();
        const char *msg = "Select an entity to inspect it";
        ImGui::SetCursorPos(ImVec2((ImGui::GetWindowWidth() - ImGui::CalcTextSize(msg).x) * 0.5f, sz.y * 0.4f));
        ImGui::TextDisabled("%s", msg);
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
    ImGui::TextDisabled("ID %u", ed.selected & 0xFFFFF);
    if (d->prefab[0]) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.7f, 1.0f, 1));
        ImGui::Text("Prefab: %s", std::filesystem::path(d->prefab).filename().string().c_str());
        ImGui::PopStyleColor();
        if (ImGui::SmallButton("Apply")) ed_apply_prefab(ed.selected);
        ImGui::SameLine();
        if (ImGui::SmallButton("Revert")) { ed_revert_prefab(ed.selected); ImGui::End(); return; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Unpack")) ed_unpack_prefab(ed.selected);
        ImGui::SameLine();
        if (ImGui::SmallButton("Select Asset")) { ed.content_dir = std::filesystem::path(d->prefab).parent_path().generic_string(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Apply writes this object to the prefab and updates all other instances in the scene.\nRevert reloads it from the prefab file.");
    }
    ImGui::Spacing();

    // Transform
    if (component_header("Transform", nullptr, Icon::Move) && begin_props("##transform")) {
        ZTransform &t = d->transform;
        if (vec2_row("Position", &t.position.x, 0.02f, 0)) ed_mark_edited();
        begin_row("Rotation");
        if (ImGui::DragFloat("##rot", &t.rotation, 0.5f, 0, 0, "%.2f deg")) ed_mark_edited();
        if (vec2_row("Scale", &t.scale.x, 0.01f, 1)) ed_mark_edited();
        ImGui::EndTable();
    }

    bool remove_sprite = false, remove_camera = false;
    if (d->mask & Z_COMP_SPRITE) {
        if (component_header("Sprite Renderer", &remove_sprite, Icon::Sprite) && begin_props("##sprite")) {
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
            begin_row("Pixels / Unit");
            if (ImGui::DragFloat("##ppu", &sp.pixels_per_unit, 0.5f, 1, 4096, "%.1f")) ed_mark_edited();
            begin_row("Sorting Layer");
            if (ImGui::DragInt("##layer", &sp.layer, 0.2f, -1000, 1000)) ed_mark_edited();
            begin_row("Flip");
            if (ImGui::Checkbox("X##fx", &sp.flip_x)) ed_mark_edited();
            ImGui::SameLine();
            if (ImGui::Checkbox("Y##fy", &sp.flip_y)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_CAMERA) {
        if (component_header("Camera", &remove_camera, Icon::Camera) && begin_props("##camera")) {
            ZCamera &c = d->camera;
            begin_row("Orthographic Size");
            if (ImGui::DragFloat("##os", &c.ortho_size, 0.05f, 0.05f, 1000.0f, "%.2f")) ed_mark_edited();
            begin_row("Background");
            if (ImGui::ColorEdit4("##bg", &c.clear_color.r, ImGuiColorEditFlags_NoAlpha)) ed_mark_edited();
            begin_row("Primary");
            if (ImGui::Checkbox("##primary", &c.primary)) {
                if (c.primary)
                    Z_SCENE_FOREACH(&ed.scene, other)
                        if (other != ed.selected) z_entity_get(&ed.scene, other)->camera.primary = false;
                ed_mark_edited();
            }
            ImGui::EndTable();
        }
    }
    bool remove_ui = false;
    bool remove_body = false, remove_collider = false, remove_script = false, remove_audio = false, remove_anim = false;
    if (d->mask & Z_COMP_RIGIDBODY) {
        if (component_header("Rigidbody 2D", &remove_body, Icon::Body) && begin_props("##body")) {
            ZRigidbody &b = d->body;
            begin_row("Body Type");
            const char *types[] = {"Static", "Dynamic", "Kinematic"};
            int t = (int)b.type;
            if (ImGui::Combo("##type", &t, types, 3)) { b.type = (ZBodyType)t; ed_mark_edited(); }
            if (b.type == Z_BODY_DYNAMIC) {
                begin_row("Mass");
                if (ImGui::DragFloat("##mass", &b.mass, 0.05f, 0.001f, 10000.0f, "%.3f")) ed_mark_edited();
                begin_row("Gravity Scale");
                if (ImGui::DragFloat("##gs", &b.gravity_scale, 0.02f, -10, 10, "%.2f")) ed_mark_edited();
                begin_row("Linear Drag");
                if (ImGui::DragFloat("##ld", &b.linear_drag, 0.02f, 0, 100, "%.2f")) ed_mark_edited();
                begin_row("Angular Drag");
                if (ImGui::DragFloat("##ad", &b.angular_drag, 0.02f, 0, 100, "%.2f")) ed_mark_edited();
                begin_row("Fixed Rotation");
                if (ImGui::Checkbox("##fr", &b.fixed_rotation)) ed_mark_edited();
            }
            if (ed.play != PlayState::Edit) {
                begin_row("Velocity");
                ImGui::TextDisabled("%.2f, %.2f", b.velocity.x, b.velocity.y);
            }
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_COLLIDER) {
        if (component_header("Collider 2D", &remove_collider, Icon::Collider) && begin_props("##collider")) {
            ZCollider &c = d->collider;
            begin_row("Shape");
            const char *shapes[] = {"Box", "Circle"};
            int sh = (int)c.shape;
            if (ImGui::Combo("##shape", &sh, shapes, 2)) { c.shape = (ZShapeType)sh; ed_mark_edited(); }
            if (c.shape == Z_SHAPE_BOX) {
                if (vec2_row("Size", &c.size.x, 0.02f, 1)) ed_mark_edited();
            } else {
                begin_row("Radius");
                if (ImGui::DragFloat("##r", &c.radius, 0.01f, 0.01f, 1000, "%.3f")) ed_mark_edited();
            }
            if (vec2_row("Offset", &c.offset.x, 0.02f, 0)) ed_mark_edited();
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
        if (component_header("UI Element", &remove_ui, Icon::UIElement) && begin_props("##ui")) {
            ZUI &u = d->ui;
            begin_row("Type");
            const char *types[] = {"Panel", "Text", "Image", "Button"};
            int t = (int)u.type;
            if (ImGui::Combo("##uitype", &t, types, 4)) { u.type = (ZUIType)t; ed_mark_edited(); }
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
                if (ImGui::Button("Stretch", ImVec2(96, 22))) { u.anchor = Z_ANCHOR_STRETCH; ed_mark_edited(); }
                if (st) ImGui::PopStyleColor();
            }
            if (u.anchor == Z_ANCHOR_STRETCH) {
                if (vec2_row("Margin", &u.offset.x, 0.5f, 0, "%.0f")) ed_mark_edited();
            } else {
                if (vec2_row("Offset (px)", &u.offset.x, 0.5f, 0, "%.0f")) ed_mark_edited();
                if (vec2_row("Size (px)", &u.size.x, 0.5f, 100, "%.0f")) ed_mark_edited();
                if (vec2_row("Pivot", &u.pivot.x, 0.01f, 0.5f, "%.2f")) ed_mark_edited();
            }
            begin_row(u.type == Z_UI_TEXT ? "Text Color" : "Color");
            if (ImGui::ColorEdit4("##uicol", &u.color.r, ImGuiColorEditFlags_AlphaBar)) ed_mark_edited();
            if (u.type == Z_UI_TEXT || u.type == Z_UI_BUTTON) {
                begin_row("Text");
                if (ImGui::InputTextMultiline("##uitext", u.text, sizeof u.text, ImVec2(-FLT_MIN, 54))) ed_mark_edited();
                begin_row("Font Size");
                if (ImGui::DragFloat("##uifs", &u.font_size, 0.2f, 6, 64, "%.0f px")) ed_mark_edited();
                begin_row("Align");
                const char *aligns[] = {"Left", "Center", "Right"};
                if (ImGui::Combo("##uialign", &u.align, aligns, 3)) ed_mark_edited();
            }
            if (u.type == Z_UI_IMAGE) {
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
            if (u.type == Z_UI_BUTTON) {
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
    if (d->mask & Z_COMP_ANIMATOR) {
        if (component_header("Animator", &remove_anim, Icon::Animation) && begin_props("##animator")) {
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
            if (ImGui::Button("Edit") && an.clip[0]) ed_open_clip(an.clip);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickclip")) {
                if (ImGui::Selectable("None")) { an.clip[0] = 0; ed_mark_edited(); }
                for (auto &a : ed.anim_assets)
                    if (ImGui::Selectable(a.c_str(), a == an.clip)) { snprintf(an.clip, sizeof an.clip, "%s", a.c_str()); an.time = 0; ed_mark_edited(); }
                if (ed.anim_assets.empty()) ImGui::TextDisabled("No clips yet: Content Browser > + Add > Animation Clip");
                ImGui::EndPopup();
            }
            begin_row("Speed");
            if (ImGui::DragFloat("##aspd", &an.speed, 0.02f, -10, 10, "%.2f")) ed_mark_edited();
            begin_row("Playing");
            if (ImGui::Checkbox("##aplay", &an.playing)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_AUDIO) {
        if (component_header("Audio Source", &remove_audio, Icon::Audio) && begin_props("##audio")) {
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
            if (ImGui::Button("Play") && au.clip[0]) z_audio_play(z_audio_clip_get(au.clip), au.volume, 1.0f, false);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickaudio")) {
                if (ImGui::Selectable("None")) { au.clip[0] = 0; ed_mark_edited(); }
                for (auto &a : ed.audio_assets)
                    if (ImGui::Selectable(a.c_str(), a == au.clip)) { snprintf(au.clip, sizeof au.clip, "%s", a.c_str()); ed_mark_edited(); }
                if (ed.audio_assets.empty()) ImGui::TextDisabled("Put .wav / .ogg files into Assets/");
                ImGui::EndPopup();
            }
            begin_row("Volume");
            if (ImGui::SliderFloat("##vol", &au.volume, 0, 1, "%.2f")) ed_mark_edited();
            begin_row("Loop");
            if (ImGui::Checkbox("##loop", &au.loop)) ed_mark_edited();
            begin_row("Play On Start");
            if (ImGui::Checkbox("##pos", &au.play_on_start)) ed_mark_edited();
            ImGui::EndTable();
        }
    }
    if (d->mask & Z_COMP_SCRIPT) {
        if (component_header("Script (Visual)", &remove_script, Icon::Graph) && begin_props("##script")) {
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
            if (ImGui::Button("Edit") && sc.graph[0]) ed_open_graph(sc.graph);
            ed_rescan_assets(false);
            if (ImGui::BeginPopup("##pickgraph")) {
                if (ImGui::Selectable("None")) { sc.graph[0] = 0; ed_mark_edited(); }
                for (auto &g : ed.graph_assets)
                    if (ImGui::Selectable(g.c_str(), g == sc.graph)) { snprintf(sc.graph, sizeof sc.graph, "%s", g.c_str()); ed_mark_edited(); }
                if (ed.graph_assets.empty()) ImGui::TextDisabled("No graphs yet: Content Browser > + Add > Visual Script");
                ImGui::EndPopup();
            }
            ImGui::EndTable();
        }
    }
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
    if (ImGui::Button("Add Component", ImVec2(bw, 28))) ImGui::OpenPopup("##addcomp");
    ImGui::SetNextWindowSizeConstraints(ImVec2(bw, 0), ImVec2(bw, 400));
    if (ImGui::BeginPopup("##addcomp")) {
        if (ImGui::MenuItem("Sprite Renderer", nullptr, false, !(d->mask & Z_COMP_SPRITE))) {
            d->mask |= Z_COMP_SPRITE;
            d->sprite.color = Z_COLOR_WHITE;
            d->sprite.pixels_per_unit = 64;
            snprintf(d->sprite.texture, sizeof d->sprite.texture, "Assets/Sprites/square.png");
            ed_mark_edited();
        }
        if (ImGui::MenuItem("Camera", nullptr, false, !(d->mask & Z_COMP_CAMERA))) {
            bool first = !z_scene_primary_camera(&ed.scene);
            d->mask |= Z_COMP_CAMERA;
            d->camera = {5.0f, {0.1f, 0.1f, 0.12f, 1}, first};
            ed_mark_edited();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Rigidbody 2D", nullptr, false, !(d->mask & Z_COMP_RIGIDBODY))) { z_entity_add_rigidbody(d); ed_mark_edited(); }
        if (ImGui::MenuItem("Collider 2D", nullptr, false, !(d->mask & Z_COMP_COLLIDER))) {
            z_entity_add_collider(d);
            if (d->mask & Z_COMP_SPRITE) d->collider.size = z_sprite_size(&d->sprite);
            ed_mark_edited();
        }
        if (ImGui::MenuItem("Script (Visual)", nullptr, false, !(d->mask & Z_COMP_SCRIPT))) { d->mask |= Z_COMP_SCRIPT; d->script.graph[0] = 0; ed_mark_edited(); }
        if (ImGui::BeginMenu("UI Element", !(d->mask & Z_COMP_UI))) {
            if (ImGui::MenuItem("Panel")) { z_entity_add_ui(d, Z_UI_PANEL); ed_mark_edited(); }
            if (ImGui::MenuItem("Text")) { z_entity_add_ui(d, Z_UI_TEXT); ed_mark_edited(); }
            if (ImGui::MenuItem("Button")) { z_entity_add_ui(d, Z_UI_BUTTON); ed_mark_edited(); }
            if (ImGui::MenuItem("Image")) { z_entity_add_ui(d, Z_UI_IMAGE); ed_mark_edited(); }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Animator", nullptr, false, !(d->mask & Z_COMP_ANIMATOR))) { z_entity_add_animator(d); ed_mark_edited(); }
        if (ImGui::MenuItem("Audio Source", nullptr, false, !(d->mask & Z_COMP_AUDIO))) { z_entity_add_audio(d); ed_mark_edited(); }
        ImGui::BeginDisabled();
        ImGui::TextDisabled("Coming soon: Particles, Tilemap");
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::End();
}
