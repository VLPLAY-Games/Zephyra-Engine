// Console panel: engine log with level filters.
#include "editor.h"

void panel_console() {
    if (!ed.show_console) return;
    if (!ImGui::Begin("Console", &ed.show_console)) { ImGui::End(); return; }

    static bool show_info = true, show_warn = true, show_err = true, autoscroll = true;
    static char filter[64];
    static double t0 = z_time_now();

    if (ImGui::Button("Clear")) { ed.log.clear(); ed.log_infos = ed.log_warns = ed.log_errors = 0; }
    ImGui::SameLine();
    char buf[48];
    snprintf(buf, sizeof buf, "Info %d", ed.log_infos);  ImGui::Checkbox(buf, &show_info);  ImGui::SameLine();
    snprintf(buf, sizeof buf, "Warn %d", ed.log_warns);  ImGui::Checkbox(buf, &show_warn);  ImGui::SameLine();
    snprintf(buf, sizeof buf, "Error %d", ed.log_errors); ImGui::Checkbox(buf, &show_err);  ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &autoscroll);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##f", "Filter...", filter, sizeof filter);
    ImGui::Separator();

    ImGui::BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (size_t i = 0; i < ed.log.size(); i++) {
        const LogLine &l = ed.log[i];
        bool ok = (l.level == Z_LOG_ERROR && show_err) || (l.level == Z_LOG_WARN && show_warn) ||
                  ((l.level == Z_LOG_INFO || l.level == Z_LOG_TRACE) && show_info);
        if (!ok || (filter[0] && l.text.find(filter) == std::string::npos)) continue;
        ImVec4 col = l.level == Z_LOG_ERROR ? ImVec4(1, 0.45f, 0.45f, 1) : l.level == Z_LOG_WARN ? ImVec4(1, 0.82f, 0.35f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImGui::PushID((int)i);
        ImGui::TextDisabled("[%7.2f]", l.time - t0);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::Selectable(l.text.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) ImGui::SetClipboardText(l.text.c_str());
        ImGui::PopID();
    }
    if (autoscroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::End();
}
