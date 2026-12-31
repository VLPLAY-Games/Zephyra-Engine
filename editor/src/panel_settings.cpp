#include "editor_xr.h"
#include "content_search.h"
bool auxiliary_workspace_can_edit();
// Project Settings: identity, display, physics and save options, plus a viewer for the save data.
#include "editor.h"
#include "zephyra/package_protection.h"
#include "zephyra/runtime_settings.h"
#include "package_key_policy.h"

#include <algorithm>
#include <filesystem>

namespace {

char setting_search[128];
bool section(const char *label) { return (!*setting_search||content_search_contains(label,setting_search))&&ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen); }

void row(const char *label) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(ed_text(label));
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
    if (!ImGui::Begin(ed_label("Project Settings"), &ed.show_settings)) { ImGui::End(); return; }
    if (auxiliary_workspace_can_edit() && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[0]), false)) ed_save_settings();
        const bool undo_key = ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[3]), false);
        if (undo_key && !ImGui::GetIO().KeyShift) ed_undo();
        if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[4]), false) || (undo_key && ImGui::GetIO().KeyShift)) ed_redo();
    }
    ZProjectSettings &st = ed.settings;
    ImGui::TextDisabled(ed_text("%s"),ed_text("Shared project defaults (version controlled). Scene rendering options save with the scene."));
    ImGui::InputTextWithHint(ed_label("Search settings"),ed_text("Section name"),setting_search,sizeof setting_search);
    if(ImGui::Button(ed_label("Reset project defaults"))){z_project_settings_default(&st);changed();}


    ImGui::TextDisabled(ed_text("%s"), ed.settings_path.c_str());
    if (ed.settings_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    ImGui::SameLine(ImGui::GetWindowWidth() - 150);
    if (ImGui::Button(ed_label("Save"))) ed_save_settings();
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Revert"))) ed_load_settings();
    ImGui::Separator();

    if(section("OpenXR"))ed_xr_settings();
    if(section(ed_text("Render Pipeline (SRP)"))&&begin_table("##renderpipeline")) {
        static char path[256]="Assets/RenderPipeline.zpipeline";
        static std::string loaded_path; static ZRenderPipelineSettings asset_policy; static std::string result;
        if(loaded_path!=ed.scene.render_pipeline) { loaded_path=ed.scene.render_pipeline; asset_policy=ed.scene.render_settings; if(!loaded_path.empty()) { z_render_pipeline_load(&asset_policy,loaded_path.c_str()); snprintf(path,256,"%s",loaded_path.c_str()); } }
        ZRenderPipelineSettings &p=ed.scene.render_pipeline[0]?asset_policy:ed.scene.render_settings;
        row(ed_text("Pipeline Asset")); ImGui::InputText("##pipelinepath",path,256);
        if(ImGui::Button(ed_label("Use Asset"))) { ZRenderPipelineSettings fresh; if(z_render_pipeline_load(&fresh,path)) { asset_policy=fresh; snprintf(ed.scene.render_pipeline,256,"%s",path); loaded_path=path; ed_mark_edited(); result.clear(); } else result="Cannot load pipeline asset."; }
        ImGui::SameLine(); if(ImGui::Button(ed_label("Use Scene Policy"))) { ed.scene.render_settings=p; ed.scene.render_pipeline[0]=0; loaded_path.clear(); ed_mark_edited(); }
        bool edited=false;
        row(ed_text("Shadows")); edited|=ImGui::Checkbox("##pipeshadows",&p.shadows);
        row(ed_text("Depth Prepass")); edited|=ImGui::Checkbox("##pipedepth",&p.depth_prepass);
        row(ed_text("SSAO")); edited|=ImGui::Checkbox("##pipeao",&p.ssao);
        row(ed_text("Sky")); edited|=ImGui::Checkbox("##pipesky",&p.sky);
        row(ed_text("Transparent / Particles")); edited|=ImGui::Checkbox("##pipetrans",&p.transparent);
        row(ed_text("Bloom")); edited|=ImGui::Checkbox("##pipebloom",&p.bloom);
        row(ed_text("GPU Instancing")); edited|=ImGui::Checkbox("##pipeinstances",&p.instancing);
        row(ed_text("Static Batching")); edited|=ImGui::Checkbox("##pipebatches",&p.static_batching);
        row(ed_text("Batch Limit")); edited|=ImGui::SliderInt("##pipelimit",&p.batch_limit,2,4096);
        row(ed_text("Tone Mapping")); const char *curves[]={"ACES","Reinhard","Linear"}; int tone=p.tone_mapping;
        if(ed_combo("##pipetone",&tone,curves,3)) { p.tone_mapping=(ZToneMapping)tone; edited=true; }
        row(ed_text("Exposure Multiplier")); edited|=ImGui::DragFloat("##pipeexposure",&p.exposure,0.02f,0.001f,1000);
        ZPost3D &fx=p.post;
        row(ed_text("Anti-aliasing")); const char *aa_names[]={"None","FXAA","TAA","MSAA"}; int aa=fx.aa;
        if(ed_combo("##postaa",&aa,aa_names,4)) {fx.aa=(ZAntiAliasing)aa;edited=true;}
        if(fx.aa==Z_AA_MSAA) { row(ed_text("MSAA Samples")); const char *names[]={"2x","4x","8x"}; int n=fx.msaa_samples==8?2:fx.msaa_samples==2?0:1; if(ed_combo("##postsamples",&n,names,3)) {fx.msaa_samples=2<<n;edited=true;} }
        if(fx.aa==Z_AA_TAA) {row(ed_text("TAA History Weight"));edited|=ImGui::SliderFloat("##posttaa",&fx.taa_weight,0,.98f);}
        row(ed_text("Motion Blur"));edited|=ImGui::Checkbox("##postmotion",&fx.motion_blur);
        if(fx.motion_blur) {
            row(ed_text("Shutter (frame fraction)"));edited|=ImGui::SliderFloat("##postshutter",&fx.shutter,0,2);
            row(ed_text("Maximum Blur (px)"));edited|=ImGui::SliderFloat("##postmaxblur",&fx.max_blur_pixels,0,128);
        }
        row(ed_text("Depth of Field"));edited|=ImGui::Checkbox("##postdof",&fx.dof);
        if(fx.dof) {
            row(ed_text("Focus Distance"));edited|=ImGui::DragFloat("##postfocus",&fx.focus_distance,.1f,0,100000);
            row(ed_text("Focus Range"));edited|=ImGui::DragFloat("##postrange",&fx.focus_range,.1f,0,100000);
            row(ed_text("Aperture Radius (px)"));edited|=ImGui::SliderFloat("##postaperture",&fx.aperture,0,32);
        }
        row(ed_text("Screen Space Reflections"));edited|=ImGui::Checkbox("##postssr",&fx.ssr);
        if(fx.ssr) {
            row(ed_text("SSR Strength"));edited|=ImGui::SliderFloat("##postssrk",&fx.ssr_strength,0,1);
            row(ed_text("SSR Trace Distance"));edited|=ImGui::DragFloat("##postssrd",&fx.ssr_distance,.1f,0,1000);
            row(ed_text("SSR Thickness"));edited|=ImGui::DragFloat("##postssrt",&fx.ssr_thickness,.01f,0,10);
        }
        row(ed_text("Volumetric Fog"));edited|=ImGui::Checkbox("##postfog",&fx.fog);
        if(fx.fog) {
            row(ed_text("Fog Color"));edited|=ImGui::ColorEdit3("##postfogcolor",fx.fog_color,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR);
            row(ed_text("Fog Density"));edited|=ImGui::DragFloat("##postdensity",&fx.fog_density,.001f,0,10,"%.4f");
            row(ed_text("Fog Base Height"));edited|=ImGui::DragFloat("##postheight",&fx.fog_height,.1f,-100000,100000);
            row(ed_text("Fog Height Falloff"));edited|=ImGui::DragFloat("##postfalloff",&fx.fog_falloff,.01f,0,10);
            row(ed_text("Fog Distance"));edited|=ImGui::DragFloat("##postfogdist",&fx.fog_distance,1,0,100000);
            row(ed_text("Fog Anisotropy"));edited|=ImGui::SliderFloat("##postphase",&fx.fog_anisotropy,-.9f,.9f);
        }
        row(ed_text("Color LUT (.cube)"));edited|=ImGui::InputText("##postlut",fx.lut,sizeof fx.lut);
        row(ed_text("LUT Strength"));edited|=ImGui::SliderFloat("##postlutstrength",&fx.lut_strength,0,1);
        row(ed_text("Postprocessing Cache"));if(ImGui::Button(ed_label("Reload LUT / Reset History"))) z_render3d_reload_postfx();
        if(edited&&!ed.scene.render_pipeline[0]) ed_mark_edited();
        row(ed_text("Save Pipeline"));
        if(ImGui::Button(ed_label("Save Policy to Asset"))) {
            std::error_code error; auto parent=std::filesystem::path(path).parent_path(); if(!parent.empty()) std::filesystem::create_directories(parent,error);
            if(!error&&z_render_pipeline_save(&p,path)) { snprintf(ed.scene.render_pipeline,256,"%s",path); asset_policy=p; loaded_path=path; ed_mark_edited(); result="Pipeline saved."; } else result="Cannot save pipeline.";
        }
        ImGui::EndTable();
        if(ed.scene.render_pipeline[0]) ImGui::TextWrapped(ed_text("%s"),ed_text("Asset edits take effect after Save Policy to Asset."));
        if(!p.depth_prepass&&p.ssao) ImGui::TextWrapped(ed_text("%s"),ed_text("SSAO is disabled while Depth Prepass is off."));
        if(!result.empty()) ImGui::TextWrapped(ed_text("%s"),result.c_str());
        auto stats=z_render3d_stats(); ImGui::TextDisabled(ed_text("Mesh draws %d; instanced draws %d (%d instances); static batches %d (%d meshes)"),stats.mesh_draw_calls,stats.instance_draw_calls,stats.instances,stats.batch_draw_calls,stats.batched_meshes);
    }

    if (section(ed_text("Scene Lighting 3D")) && begin_table("##lighting3d")) {
        ZLighting3D &l = ed.scene.lighting3d;
        row(ed_text("HDR Environment"));
        if (ImGui::InputText("##lenv", l.environment, sizeof l.environment)) ed_mark_edited();
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                snprintf(l.environment, sizeof l.environment, "%s", (const char *)pl->Data); ed_mark_edited();
            }
            ImGui::EndDragDropTarget();
        }
        row(ed_text("Environment Intensity")); if (ImGui::DragFloat("##leint", &l.environment_intensity, 0.02f, 0, 100)) ed_mark_edited();
        float distance=z_runtime_render_get(&ed.scene,"draw_distance",-1);
        row(ed_text("Camera Draw Distance"));ImGui::BeginDisabled(distance<0);
        if(ImGui::DragFloat("##drawdistance",&distance,1,.1f,100000) && z_runtime_render_set(&ed.scene,"draw_distance",distance))ed_mark_edited();
        ImGui::EndDisabled();ImGui::SetItemTooltip(ed_text("%s"),ed_text("Updates all scene cameras and the Scene preview. Runtime nodes use the draw_distance key."));
        row(ed_text("Environment Rotation")); if (ImGui::DragFloat("##lerot", &l.environment_rotation, 0.5f, -360, 360)) ed_mark_edited();
        row(ed_text("Environment Sky")); if (ImGui::Checkbox("##lesky", &l.environment_sky)) ed_mark_edited();
        row(ed_text("Shadow Resolution"));
        const char *sizes[] = {"256", "512", "1024", "2048"}; int resolution = l.shadow_resolution >= 2048 ? 3 : l.shadow_resolution >= 1024 ? 2 : l.shadow_resolution >= 512 ? 1 : 0;
        if (ed_combo("##lsres", &resolution, sizes, 4)) { l.shadow_resolution = 256 << resolution; ed_mark_edited(); }
        row(ed_text("Shadow Distance")); if (ImGui::DragFloat("##lsdist", &l.shadow_distance, 0.5f, 1, 2000)) ed_mark_edited();
        row(ed_text("Cascade Split Lambda")); if (ImGui::SliderFloat("##lscsm", &l.cascade_lambda, 0, 1)) ed_mark_edited();
        row(ed_text("Shadow Bias")); if (ImGui::DragFloat("##lsbias", &l.shadow_bias, 0.00005f, 0, 0.02f, "%.5f")) ed_mark_edited();
        row(ed_text("Slope Bias")); if (ImGui::DragFloat("##lsnbias", &l.shadow_normal_bias, 0.0001f, 0, 0.05f, "%.5f")) ed_mark_edited();
        row(ed_text("SSAO")); if (ImGui::Checkbox("##lao", &l.ssao)) ed_mark_edited();
        row(ed_text("SSAO Radius")); if (ImGui::DragFloat("##laor", &l.ssao_radius, 0.02f, 0.01f, 10)) ed_mark_edited();
        row(ed_text("SSAO Bias")); if (ImGui::DragFloat("##laob", &l.ssao_bias, 0.001f, 0, 0.5f)) ed_mark_edited();
        row(ed_text("SSAO Strength")); if (ImGui::SliderFloat("##laos", &l.ssao_strength, 0, 3)) ed_mark_edited();
        row(ed_text("Light Probes"));
        static int samples = 128; static std::string result;
        ImGui::InputInt(ed_label("Bake Samples"), &samples); samples = std::clamp(samples, 16, 4096);
        if (ImGui::Button(ed_label("Bake All Probes"))) {
            ZLightingBakeOptions options; z_lighting_bake_defaults(&options); options.samples = samples;
            if (z_lighting_bake_probes(&ed.scene, &options)) { result = "Probes baked. Save the scene to keep them."; ed_mark_edited(); z_render3d_invalidate_lighting(); }
            else result = "Bake failed. Check the environment path and engine log.";
        }
        row(ed_text("Asset Cache")); if (ImGui::Button(ed_label("Reload Environment / Lightmaps"))) z_render3d_invalidate_lighting();
        ImGui::EndTable();
        ImGui::TextDisabled(ed_text("%s"),ed_text("Lighting settings and probes are saved with the scene."));
        if (!result.empty()) ImGui::TextWrapped(ed_text("%s"), result.c_str());
        ZRender3DStats stats = z_render3d_stats();
        ImGui::TextDisabled(ed_text("Shadows: %d lights / %d maps; probes: %d; lightmaps: %d"), stats.shadow_lights, stats.shadow_maps, stats.probes, stats.lightmapped_meshes);
        if (stats.dropped_shadow_lights || stats.dropped_probes || stats.dropped_lightmaps)
            ImGui::TextWrapped(ed_text("Capacity exceeded: %d shadow lights, %d probes, %d lightmaps omitted."), stats.dropped_shadow_lights, stats.dropped_probes, stats.dropped_lightmaps);
    }

    if (section(ed_text("General")) && begin_table("##general")) {
        row(ed_text("Product Name"));
        if (ImGui::InputText("##prod", st.product, sizeof st.product)) changed();
        row(ed_text("Company"));
        if (ImGui::InputText("##comp", st.company, sizeof st.company)) changed();
        row(ed_text("Version"));
        if (ImGui::InputText("##ver", st.version, sizeof st.version)) changed();
        row(ed_text("Window Icon"));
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
                if (ImGui::Selectable(ed_label("None"))) { st.icon[0] = 0; changed(); }
                for (auto &a : ed.image_assets) if (ImGui::Selectable(a.c_str(), a == st.icon)) { snprintf(st.icon, sizeof st.icon, "%s", a.c_str()); changed(); }
                ImGui::EndPopup();
            }
        }
        row(ed_text("Start Scene"));
        if (ImGui::BeginCombo("##start", st.start_scene[0] ? st.start_scene : "(none)")) {
            for (auto &sc : ed.scene_assets) if (ImGui::Selectable(sc.c_str(), sc == st.start_scene)) { snprintf(st.start_scene, sizeof st.start_scene, "%s", sc.c_str()); changed(); }
            ImGui::EndCombo();
        }
        ImGui::EndTable();
    }

    if (section(ed_text("Display")) && begin_table("##display")) {
        row(ed_text("Window Size"));
        {
            int wh[2] = {st.width, st.height};
            if (ImGui::DragInt2("##size", wh, 4, 160, 7680, "%d px")) { st.width = std::max(160, wh[0]); st.height = std::max(120, wh[1]); changed(); }
        }
        row(ed_text("Presets"));
        {
            static const struct { const char *label; int w, h; } presets[] = {{"720p", 1280, 720}, {"1080p", 1920, 1080}, {"4:3", 1024, 768}, {"Small", 800, 600}};
            for (auto &p : presets) {
                if (ImGui::SmallButton(p.label)) { st.width = p.w; st.height = p.h; changed(); }
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
        row(ed_text("Fullscreen"));
        if (ImGui::Checkbox("##fs", &st.fullscreen)) changed();
        row(ed_text("Resizable"));
        if (ImGui::Checkbox("##rs", &st.resizable)) changed();
        row(ed_text("VSync"));
        if (ImGui::Checkbox("##vs", &st.vsync)) changed();
        row(ed_text("FPS Cap (0 = off)"));
        if (ImGui::DragInt("##fps", &st.fps_cap, 1, 0, 1000)) { st.fps_cap = std::max(0, st.fps_cap); changed(); }
        ImGui::EndTable();
    }

    if (section(ed_text("Physics")) && begin_table("##physics")) {
        row(ed_text("Gravity"));
        if (ImGui::DragFloat2("##grav", &st.gravity.x, 0.05f, -100, 100, "%.2f")) changed();
        row(ed_text("Solver Iterations"));
        if (ImGui::DragInt("##it", &st.physics_iterations, 0.2f, 1, 64)) changed();
        row(ed_text("Simulation Rate"));
        {
            float hz = 1.0f / std::max(0.001f, st.physics_step);
            if (ImGui::DragFloat("##hz", &hz, 1.0f, 10, 480, "%.0f Hz")) { st.physics_step = 1.0f / std::max(10.0f, hz); changed(); }
        }
        ImGui::EndTable();
        ImGui::TextDisabled(ed_text("%s"),ed_text("Applied in Play mode and in built games."));
    }

    if (section(ed_text("Saves")) && begin_table("##saves")) {
        row(ed_text("Default Slot"));
        if (ImGui::DragInt("##slot", &st.default_slot, 0.1f, 1, 99)) { st.default_slot = std::max(1, st.default_slot); changed(); }
        row(ed_text("Save On Quit"));
        if (ImGui::Checkbox("##aq", &st.autosave_on_quit)) changed();
        ImGui::EndTable();
        char dir[512] = "";
        z_user_data_dir(st.product, dir, sizeof dir);
        ImGui::TextDisabled(ed_text("Built game saves to: %s"), dir);
        ImGui::TextDisabled(ed_text("%s"),ed_text("Editor play sessions save to: <project>/Saves"));

        ImGui::Spacing();
        ImGui::TextUnformatted(ed_text("Save data (current play / editor session)"));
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
        if (z_save_count() == 0) ImGui::TextDisabled("%s",ed_text(z_save_slot_exists(z_save_current_slot()) ? "Slot is empty." : "No save file for this slot yet."));
        if (ImGui::BeginTable("##kv", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Key");
            ImGui::TableSetupColumn("Value");
            ImGui::TableHeadersRow();
            for (int i = 0; i < z_save_count(); i++) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(z_save_key_at(i));
                ImGui::TableSetColumnIndex(1);
                if (z_save_is_string_at(i)) ImGui::Text(ed_text("\"%s\""), z_save_string_at(i)); else ImGui::Text(ed_text("%g"), z_save_float_at(i));
            }
            ImGui::EndTable();
        }
        if (ImGui::Button(ed_label("Delete This Slot"))) z_save_delete_slot(z_save_current_slot());
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Write To Disk"))) z_save_flush();
    }
    if (section(ed_text("Build")) && begin_table("##build")) {
        row(ed_text("Pack Assets"));
        if (ImGui::Checkbox("##pack", &st.pack_assets)) changed();
        ImGui::SetItemTooltip(ed_text("%s"),ed_text("Writes Assets into a single data.zpak next to the game instead of copying the folder"));
        row(ed_text("Obfuscation key"));
        if (ImGui::InputScalar("##package_seed", ImGuiDataType_U32, &st.package_seed)) changed();
        ImGui::SetItemTooltip(ed_text("%s"),ed_text("0 disables obfuscation. Requires packed assets and a compatible player. "
                              "Audio and streamed scenes stay readable. This is not encryption."));
        row(ed_text("Encrypt package (ZPKE 1)"));
        if(ImGui::Checkbox("##encryptpackage",&st.encrypt_package))changed();
        if(st.encrypt_package) {
            row(ed_text("Ship offline key"));if(ImGui::Checkbox("##shipkey",&st.ship_package_key))changed();
            ImGui::SetItemTooltip(ed_text("%s"),ed_text("Copies data.zpak.key beside the game. A client-distributed key can be extracted. Leave off when the host supplies ZEPHYRA_PACKAGE_KEY."));
            row(ed_text("Local package key"));
            static char key_text[65];static std::string key_status;
            ImGui::InputTextWithHint("##keyhex",ed_text("64 hexadecimal digits"),key_text,sizeof key_text,ImGuiInputTextFlags_Password);
            if(ImGui::Button(ed_label("Store key"))) {
                uint8_t key[32]={0};
                bool ok=z_package_key_parse(key,key_text)&&ensure_package_key_ignore(std::filesystem::path("."))&&z_package_key_save(key,".zephyra-package.key");
                z_package_key_clear(key);memset(key_text,0,sizeof key_text);
                key_status=ok?"Local key stored outside project settings.":"Use 64 hex digits and writable project .gitignore/key paths.";
            }
            ImGui::SameLine();
            if(ImGui::Button(ed_label("Generate / rotate key")))ImGui::OpenPopup(ed_label("Rotate package key?"));
            if(ImGui::BeginPopupModal(ed_label("Rotate package key?"),nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted(ed_text("Keep a private backup of the old key if old packages must remain usable."));
                if(ImGui::Button(ed_label("Generate and replace"))) {
                    uint8_t key[32]={0};bool ok=z_package_key_generate(key)&&ensure_package_key_ignore(std::filesystem::path("."))&&z_package_key_save(key,".zephyra-package.key");
                    z_package_key_clear(key);key_status=ok?"Random local key stored. Rebuild the package and redeploy its key together.":"Cannot generate/store key or update project ignore rules.";ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();if(ImGui::Button(ed_label("Cancel")))ImGui::CloseCurrentPopup();ImGui::EndPopup();
            }
            ImGui::TextWrapped(ed_text("%s"),ed_text(key_status.c_str()));
            ImGui::TextWrapped(ed_text("%s"),ed_text("Requires Pack Assets and a current package ABI 3 player. Uses a private temporary plaintext archive during play; temporary storage must fit the archive. Key: .zephyra-package.key or ZEPHYRA_PACKAGE_KEY. Source assets and native/generated code are not encrypted."));
        }
        ImGui::EndTable();
    }
    if (section(ed_text("Localization")) && begin_table("##loc")) {
        row(ed_text("String Table (.zloc)"));
        if (ImGui::InputText("##loc", st.localization, sizeof st.localization)) changed();
        row(ed_text("Start Language"));
        if (ImGui::InputText("##lang", st.language, sizeof st.language)) changed();
        ImGui::EndTable();
        ImGui::TextDisabled(ed_text("%s"),ed_text("UI text starting with # is a key: #menu.start. Graphs switch language with Set Language."));
    }
    if (section(ed_text("Input Actions"))) {
        static int listen = -1;
        const ZInput *in = ed.window ? z_window_input(ed.window) : nullptr;
        ZInputMap &m = ed.actions;
        if (listen >= 0 && listen < m.count) {
            if(!m.system) z_gamepad_poll(&m.pad);
            const ZInputDevice *dev=z_input_player_device(m.system,m.player);
            const bool *buttons=dev?dev->button:m.pad.button;
            const float *axes=dev?dev->axis:m.pad.axis;
            ZInputAction &a = m.actions[listen];
            bool got = false;
            if (in) {
                for (int k = 1; k < Z_KEY_COUNT && !got; k++)
                    if (in->key_pressed[k] && k != Z_KEY_ESCAPE) { z_input_action_bind(&a, Z_BIND_KEY, k); got = true; }
            }
            for (int b = 0; b < Z_PAD_BUTTON_COUNT && !got; b++) if (buttons[b]) { z_input_action_bind(&a, Z_BIND_PAD_BUTTON, b); got = true; }
            for (int x = 0; x < Z_PAD_AXIS_COUNT && !got; x++) {
                if (axes[x] > 0.7f) { z_input_action_bind(&a, Z_BIND_PAD_AXIS_POS, x); got = true; }
                else if (axes[x] < -0.7f && x != Z_PAD_LT && x != Z_PAD_RT) { z_input_action_bind(&a, Z_BIND_PAD_AXIS_NEG, x); got = true; }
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
                case Z_BIND_MOUSE_DELTA_X: snprintf(label,sizeof label,"Mouse delta X");break;
                case Z_BIND_MOUSE_DELTA_Y: snprintf(label,sizeof label,"Mouse delta Y");break;
                case Z_BIND_MOUSE_WHEEL_X: snprintf(label,sizeof label,"Mouse wheel X");break;
                case Z_BIND_MOUSE_WHEEL_Y: snprintf(label,sizeof label,"Mouse wheel Y");break;
                default: snprintf(label, sizeof label, "Pad %s%s", b.type == Z_BIND_PAD_AXIS_POS ? "+" : "-", b.code >= 0 && b.code < Z_PAD_AXIS_COUNT ? pad_axes[b.code] : "?"); break;
                }
                ImGui::SameLine();
                ImGui::PushID(k);
                if (ImGui::SmallButton(label)) remove_bind = k;
                ImGui::SetItemTooltip(ed_text("%s"),ed_text("Click to remove"));
                ImGui::PopID();
            }
            if (remove_bind >= 0) {
                for (int k = remove_bind; k + 1 < a.binding_count; k++) {a.bindings[k] = a.bindings[k + 1];a.scales[k]=a.scales[k+1];}
                a.binding_count--;
                ed.actions_dirty = true;
            }
            ImGui::SameLine();
            if (listen == i) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "press a key or pad input...");
            else if (ImGui::SmallButton(ed_label("+ Bind"))) listen = i;
            ImGui::SameLine();
            if (ImGui::SmallButton(ed_label("x"))) remove_action = i;
            ImGui::PopID();
        }
        if (remove_action >= 0) {
            for (int i = remove_action; i + 1 < m.count; i++) m.actions[i] = m.actions[i + 1];
            m.count--; listen = -1; ed.actions_dirty = true;
        }
        if (ImGui::Button(ed_label("Add Action"))) {
            char nm[32];
            snprintf(nm, sizeof nm, "Action%d", m.count + 1);
            z_input_action_add(&m, nm);
            ed.actions_dirty = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        if (ImGui::SliderFloat(ed_label("Stick dead zone"), &m.deadzone, 0.0f, 0.9f, "%.2f")) ed.actions_dirty = true;
        if (ed.actions_dirty) {
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Save Actions"))) ed_save_actions();
        }
        ImGui::TextDisabled(ed_text("%s"),ed_text("Graphs read actions with Action Value / Down / Pressed / Axis nodes. File: Assets/input.zinput"));
    }
    ImGui::End();
}
