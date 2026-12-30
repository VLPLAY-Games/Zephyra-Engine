// Small vector icon set drawn with ImDrawList so the editor needs no icon font.
#include "editor.h"

static void arrow(ImDrawList *dl, ImVec2 a, ImVec2 b, float head, ImU32 col, float th) {
    ImVec2 d(b.x - a.x, b.y - a.y);
    float len = sqrtf(d.x * d.x + d.y * d.y);
    if (len < 0.001f) return;
    d = ImVec2(d.x / len, d.y / len);
    ImVec2 n(-d.y, d.x);
    dl->AddLine(a, ImVec2(b.x - d.x * head, b.y - d.y * head), col, th);
    dl->AddTriangleFilled(b, ImVec2(b.x - d.x * head + n.x * head * 0.6f, b.y - d.y * head + n.y * head * 0.6f),
                          ImVec2(b.x - d.x * head - n.x * head * 0.6f, b.y - d.y * head - n.y * head * 0.6f), col);
}

void draw_icon(ImDrawList *dl, Icon icon, ImVec2 c, float size, ImU32 col) {
    float h = size * 0.5f, th = fmaxf(1.5f, size / 12.0f);
    switch (icon) {
    case Icon::Play:
        dl->AddTriangleFilled(ImVec2(c.x - h * 0.55f, c.y - h * 0.75f), ImVec2(c.x - h * 0.55f, c.y + h * 0.75f),
                              ImVec2(c.x + h * 0.8f, c.y), col);
        break;
    case Icon::Pause:
        dl->AddRectFilled(ImVec2(c.x - h * 0.6f, c.y - h * 0.7f), ImVec2(c.x - h * 0.15f, c.y + h * 0.7f), col, 1);
        dl->AddRectFilled(ImVec2(c.x + h * 0.15f, c.y - h * 0.7f), ImVec2(c.x + h * 0.6f, c.y + h * 0.7f), col, 1);
        break;
    case Icon::Step:
        dl->AddTriangleFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.7f), ImVec2(c.x - h * 0.7f, c.y + h * 0.7f), ImVec2(c.x + h * 0.4f, c.y), col);
        dl->AddRectFilled(ImVec2(c.x + h * 0.5f, c.y - h * 0.7f), ImVec2(c.x + h * 0.8f, c.y + h * 0.7f), col, 1);
        break;
    case Icon::Stop:
        dl->AddRectFilled(ImVec2(c.x - h * 0.65f, c.y - h * 0.65f), ImVec2(c.x + h * 0.65f, c.y + h * 0.65f), col, 2);
        break;
    case Icon::Hand:
        for (int i = 0; i < 4; i++) {
            float x = c.x - h * 0.6f + i * h * 0.4f;
            dl->AddRectFilled(ImVec2(x - h * 0.1f, c.y - h * (0.7f + (i == 1 || i == 2 ? 0.2f : 0.0f))), ImVec2(x + h * 0.1f, c.y), col, 2);
        }
        dl->AddRectFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.15f), ImVec2(c.x + h * 0.7f, c.y + h * 0.7f), col, h * 0.4f);
        break;
    case Icon::Move:
        arrow(dl, c, ImVec2(c.x + h, c.y), h * 0.45f, col, th);
        arrow(dl, c, ImVec2(c.x - h, c.y), h * 0.45f, col, th);
        arrow(dl, c, ImVec2(c.x, c.y + h), h * 0.45f, col, th);
        arrow(dl, c, ImVec2(c.x, c.y - h), h * 0.45f, col, th);
        break;
    case Icon::Rotate:
        dl->PathArcTo(c, h * 0.8f, -0.4f, 4.4f, 24);
        dl->PathStroke(col, th, ImDrawFlags_None);
        arrow(dl, ImVec2(c.x + h * 0.55f, c.y - h * 0.6f), ImVec2(c.x + h * 0.85f, c.y - h * 0.2f), h * 0.45f, col, th);
        break;
    case Icon::Scale:
        dl->AddRect(ImVec2(c.x - h * 0.85f, c.y - h * 0.1f), ImVec2(c.x + h * 0.1f, c.y + h * 0.85f), col, 1, th, ImDrawFlags_None);
        arrow(dl, ImVec2(c.x - h * 0.1f, c.y + h * 0.1f), ImVec2(c.x + h * 0.85f, c.y - h * 0.85f), h * 0.5f, col, th);
        break;
    case Icon::Folder:
        dl->AddRectFilled(ImVec2(c.x - h * 0.9f, c.y - h * 0.6f), ImVec2(c.x - h * 0.1f, c.y - h * 0.3f), col, 2);
        dl->AddRectFilled(ImVec2(c.x - h * 0.9f, c.y - h * 0.4f), ImVec2(c.x + h * 0.9f, c.y + h * 0.7f), col, 3);
        break;
    case Icon::File:
        dl->AddRectFilled(ImVec2(c.x - h * 0.6f, c.y - h * 0.85f), ImVec2(c.x + h * 0.6f, c.y + h * 0.85f), col, 2);
        break;
    case Icon::Image:
        dl->AddRect(ImVec2(c.x - h * 0.8f, c.y - h * 0.65f), ImVec2(c.x + h * 0.8f, c.y + h * 0.65f), col, 2, th, ImDrawFlags_None);
        dl->AddTriangleFilled(ImVec2(c.x - h * 0.6f, c.y + h * 0.45f), ImVec2(c.x - h * 0.1f, c.y - h * 0.15f), ImVec2(c.x + h * 0.3f, c.y + h * 0.45f), col);
        dl->AddCircleFilled(ImVec2(c.x + h * 0.4f, c.y - h * 0.25f), h * 0.18f, col);
        break;
    case Icon::Scene:
        dl->AddRect(ImVec2(c.x - h * 0.8f, c.y - h * 0.7f), ImVec2(c.x + h * 0.8f, c.y + h * 0.7f), col, 2, th, ImDrawFlags_None);
        dl->AddCircleFilled(c, h * 0.28f, col);
        break;
    case Icon::Plus:
        dl->AddLine(ImVec2(c.x - h * 0.7f, c.y), ImVec2(c.x + h * 0.7f, c.y), col, th * 1.3f);
        dl->AddLine(ImVec2(c.x, c.y - h * 0.7f), ImVec2(c.x, c.y + h * 0.7f), col, th * 1.3f);
        break;
    case Icon::Eye:
        dl->AddEllipse(c, ImVec2(h * 0.9f, h * 0.55f), col, 0, 20, th);
        dl->AddCircleFilled(c, h * 0.25f, col);
        break;
    case Icon::Camera:
        dl->AddRect(ImVec2(c.x - h * 0.8f, c.y - h * 0.5f), ImVec2(c.x + h * 0.3f, c.y + h * 0.5f), col, 2, th, ImDrawFlags_None);
        dl->AddTriangleFilled(ImVec2(c.x + h * 0.4f, c.y), ImVec2(c.x + h * 0.9f, c.y - h * 0.45f), ImVec2(c.x + h * 0.9f, c.y + h * 0.45f), col);
        break;
    case Icon::Sprite:
        dl->AddRectFilled(ImVec2(c.x - h * 0.7f, c.y - h * 0.7f), ImVec2(c.x + h * 0.7f, c.y + h * 0.7f), col, 3);
        break;
    case Icon::Entity:
        dl->AddRect(ImVec2(c.x - h * 0.6f, c.y - h * 0.6f), ImVec2(c.x + h * 0.6f, c.y + h * 0.6f), col, 2, th, ImDrawFlags_None);
        break;
    case Icon::Light:
        dl->AddCircleFilled(c, h * 0.38f, col);
        for (int i = 0; i < 8; i++) {
            float a = (float)i * Z_PI / 4;
            dl->AddLine(ImVec2(c.x + cosf(a) * h * 0.6f, c.y + sinf(a) * h * 0.6f), ImVec2(c.x + cosf(a) * h * 0.95f, c.y + sinf(a) * h * 0.95f), col, th);
        }
        break;
    case Icon::Timeline:
        dl->AddLine(ImVec2(c.x - h * 0.9f, c.y + h * 0.6f), ImVec2(c.x + h * 0.9f, c.y + h * 0.6f), col, th);
        for (int i = 0; i < 3; i++) {
            float x = c.x - h * 0.6f + (float)i * h * 0.6f, y = c.y - h * 0.5f + (float)(i % 2) * h * 0.5f;
            dl->AddQuadFilled(ImVec2(x, y - h * 0.22f), ImVec2(x + h * 0.22f, y), ImVec2(x, y + h * 0.22f), ImVec2(x - h * 0.22f, y), col);
        }
        break;
    case Icon::Brush:
        dl->AddLine(ImVec2(c.x + h * 0.8f, c.y - h * 0.8f), ImVec2(c.x - h * 0.1f, c.y + h * 0.1f), col, th * 1.6f);
        dl->AddCircleFilled(ImVec2(c.x - h * 0.4f, c.y + h * 0.45f), h * 0.42f, col);
        break;
    case Icon::Particles:
        dl->AddCircleFilled(ImVec2(c.x, c.y + h * 0.5f), h * 0.3f, col);
        dl->AddCircleFilled(ImVec2(c.x - h * 0.5f, c.y - h * 0.1f), h * 0.2f, col);
        dl->AddCircleFilled(ImVec2(c.x + h * 0.4f, c.y - h * 0.3f), h * 0.22f, col);
        dl->AddCircleFilled(ImVec2(c.x - h * 0.1f, c.y - h * 0.7f), h * 0.14f, col);
        break;
    case Icon::Tilemap:
        for (int i = 0; i < 2; i++) for (int k = 0; k < 2; k++)
            dl->AddRectFilled(ImVec2(c.x - h * 0.85f + k * h * 0.9f, c.y - h * 0.85f + i * h * 0.9f), ImVec2(c.x - h * 0.05f + k * h * 0.9f, c.y - h * 0.05f + i * h * 0.9f), col, 1.0f);
        break;
    case Icon::Prefab:
        dl->AddRect(ImVec2(c.x - h * 0.5f, c.y - h * 0.25f), ImVec2(c.x + h * 0.9f, c.y + h * 0.85f), col, 1.0f, th);
        dl->AddRectFilled(ImVec2(c.x - h * 0.9f, c.y - h * 0.8f), ImVec2(c.x + h * 0.3f, c.y + h * 0.3f), col, 1.0f);
        break;
    case Icon::UIElement:
        dl->AddRect(ImVec2(c.x - h * 0.9f, c.y - h * 0.6f), ImVec2(c.x + h * 0.9f, c.y + h * 0.6f), col, 3.0f, th);
        dl->AddLine(ImVec2(c.x - h * 0.45f, c.y), ImVec2(c.x + h * 0.45f, c.y), col, th);
        break;
    case Icon::Audio:
        dl->AddRectFilled(ImVec2(c.x - h * 0.8f, c.y - h * 0.3f), ImVec2(c.x - h * 0.3f, c.y + h * 0.3f), col, 1);
        dl->AddTriangleFilled(ImVec2(c.x - h * 0.3f, c.y - h * 0.3f), ImVec2(c.x + h * 0.2f, c.y - h * 0.8f), ImVec2(c.x + h * 0.2f, c.y + h * 0.8f), col);
        dl->AddTriangleFilled(ImVec2(c.x - h * 0.3f, c.y + h * 0.3f), ImVec2(c.x + h * 0.2f, c.y + h * 0.8f), ImVec2(c.x + h * 0.2f, c.y - h * 0.8f), col);
        dl->PathArcTo(c, h * 0.75f, -0.7f, 0.7f, 10);
        dl->PathStroke(col, th);
        break;
    case Icon::Animation:
        for (int i = 0; i < 3; i++)
            dl->AddRect(ImVec2(c.x - h * 0.9f + i * h * 0.45f, c.y - h * 0.5f + i * h * 0.2f), ImVec2(c.x - h * 0.1f + i * h * 0.45f, c.y + h * 0.3f + i * h * 0.2f), col, 1.0f, th * 0.8f);
        break;
    case Icon::Graph:
        dl->AddRectFilled(ImVec2(c.x - h * 0.9f, c.y - h * 0.7f), ImVec2(c.x - h * 0.2f, c.y - h * 0.1f), col, 2);
        dl->AddRectFilled(ImVec2(c.x + h * 0.2f, c.y + h * 0.1f), ImVec2(c.x + h * 0.9f, c.y + h * 0.7f), col, 2);
        dl->AddBezierCubic(ImVec2(c.x - h * 0.2f, c.y - h * 0.4f), ImVec2(c.x + h * 0.3f, c.y - h * 0.4f), ImVec2(c.x - h * 0.3f, c.y + h * 0.4f), ImVec2(c.x + h * 0.2f, c.y + h * 0.4f), col, th);
        break;
    case Icon::Body:
        dl->AddCircle(c, h * 0.75f, col, 0, th);
        dl->AddLine(ImVec2(c.x, c.y), ImVec2(c.x + h * 0.6f, c.y - h * 0.4f), col, th);
        break;
    case Icon::Collider:
        dl->AddRect(ImVec2(c.x - h * 0.75f, c.y - h * 0.75f), ImVec2(c.x + h * 0.75f, c.y + h * 0.75f), col, 0.0f, th);
        dl->AddCircle(c, h * 0.35f, col, 0, th);
        break;
    case Icon::Grid:
        for (int i = -1; i <= 1; i++) {
            dl->AddLine(ImVec2(c.x + i * h * 0.6f, c.y - h * 0.9f), ImVec2(c.x + i * h * 0.6f, c.y + h * 0.9f), col, th * 0.8f);
            dl->AddLine(ImVec2(c.x - h * 0.9f, c.y + i * h * 0.6f), ImVec2(c.x + h * 0.9f, c.y + i * h * 0.6f), col, th * 0.8f);
        }
        break;
    }
}

bool icon_button(const char *id, Icon icon, bool active, ImVec2 size, ImU32 active_color, const char *tooltip) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImU32 bg = active ? (active_color ? active_color : ImGui::GetColorU32(ImGuiCol_ButtonActive))
                      : hovered ? ImGui::GetColorU32(ImGuiCol_ButtonHovered) : 0;
    if (bg) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), bg, 4);
    ImU32 fg = active ? IM_COL32(255, 255, 255, 255) : ImGui::GetColorU32(hovered ? ImGuiCol_Text : ImGuiCol_Text, hovered ? 1.0f : 0.8f);
    draw_icon(dl, icon, ImVec2(p.x + size.x * 0.5f, p.y + size.y * 0.5f), fminf(size.x, size.y) * 0.5f, fg);
    if (tooltip && hovered) ImGui::SetTooltip(ed_text("%s"), tooltip);
    return pressed;
}

Icon icon_for_path(const std::string &path, bool is_dir) {
    if (is_dir) return Icon::Folder;
    auto ends = [&](const char *ext) {
        size_t n = strlen(ext);
        return path.size() >= n && strcasecmp(path.c_str() + path.size() - n, ext) == 0;
    };
    if (ends(".png") || ends(".jpg") || ends(".jpeg") || ends(".bmp") || ends(".tga")) return Icon::Image;
    if (ends(".zscene")) return Icon::Scene;
    if (ends(".zmat") || ends(".zshadergraph")) return Icon::Graph;
    if (ends(".zgraph")) return Icon::Graph;
    if (ends(".zprefab")) return Icon::Prefab;
    if (ends(".ztimeline")) return Icon::Timeline;
    if (ends(".wav") || ends(".ogg") || ends(".mp3") || ends(".flac")) return Icon::Audio;
    if (ends(".zanim") || ends(".zctrl")) return Icon::Animation;
    return Icon::File;
}

void apply_editor_icon(ZWindow *window, const std::string &dir) {
    int w = 0, h = 0;
    auto *pixels = z_image_load_rgba((dir + "/assets/icons/zephyra-128.png").c_str(), &w, &h);
    if (!pixels) return;
    z_window_set_icon(window, pixels, w, h);
    z_image_free(pixels);
}
