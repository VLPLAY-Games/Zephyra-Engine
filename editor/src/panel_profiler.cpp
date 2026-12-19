// Profiler: frame time history and the CPU scopes of the last frame.
#include "editor.h"

void panel_profiler() {
    if (!ed.show_profiler) { z_prof_set_enabled(false); return; }
    z_prof_set_enabled(true);
    ImGui::SetNextWindowSize(ImVec2(420, 360), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Profiler", &ed.show_profiler)) { ImGui::End(); return; }
    float hist[Z_PROF_HISTORY];
    int n = z_prof_history(hist, Z_PROF_HISTORY);
    float worst = 1.0f, sum = 0;
    for (int i = 0; i < n; i++) { worst = hist[i] > worst ? hist[i] : worst; sum += hist[i]; }
    char overlay[64];
    snprintf(overlay, sizeof overlay, "%.2f ms (avg %.2f, worst %.2f)", z_prof_frame_ms(), n ? sum / (float)n : 0, worst);
    ImGui::PlotLines("##frames", hist, n, 0, overlay, 0.0f, worst * 1.2f, ImVec2(-FLT_MIN, 70));
    ImGui::Text("%.0f FPS    entities: %d    voices: %d", z_prof_frame_ms() > 0 ? 1000.0 / z_prof_frame_ms() : 0.0, ed.scene.count, z_audio_active_voices());
    ZRender3DStats render=z_render3d_stats();
    if(ImGui::CollapsingHeader("Last 3D View")) {
        ImGui::Text("Items %d | frustum %d | distance %d",render.scene_items,render.frustum_culled,render.distance_culled);
        ImGui::Text("Occlusion %d queries / %d hidden",render.occlusion_queries,render.occlusion_culled);
        ImGui::Text("LOD %d | impostors %d | vegetation %d",render.lod_items,render.impostors,render.vegetation_items);
        ImGui::Text("Draws %d | instanced draws %d (%d instances)",render.mesh_draw_calls,render.instance_draw_calls,render.instances);
        ImGui::Text("Streamed textures %.1f MiB | uploads %d",render.streamed_texture_bytes/1048576.0,render.streamed_texture_uploads);
    }
    ImGui::Separator();
    if (ImGui::BeginTable("##scopes", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Scope");
        ImGui::TableSetupColumn("ms", ImGuiTableColumnFlags_WidthFixed, 70);
        ImGui::TableSetupColumn("Calls", ImGuiTableColumnFlags_WidthFixed, 50);
        ImGui::TableHeadersRow();
        double total = z_prof_frame_ms() > 0 ? z_prof_frame_ms() : 1;
        for (int i = 0; i < z_prof_scope_count(); i++) {
            ZProfScope sc = z_prof_scope(i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::Indent((float)sc.depth * 12);
            ImGui::TextUnformatted(sc.name);
            ImGui::Unindent((float)sc.depth * 12);
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%.3f", sc.ms);
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%d", sc.calls);
            ImVec2 a = ImGui::GetItemRectMin();
            (void)a;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(ImGui::GetWindowPos().x + 2, ImGui::GetCursorScreenPos().y - 3),
                                                       ImVec2(ImGui::GetWindowPos().x + 2 + (float)(sc.ms / total) * 80.0f, ImGui::GetCursorScreenPos().y - 1), IM_COL32(61, 139, 255, 160));
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Scopes appear while the game runs (Play).");
    ImGui::End();
}
