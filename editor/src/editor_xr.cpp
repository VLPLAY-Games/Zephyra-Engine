#include "editor.h"
#include "editor_xr.h"
#include "zephyra/xr_app.h"
#include "zephyra/audio.h"
#include <filesystem>
static ZXrApp *app;
static ZXrSettings xr_settings;
static bool loaded, invalid;
static std::string loaded_project, status;
static void load() {
    if (loaded && loaded_project == ed.settings_path)
        return;
    loaded = true;
    loaded_project = ed.settings_path;
    invalid = false;
    z_xr_settings_defaults(&xr_settings);
    char error[512];
    if (z_file_exists(Z_XR_PROJECT_PATH) && !z_xr_settings_load(&xr_settings, Z_XR_PROJECT_PATH, error, sizeof error)) {
        status = error;
        invalid = true;
    }
}
void ed_xr_stop() {
    if (app) {
        z_xr_app_destroy(app);
        app = nullptr;
        z_window_set_vsync(ed.window, ed.settings.vsync);
        ed.game_input = {};
    }
}
void ed_xr_scene_change() {
    if (app)
        z_xr_app_scene_will_change(app);
}
static bool start_xr() {
    char error[512]{};
    if (invalid || !z_xr_settings_validate(&xr_settings)) {
        status = "Invalid XR settings";
        return false;
    }
    if (ed.play == PlayState::Edit)
        ed_play();
    if (ed.play == PlayState::Edit)
        return false;
    char user[512];
    z_user_data_dir(ed.settings.product, user, sizeof user);
    std::string saved = std::string(user) + "/xr-controls";
    app = z_xr_app_create(ed.window, &xr_settings, saved.c_str(), error, sizeof error);
    status = app ? "OpenXR started" : error;
    if (app) {
        z_window_set_vsync(ed.window, false);
        ed.show_game = true;
        ed.focus_game_tab = true;
    } else
        Z_WARN("XR Play unavailable: %s", status.c_str());

    return app != nullptr;
}
void ed_xr_toolbar() {
    load();
    ImGui::SameLine();
    if (ImGui::Button(ed_label(app ? "Stop XR" : "XR Play"), ImVec2(70, 28))) {
        if (app) {
            ed_stop();
            return;
        }
        start_xr();
    }
    if (!status.empty() && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", status.c_str());
}
void ed_xr_tick(float dt) {
    if (!app)
        return;
    if (ed.play == PlayState::Edit) {
        ed_xr_stop();
        return;
    }
    if (!z_xr_app_tick(app, &ed.rt, dt, ed.play == PlayState::Paused)) {
        status = z_xr_app_diagnostic(app);
        Z_WARN("%s", status.c_str());
        ed_xr_stop();
    }
}
bool ed_xr_render(int width, int height) {
    if (!app)
        return false;
    auto frame = z_xr_app_frame(app);
    bool expected = frame && frame->running && frame->should_render && frame->views_valid && frame->head.tracked;
    bool result = z_xr_app_render(app, &ed.scene, (float)ed.play_time, width, height);
    if (expected && !result) {
        status = "XR rendering failed; desktop mode restored";
        Z_WARN("%s", status.c_str());
        ed_xr_stop();
    }
    return result && xr_settings.mirror;
}
void ed_xr_settings() {
    load();
    bool changed = false;
    ImGui::BeginDisabled(invalid || app != nullptr);
    ImGui::TextUnformatted(ed_text("OpenXR / Desktop VR (optional)"));
    changed |= ImGui::Checkbox(ed_label("Enable XR builds"), &xr_settings.enabled);
    changed |= ImGui::Checkbox(ed_label("Require runtime (otherwise desktop fallback)"), &xr_settings.required);
    changed |= ImGui::Checkbox(ed_label("Standing / STAGE reference"), &xr_settings.stage);
    changed |= ImGui::Checkbox(ed_label("Desktop mirror"), &xr_settings.mirror);
    changed |= ImGui::Checkbox(ed_label("Pause game without XR focus"), &xr_settings.pause_unfocused);
    changed |= ImGui::Checkbox(ed_label("World-space UI"), &xr_settings.world_ui);
    changed |= ImGui::InputFloat3(ed_label("Rig origin (meters)"), &xr_settings.origin.x);
    changed |= ImGui::SliderAngle(ed_label("Rig yaw"), &xr_settings.yaw);
    changed |= ImGui::InputFloat(ed_label("Near clip"), &xr_settings.near_z);
    changed |= ImGui::InputFloat(ed_label("Far clip"), &xr_settings.far_z);
    changed |= ImGui::Checkbox(ed_label("Snap turn"), &xr_settings.comfort.snap_turn);
    changed |= ImGui::SliderFloat(ed_label("Snap degrees"), &xr_settings.comfort.snap_degrees, 1, 180);
    changed |=
        ImGui::SliderFloat(ed_label("Smooth degrees / second"), &xr_settings.comfort.smooth_degrees_per_second, 0, 360);
    changed |= ImGui::SliderFloat(ed_label("Movement m/s"), &xr_settings.comfort.move_speed, 0, 10);
    changed |= ImGui::SliderFloat(ed_label("Stick deadzone"), &xr_settings.comfort.deadzone, 0, .9f);
    changed |= ImGui::SliderFloat(ed_label("Teleport meters"), &xr_settings.comfort.teleport_distance, .1f, 100);
    changed |= ImGui::InputText(ed_label("Left .zinput"), xr_settings.left_actions, sizeof xr_settings.left_actions);
    changed |= ImGui::InputText(ed_label("Right .zinput"), xr_settings.right_actions, sizeof xr_settings.right_actions);
    const char *aa[] = {"None", "FXAA", "TAA", "MSAA"};
    int value = xr_settings.render.post.aa;
    if (ImGui::Combo(ed_label("XR antialiasing"), &value, aa, 4)) {
        xr_settings.render.post.aa = (ZAntiAliasing)value;
        changed = true;
    }
    changed |= ImGui::Checkbox(ed_label("XR shadows"), &xr_settings.render.shadows);
    changed |= ImGui::Checkbox(ed_label("XR SSAO"), &xr_settings.render.ssao);
    changed |= ImGui::Checkbox(ed_label("XR SSR"), &xr_settings.render.post.ssr);
    changed |= ImGui::Checkbox(ed_label("XR motion blur"), &xr_settings.render.post.motion_blur);
    changed |= ImGui::Checkbox(ed_label("XR DoF"), &xr_settings.render.post.dof);
    changed |= ImGui::Checkbox(ed_label("XR fog"), &xr_settings.render.post.fog);
    changed |= ImGui::Checkbox(ed_label("XR bloom"), &xr_settings.render.bloom);
    changed |= ImGui::InputText(ed_label("XR LUT"), xr_settings.render.post.lut, sizeof xr_settings.render.post.lut);
    changed |= ImGui::SliderFloat(ed_label("XR exposure"), &xr_settings.render.exposure, .01f, 8);
    if (changed) {
        if (z_xr_settings_save(&xr_settings, Z_XR_PROJECT_PATH))
            status = "XR settings saved";
        else
            status = "Invalid XR settings or file cannot be saved";
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(app != nullptr);
    if (ImGui::Button(ed_label("Verify OpenXR runtime"))) {
        ZXr *probe = nullptr;
        char error[512]{};
        if (z_xr_create(ed.window, &probe, error, sizeof error)) {
            status = z_xr_runtime(probe);
            z_xr_destroy(probe);
        } else
            status = error;
    }
    ImGui::EndDisabled();
    if (app) {
        auto t = z_xr_app_timing(app);
        auto f = z_xr_app_frame(app);
        ImGui::Text(ed_text("XR CPU %.2f ms / GPU %.2f ms / budget %.2f ms"), t.cpu_ms, t.gpu_ms, t.budget_ms);
        ImGui::Text(ed_text("Frames %llu / budget overruns %llu / display gaps %llu"), (unsigned long long)t.frames,
                    (unsigned long long)t.over_budget, (unsigned long long)t.display_gaps);
        ImGui::Text(ed_text("Session %s / focus %s"), f && f->running ? "running" : "idle",
                    z_xr_app_focused(app) ? "yes" : "no");
        if (f)
            for (unsigned h = 0; h < 2; h++)
                ImGui::TextWrapped(ed_text("%s: %s / tracking %s"), h ? "Right" : "Left", f->hands[h].profile,
                                   f->hands[h].active ? "yes" : "no");
    }
    if (!status.empty())
        ImGui::TextWrapped("%s", ed_text(status.c_str()));
    ImGui::TextDisabled("%s", ed_text("Settings save immediately to Assets/XR.zxr. Restart XR Play after changes."));
}

bool ed_xr_should_pause() { return z_xr_app_should_pause(app); }

bool ed_xr_active() { return app != nullptr; }

void ed_xr_smoke() {
    load();
    int count = ed.scene.count;
    if (!z_scene_is_3d(&ed.scene)) {
        Z_ERROR("XR sample did not open its 3D scene");
        std::abort();
    }
    bool started = start_xr();
    if (started || status.empty() || ed.play != PlayState::Playing) {
        Z_ERROR("XR editor fallback smoke failed");
        std::abort();
    }
    ed_stop();
    if (ed.play != PlayState::Edit || ed.rt_active || ed.scene.count != count || ed_xr_active()) {
        Z_ERROR("XR editor Stop restoration smoke failed");
        std::abort();
    }
    ed.show_settings = true;
    ed.focus_settings = true;
    Z_INFO("XR editor smoke passed: runtime preflight, desktop fallback, Stop and scene restoration");
}
