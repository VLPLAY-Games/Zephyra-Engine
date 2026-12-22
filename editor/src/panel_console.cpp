#include "editor.h"
#include <algorithm>
namespace {
std::vector<std::string> history;
int position = -1;
char command[512];
int completion(ImGuiInputTextCallbackData *d) {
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
    } else if (d->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        std::string prefix(d->Buf, d->BufTextLen);
        std::vector<std::string> matches;
        for (int i = 0; i < z_command_count(); i++)
            if (std::string(z_command_name(i)).find(prefix) == 0)
                matches.emplace_back(z_command_name(i));
        if (matches.size() == 1) {
            d->DeleteChars(0, d->BufTextLen);
            d->InsertChars(0, (matches[0] + " ").c_str());
        } else
            for (auto &m : matches)
                Z_INFO("%s", m.c_str());
    }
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
        ed.log.clear();
        ed.log_infos = ed.log_warns = ed.log_errors = 0;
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
    ImGui::BeginChild("##log", ImVec2(0, -65), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (size_t i = 0; i < ed.log.size(); i++) {
        auto &l = ed.log[i];
        if ((l.level == Z_LOG_ERROR && !error) || (l.level == Z_LOG_WARN && !warn) ||
            (l.level <= Z_LOG_INFO && !info) || (*filter && l.text.find(filter) == std::string::npos))
            continue;
        ImGui::PushID((int)i);
        ImVec4 color = l.level == Z_LOG_ERROR  ? ImVec4(1, .45f, .45f, 1)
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
    if (ImGui::InputText("Command", command, sizeof command,
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                             ImGuiInputTextFlags_CallbackCompletion,
                         completion) &&
        *command) {
        history.emplace_back(command);
        if (history.size() > 128)
            history.erase(history.begin());
        position = -1;
        char output[8192];
        ZCommandContext ctx{&ed.scene, ed.rt_active ? &ed.rt : nullptr, true};
        bool ok = z_command_execute(&ctx, command, output, sizeof output);
        Z_INFO("> %s\n%s", command, output);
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
