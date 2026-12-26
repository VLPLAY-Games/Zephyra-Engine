#include "editor.h"
#include <algorithm>
namespace {
std::vector<std::string> history;
int position = -1;
char command[512];
unsigned overlay = 0;
int choice = 0;
std::vector<int> suggestions(const char *prefix) {
    std::vector<int> matches;
    if (*prefix)
        for (int i = 0; i < z_command_count(); ++i)
            if (!strncmp(z_command_name(i), prefix, strlen(prefix))) matches.push_back(i);
    return matches;
}
void clear_log() {
    ed.log.clear();
    ed.log_infos = ed.log_warns = ed.log_errors = 0;
}
int completion(ImGuiInputTextCallbackData *d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackEdit) {
        choice = 0;
        return 0;
    }
    auto matches = suggestions(d->Buf);
    if (!matches.empty() && (matches.size() > 1 || strcmp(d->Buf, z_command_name(matches[0])))) {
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
    if (!ed.show_console)
        return;
    static bool full = false;
    static ImVec2 oldpos, oldsize;
    static ImGuiID olddock = 0;
    static bool toggle = false;
    if (toggle) {
        if (full) {
            auto *v = ImGui::GetMainViewport();
            ImGui::SetNextWindowDockID(0);
            ImGui::SetNextWindowPos(v->WorkPos);
            ImGui::SetNextWindowSize(v->WorkSize);
        } else {
            ImGui::SetNextWindowDockID(olddock);
            if (!olddock) {
                ImGui::SetNextWindowPos(oldpos);
                ImGui::SetNextWindowSize(oldsize);
            }
        }
        toggle = false;
    }
    if (!ImGui::Begin("Console", &ed.show_console, full ? ImGuiWindowFlags_NoDocking : 0)) {
        ImGui::End();
        return;
    }
    if (ImGui::Button(full ? "Restore" : "Fullscreen")) {
        if (!full) {
            oldpos = ImGui::GetWindowPos();
            oldsize = ImGui::GetWindowSize();
            olddock = ImGui::GetWindowDockID();
        }
        full = !full;
        toggle = true;
    }
    static bool info = true, warn = true, error = true, scroll = true;
    static char filter[128];
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        clear_log();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Info", &info);
    ImGui::SameLine();
    ImGui::Checkbox("Warn", &warn);
    ImGui::SameLine();
    ImGui::Checkbox("Error", &error);
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &scroll);
    ImGui::SameLine();
    if (ImGui::Button("Copy visible")) {
        std::string all;
        for (auto &l : ed.log)
            if ((!*filter || l.text.find(filter) != std::string::npos) &&
                ((l.level == Z_LOG_ERROR && error) || (l.level == Z_LOG_WARN && warn) ||
                 (l.level <= Z_LOG_INFO && info)))
                all += l.text + "\n";
        ImGui::SetClipboardText(all.c_str());
    }
    ImGui::InputTextWithHint("##filter", "Filter logs", filter, sizeof filter);
    auto matches = suggestions(command);
    int rows = *command ? std::clamp((int)matches.size(), 1, 5) : 0;
    float area = rows * ImGui::GetTextLineHeightWithSpacing();
    ImGui::BeginChild("##log", ImVec2(0, -65-area), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (size_t i = 0; i < ed.log.size(); i++) {
        auto &l = ed.log[i];
        if ((l.level == Z_LOG_ERROR && !error) || (l.level == Z_LOG_WARN && !warn) ||
            (l.level <= Z_LOG_INFO && !info) || (*filter && l.text.find(filter) == std::string::npos))
            continue;
        ImGui::PushID((int)i);
        ImVec4 color = l.level == Z_LOG_ERROR  ? ImVec4(1, .45f, .45f, 1)
                       : l.level == Z_LOG_TRACE ? ImVec4(.58f,.66f,.74f,1)
                       : l.level == Z_LOG_WARN ? ImVec4(1, .82f, .35f, 1)
                                               : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        if (ImGui::Selectable(l.text.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) &&
            ImGui::IsMouseDoubleClicked(0))
            ImGui::SetClipboardText(l.text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    if (scroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4)
        ImGui::SetScrollHereY(1);
    ImGui::EndChild();
    ImGui::TextDisabled("Context: %s. Tab completes, Up/Down history. Type help.",
                        ed.rt_active ? "Play runtime" : "Editor scene");
    if (rows && matches.empty()) ImGui::TextDisabled("No matching command");
    if (!matches.empty()) {
        choice = std::clamp(choice, 0, (int)matches.size()-1);
        int first = std::clamp(choice-2, 0, (int)matches.size()-rows);
        for (int i = first; i < first+rows; ++i) {
            auto index = matches[i];
            std::string label = std::string(z_command_name(index))+"    "+z_command_help(index);
            if (ImGui::Selectable(label.c_str(), choice == i)) {
                snprintf(command, sizeof command, "%s", z_command_name(index));
                choice = 0;
                ImGui::SetKeyboardFocusHere(rows - (i-first) - 1);
            }
        }
    }
    if (ImGui::InputText("Command", command, sizeof command,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                             ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackEdit,
                         completion) &&
        *command) {
        history.emplace_back(command);
        if (history.size() > 128)
            history.erase(history.begin());
        position = -1;
        char output[8192];
        ZCommandContext ctx{&ed.scene, ed.rt_active ? &ed.rt : nullptr, true, overlay, false};
        bool ok = z_command_execute(&ctx, command, output, sizeof output);
        overlay = ctx.stats;
        choice = 0;
        if (ctx.clear_log) clear_log();
        else if (!ok) Z_WARN("> %s: %s", command, output);
        else Z_INFO("> %s: %s", command, output);
        if (ok) {
            if (!strcmp(command, "pause") && ed.play == PlayState::Playing)
                ed_pause_toggle();
            else if (!strcmp(command, "resume") && ed.play == PlayState::Paused)
                ed_pause_toggle();
            else if (ed.play == PlayState::Edit && !strncmp(command, "render.set", 10))
                ed_mark_edited();
        }
        command[0] = 0;
        ImGui::SetKeyboardFocusHere(-1);
    }
    ImGui::End();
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
        auto *frame = z_debug_frame();
        if (three_d && frame && frame->gpu_ready && z_debug_capturing()) {
            double ms = 0;
            for (int i=0; i<frame->graph.pass_count; ++i) ms += frame->gpu_ms[i];
            snprintf(line,sizeof line,"Captured GPU passes  |  %.2f ms",ms);
            row(line);
        }
    }
    if (overlay & Z_STAT_MEMORY) {
        auto m = z_memory_snapshot();
        snprintf(line,sizeof line,"Tracked CPU  |  %.2f MiB  |  peak %.2f MiB",m.live_bytes/1048576.,m.peak_bytes/1048576.);
        row(line);
    }
}
