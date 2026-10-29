// Project Settings: identity, display, physics and save options, plus a viewer for the save data.
#include "editor.h"

#include <algorithm>
#include <filesystem>

namespace {

bool section(const char *label) { return ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen); }

void row(const char *label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

bool begin_table(const char *id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings)) return false;
    ImGui::TableSetupColumn("l", ImGuiTableColumnFlags_WidthFixed, 170);
    ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

void changed() { ed.settings_dirty = true; }

}  // namespace

void panel_settings() {
    if (!ed.show_settings) return;
    if (ed.focus_settings) { ImGui::SetNextWindowFocus(); ed.focus_settings = false; }
    ImGui::SetNextWindowSize(ImVec2(520, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Project Settings", &ed.show_settings)) { ImGui::End(); return; }
    ZProjectSettings &st = ed.settings;

    ImGui::TextDisabled("%s", ed.settings_path.c_str());
    if (ed.settings_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    ImGui::SameLine(ImGui::GetWindowWidth() - 150);
    if (ImGui::Button("Save")) ed_save_settings();
    ImGui::SameLine();
    if (ImGui::Button("Revert")) ed_load_settings();
    ImGui::Separator();

    if (section("General") && begin_table("##general")) {
        row("Product Name");
        if (ImGui::InputText("##prod", st.product, sizeof st.product)) changed();
        row("Company");
        if (ImGui::InputText("##comp", st.company, sizeof st.company)) changed();
        row("Version");
        if (ImGui::InputText("##ver", st.version, sizeof st.version)) changed();
        row("Window Icon");
        {
            ed_rescan_assets(false);
            const ZTexture *icon = z_texture_cache_get(st.icon);
            if (icon) { ImGui::Image(tex_id(*icon), ImVec2(24, 24)); ImGui::SameLine(); }
            std::string nm = st.icon[0] ? std::filesystem::path(st.icon).filename().string() : "None";
            if (ImGui::Button(nm.c_str(), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##icon");
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const char *path = (const char *)pl->Data;
                    if (icon_for_path(path, false) == Icon::Image) { snprintf(st.icon, sizeof st.icon, "%s", path); changed(); }
                }
                ImGui::EndDragDropTarget();
            }
            if (ImGui::BeginPopup("##icon")) {
                if (ImGui::Selectable("None")) { st.icon[0] = 0; changed(); }
                for (auto &a : ed.image_assets) if (ImGui::Selectable(a.c_str(), a == st.icon)) { snprintf(st.icon, sizeof st.icon, "%s", a.c_str()); changed(); }
                ImGui::EndPopup();
            }
        }
        row("Start Scene");
        if (ImGui::BeginCombo("##start", st.start_scene[0] ? st.start_scene : "(none)")) {
            for (auto &sc : ed.scene_assets) if (ImGui::Selectable(sc.c_str(), sc == st.start_scene)) { snprintf(st.start_scene, sizeof st.start_scene, "%s", sc.c_str()); changed(); }
            ImGui::EndCombo();
        }
        ImGui::EndTable();
    }

    if (section("Display") && begin_table("##display")) {
        row("Window Size");
        {
            int wh[2] = {st.width, st.height};
            if (ImGui::DragInt2("##size", wh, 4, 160, 7680, "%d px")) { st.width = std::max(160, wh[0]); st.height = std::max(120, wh[1]); changed(); }
        }
        row("Presets");
        {
            static const struct { const char *label; int w, h; } presets[] = {{"720p", 1280, 720}, {"1080p", 1920, 1080}, {"4:3", 1024, 768}, {"Small", 800, 600}};
            for (auto &p : presets) {
                if (ImGui::SmallButton(p.label)) { st.width = p.w; st.height = p.h; changed(); }
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
        row("Fullscreen");
        if (ImGui::Checkbox("##fs", &st.fullscreen)) changed();
        row("Resizable");
        if (ImGui::Checkbox("##rs", &st.resizable)) changed();
        row("VSync");
        if (ImGui::Checkbox("##vs", &st.vsync)) changed();
        row("FPS Cap (0 = off)");
        if (ImGui::DragInt("##fps", &st.fps_cap, 1, 0, 1000)) { st.fps_cap = std::max(0, st.fps_cap); changed(); }
        ImGui::EndTable();
    }

    if (section("Physics") && begin_table("##physics")) {
        row("Gravity");
        if (ImGui::DragFloat2("##grav", &st.gravity.x, 0.05f, -100, 100, "%.2f")) changed();
        row("Solver Iterations");
        if (ImGui::DragInt("##it", &st.physics_iterations, 0.2f, 1, 64)) changed();
        row("Simulation Rate");
        {
            float hz = 1.0f / std::max(0.001f, st.physics_step);
            if (ImGui::DragFloat("##hz", &hz, 1.0f, 10, 480, "%.0f Hz")) { st.physics_step = 1.0f / std::max(10.0f, hz); changed(); }
        }
        ImGui::EndTable();
        ImGui::TextDisabled("Applied in Play mode and in built games.");
    }

    if (section("Saves") && begin_table("##saves")) {
        row("Default Slot");
        if (ImGui::DragInt("##slot", &st.default_slot, 0.1f, 1, 99)) { st.default_slot = std::max(1, st.default_slot); changed(); }
        row("Save On Quit");
        if (ImGui::Checkbox("##aq", &st.autosave_on_quit)) changed();
        ImGui::EndTable();
        char dir[512] = "";
        z_user_data_dir(st.product, dir, sizeof dir);
        ImGui::TextDisabled("Built game saves to: %s", dir);
        ImGui::TextDisabled("Editor play sessions save to: <project>/Saves");

        ImGui::Spacing();
        ImGui::TextUnformatted("Save data (current play / editor session)");
        for (int slot = 1; slot <= 5; slot++) {
            char label[16];
            snprintf(label, sizeof label, "Slot %d", slot);
            bool on = ed.saves_view_slot == slot;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 1.0f, 1));
            if (ImGui::SmallButton(label)) { ed.saves_view_slot = slot; z_save_select_slot(slot); }
            if (on) ImGui::PopStyleColor();
            if (slot < 5) ImGui::SameLine();
        }
        if (z_save_current_slot() != ed.saves_view_slot && ed.play == PlayState::Edit) z_save_select_slot(ed.saves_view_slot);
        if (z_save_count() == 0) ImGui::TextDisabled(z_save_slot_exists(z_save_current_slot()) ? "Slot is empty." : "No save file for this slot yet.");
        if (ImGui::BeginTable("##kv", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Key");
            ImGui::TableSetupColumn("Value");
            ImGui::TableHeadersRow();
            for (int i = 0; i < z_save_count(); i++) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(z_save_key_at(i));
                ImGui::TableSetColumnIndex(1);
                if (z_save_is_string_at(i)) ImGui::Text("\"%s\"", z_save_string_at(i)); else ImGui::Text("%g", z_save_float_at(i));
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Delete This Slot")) z_save_delete_slot(z_save_current_slot());
        ImGui::SameLine();
        if (ImGui::Button("Write To Disk")) z_save_flush();
    }
    if (section("Build") && begin_table("##build")) {
        row("Pack Assets");
        if (ImGui::Checkbox("##pack", &st.pack_assets)) changed();
        ImGui::SetItemTooltip("Writes Assets into a single data.zpak next to the game instead of copying the folder");
        ImGui::EndTable();
    }
    if (section("Localization") && begin_table("##loc")) {
        row("String Table (.zloc)");
        if (ImGui::InputText("##loc", st.localization, sizeof st.localization)) changed();
        row("Start Language");
        if (ImGui::InputText("##lang", st.language, sizeof st.language)) changed();
        ImGui::EndTable();
        ImGui::TextDisabled("UI text starting with # is a key: #menu.start. Graphs switch language with Set Language.");
    }
    if (section("Input Actions")) {
        static int listen = -1;
        const ZInput *in = ed.window ? z_window_input(ed.window) : nullptr;
        ZInputMap &m = ed.actions;
        if (listen >= 0 && listen < m.count) {
            z_gamepad_poll(&m.pad);
            ZInputAction &a = m.actions[listen];
            bool got = false;
            if (in) {
                for (int k = 1; k < Z_KEY_COUNT && !got; k++)
                    if (in->key_pressed[k] && k != Z_KEY_ESCAPE) { z_input_action_bind(&a, Z_BIND_KEY, k); got = true; }
            }
            for (int b = 0; b < Z_PAD_BUTTON_COUNT && !got; b++) if (m.pad.button[b]) { z_input_action_bind(&a, Z_BIND_PAD_BUTTON, b); got = true; }
            for (int x = 0; x < Z_PAD_AXIS_COUNT && !got; x++) {
                if (m.pad.axis[x] > 0.7f) { z_input_action_bind(&a, Z_BIND_PAD_AXIS_POS, x); got = true; }
                else if (m.pad.axis[x] < -0.7f && x != Z_PAD_LT && x != Z_PAD_RT) { z_input_action_bind(&a, Z_BIND_PAD_AXIS_NEG, x); got = true; }
            }
            if (got || (in && in->key_pressed[Z_KEY_ESCAPE])) { listen = -1; if (got) ed.actions_dirty = true; }
        } else {
            listen = -1;
        }
        static const char *pad_buttons[] = {"A", "B", "X", "Y", "LB", "RB", "Back", "Start", "Guide", "L3", "R3", "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right"};
        static const char *pad_axes[] = {"Left Stick X", "Left Stick Y", "LT", "Right Stick X", "Right Stick Y", "RT"};
        static const char *mouse_names[] = {"Mouse Left", "Mouse Right", "Mouse Middle"};
        int remove_action = -1;
        for (int i = 0; i < m.count; i++) {
            ZInputAction &a = m.actions[i];
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(110);
            if (ImGui::InputText("##name", a.name, sizeof a.name)) ed.actions_dirty = true;
            int remove_bind = -1;
            for (int k = 0; k < a.binding_count; k++) {
                ZBinding b = a.bindings[k];
                char label[48];
                switch (b.type) {
                case Z_BIND_KEY: snprintf(label, sizeof label, "%s", z_key_name(b.code)); break;
                case Z_BIND_MOUSE: snprintf(label, sizeof label, "%s", b.code >= 0 && b.code < 3 ? mouse_names[b.code] : "Mouse"); break;
                case Z_BIND_PAD_BUTTON: snprintf(label, sizeof label, "Pad %s", b.code >= 0 && b.code < Z_PAD_BUTTON_COUNT ? pad_buttons[b.code] : "?"); break;
                default: snprintf(label, sizeof label, "Pad %s%s", b.type == Z_BIND_PAD_AXIS_POS ? "+" : "-", b.code >= 0 && b.code < Z_PAD_AXIS_COUNT ? pad_axes[b.code] : "?"); break;
                }
                ImGui::SameLine();
                ImGui::PushID(k);
                if (ImGui::SmallButton(label)) remove_bind = k;
                ImGui::SetItemTooltip("Click to remove");
                ImGui::PopID();
            }
            if (remove_bind >= 0) {
                for (int k = remove_bind; k + 1 < a.binding_count; k++) a.bindings[k] = a.bindings[k + 1];
                a.binding_count--;
                ed.actions_dirty = true;
            }
            ImGui::SameLine();
            if (listen == i) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "press a key or pad input...");
            else if (ImGui::SmallButton("+ Bind")) listen = i;
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) remove_action = i;
            ImGui::PopID();
        }
        if (remove_action >= 0) {
            for (int i = remove_action; i + 1 < m.count; i++) m.actions[i] = m.actions[i + 1];
            m.count--; listen = -1; ed.actions_dirty = true;
        }
        if (ImGui::Button("Add Action")) {
            char nm[32];
            snprintf(nm, sizeof nm, "Action%d", m.count + 1);
            z_input_action_add(&m, nm);
            ed.actions_dirty = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        if (ImGui::SliderFloat("Stick dead zone", &m.deadzone, 0.0f, 0.9f, "%.2f")) ed.actions_dirty = true;
        if (ed.actions_dirty) {
            ImGui::SameLine();
            if (ImGui::Button("Save Actions")) ed_save_actions();
        }
        ImGui::TextDisabled("Graphs read actions with Action Value / Down / Pressed / Axis nodes. File: Assets/input.zinput");
    }
    ImGui::End();
}
