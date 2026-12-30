#include "content_search.h"
#include "editor.h"
#include "console_log.h"
#include "console_suggestions.h"
#include "imgui_internal.h"
#include <algorithm>
#include <thread>
namespace {
bool full = false;
struct ConsoleSmoke {
    bool active = getenv("ZEPHYRA_AUTOTEST") && !strcmp(getenv("ZEPHYRA_AUTOTEST"), "console");
    int frame = 0, step = 0, phase = 0, resize_frame = 0;
    ImVec2 button, original_size;
    ImGuiID dock = 0;
} smoke;
std::vector<std::string> history;
int position = -1;
char command[512];
unsigned overlay = 0;
int choice = 0;
void clear_log() {
    ed_clear_logs();
}
int completion(ImGuiInputTextCallbackData *d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackEdit) {
        choice = 0;
        position = -1;
        return 0;
    }
    auto suggested = console_command_suggestions(d->Buf);
    const auto &matches = suggested.matches;
    if (suggested.arguments && d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) return 0;
    if (!suggested.arguments && !matches.empty() && (matches.size() > 1 || strcmp(d->Buf, z_command_name(matches[0])))) {
        int count = (int)matches.size();
        if (d->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
            choice = (choice + (d->EventKey == ImGuiKey_UpArrow ? count-1 : 1)) % count;
        } else {
            std::string selected = z_command_name(matches[choice % count]);
            d->DeleteChars(0, d->BufTextLen);
            d->InsertChars(0, selected.c_str());
            choice = 0;
        }
        return 0;
    }
    if (d->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        if (history.empty())
            return 0;
        if (d->EventKey == ImGuiKey_UpArrow)
            position = position < 0 ? (int)history.size() - 1 : std::max(0, position - 1);
        else
            position = std::min((int)history.size(), position + 1);
        d->DeleteChars(0, d->BufTextLen);
        if (position >= 0 && position < (int)history.size())
            d->InsertChars(0, history[position].c_str());
    } else if (d->BufTextLen)
        d->InsertChars(d->BufTextLen, " ");
    return 0;
}
} // namespace
void panel_console() {
    if (!ed.show_console) {
        full = false;
        return;
    }
    if (smoke.active && smoke.frame < 15) ImGui::SetNextWindowFocus();
    // Keep the docked window alive so maximizing never destroys its dock node.
    bool visible = ImGui::Begin(ed_label("Console"), &ed.show_console);
    if (full) {
        ImGui::End();
        auto *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        visible = ImGui::Begin(ed_label("Console fullscreen"), &ed.show_console,
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    }
    if (!visible) {
        ImGui::End();
        return;
    }
    if (ImGui::Button(ed_label(full ? "Restore" : "Fullscreen"))) {
        full = !full;
    }
    if (smoke.active) {
        auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        smoke.button = ImVec2((a.x+b.x)*.5f, (a.y+b.y)*.5f);
    }
    static bool info = true, warn = true, error = true, trace=true, scroll = true;
    static char filter[128];
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Clear"))) {
        clear_log();
    }
    ImGui::SameLine();
    ImGui::Checkbox(ed_label("Info"), &info);
    ImGui::SameLine();
    ImGui::Checkbox(ed_label("Warn"), &warn);
    ImGui::SameLine();
    ImGui::Checkbox(ed_label("Error"), &error);
    ImGui::SameLine();ImGui::Checkbox(ed_label("Debug"),&trace);
    ImGui::SameLine();
    ImGui::Checkbox(ed_label("Auto-scroll"), &scroll);
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Copy visible"))) {
        std::string all;
        for (auto &l : ed.log)
            if ((!*filter || content_search_contains(l.text, filter)) &&
                ((l.level == Z_LOG_ERROR && error) || (l.level == Z_LOG_WARN && warn) ||
                 (l.level == Z_LOG_INFO && info) || (l.level==Z_LOG_TRACE&&trace)))
                all += l.text + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    ImGui::InputTextWithHint("##filter", ed_text("Filter logs"), filter, sizeof filter);
    float &log_scale = editor_preferences.console_scale;
    ImGui::SetNextItemWidth(160);
    if (ImGui::SliderFloat(ed_label("Log text size"), &log_scale, 0.75f, 2.0f, "%.2fx")) editor_preferences_save();
    auto suggested = console_command_suggestions(command);
    const auto &matches = suggested.matches;
    int rows = *command ? std::clamp((int)matches.size(), 1, 5) : 0;
    float area = rows * ImGui::GetTextLineHeightWithSpacing();
    ImGui::BeginChild("##log", ImVec2(0, -65-area), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PushFont(nullptr, ImGui::GetFontSize()*log_scale);
    for (size_t i = 0; i < ed.log.size(); i++) {
        auto &l = ed.log[i];
        if ((l.level == Z_LOG_ERROR && !error) || (l.level == Z_LOG_WARN && !warn) ||
            (l.level == Z_LOG_INFO && !info) || (l.level==Z_LOG_TRACE&&!trace) || (*filter && !content_search_contains(l.text, filter)))
            continue;
        ImGui::PushID((int)i);
        ImVec4 color = l.level == Z_LOG_ERROR  ? ImVec4(1, .45f, .45f, 1)
                       : l.level == Z_LOG_TRACE ? ImVec4(.58f,.66f,.74f,1)
                       : l.level == Z_LOG_WARN ? ImVec4(1, .82f, .35f, 1)
                       : console_log_contains(l.text, "[import]") ? ImVec4(.35f, .85f, .8f, 1)
                       : console_log_contains(l.text, "[build]") ? ImVec4(.68f, .65f, 1, 1)
                                               : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextUnformatted(l.text.c_str());
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
            ImGui::SetClipboardText(l.text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    if (scroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4)
        ImGui::SetScrollHereY(1);
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::TextDisabled(ed_text("Context: %s. Tab completes; Up/Down suggestions or history. Type help."),
                        ed.rt_active ? "Play runtime" : "Editor scene");
    if (rows && matches.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No matching command"));
    if (!matches.empty()) {
        choice = std::clamp(choice, 0, (int)matches.size()-1);
        int first = std::clamp(choice-2, 0, (int)matches.size()-rows);
        for (int i = first; i < first+rows; ++i) {
            auto index = matches[i];
            std::string label = std::string(z_command_name(index))+"    "+z_command_help(index);
            if (suggested.arguments) ImGui::TextDisabled(ed_text("%s"), label.c_str());
            else if (ImGui::Selectable(label.c_str(), choice == i)) {
                snprintf(command, sizeof command, "%s", z_command_name(index));
                choice = 0;
                ImGui::SetKeyboardFocusHere(rows - (i-first) - 1);
            }
        }
    }
    if (ImGui::InputText(ed_label("Command"), command, sizeof command,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                             ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackEdit,
                         completion) &&
        *command) {
        history.emplace_back(command);
        if (history.size() > 128)
            history.erase(history.begin());
        position = -1;
        char output[8192];
        ZCommandContext ctx{&ed.scene, ed.rt_active ? &ed.rt : nullptr, true, overlay, false, false, false};
        bool ok = z_command_execute(&ctx, command, output, sizeof output);
        if (ctx.vsync_change) { ed.settings.vsync = ctx.vsync; ed.settings_dirty = true; z_window_set_vsync(ed.window, ctx.vsync); }
        overlay = ctx.stats;
        choice = 0;
        if (ctx.clear_log) clear_log();
        else if (!ok) Z_WARN("> %s: %s", command, output);
        else Z_INFO("> %s: %s", command, output);
        if (ok) {
            std::string verb=command;
            auto first=verb.find_first_not_of(" \t");
            if(first!=std::string::npos)verb.erase(0,first);
            verb.resize(verb.find_first_of(" \t")==std::string::npos?verb.size():verb.find_first_of(" \t"));
            for(char &ch:verb)if(ch>='A'&&ch<='Z')ch+='a'-'A';
            if (verb=="pause" && ed.play == PlayState::Playing)
                ed_pause_toggle();
            else if (verb=="resume" && ed.play == PlayState::Paused)
                ed_pause_toggle();
            else if (ed.play == PlayState::Edit && verb=="render.set")
                ed_mark_edited();
        }
        command[0] = 0;
        ImGui::SetKeyboardFocusHere(-1);
    }
    ImGui::End();
}

void console_smoke_input() {
    if (!smoke.active) return;
    auto &io = ImGui::GetIO();
    io.AddFocusEvent(true);
    if (!smoke.phase) return;
    if (smoke.phase <= 3) io.AddMousePosEvent(smoke.button.x, smoke.button.y);
    if (smoke.phase == 2) io.AddMouseButtonEvent(0, true);
    if (smoke.phase == 3) io.AddMouseButtonEvent(0, false);
    if (++smoke.phase == 6) smoke.phase = 0;
}

void console_smoke_frame() {
    if (!smoke.active) return;
    ++smoke.frame;
    auto require = [](bool ok, const char *why) {
        if (!ok) {
            Z_ERROR("Console UI smoke failed: %s (step %d, frame %d, full %d, phase %d)",
                    why, smoke.step, smoke.frame, full, smoke.phase);
            std::abort();
        }
    };
    if (smoke.frame == 1) {
        ed.show_console = true;
        Z_INFO("[info] Console regression ## full message remains visible");
        Z_INFO("[Import] Asset import completed");
        Z_INFO("[Build] Compilation and linking completed");
        Z_INFO("[warn] Tagged warning");
        Z_ERROR("[error] Console regression sample");
        std::thread worker([] { Z_INFO("[Import] Background log regression"); });
        worker.join();
    }
    if (smoke.frame == 3) {
        bool background = false, warning = false;
        for (const auto &line : ed.log) {
            if (line.text == "[Import] Background log regression") background = true;
            if (line.text == "[warn] Tagged warning" && line.level == Z_LOG_WARN) warning = true;
        }
        require(background && warning, "queued logs or tagged severity were not delivered");
    }
    if (smoke.step == 6) return;
    require(smoke.frame < 85, "fullscreen cycle timed out");
    if (smoke.frame < 15 || smoke.phase) return;
    auto *window = ImGui::FindWindowByName("Console");
    require(window != nullptr, "Console window missing");
    if (smoke.step == 0) {
        smoke.dock = window->DockId;
        smoke.original_size = window->Size;
        require(smoke.dock != 0, "test requires a docked Console");
        smoke.phase = 1;
        smoke.step = 1;
    } else if (smoke.step == 1 || smoke.step == 3 || smoke.step == 4) {
        if (!full) return;
        auto *expanded = ImGui::FindWindowByName("Console fullscreen");
        require(expanded && expanded->Active, "fullscreen overlay missing");
        require(window->DockId == smoke.dock, "fullscreen changed the dock node");
        if (smoke.step == 3) {
            z_window_resize(ed.window, 1200, 800);
            smoke.resize_frame = smoke.frame;
            smoke.step = 4;
            return;
        }
        if (smoke.step == 4 && smoke.frame - smoke.resize_frame < 5) return;
        auto size = ImGui::GetMainViewport()->WorkSize;
        require(fabsf(expanded->Size.x-size.x) < 2 && fabsf(expanded->Size.y-size.y) < 2,
                "fullscreen did not follow viewport size");
        smoke.phase = 1;
        smoke.step = smoke.step == 1 ? 2 : 5;
    } else if (smoke.step == 2 || smoke.step == 5) {
        if (full) return;
        require(window->DockId == smoke.dock, "Restore lost the original dock node");
        if (smoke.step == 2) {
            require(fabsf(window->Size.x-smoke.original_size.x) < 2 &&
                    fabsf(window->Size.y-smoke.original_size.y) < 2, "Restore changed the compact size");
            smoke.phase = 1;
            smoke.step = 3;
        } else {
            const char *report = getenv("ZEPHYRA_CONSOLE_REPORT");
            if (report) require(z_write_file(report, "passed\n", 7), "cannot write report");
            Z_INFO("Console UI smoke: passed");
            smoke.step = 6;
        }
    }
}

void scene_stats_overlay(ImVec2 origin, bool three_d) {
    if (!overlay) return;
    auto *dl = ImGui::GetWindowDrawList();
    ImVec2 pos(origin.x+12, origin.y+12);
    auto row = [&](const char *text) {
        auto size = ImGui::CalcTextSize(text);
        dl->AddRectFilled(ImVec2(pos.x-5,pos.y-2), ImVec2(pos.x+size.x+5,pos.y+size.y+2), IM_COL32(10,16,24,218));
        dl->AddText(pos, IM_COL32(158,239,219,255), text);
        pos.y += size.y+4;
    };
    char line[160];
    if (overlay & Z_STAT_FPS) {
        snprintf(line,sizeof line,"%.1f FPS  |  %.2f ms/frame",ed.fps,ed.dt*1000);
        row(line);
    }
    if (overlay & Z_STAT_RENDER) {
        if (three_d) {
            auto r = z_render3d_stats();
            snprintf(line,sizeof line,"Mesh passes  |  %d draws  |  %llu triangles",r.mesh_draw_calls,
                     (unsigned long long)r.submitted_triangles);
        } else {
            auto r = z_renderer_stats();
            snprintf(line,sizeof line,"Last 2D batch  |  %d draws  |  %d triangles",r.draw_calls,r.triangles+2*r.quads);
        }
        row(line);
    }
    if(overlay & Z_STAT_GPU) {
        auto *frame = z_debug_frame();
        if (three_d && frame && frame->gpu_ready && z_debug_capturing()) {
            double ms = 0;
            for (int i=0; i<frame->graph.pass_count; ++i) ms += frame->gpu_ms[i];
            snprintf(line,sizeof line,"Last captured 3D view GPU passes  |  %.2f ms",ms);
            row(line);
        } else row(three_d?"GPU timing pending/unavailable":"GPU pass timing unavailable for the 2D preview");
    }
    if(overlay & Z_STAT_CPU) {
        if(z_prof_enabled()&&z_prof_scope_count()) {
            snprintf(line,sizeof line,"Profiled work frame  |  %.2f ms wall",z_prof_frame_ms());row(line);
        }else row("CPU scope timing unavailable");
    }
    if (overlay & Z_STAT_MEMORY) {
        if(!z_memory_tracking_enabled())row("Tracked CPU allocations unavailable in the linked runtime");
        else {
        auto m = z_memory_snapshot();
        snprintf(line,sizeof line,"Tracked CPU  |  %.2f MiB  |  peak %.2f MiB",m.live_bytes/1048576.,m.peak_bytes/1048576.);
        row(line);
        }
    }
}
