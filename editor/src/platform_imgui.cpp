// Bridges the Zephyra platform layer to Dear ImGui (no GLFW/SDL involved).
#include "editor.h"

static ZWindow *g_win;
static std::string g_composition;
static ImVec2 g_ime_position;

static ImGuiKey translate_key(int k) {
    if (k >= Z_KEY_A && k <= Z_KEY_A + 25) return (ImGuiKey)(ImGuiKey_A + (k - Z_KEY_A));
    if (k >= Z_KEY_0 && k <= Z_KEY_0 + 9) return (ImGuiKey)(ImGuiKey_0 + (k - Z_KEY_0));
    if (k >= Z_KEY_F1 && k <= Z_KEY_F12) return (ImGuiKey)(ImGuiKey_F1 + (k - Z_KEY_F1));
    switch (k) {
    case Z_KEY_SPACE: return ImGuiKey_Space;
    case Z_KEY_APOSTROPHE: return ImGuiKey_Apostrophe;
    case Z_KEY_COMMA: return ImGuiKey_Comma;
    case Z_KEY_MINUS: return ImGuiKey_Minus;
    case Z_KEY_PERIOD: return ImGuiKey_Period;
    case Z_KEY_SLASH: return ImGuiKey_Slash;
    case Z_KEY_SEMICOLON: return ImGuiKey_Semicolon;
    case Z_KEY_EQUAL: return ImGuiKey_Equal;
    case Z_KEY_LBRACKET: return ImGuiKey_LeftBracket;
    case Z_KEY_BACKSLASH: return ImGuiKey_Backslash;
    case Z_KEY_RBRACKET: return ImGuiKey_RightBracket;
    case Z_KEY_GRAVE: return ImGuiKey_GraveAccent;
    case Z_KEY_ESCAPE: return ImGuiKey_Escape;
    case Z_KEY_ENTER: return ImGuiKey_Enter;
    case Z_KEY_TAB: return ImGuiKey_Tab;
    case Z_KEY_BACKSPACE: return ImGuiKey_Backspace;
    case Z_KEY_INSERT: return ImGuiKey_Insert;
    case Z_KEY_DELETE: return ImGuiKey_Delete;
    case Z_KEY_RIGHT: return ImGuiKey_RightArrow;
    case Z_KEY_LEFT: return ImGuiKey_LeftArrow;
    case Z_KEY_DOWN: return ImGuiKey_DownArrow;
    case Z_KEY_UP: return ImGuiKey_UpArrow;
    case Z_KEY_PAGE_UP: return ImGuiKey_PageUp;
    case Z_KEY_PAGE_DOWN: return ImGuiKey_PageDown;
    case Z_KEY_HOME: return ImGuiKey_Home;
    case Z_KEY_END: return ImGuiKey_End;
    case Z_KEY_CAPS_LOCK: return ImGuiKey_CapsLock;
    case Z_KEY_LSHIFT: return ImGuiKey_LeftShift;
    case Z_KEY_RSHIFT: return ImGuiKey_RightShift;
    case Z_KEY_LCTRL: return ImGuiKey_LeftCtrl;
    case Z_KEY_RCTRL: return ImGuiKey_RightCtrl;
    case Z_KEY_LALT: return ImGuiKey_LeftAlt;
    case Z_KEY_RALT: return ImGuiKey_RightAlt;
    case Z_KEY_LSUPER: return ImGuiKey_LeftSuper;
    case Z_KEY_RSUPER: return ImGuiKey_RightSuper;
    case Z_KEY_MENU: return ImGuiKey_Menu;
    default: return ImGuiKey_None;
    }
}

void imgui_platform_init(ZWindow *w) {
    g_win = w;
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    pio.Platform_SetImeDataFn=[](ImGuiContext*,ImGuiViewport *viewport,ImGuiPlatformImeData *data){g_ime_position=data->InputPos;z_window_ime_position(g_win,int(data->InputPos.x-viewport->Pos.x),int(data->InputPos.y-viewport->Pos.y),int(data->InputLineHeight));if(!data->WantVisible)g_composition.clear();};
    pio.Platform_GetClipboardTextFn = [](ImGuiContext *) -> const char * { return z_clipboard_get(g_win); };
    pio.Platform_SetClipboardTextFn = [](ImGuiContext *, const char *text) { z_clipboard_set(g_win, text); };
}

void imgui_platform_event(const ZEvent &e) {
    ImGuiIO &io = ImGui::GetIO();
    switch (e.type) {
    case Z_EVENT_KEY: {
        ImGuiKey k = translate_key(e.key);
        if (k != ImGuiKey_None) io.AddKeyEvent(k, e.down);
        break;
    }
    case Z_EVENT_COMPOSITION: g_composition=e.down?e.text:"";break;
    case Z_EVENT_CHAR: io.AddInputCharacter(e.codepoint); break;
    case Z_EVENT_MOUSE_MOVE: io.AddMousePosEvent(e.x, e.y); break;
    case Z_EVENT_MOUSE_BUTTON:
        io.AddMousePosEvent(e.x, e.y);
        io.AddMouseButtonEvent(e.button, e.down);
        break;
    case Z_EVENT_SCROLL: io.AddMouseWheelEvent(e.x, e.y); break;
    case Z_EVENT_FOCUS: io.AddFocusEvent(e.down); break;
    case Z_EVENT_DPI: {
        if (e.x >= .5f && e.x <= 8) {
            ImGuiStyle &style = ImGui::GetStyle();
            const float previous = style.FontScaleDpi > 0 ? style.FontScaleDpi : 1;
            style.ScaleAllSizes(e.x/previous);
            style.FontScaleDpi = e.x;
        }
        break;
    }
    default: break;
    }
}

void imgui_platform_new_frame(ZWindow *w, float dt) {
    ImGuiIO &io = ImGui::GetIO();
    int cw, ch;
    z_window_size(w, &cw, &ch);
    io.DisplaySize = ImVec2((float)cw, (float)ch);
    io.DeltaTime = dt > 0 ? dt : 1.0f / 60.0f;
}

void imgui_platform_apply_cursor() {
    if(!g_composition.empty()){auto *draw=ImGui::GetForegroundDrawList();ImVec2 size=ImGui::CalcTextSize(g_composition.c_str());draw->AddRectFilled(g_ime_position,ImVec2(g_ime_position.x+size.x+8,g_ime_position.y+size.y+4),IM_COL32(30,30,35,255));draw->AddText(g_ime_position,IM_COL32_WHITE,g_composition.c_str());draw->AddLine(ImVec2(g_ime_position.x,g_ime_position.y+size.y),ImVec2(g_ime_position.x+size.x,g_ime_position.y+size.y),IM_COL32(240,190,50,255));}

    ImGuiMouseCursor c = ImGui::GetMouseCursor();
    ZCursor zc = Z_CURSOR_ARROW;
    switch (c) {
    case ImGuiMouseCursor_TextInput: zc = Z_CURSOR_IBEAM; break;
    case ImGuiMouseCursor_ResizeAll: zc = Z_CURSOR_RESIZE_ALL; break;
    case ImGuiMouseCursor_ResizeNS: zc = Z_CURSOR_RESIZE_NS; break;
    case ImGuiMouseCursor_ResizeEW: zc = Z_CURSOR_RESIZE_EW; break;
    case ImGuiMouseCursor_Hand: zc = Z_CURSOR_HAND; break;
    case ImGuiMouseCursor_NotAllowed: zc = Z_CURSOR_NOT_ALLOWED; break;
    default: break;
    }
    z_window_set_cursor(g_win, zc);
}
