#pragma once
#include "imgui_internal.h"
#include "zephyra/platform.h"
// Reserve real viewport work space, so docking and menus never overlap controls.
inline bool window_chrome(ZWindow *window, const char *title) {
    bool close = false;
    auto *vp = ImGui::GetMainViewport();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(8,4));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(6,3));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(5,3));
    if (ImGui::BeginViewportSideBar("##ZephyraChrome", vp, ImGuiDir_Up, 36,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings)) {
        auto max = z_window_state(window) == Z_WINDOW_MAXIMIZED;
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255,195,59,255));
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        float width = ImGui::GetContentRegionAvail().x - 140;
        ImGui::InvisibleButton("##caption", ImVec2(width > 1 ? width : 1, 25));
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) z_window_set_state(window,max?Z_WINDOW_NORMAL:Z_WINDOW_MAXIMIZED);
        else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) z_window_begin_move(window);
        ImGui::SameLine();
        if (ImGui::Button("_",ImVec2(36,25))) z_window_set_state(window,Z_WINDOW_MINIMIZED);
        ImGui::SameLine();
        if (ImGui::Button(max?"<>":"[]",ImVec2(36,25))) z_window_set_state(window,max?Z_WINDOW_NORMAL:Z_WINDOW_MAXIMIZED);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(180,45,65,255));
        close = ImGui::Button("X",ImVec2(36,25));
        ImGui::PopStyleColor();
        ImGui::End();
    }
    ImGui::PopStyleVar(3);
    if (z_window_state(window) == Z_WINDOW_NORMAL) {
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x+vp->Size.x-16,vp->Pos.y+vp->Size.y-16));
        ImGui::SetNextWindowSize(ImVec2(16,16));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        ImGui::Begin("##ResizeCorner",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBackground|ImGuiWindowFlags_NoDocking);
        ImGui::InvisibleButton("resize",ImVec2(16,16));
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0)) z_window_begin_resize(window);
        ImGui::End(); ImGui::PopStyleVar();
    }
    return close;
}
