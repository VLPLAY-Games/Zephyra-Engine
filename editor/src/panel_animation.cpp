// Animation Clip editor: sprite sheet grid, frame sequence, live preview.
#include "editor.h"

#include <algorithm>

void panel_animation() {
    if (!ed.show_anim) return;
    if (ed.focus_anim_tab) { ImGui::SetNextWindowFocus(); ed.focus_anim_tab = false; }
    if (!ImGui::Begin(ed_label("Animation Clip"), &ed.show_anim)) { ImGui::End(); return; }
    if (!ed.clip_open) {
        ImGui::TextDisabled(ed_text("%s"),ed_text("No clip open. Double-click a .zanim in the Content Browser"));
        ImGui::TextDisabled(ed_text("%s"),ed_text("(+ Add > Animation Clip), or press Edit on an Animator component."));
        ImGui::End();
        return;
    }
    ZAnimClip &c = ed.clip;
    static bool playing = true;
    auto dirty = [&]() { ed.clip_dirty = true; };

    ImGui::Text(ed_text("%s"), c.path);
    if (ed.clip_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    ImGui::SameLine(ImGui::GetWindowWidth() - 80);
    if (ImGui::Button(ed_label("Save"))) ed_save_clip();
    ImGui::Separator();

    // ---- properties
    ImGui::BeginChild("##props", ImVec2(250, 0), ImGuiChildFlags_Borders);
    ImGui::TextDisabled(ed_text("%s"),ed_text("SPRITE SHEET"));
    ed_rescan_assets(false);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string cur = c.texture[0] ? c.texture : "(none)";
    if (ImGui::BeginCombo("##tex", cur.c_str())) {
        for (auto &a : ed.image_assets)
            if (ImGui::Selectable(a.c_str(), a == c.texture)) { snprintf(c.texture, sizeof c.texture, "%s", a.c_str()); dirty(); }
        ImGui::EndCombo();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            const char *path = (const char *)pl->Data;
            if (icon_for_path(path, false) == Icon::Image) { snprintf(c.texture, sizeof c.texture, "%s", path); dirty(); }
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if(ImGui::InputTextWithHint("##atlas",ed_text("Atlas (.zatlas)"),c.atlas,sizeof c.atlas))dirty();
    const ZSpriteAtlas *atlas=z_sprite_atlas_get(c.atlas);
    if(atlas) {
        if(ImGui::Button(ed_label("Use all named regions"))) {
            c.region_count=std::min(atlas->count,Z_ANIM_MAX_FRAMES);c.frame_count=0;
            for(int i=0;i<c.region_count;i++)snprintf(c.regions[i],sizeof c.regions[i],"%s",atlas->regions[i].name);
            dirty();
        }
        ImGui::TextDisabled(ed_text("%d named regions"),c.region_count);
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::DragInt("##cols", &c.cols, 0.2f, 1, 64, "Columns %d")) { c.cols = std::max(1, c.cols); dirty(); }
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::DragInt("##rows", &c.rows, 0.2f, 1, 64, "Rows %d")) { c.rows = std::max(1, c.rows); dirty(); }
    ImGui::Spacing();
    ImGui::TextDisabled(ed_text("%s"),ed_text("PLAYBACK"));
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::DragFloat("##fps", &c.fps, 0.1f, 0.1f, 120, "%.1f frames/sec")) dirty();
    if (ImGui::Checkbox(ed_label("Loop"), &c.loop)) dirty();
    ImGui::Spacing();
    ImGui::TextDisabled(ed_text("SEQUENCE (%d frames)"), z_anim_clip_length(&c));
    if (c.frame_count == 0) ImGui::TextWrapped(ed_text("%s"),ed_text("All cells, left to right. Click cells in the sheet to build a custom order."));
    for (int i = 0; i < c.frame_count; i++) {
        ImGui::PushID(i);
        if (ImGui::SmallButton(std::to_string(c.frames[i]).c_str())) {   // click a chip to remove it
            for (int k = i; k + 1 < c.frame_count; k++) c.frames[k] = c.frames[k + 1];
            c.frame_count--;
            dirty();
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
        if ((i + 1) % 6) ImGui::SameLine();
    }
    ImGui::NewLine();
    if (c.frame_count && ImGui::Button(ed_label("Use all cells"), ImVec2(-FLT_MIN, 0))) { c.frame_count = 0; dirty(); }
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- sheet + preview
    ImGui::BeginChild("##view", ImVec2(0, 0));
    if (playing) ed.clip_preview_time += ed.dt;
    const ZTexture *tex = z_texture_cache_get(z_anim_clip_texture(&c));

    ImGui::TextDisabled(ed_text("%s"),ed_text("PREVIEW"));
    ImVec2 box(140, 140), p = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + box.x, p.y + box.y), IM_COL32(30, 31, 35, 255), 6);
    int cell = z_anim_sheet_cell_at(&c, ed.clip_preview_time);
    if (tex) {
        ZRect uv = z_anim_cell_uv(&c, cell);
        float fw = (float)tex->width * uv.w, fh = (float)tex->height * uv.h;
        float s = std::min((box.x - 16) / fw, (box.y - 16) / fh);
        ImVec2 sz(fw * s, fh * s), o(p.x + (box.x - sz.x) * 0.5f, p.y + (box.y - sz.y) * 0.5f);
        dl->AddImage(tex_id(*tex), o, ImVec2(o.x + sz.x, o.y + sz.y), ImVec2(uv.x, uv.y), ImVec2(uv.x + uv.w, uv.y + uv.h));
    }
    ImGui::Dummy(box);
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (ImGui::Button(ed_label(playing ? "Pause" : "Play"), ImVec2(80, 0))) playing = !playing;
    if (ImGui::Button(ed_label("Restart"), ImVec2(80, 0))) ed.clip_preview_time = 0;
    ImGui::TextDisabled(ed_text("frame cell %d"), cell);
    ImGui::TextDisabled(ed_text("%.2f s long"), z_anim_clip_duration(&c));
    ImGui::EndGroup();
    ImGui::Spacing();

    ImGui::TextDisabled(ed_text("%s"),ed_text("SHEET - click a cell to append it to the sequence"));
    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (!tex) {
        ImGui::TextDisabled(ed_text("%s"),ed_text("Pick a texture to see the sheet."));
    } else if(c.atlas[0]) {
        for(int i=0;i<c.region_count;i++) {
            ZRect region=z_anim_cell_uv(&c,i);
            if(ImGui::Selectable(c.regions[i],i==cell)&&c.frame_count<Z_ANIM_MAX_FRAMES){c.frames[c.frame_count++]=i;dirty();}
            ImGui::SameLine();
            ImGui::Image(tex_id(*tex),ImVec2(32,32),ImVec2(region.x,region.y),ImVec2(region.x+region.w,region.y+region.h));
        }
    } else {
        float s = std::min(avail.x / (float)tex->width, avail.y / (float)tex->height);
        s = std::min(s, 4.0f);
        ImVec2 sz((float)tex->width * s, (float)tex->height * s), o = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(o, ImVec2(o.x + sz.x, o.y + sz.y), IM_COL32(40, 42, 46, 255));
        dl->AddImage(tex_id(*tex), o, ImVec2(o.x + sz.x, o.y + sz.y));
        ImGui::InvisibleButton("##sheet", sz);
        bool hovered = ImGui::IsItemHovered();
        float cw = sz.x / (float)c.cols, ch = sz.y / (float)c.rows;
        for (int i = 0; i <= c.cols; i++) dl->AddLine(ImVec2(o.x + i * cw, o.y), ImVec2(o.x + i * cw, o.y + sz.y), IM_COL32(255, 255, 255, 60));
        for (int i = 0; i <= c.rows; i++) dl->AddLine(ImVec2(o.x, o.y + i * ch), ImVec2(o.x + sz.x, o.y + i * ch), IM_COL32(255, 255, 255, 60));
        for (int r = 0; r < c.rows; r++)
            for (int k = 0; k < c.cols; k++) {
                ImVec2 a(o.x + k * cw, o.y + r * ch);
                char num[16];
                snprintf(num, sizeof num, "%d", r * c.cols + k);
                dl->AddText(ImVec2(a.x + 3, a.y + 2), IM_COL32(255, 255, 255, 140), num);
            }
        int cr = cell / c.cols, cc = cell % c.cols;
        dl->AddRect(ImVec2(o.x + cc * cw, o.y + cr * ch), ImVec2(o.x + (cc + 1) * cw, o.y + (cr + 1) * ch), IM_COL32(255, 220, 70, 255), 0.0f, 2.0f);
        if (hovered && ImGui::IsMouseClicked(0) && c.frame_count < Z_ANIM_MAX_FRAMES) {
            ImVec2 m = ImGui::GetIO().MousePos;
            int col = std::clamp((int)((m.x - o.x) / cw), 0, c.cols - 1), row = std::clamp((int)((m.y - o.y) / ch), 0, c.rows - 1);
            if (c.frame_count == 0) ed.clip_preview_time = 0;
            c.frames[c.frame_count++] = row * c.cols + col;
            dirty();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}
