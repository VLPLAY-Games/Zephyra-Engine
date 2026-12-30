// Timeline editor: tracks, keyframes, scrubbing and a preview that is rolled back on reset.
#include "editor.h"

#include <algorithm>
#include <filesystem>

namespace {

const float kLabelW = 190, kRowH = 28, kRulerH = 24;

void mark() { ed.timeline_dirty = true; }

void begin_preview() {
    if (ed.timeline_preview) return;
    z_scene_free(&ed.timeline_backup);
    z_scene_copy(&ed.timeline_backup, &ed.scene);
    ed.timeline_preview = true;
}

// Reads the target's current values into a key so recording a pose is one click.
void record_key(const ZTrack &tr, ZKeyframe &k) {
    ZEntity e = Z_NULL_ENTITY;
    if (tr.target[0]) Z_SCENE_FOREACH(&ed.scene, c) if (!strcmp(z_entity_get(&ed.scene, c)->name, tr.target)) e = c;
    const ZEntityData *d = z_entity_get_const(&ed.scene, e);
    if (!d) return;
    switch (tr.type) {
    case Z_TRACK_POSITION3: k.v[0] = d->transform.position.x; k.v[1] = d->transform.position.y; k.v[2] = d->transform.z; break;
    case Z_TRACK_ROTATION3: k.v[0] = d->transform.rot_x; k.v[1] = d->transform.rot_y; k.v[2] = d->transform.rotation; break;
    case Z_TRACK_SCALE3: k.v[0] = d->transform.scale.x; k.v[1] = d->transform.scale.y; k.v[2] = d->transform.scale_z; break;
    case Z_TRACK_POSITION: k.v[0] = d->transform.position.x; k.v[1] = d->transform.position.y; break;
    case Z_TRACK_ROTATION: k.v[0] = d->transform.rotation; break;
    case Z_TRACK_SCALE: k.v[0] = d->transform.scale.x; k.v[1] = d->transform.scale.y; break;
    case Z_TRACK_COLOR: {
        ZColor c = (d->mask & Z_COMP_UI) ? d->ui.color : d->sprite.color;
        k.v[0] = c.r; k.v[1] = c.g; k.v[2] = c.b; k.v[3] = c.a;
        break;
    }
    case Z_TRACK_ACTIVE: k.v[0] = d->active ? 1.0f : 0.0f; break;
    default: break;
    }
}

void apply_preview(float prev, float now, bool fire) {
    begin_preview();
    z_timeline_apply(&ed.scene, ed.timeline, ed.selected, prev, now, fire);
}

}  // namespace

void panel_timeline() {
    if (!ed.show_timeline) return;
    if (ed.focus_timeline_tab) { ImGui::SetNextWindowFocus(); ed.focus_timeline_tab = false; }
    if (!ImGui::Begin(ed_label("Timeline"), &ed.show_timeline)) { ImGui::End(); return; }
    if (!ed.timeline_open || !ed.timeline) {
        ImGui::TextDisabled(ed_text("%s"),ed_text("No timeline open. Double-click a .ztimeline in the Content Browser"));
        ImGui::TextDisabled(ed_text("%s"),ed_text("(+ Add > Timeline), or press Edit on a Timeline Player component."));
        ImGui::End();
        return;
    }
    ZTimeline &tl = *ed.timeline;

    // ---- header and transport
    ImGui::Text(ed_text("%s"), tl.path);
    if (ed.timeline_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    ImGui::SameLine(ImGui::GetWindowWidth() - 70);
    if (ImGui::Button(ed_label("Save"))) ed_save_timeline();

    if (ImGui::Button(ed_label(ed.tl_playing ? "Pause" : "Play"), ImVec2(60, 0))) {
        if (ed.play != PlayState::Edit) Z_WARN("Stop play mode first: the timeline preview edits the scene");
        else {
            ed.tl_playing = !ed.tl_playing;
            if (ed.tl_playing && ed.tl_time >= tl.duration) ed.tl_time = 0;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Reset"), ImVec2(60, 0))) ed_timeline_preview_end();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    float t_edit = ed.tl_time;
    if (ImGui::DragFloat("##time", &t_edit, 0.01f, 0, tl.duration, "t = %.2f s") && ed.play == PlayState::Edit) {
        float prev = ed.tl_time;
        ed.tl_time = z_clamp(t_edit, 0, tl.duration);
        apply_preview(prev, ed.tl_time, false);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    if (ImGui::DragFloat("##dur", &tl.duration, 0.05f, 0.1f, 600, "length %.1f s")) mark();
    ImGui::SameLine();
    if (ImGui::Checkbox(ed_label("Loop"), &tl.loop)) mark();
    ImGui::SameLine();
    if (ImGui::Button(ed_label("+ Track"))) ImGui::OpenPopup("##addtrack");
    if (ed.timeline_preview) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "PREVIEW - scene changes are discarded on Reset");
    }
    if (ImGui::BeginPopup("##addtrack")) {
        static int type = Z_TRACK_POSITION;
        static char target[64];
        ImGui::SetNextItemWidth(180);
        if (ImGui::BeginCombo("##ttype", z_track_type_name(type))) {
            for (int i = 0; i < Z_TRACK_TYPE_COUNT; i++) if (ImGui::Selectable(z_track_type_name(i), i == type)) type = i;
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(180);
        if (ImGui::BeginCombo("##ttarget", target[0] ? target : "(entity with the player)")) {
            if (ImGui::Selectable(ed_label("(entity with the player)"))) target[0] = 0;
            Z_SCENE_FOREACH(&ed.scene, e)
                if (ImGui::Selectable(z_entity_get(&ed.scene, e)->name, !strcmp(target, z_entity_get(&ed.scene, e)->name))) snprintf(target, sizeof target, "%s", z_entity_get(&ed.scene, e)->name);
            ImGui::EndCombo();
        }
        if (ImGui::Button(ed_label("Add Track"), ImVec2(180, 0)) && tl.track_count < Z_TL_MAX_TRACKS) {
            ZTrack &tr = tl.tracks[tl.track_count];
            memset(&tr, 0, sizeof tr);
            tr.type = type;
            snprintf(tr.target, sizeof tr.target, "%s", target);
            ed.tl_track = tl.track_count++;
            ed.tl_key = -1;
            mark();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::Separator();

    // ---- playback of the preview
    if (ed.tl_playing && ed.play == PlayState::Edit) {
        float prev = ed.tl_time;
        ed.tl_time += ed.dt;
        bool wrap = false;
        if (ed.tl_time >= tl.duration) {
            if (tl.loop) { wrap = true; ed.tl_time = fmodf(ed.tl_time, tl.duration); } else { ed.tl_time = tl.duration; ed.tl_playing = false; }
        }
        apply_preview(prev, wrap ? tl.duration : ed.tl_time, true);
        if (wrap) apply_preview(-1.0f, ed.tl_time, true);
    }

    // ---- track labels + canvas
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float avail_w = ImGui::GetContentRegionAvail().x, canvas_w = std::max(100.0f, avail_w - kLabelW - 12);
    float pps = canvas_w / std::max(0.1f, tl.duration);
    int rows = std::max(1, tl.track_count);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 cv0(origin.x + kLabelW, origin.y), cv1(cv0.x + canvas_w, origin.y + kRulerH + rows * kRowH);
    dl->AddRectFilled(origin, ImVec2(cv1.x, cv1.y), IM_COL32(26, 27, 31, 255));

    // ruler
    float step = pps > 160 ? 0.1f : pps > 60 ? 0.25f : pps > 30 ? 0.5f : 1.0f;
    for (float t = 0; t <= tl.duration + 1e-4f; t += step) {
        float x = cv0.x + t * pps;
        bool whole = fabsf(t - roundf(t)) < 1e-3f;
        dl->AddLine(ImVec2(x, cv0.y + (whole ? 4 : 12)), ImVec2(x, cv1.y), whole ? IM_COL32(255, 255, 255, 40) : IM_COL32(255, 255, 255, 14));
        if (whole) { char b[16]; snprintf(b, sizeof b, "%.0fs", t); dl->AddText(ImVec2(x + 3, cv0.y + 3), IM_COL32(170, 172, 180, 255), b); }
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##tlcanvas", ImVec2(cv1.x - origin.x, cv1.y - origin.y), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    static int drag_track = -1, drag_key = -1;
    bool preview_ok = ed.play == PlayState::Edit;

    int hit_track = -1, hit_key = -1;
    for (int i = 0; i < tl.track_count; i++) {
        ZTrack &tr = tl.tracks[i];
        float y0 = cv0.y + kRulerH + i * kRowH, cy = y0 + kRowH * 0.5f;
        bool sel_row = ed.tl_track == i;
        dl->AddRectFilled(ImVec2(origin.x, y0), ImVec2(cv1.x, y0 + kRowH - 1), sel_row ? IM_COL32(44, 58, 86, 255) : (i % 2 ? IM_COL32(32, 33, 38, 255) : IM_COL32(36, 37, 42, 255)));
        char label[96];
        snprintf(label, sizeof label, "%s  %s", z_track_type_name(tr.type), tr.target[0] ? tr.target : "(self)");
        dl->PushClipRect(ImVec2(origin.x, y0), ImVec2(origin.x + kLabelW - 4, y0 + kRowH), true);
        dl->AddText(ImVec2(origin.x + 8, cy - ImGui::GetFontSize() * 0.5f), IM_COL32(225, 226, 232, 255), label);
        dl->PopClipRect();
        for (int k = 0; k < tr.key_count; k++) {
            ImVec2 c(cv0.x + tr.keys[k].time * pps, cy);
            bool sel = ed.tl_track == i && ed.tl_key == k;
            ImU32 col = z_track_is_event(tr.type) ? IM_COL32(255, 170, 80, 255) : IM_COL32(120, 190, 255, 255);
            if (sel) col = IM_COL32(255, 235, 90, 255);
            dl->AddQuadFilled(ImVec2(c.x, c.y - 7), ImVec2(c.x + 7, c.y), ImVec2(c.x, c.y + 7), ImVec2(c.x - 7, c.y), col);
            if (hovered && hypotf(mouse.x - c.x, mouse.y - c.y) < 8) { hit_track = i; hit_key = k; }
        }
    }
    if (!tl.track_count) dl->AddText(ImVec2(cv0.x + 10, cv0.y + kRulerH + 8), IM_COL32(130, 134, 142, 255), "Add a track with + Track, then double-click a row to add keyframes.");

    float time_at_mouse = z_clamp((mouse.x - cv0.x) / pps, 0, tl.duration);
    int row_at_mouse = (int)((mouse.y - cv0.y - kRulerH) / kRowH);
    bool in_ruler = mouse.y < cv0.y + kRulerH;

    if (hovered && ImGui::IsMouseClicked(0)) {
        if (hit_key >= 0) { ed.tl_track = hit_track; ed.tl_key = hit_key; drag_track = hit_track; drag_key = hit_key; }
        else if (in_ruler && mouse.x >= cv0.x && preview_ok) { float prev = ed.tl_time; ed.tl_time = time_at_mouse; ed.tl_playing = false; apply_preview(prev, ed.tl_time, false); }
        else if (row_at_mouse >= 0 && row_at_mouse < tl.track_count) { ed.tl_track = row_at_mouse; ed.tl_key = -1; }
    }
    if (hovered && ImGui::IsMouseDoubleClicked(0) && hit_key < 0 && !in_ruler && row_at_mouse >= 0 && row_at_mouse < tl.track_count && mouse.x >= cv0.x) {
        ZTrack &tr = tl.tracks[row_at_mouse];
        ZKeyframe k = {};
        k.time = roundf(time_at_mouse * 20.0f) / 20.0f;
        k.v[0] = tr.type == Z_TRACK_BURST ? 20.0f : tr.type == Z_TRACK_SOUND ? 1.0f : tr.type == Z_TRACK_SCALE ? 1.0f : 0.0f;
        if (tr.type == Z_TRACK_SCALE) k.v[1] = 1;
        if (tr.type == Z_TRACK_SCALE3) k.v[0] = k.v[1] = k.v[2] = 1;
        if (tr.type == Z_TRACK_COLOR) k.v[0] = k.v[1] = k.v[2] = k.v[3] = 1;
        record_key(tr, k);
        int idx = z_timeline_add_key(&tr, &k);
        ed.tl_track = row_at_mouse; ed.tl_key = idx;
        mark();
    }
    if (drag_key >= 0 && active && ImGui::IsMouseDown(0) && drag_track < tl.track_count) {   // drag a key in time
        ZTrack &tr = tl.tracks[drag_track];
        if (drag_key < tr.key_count) {
            float nt = roundf(time_at_mouse * 20.0f) / 20.0f;
            if (nt != tr.keys[drag_key].time) { tr.keys[drag_key].time = nt; mark(); }
        }
    }
    if (drag_key >= 0 && !ImGui::IsMouseDown(0)) {
        if (drag_track < tl.track_count) {
            ZTrack &tr = tl.tracks[drag_track];
            float t = drag_key < tr.key_count ? tr.keys[drag_key].time : 0;
            z_timeline_sort_keys(&tr);
            for (int k = 0; k < tr.key_count; k++) if (tr.keys[k].time == t) ed.tl_key = k;
        }
        drag_key = drag_track = -1;
    }
    if (hovered && ImGui::IsMouseClicked(1) && hit_key >= 0) { z_timeline_remove_key(&tl.tracks[hit_track], hit_key); ed.tl_key = -1; mark(); }
    // playhead
    float px = cv0.x + ed.tl_time * pps;
    dl->AddLine(ImVec2(px, cv0.y), ImVec2(px, cv1.y), IM_COL32(255, 80, 80, 255), 2.0f);
    dl->AddTriangleFilled(ImVec2(px - 6, cv0.y), ImVec2(px + 6, cv0.y), ImVec2(px, cv0.y + 9), IM_COL32(255, 80, 80, 255));
    ImGui::SetCursorScreenPos(ImVec2(origin.x, cv1.y + 8));

    // ---- selected track / key editor
    ImGui::Separator();
    if (ed.tl_track >= 0 && ed.tl_track < tl.track_count) {
        ZTrack &tr = tl.tracks[ed.tl_track];
        ImGui::Text(ed_text("Track: %s"), z_track_type_name(tr.type));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180);
        if (ImGui::BeginCombo("##target", tr.target[0] ? tr.target : "(entity with the player)")) {
            if (ImGui::Selectable(ed_label("(entity with the player)"))) { tr.target[0] = 0; mark(); }
            Z_SCENE_FOREACH(&ed.scene, e)
                if (ImGui::Selectable(z_entity_get(&ed.scene, e)->name, !strcmp(tr.target, z_entity_get(&ed.scene, e)->name))) { snprintf(tr.target, sizeof tr.target, "%s", z_entity_get(&ed.scene, e)->name); mark(); }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Delete Track"))) {
            for (int i = ed.tl_track; i + 1 < tl.track_count; i++) tl.tracks[i] = tl.tracks[i + 1];
            tl.track_count--;
            ed.tl_track = ed.tl_key = -1;
            mark();
        } else if (ed.tl_key >= 0 && ed.tl_key < tr.key_count) {
            ZKeyframe &k = tr.keys[ed.tl_key];
            ImGui::Text(ed_text("Key %d"), ed.tl_key);
            ImGui::SetNextItemWidth(110);
            if (ImGui::DragFloat(ed_label("Time"), &k.time, 0.01f, 0, tl.duration, "%.2f s")) { k.time = z_clamp(k.time, 0, tl.duration); mark(); }
            if (!z_track_is_event(tr.type)) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(110);
                const char *interps[] = {"Linear", "Step", "Smooth"};
                if (ed_combo("To next", &k.interp, interps, 3)) mark();
            }
            ImGui::SetNextItemWidth(260);
            switch (tr.type) {
            case Z_TRACK_CAMERA:
                if(ImGui::InputText(ed_label("Source camera"),k.text,sizeof k.text)|ImGui::DragFloat(ed_label("Blend-in seconds"),k.v,.01f,0,30))mark();
                break;
            case Z_TRACK_EVENT: case Z_TRACK_ANIM_PARAMETER:
                if(ImGui::InputText(ed_label("Event / parameter"),k.text,sizeof k.text))mark();
                if(ImGui::DragFloat(ed_label("Value"),k.v,.01f))mark();
                break;
            case Z_TRACK_CAMERA_FOV: case Z_TRACK_LIGHT_INTENSITY:
                if(ImGui::DragFloat(ed_label("Value"),k.v,.01f))mark();
                break;
            case Z_TRACK_POSITION3: case Z_TRACK_ROTATION3: case Z_TRACK_SCALE3:
                if (ImGui::DragFloat3(ed_label("XYZ"), k.v, 0.02f)) mark();
                break;
            case Z_TRACK_POSITION: case Z_TRACK_SCALE: if (ImGui::DragFloat2(ed_label("Value"), k.v, 0.02f)) mark(); break;
            case Z_TRACK_ROTATION: if (ImGui::DragFloat(ed_label("Degrees"), &k.v[0], 0.5f)) mark(); break;
            case Z_TRACK_COLOR: if (ImGui::ColorEdit4(ed_label("Color"), k.v, ImGuiColorEditFlags_AlphaBar)) mark(); break;
            case Z_TRACK_ACTIVE: { bool on = k.v[0] != 0; if (ImGui::Checkbox(ed_label("Active"), &on)) { k.v[0] = on ? 1.0f : 0.0f; mark(); } break; }
            case Z_TRACK_BURST: if (ImGui::DragFloat(ed_label("Particles"), &k.v[0], 0.5f, 1, 5000, "%.0f")) mark(); break;
            case Z_TRACK_SOUND: case Z_TRACK_ANIMATION: {
                const std::vector<std::string> &list = tr.type == Z_TRACK_SOUND ? ed.audio_assets : ed.anim_assets;
                if (ImGui::BeginCombo(ed_label("Asset"), k.text[0] ? k.text : "(choose)")) {
                    for (auto &a : list) if (ImGui::Selectable(a.c_str(), a == k.text)) { snprintf(k.text, sizeof k.text, "%s", a.c_str()); mark(); }
                    ImGui::EndCombo();
                }
                if (tr.type == Z_TRACK_SOUND) { ImGui::SetNextItemWidth(260); if (ImGui::SliderFloat(ed_label("Volume"), &k.v[0], 0, 1)) mark(); }
                break;
            }
            }

            if(!z_track_is_event(tr.type)&&ImGui::CollapsingHeader(ed_label("Curve editor"))){
                static int channel=0;ImGui::SliderInt(ed_label("Channel"),&channel,0,3);
                float lo=0,hi=1;for(int i=0;i<tr.key_count;i++){lo=std::min(lo,tr.keys[i].v[channel]);hi=std::max(hi,tr.keys[i].v[channel]);}float pad=(hi-lo)*.1f;lo-=pad;hi+=pad;
                ImVec2 p=ImGui::GetCursorScreenPos(),sz(ImGui::GetContentRegionAvail().x,150);ImGui::InvisibleButton("Curve canvas",sz);auto*draw=ImGui::GetWindowDrawList();draw->AddRectFilled(p,ImVec2(p.x+sz.x,p.y+sz.y),IM_COL32(20,23,28,255));
                auto screen=[&](float t,float v){return ImVec2(p.x+t/std::max(.01f,tl.duration)*sz.x,p.y+sz.y-(v-lo)/(hi-lo)*sz.y);};float v[4];ImVec2 prev{};for(int i=0;i<=256;i++){float time=tl.duration*i/256.f;if(z_timeline_sample(&tr,time,v)){auto pt=screen(time,v[channel]);if(i)draw->AddLine(prev,pt,IM_COL32(90,210,140,255),2);prev=pt;}}
                for(int i=0;i<tr.key_count;i++){auto pt=screen(tr.keys[i].time,tr.keys[i].v[channel]);draw->AddCircleFilled(pt,5,i==ed.tl_key?IM_COL32(255,190,50,255):~0u);if(ImGui::IsItemHovered()&&ImGui::IsMouseClicked(0)&&hypotf(pt.x-ImGui::GetIO().MousePos.x,pt.y-ImGui::GetIO().MousePos.y)<10)ed.tl_key=i;}
                if(ImGui::IsItemActive()&&ImGui::IsMouseDragging(0)&&ed.tl_key>=0){auto&key=tr.keys[ed.tl_key];key.time=z_clamp((ImGui::GetIO().MousePos.x-p.x)/sz.x*tl.duration,0,tl.duration);key.v[channel]=lo+(p.y+sz.y-ImGui::GetIO().MousePos.y)/sz.y*(hi-lo);mark();}
                if(ImGui::IsItemDeactivatedAfterEdit()||ImGui::IsMouseReleased(0))z_timeline_sort_keys(&tr);
            }
            if (!z_track_is_event(tr.type) && ImGui::Button(ed_label("Record current values"))) { record_key(tr, k); mark(); }
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Delete Key"))) { z_timeline_remove_key(&tr, ed.tl_key); ed.tl_key = -1; mark(); }
        } else {
            ImGui::TextDisabled(ed_text("%s"),ed_text("Double-click the row to add a keyframe; click a key to edit it, right-click to delete."));
        }
    } else {
        ImGui::TextDisabled(ed_text("%s"),ed_text("Select a track. Scrub on the ruler to preview; Reset restores the scene."));
    }
    ImGui::End();
}
