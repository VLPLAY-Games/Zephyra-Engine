// Profiler: frame time history and the CPU scopes of the last frame.
#include "editor.h"

void panel_profiler() {
    if (!ed.show_profiler) { z_prof_set_enabled(false);z_debug_capture(false,false); return; }
    z_prof_set_enabled(true);
    ImGui::SetNextWindowSize(ImVec2(420, 360), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Profiler"), &ed.show_profiler)) { ImGui::End(); return; }
    float hist[Z_PROF_HISTORY];
    int n = z_prof_history(hist, Z_PROF_HISTORY);
    float worst = 1.0f, sum = 0;
    for (int i = 0; i < n; i++) { worst = hist[i] > worst ? hist[i] : worst; sum += hist[i]; }
    char overlay[64];
    snprintf(overlay, sizeof overlay, "%.2f ms (avg %.2f, worst %.2f)", z_prof_frame_ms(), n ? sum / (float)n : 0, worst);
    ImGui::PlotLines("##frames", hist, n, 0, overlay, 0.0f, worst * 1.2f, ImVec2(-FLT_MIN, 70));
    ImGui::Text(ed_text("%.0f FPS    entities: %d    voices: %d"), z_prof_frame_ms() > 0 ? 1000.0 / z_prof_frame_ms() : 0.0, ed.scene.count, z_audio_active_voices());
    ZRender3DStats render=z_render3d_stats();
    if(ImGui::CollapsingHeader(ed_label("Last 3D View"))) {
        ImGui::Text(ed_text("Items %d | frustum %d | distance %d"),render.scene_items,render.frustum_culled,render.distance_culled);
        ImGui::Text(ed_text("Occlusion %d queries / %d hidden"),render.occlusion_queries,render.occlusion_culled);
        ImGui::Text(ed_text("LOD %d | impostors %d | vegetation %d"),render.lod_items,render.impostors,render.vegetation_items);
        ImGui::Text(ed_text("Draws %d | instanced draws %d (%d instances)"),render.mesh_draw_calls,render.instance_draw_calls,render.instances);
        ImGui::Text(ed_text("Streamed textures %.1f MiB | uploads %d"),render.streamed_texture_bytes/1048576.0,render.streamed_texture_uploads);
    }
    ImGui::Separator();
    static bool capture=false,freeze=false;
    ImGui::Checkbox(ed_label("Frame debugger / GPU timing"),&capture);ImGui::SameLine();ImGui::Checkbox(ed_label("Freeze capture"),&freeze);z_debug_capture(capture,freeze);
    const auto*f=z_debug_frame();
    if(capture&&ImGui::CollapsingHeader(ed_label("Render graph / draws"),ImGuiTreeNodeFlags_DefaultOpen)){
        ImGui::TextDisabled(ed_text("%s. Timing arrives asynchronously; no waits. Mesh submissions listed below."),f->gpu_ready?"GPU result ready":"GPU pending / unavailable");
        for(int i=0;i<f->graph.pass_count;i++){const auto&p=f->graph.passes[i];ImGui::PushID(i);if(ImGui::TreeNode(p.name?p.name:"Pass")){ImGui::Text(ed_text("GPU %.4f ms; reads 0x%x writes 0x%x"),f->gpu_ms[i],p.reads,p.writes);for(int j=0;j<f->draw_count;j++)if(f->draws[j].pass==i)ImGui::Text(ed_text("Draw %d: %d indices x %d instances"),j,f->draws[j].indices,f->draws[j].instances);ImGui::TreePop();}ImGui::PopID();}
        for(int i=0;i<f->graph.resource_count;i++){const auto&r=f->graph.resources[i];ImGui::Text(ed_text("Resource %s: lifetime %d..%d%s"),r.name,r.first_use,r.last_use,r.imported?" imported":"");}
        ImGui::Text(ed_text("Dropped draws: %d"),f->dropped_draws);
    }
    if(ImGui::CollapsingHeader(ed_label("Memory"))){auto m=z_memory_snapshot();ImGui::Text(ed_text("Tracked CPU: %.2f MiB; peak %.2f; %zu blocks"),m.live_bytes/1048576.0,m.peak_bytes/1048576.0,m.allocations);ImGui::Text(ed_text("Font cache: %.2f MiB; streamed GPU textures %.2f MiB"),z_font_cache_bytes()/1048576.0,render.streamed_texture_bytes/1048576.0);ImGui::TextDisabled(ed_text("%s"),ed_text("CPU tracking uses engine allocator in Debug. GPU figures are estimates, not driver residency."));ImGui::Text(ed_text("Estimated render targets/shadows: %.2f MiB"),z_render3d_target_bytes()/1048576.0);static ZMemorySnapshot previous{};if(ImGui::Button(ed_label("Take snapshot")))previous=m;ImGui::Text(ed_text("Delta from snapshot: %.2f MiB"),((double)m.live_bytes-previous.live_bytes)/1048576.0);for(int i=0;i<z_memory_tag_count();i++){ZMemorySnapshot tag{};const char*name=z_memory_tag_at(i,&tag);ImGui::Text(ed_text("%s: %zu bytes / %zu allocations"),name,tag.live_bytes,tag.allocations);}}
    if(ImGui::CollapsingHeader(ed_label("Physics"))){ImGui::Checkbox(ed_label("Draw collider gizmos"),&ed.show_gizmos);int colliders=0;for(int i=0;i<ed.scene.count;i++){const auto&d=ed.scene.slots[i];if(d.alive&&(d.mask&(Z_COMP_COLLIDER|Z_COMP_COLLIDER3D))){colliders++;ImGui::Text(ed_text("%s: %s"),d.name,(d.mask&Z_COMP_COLLIDER3D)?"3D collider":"2D collider");}}ImGui::Text(ed_text("%d colliders; active pairs 2D %d / 3D %d"),colliders,ed.rt.physics.pair_count,ed.rt.physics3d.pair_count);if(ed.rt_active)for(int i=0;i<ed.rt.physics3d.event_count;i++){auto&e=ed.rt.physics3d.events[i];ImGui::Text(ed_text("3D event %u / %u"),e.a,e.b);}}

    if(ImGui::CollapsingHeader(ed_label("Recent physics queries"))){for(int i=0;i<z_debug_query_count();i++){auto q=z_debug_query_at(i);ImGui::Text(ed_text("%s at %.2f %.2f %.2f: %d hits"),q.kind==0?"Ray":q.kind==1?"Sphere":"Box",q.origin.x,q.origin.y,q.origin.z,q.hits);}}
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
            ImGui::Text(ed_text("%s [thread %llx]"),sc.name,(unsigned long long)sc.thread);
            ImGui::Unindent((float)sc.depth * 12);
            ImGui::TableSetColumnIndex(1);
            ImGui::Text(ed_text("%.3f"), sc.ms);
            ImGui::TableSetColumnIndex(2);
            ImGui::Text(ed_text("%d"), sc.calls);
            ImVec2 a = ImGui::GetItemRectMin();
            (void)a;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(ImGui::GetWindowPos().x + 2, ImGui::GetCursorScreenPos().y - 3),
                                                       ImVec2(ImGui::GetWindowPos().x + 2 + (float)(sc.ms / total) * 80.0f, ImGui::GetCursorScreenPos().y - 1), IM_COL32(61, 139, 255, 160));
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled(ed_text("%s"),ed_text("Scopes appear while the game runs (Play)."));
    ImGui::End();
}
