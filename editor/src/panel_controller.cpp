// Animator Controller editor: parameters, states (clip + speed), transitions with conditions, and a small state diagram.
#include "editor.h"

#include <algorithm>
#include <filesystem>

namespace {

void dirty() { ed.ctrl_dirty = true; }

void clip_picker(const char *id, char *clip) {
    std::string nm = clip[0] ? std::filesystem::path(clip).filename().string() : "None";
    if (ImGui::Button(nm.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup(id);
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            const char *path = (const char *)pl->Data;
            size_t n = strlen(path);
            if (n > 6 && !strcmp(path + n - 6, ".zanim")) { snprintf(clip, 256, "%s", path); dirty(); }
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopup(id)) {
        if (ImGui::Selectable(ed_label("None"))) { clip[0] = 0; dirty(); }
        for (auto &a : ed.anim_assets)
            if (ImGui::Selectable(a.c_str(), a == clip)) { snprintf(clip, 256, "%s", a.c_str()); dirty(); }
        ImGui::EndPopup();
    }
}

std::string state_label(const ZAnimController &c, int i) {
    if (i < 0) return "Any State";
    return i < c.state_count ? c.states[i].name : "?";
}

void state_combo(const char *id, const ZAnimController &c, int *v, bool allow_any) {
    ImGui::SetNextItemWidth(110);
    if (ImGui::BeginCombo(id, state_label(c, *v).c_str())) {
        if (allow_any && ImGui::Selectable(ed_label("Any State"), *v == -1)) { *v = -1; dirty(); }
        for (int i = 0; i < c.state_count; i++)
            if (ImGui::Selectable(c.states[i].name, *v == i)) { *v = i; dirty(); }
        ImGui::EndCombo();
    }
}

void diagram(const ZAnimController &c, float height) {
    ImVec2 p0 = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
    ImVec2 size(avail.x, height);
    ImGui::InvisibleButton("##diagram", size);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(24, 25, 29, 255), 4);
    int n = c.state_count;
    if (n == 0) return;
    ImVec2 ctr(p0.x + size.x * 0.5f, p0.y + size.y * 0.5f);
    float rx = size.x * 0.5f - 70, ry = size.y * 0.5f - 24;
    std::vector<ImVec2> pos(n);
    for (int i = 0; i < n; i++) {
        float a = n == 1 ? 0 : (float)i / (float)n * 6.2831853f - 1.5707963f;
        pos[i] = n == 1 ? ctr : ImVec2(ctr.x + cosf(a) * rx, ctr.y + sinf(a) * ry);
    }
    const float hw = 52, hh = 15;
    for (int i = 0; i < c.transition_count; i++) {
        const ZAnimTransition &t = c.transitions[i];
        if (t.to < 0 || t.to >= n) continue;
        ImVec2 a, b = pos[t.to];
        if (t.from < 0) a = ImVec2(b.x - 90, b.y - 40);
        else if (t.from < n) a = pos[t.from];
        else continue;
        if (t.from == t.to) continue;
        ImVec2 d(b.x - a.x, b.y - a.y);
        float len = sqrtf(d.x * d.x + d.y * d.y);
        if (len < 1) continue;
        ImVec2 u(d.x / len, d.y / len), nrm(-u.y * 4, u.x * 4);   // offset so opposite transitions do not overlap
        float cut = fminf(hw / fmaxf(fabsf(u.x), 0.001f), hh / fmaxf(fabsf(u.y), 0.001f));
        ImVec2 s(a.x + u.x * (t.from < 0 ? 0 : cut) + nrm.x, a.y + u.y * (t.from < 0 ? 0 : cut) + nrm.y);
        ImVec2 e(b.x - u.x * (cut + 2) + nrm.x, b.y - u.y * (cut + 2) + nrm.y);
        ImU32 col = t.from < 0 ? IM_COL32(230, 170, 90, 220) : IM_COL32(150, 160, 190, 220);
        dl->AddLine(s, e, col, 1.5f);
        ImVec2 l(e.x - u.x * 8 - u.y * 4, e.y - u.y * 8 + u.x * 4), r(e.x - u.x * 8 + u.y * 4, e.y - u.y * 8 - u.x * 4);
        dl->AddTriangleFilled(e, l, r, col);
    }
    for (int i = 0; i < n; i++) {
        bool def = i == c.default_state;
        dl->AddRectFilled(ImVec2(pos[i].x - hw, pos[i].y - hh), ImVec2(pos[i].x + hw, pos[i].y + hh), def ? IM_COL32(210, 120, 40, 255) : IM_COL32(61, 90, 150, 255), 5);
        const char *nm = c.states[i].name;
        ImVec2 ts = ImGui::CalcTextSize(nm);
        dl->AddText(ImVec2(pos[i].x - ts.x * 0.5f, pos[i].y - ts.y * 0.5f), IM_COL32_WHITE, nm);
    }
}

}  // namespace

void panel_controller() {
    if (!ed.show_ctrl) return;
    if (ed.focus_ctrl) { ImGui::SetNextWindowFocus(); ed.focus_ctrl = false; }
    ImGui::SetNextWindowSize(ImVec2(560, 620), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Animator Controller"), &ed.show_ctrl)) { ImGui::End(); return; }
    if (!ed.ctrl_open) {
        ImGui::TextDisabled(ed_text("%s"),ed_text("No controller open. Double-click a .zctrl in the Content Browser"));
        ImGui::TextDisabled(ed_text("%s"),ed_text("(+ Add > Animator Controller), or press Edit on an Animator component."));
        ImGui::End();
        return;
    }
    ZAnimController &c = ed.ctrl;
    ed_rescan_assets(false);
    ImGui::Text(ed_text("%s"), c.path);
    if (ed.ctrl_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    ImGui::SameLine(ImGui::GetWindowWidth() - 80);
    if (ImGui::Button(ed_label("Save"))) ed_save_ctrl();
    ImGui::Separator();

    diagram(c, 190);

    if (ImGui::CollapsingHeader(ed_label("Parameters"), ImGuiTreeNodeFlags_DefaultOpen)) {
        int del = -1;
        for (int i = 0; i < c.param_count; i++) {
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(140);
            if (ImGui::InputText("##pn", c.param_names[i], sizeof c.param_names[i])) dirty();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90);
            if (ImGui::DragFloat("##pd", &c.param_defaults[i], 0.05f)) dirty();
            ImGui::SameLine();
            if (ImGui::SmallButton(ed_label("x"))) del = i;
            ImGui::PopID();
        }
        if (del >= 0) {   // remove and fix indexes used by conditions
            for (int i = del; i + 1 < c.param_count; i++) { memcpy(c.param_names[i], c.param_names[i + 1], 32); c.param_defaults[i] = c.param_defaults[i + 1]; }
            c.param_count--;
            for (int i = 0; i < c.transition_count; i++) {
                ZAnimTransition &t = c.transitions[i];
                for (int k = 0; k < t.cond_count; k++) if (t.conds[k].param == del) { t.conds[k] = t.conds[--t.cond_count]; k--; } else if (t.conds[k].param > del) t.conds[k].param--;
            }
            dirty();
        }
        if (c.param_count < Z_CTRL_MAX_PARAMS && ImGui::SmallButton(ed_label("+ Parameter"))) {
            snprintf(c.param_names[c.param_count], 32, "param%d", c.param_count + 1);
            c.param_defaults[c.param_count++] = 0;
            dirty();
        }
        ImGui::TextDisabled(ed_text("%s"),ed_text("Scripts set them with the Set Animator Parameter node. Bool = 0 / 1."));
    }
    if (ImGui::CollapsingHeader(ed_label("States"), ImGuiTreeNodeFlags_DefaultOpen)) {
        int del = -1;
        for (int i = 0; i < c.state_count; i++) {
            ImGui::PushID(1000 + i);
            ImGui::SetNextItemWidth(110);
            if (ImGui::InputText("##sn", c.states[i].name, sizeof c.states[i].name)) dirty();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160);
            clip_picker("##sc", c.states[i].clip);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(60);
            if (ImGui::DragFloat("##ss", &c.states[i].speed, 0.02f, 0.1f, 8, "x%.2f")) dirty();
            ImGui::SameLine();
            if (ImGui::RadioButton("##def", c.default_state == i)) { c.default_state = i; dirty(); }
            ImGui::SetItemTooltip(ed_text("%s"),ed_text("Default state"));
            ImGui::SameLine();
            if (ImGui::SmallButton(ed_label("x"))) del = i;
            ImGui::PopID();
        }
        if (del >= 0) {
            for (int i = del; i + 1 < c.state_count; i++) c.states[i] = c.states[i + 1];
            c.state_count--;
            int w = 0;
            for (int i = 0; i < c.transition_count; i++) {
                ZAnimTransition t = c.transitions[i];
                if (t.from == del || t.to == del) continue;
                if (t.from > del) t.from--;
                if (t.to > del) t.to--;
                c.transitions[w++] = t;
            }
            c.transition_count = w;
            if (c.default_state >= c.state_count) c.default_state = 0;
            dirty();
        }
        if (c.state_count < Z_CTRL_MAX_STATES && ImGui::SmallButton(ed_label("+ State"))) {
            ZAnimState &st = c.states[c.state_count++];
            memset(&st, 0, sizeof st);
            snprintf(st.name, sizeof st.name, "State%d", c.state_count);
            st.speed = 1;
            dirty();
        }
    }
    if (ImGui::CollapsingHeader(ed_label("Transitions"), ImGuiTreeNodeFlags_DefaultOpen)) {
        static const char *ops[] = {">", "<", "==", "!="};
        int del = -1;
        for (int i = 0; i < c.transition_count; i++) {
            ZAnimTransition &t = c.transitions[i];
            ImGui::PushID(2000 + i);
            ImGui::Separator();
            state_combo("##from", c, &t.from, true);
            ImGui::SameLine(); ImGui::TextUnformatted(ed_text("->")); ImGui::SameLine();
            state_combo("##to", c, &t.to, false);
            ImGui::SameLine();
            if (ImGui::Checkbox(ed_label("Exit time"), &t.has_exit_time)) dirty();
            if (t.has_exit_time) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70);
                if (ImGui::DragFloat("##et", &t.exit_time, 0.01f, 0, 4, "%.2f")) dirty();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(ed_label("x"))) del = i;
            int delc = -1;
            for (int k = 0; k < t.cond_count; k++) {
                ImGui::PushID(k);
                ImGui::Indent(16);
                ImGui::SetNextItemWidth(110);
                ZAnimCond &cd = t.conds[k];
                if (ImGui::BeginCombo("##cp", cd.param >= 0 && cd.param < c.param_count ? c.param_names[cd.param] : "?")) {
                    for (int p = 0; p < c.param_count; p++) if (ImGui::Selectable(c.param_names[p], cd.param == p)) { cd.param = p; dirty(); }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(50);
                if (ed_combo("##co", &cd.op, ops, 4)) dirty();
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70);
                if (ImGui::DragFloat("##cv", &cd.value, 0.05f)) dirty();
                ImGui::SameLine();
                if (ImGui::SmallButton(ed_label("-"))) delc = k;
                ImGui::Unindent(16);
                ImGui::PopID();
            }
            if (delc >= 0) { for (int k = delc; k + 1 < t.cond_count; k++) t.conds[k] = t.conds[k + 1]; t.cond_count--; dirty(); }
            if (t.cond_count < Z_CTRL_MAX_CONDS && c.param_count > 0) {
                ImGui::Indent(16);
                if (ImGui::SmallButton(ed_label("+ Condition"))) { t.conds[t.cond_count++] = ZAnimCond{0, Z_COND_GREATER, 0.5f}; dirty(); }
                ImGui::Unindent(16);
            }
            ImGui::PopID();
        }
        if (del >= 0) { for (int i = del; i + 1 < c.transition_count; i++) c.transitions[i] = c.transitions[i + 1]; c.transition_count--; dirty(); }
        ImGui::Separator();
        if (c.transition_count < Z_CTRL_MAX_TRANSITIONS && c.state_count > 1 && ImGui::SmallButton(ed_label("+ Transition"))) {
            ZAnimTransition &t = c.transitions[c.transition_count++];
            t = ZAnimTransition{};
            t.from = 0; t.to = 1;
            dirty();
        }
    }
    ImGui::End();
}
