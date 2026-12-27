// Dark "Zephyra" theme: neutral charcoal panels with a blue accent.
#include "editor.h"

#include <filesystem>

static ImVec4 hex(unsigned rgb, float a = 1.0f) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}

void apply_theme() {
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowPadding = ImVec2(8, 8);
    s.FramePadding = ImVec2(8, 4);
    s.ItemSpacing = ImVec2(8, 5);
    s.ItemInnerSpacing = ImVec2(6, 4);
    s.IndentSpacing = 16;
    s.ScrollbarSize = 12;
    s.GrabMinSize = 10;
    s.WindowBorderSize = 1;
    s.ChildBorderSize = 1;
    s.PopupBorderSize = 1;
    s.FrameBorderSize = 0;
    s.TabBorderSize = 0;
    s.TabBarOverlineSize = 2;
    s.WindowRounding = 0;
    s.ChildRounding = 4;
    s.FrameRounding = 4;
    s.PopupRounding = 6;
    s.ScrollbarRounding = 6;
    s.GrabRounding = 4;
    s.TabRounding = 5;
    s.DockingSeparatorSize = 2;
    s.WindowMenuButtonPosition = ImGuiDir_None;
    s.SeparatorTextBorderSize = 1;

    const ImVec4 accent = hex(0x3D8BFF), accent_hover = hex(0x5A9EFF), accent_dim = hex(0x2A62B8);
    ImVec4 *c = s.Colors;
    c[ImGuiCol_Text] = hex(0xDCDCDC);
    c[ImGuiCol_TextDisabled] = hex(0x7A7A7A);
    c[ImGuiCol_WindowBg] = hex(0x1E1F22);
    c[ImGuiCol_ChildBg] = hex(0x1A1B1E);
    c[ImGuiCol_PopupBg] = hex(0x25262A, 0.98f);
    c[ImGuiCol_Border] = hex(0x34363B);
    c[ImGuiCol_BorderShadow] = hex(0x000000, 0);
    c[ImGuiCol_FrameBg] = hex(0x2B2D31);
    c[ImGuiCol_FrameBgHovered] = hex(0x34373C);
    c[ImGuiCol_FrameBgActive] = hex(0x3B3F45);
    c[ImGuiCol_TitleBg] = hex(0x18191C);
    c[ImGuiCol_TitleBgActive] = hex(0x18191C);
    c[ImGuiCol_TitleBgCollapsed] = hex(0x18191C);
    c[ImGuiCol_MenuBarBg] = hex(0x18191C);
    c[ImGuiCol_ScrollbarBg] = hex(0x1A1B1E, 0.0f);
    c[ImGuiCol_ScrollbarGrab] = hex(0x45484E);
    c[ImGuiCol_ScrollbarGrabHovered] = hex(0x5A5E66);
    c[ImGuiCol_ScrollbarGrabActive] = hex(0x70747D);
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_SliderGrab] = accent_dim;
    c[ImGuiCol_SliderGrabActive] = accent;
    c[ImGuiCol_Button] = hex(0x34373C);
    c[ImGuiCol_ButtonHovered] = hex(0x41454B);
    c[ImGuiCol_ButtonActive] = accent_dim;
    c[ImGuiCol_Header] = hex(0x2C3E5C);
    c[ImGuiCol_HeaderHovered] = hex(0x33445F);
    c[ImGuiCol_HeaderActive] = accent_dim;
    c[ImGuiCol_Separator] = hex(0x34363B);
    c[ImGuiCol_SeparatorHovered] = accent_hover;
    c[ImGuiCol_SeparatorActive] = accent;
    c[ImGuiCol_ResizeGrip] = hex(0x34363B);
    c[ImGuiCol_ResizeGripHovered] = accent_hover;
    c[ImGuiCol_ResizeGripActive] = accent;
    c[ImGuiCol_Tab] = hex(0x18191C);
    c[ImGuiCol_TabHovered] = hex(0x2A2C31);
    c[ImGuiCol_TabSelected] = hex(0x25262A);
    c[ImGuiCol_TabSelectedOverline] = accent;
    c[ImGuiCol_TabDimmed] = hex(0x18191C);
    c[ImGuiCol_TabDimmedSelected] = hex(0x212226);
    c[ImGuiCol_TabDimmedSelectedOverline] = hex(0x55585F);
    c[ImGuiCol_DockingPreview] = hex(0x3D8BFF, 0.35f);
    c[ImGuiCol_DockingEmptyBg] = hex(0x141517);
    c[ImGuiCol_TableHeaderBg] = hex(0x25262A);
    c[ImGuiCol_TableBorderStrong] = hex(0x34363B);
    c[ImGuiCol_TableBorderLight] = hex(0x2B2D31);
    c[ImGuiCol_TableRowBg] = hex(0x000000, 0);
    c[ImGuiCol_TableRowBgAlt] = hex(0xFFFFFF, 0.02f);
    c[ImGuiCol_TextSelectedBg] = hex(0x3D8BFF, 0.40f);
    c[ImGuiCol_DragDropTarget] = accent;
    c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_NavWindowingHighlight] = hex(0xFFFFFF, 0.6f);
    c[ImGuiCol_NavWindowingDimBg] = hex(0x000000, 0.4f);
    c[ImGuiCol_ModalWindowDimBg] = hex(0x000000, 0.5f);
}

void load_fonts(const std::string &exe_dir) {
    ImGuiIO &io = ImGui::GetIO();
    namespace fs = std::filesystem;
    fs::path candidates[] = {fs::path(exe_dir) / "assets/fonts/Roboto-Medium.ttf",
                             fs::path(ZEPHYRA_SOURCE_DIR) / "editor/assets/fonts/Roboto-Medium.ttf"};
    for (auto &p : candidates) {
        if (fs::exists(p)) {
            io.Fonts->AddFontFromFileTTF(p.string().c_str(), 15.0f);
            auto subset = p.parent_path() / "InterfaceJP.otf";
            if (fs::exists(subset)) {
                ImFontConfig config;
                config.MergeMode = true;
                io.Fonts->AddFontFromFileTTF(subset.string().c_str(), 15.0f, &config);
            }
            return;
        }
    }
    Z_WARN("Roboto font not found; using the built-in ImGui font");
    io.Fonts->AddFontDefault();
}
