#ifndef UNICODE
#define UNICODE
#endif
#ifdef _WIN32

#include "platform_internal.h"
#include "zephyra/gl.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <imm.h>

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
#define WGL_DRAW_TO_WINDOW_ARB 0x2001
#define WGL_SUPPORT_OPENGL_ARB 0x2010
#define WGL_DOUBLE_BUFFER_ARB 0x2011
#define WGL_PIXEL_TYPE_ARB 0x2013
#define WGL_TYPE_RGBA_ARB 0x202B
#define WGL_COLOR_BITS_ARB 0x2014
#define WGL_ALPHA_BITS_ARB 0x201B

typedef HGLRC(WINAPI *PFNWGLCREATECONTEXTATTRIBSARB)(HDC, HGLRC, const int *);
typedef BOOL(WINAPI *PFNWGLCHOOSEPIXELFORMATARB)(HDC, const int *, const FLOAT *, UINT, int *, UINT *);
typedef BOOL(WINAPI *PFNWGLSWAPINTERVALEXT)(int);

struct ZWindow {
    HWND hwnd;
    HICON custom_icon;
    HDC dc;
    HGLRC rc;
    int width, height;
    HCURSOR cursors[8];
    ZCursor cursor;
    bool tracking, fullscreen, custom_chrome;
    LONG saved_style;
    RECT saved_rect;
    wchar_t high_surrogate;
    char *clip;
    ZEventQueue queue;
    ZInput input;
};

static HMODULE g_gl_module;

static void *gl_loader(const char *name) {
    void *p = (void *)wglGetProcAddress(name);
    if (!p || p == (void *)1 || p == (void *)2 || p == (void *)3 || p == (void *)-1)
        p = (void *)GetProcAddress(g_gl_module, name);
    return p;
}

static int translate_key(WPARAM vk, LPARAM lp) {
    bool ext = (lp & (1 << 24)) != 0;
    if (vk >= 'A' && vk <= 'Z') return (int)vk;
    if (vk >= '0' && vk <= '9') return (int)vk;
    if (vk >= VK_F1 && vk <= VK_F12) return Z_KEY_F1 + (int)(vk - VK_F1);
    switch (vk) {
    case VK_SPACE: return Z_KEY_SPACE;
    case VK_OEM_7: return Z_KEY_APOSTROPHE;
    case VK_OEM_COMMA: return Z_KEY_COMMA;
    case VK_OEM_MINUS: return Z_KEY_MINUS;
    case VK_OEM_PERIOD: return Z_KEY_PERIOD;
    case VK_OEM_2: return Z_KEY_SLASH;
    case VK_OEM_1: return Z_KEY_SEMICOLON;
    case VK_OEM_PLUS: return Z_KEY_EQUAL;
    case VK_OEM_4: return Z_KEY_LBRACKET;
    case VK_OEM_5: return Z_KEY_BACKSLASH;
    case VK_OEM_6: return Z_KEY_RBRACKET;
    case VK_OEM_3: return Z_KEY_GRAVE;
    case VK_ESCAPE: return Z_KEY_ESCAPE;
    case VK_RETURN: return Z_KEY_ENTER;
    case VK_TAB: return Z_KEY_TAB;
    case VK_BACK: return Z_KEY_BACKSPACE;
    case VK_INSERT: return Z_KEY_INSERT;
    case VK_DELETE: return Z_KEY_DELETE;
    case VK_RIGHT: return Z_KEY_RIGHT;
    case VK_LEFT: return Z_KEY_LEFT;
    case VK_DOWN: return Z_KEY_DOWN;
    case VK_UP: return Z_KEY_UP;
    case VK_PRIOR: return Z_KEY_PAGE_UP;
    case VK_NEXT: return Z_KEY_PAGE_DOWN;
    case VK_HOME: return Z_KEY_HOME;
    case VK_END: return Z_KEY_END;
    case VK_CAPITAL: return Z_KEY_CAPS_LOCK;
    case VK_SHIFT: return ((lp >> 16) & 0xFF) == 0x36 ? Z_KEY_RSHIFT : Z_KEY_LSHIFT;
    case VK_CONTROL: return ext ? Z_KEY_RCTRL : Z_KEY_LCTRL;
    case VK_MENU: return ext ? Z_KEY_RALT : Z_KEY_LALT;
    case VK_LWIN: return Z_KEY_LSUPER;
    case VK_RWIN: return Z_KEY_RSUPER;
    case VK_APPS: return Z_KEY_MENU;
    default: return Z_KEY_UNKNOWN;
    }
}

static int current_mods(void) {
    int m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= Z_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= Z_MOD_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) m |= Z_MOD_ALT;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) m |= Z_MOD_SUPER;
    return m;
}

static void push(ZWindow *w, ZEvent e) { z_queue_push(&w->queue, &e); }

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ZWindow *w = (ZWindow *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!w) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_NCCALCSIZE: if (w->custom_chrome && wp) return 0; break;
    case WM_NCHITTEST:
        if (w->custom_chrome && !IsZoomed(hwnd)) {
            RECT r; GetWindowRect(hwnd,&r);
            int x=GET_X_LPARAM(lp), y=GET_Y_LPARAM(lp), edge=7;
            bool left=x<r.left+edge, right=x>=r.right-edge, top=y<r.top+edge, bottom=y>=r.bottom-edge;
            if(top) return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;
            if(bottom) return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;
            if(left) return HTLEFT;
            if(right) return HTRIGHT;
        }
        break;
    case WM_CLOSE: push(w, (ZEvent){.type = Z_EVENT_CLOSE}); return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            w->width = LOWORD(lp); w->height = HIWORD(lp);
            push(w, (ZEvent){.type = Z_EVENT_RESIZE, .x = (float)w->width, .y = (float)w->height});
        }
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        SetWindowPos(hwnd, NULL, r->left, r->top, r->right-r->left, r->bottom-r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        push(w, (ZEvent){.type = Z_EVENT_DPI, .x = LOWORD(wp)/96.0f, .y = HIWORD(wp)/96.0f});
        return 0;
    }
    case WM_SETFOCUS: push(w, (ZEvent){.type = Z_EVENT_FOCUS, .down = true}); return 0;
    case WM_KILLFOCUS: push(w, (ZEvent){.type = Z_EVENT_FOCUS, .down = false}); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(w->cursors[w->cursor]); return TRUE; }
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        bool down = !(HIWORD(lp) & KF_UP);
        bool repeat = down && (HIWORD(lp) & KF_REPEAT);
        push(w, (ZEvent){.type = Z_EVENT_KEY, .key = translate_key(wp, lp), .down = down, .repeat = repeat, .mods = current_mods()});
        if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) return 0; /* keep Alt from stealing focus */
        break;
    }
    case WM_IME_STARTCOMPOSITION:
        push(w,(ZEvent){.type=Z_EVENT_COMPOSITION,.down=true});return 0;
    case WM_IME_ENDCOMPOSITION:
        push(w,(ZEvent){.type=Z_EVENT_COMPOSITION,.down=false});return 0;
    case WM_IME_COMPOSITION: {
        HIMC context=ImmGetContext(hwnd);if(context){
            if(lp&GCS_COMPSTR){wchar_t wide[128]={0};LONG bytes=ImmGetCompositionStringW(context,GCS_COMPSTR,NULL,0);
                ZEvent e={.type=Z_EVENT_COMPOSITION,.down=true};if(bytes>0&&bytes<(LONG)sizeof wide){ImmGetCompositionStringW(context,GCS_COMPSTR,wide,(DWORD)bytes);
                    WideCharToMultiByte(CP_UTF8,0,wide,(int)(bytes/sizeof(wchar_t)),e.text,sizeof e.text-1,NULL,NULL);}
                e.cursor=(int)ImmGetCompositionStringW(context,GCS_CURSORPOS,NULL,0);push(w,e);
            }ImmReleaseContext(hwnd,context);
        }
        /* Default IME handling sends committed characters through WM_CHAR. */
        break;
    }
    case WM_CHAR: {
        wchar_t c = (wchar_t)wp;
        uint32_t cp = c;
        if (c >= 0xD800 && c <= 0xDBFF) { w->high_surrogate = c; return 0; }
        if (c >= 0xDC00 && c <= 0xDFFF && w->high_surrogate) {
            cp = 0x10000 + (((uint32_t)w->high_surrogate - 0xD800) << 10) + (c - 0xDC00);
            w->high_surrogate = 0;
        }
        if (cp >= 32 && cp != 127) push(w, (ZEvent){.type = Z_EVENT_CHAR, .codepoint = cp});
        return 0;
    }
    case WM_MOUSEMOVE:
        if (!w->tracking) {
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&t);
            w->tracking = true;
        }
        push(w, (ZEvent){.type = Z_EVENT_MOUSE_MOVE, .x = (float)GET_X_LPARAM(lp), .y = (float)GET_Y_LPARAM(lp)});
        return 0;
    case WM_MOUSELEAVE: w->tracking = false; return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: {
        bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN;
        int b = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) ? Z_MOUSE_LEFT
              : (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) ? Z_MOUSE_RIGHT : Z_MOUSE_MIDDLE;
        if (down) SetCapture(hwnd); else ReleaseCapture();
        push(w, (ZEvent){.type = Z_EVENT_MOUSE_BUTTON, .button = b, .down = down, .x = (float)GET_X_LPARAM(lp), .y = (float)GET_Y_LPARAM(lp), .mods = current_mods()});
        return 0;
    }
    case WM_MOUSEWHEEL: push(w, (ZEvent){.type = Z_EVENT_SCROLL, .y = (float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA}); return 0;
    case WM_MOUSEHWHEEL: push(w, (ZEvent){.type = Z_EVENT_SCROLL, .x = (float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA}); return 0;
    default: break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *r = z_alloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, s, -1, r, n);
    return r;
}

ZWindow *z_window_create(const char *title, int width, int height) {
    SetProcessDPIAware();
    ZWindow *w = z_alloc(sizeof *w);
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof wc;
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"ZephyraWindow";
    RegisterClassExW(&wc);

    RECT r = {0, 0, width, height};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    wchar_t *wtitle = widen(title);
    w->hwnd = CreateWindowExW(0, wc.lpszClassName, wtitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                              r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    z_free(wtitle);
    if (!w->hwnd) { Z_ERROR("Win32: CreateWindow failed"); z_free(w); return NULL; }
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, (LONG_PTR)w);
    w->dc = GetDC(w->hwnd);
    g_gl_module = LoadLibraryW(L"opengl32.dll");

    /* A legacy context is needed first to fetch the ARB entry points. */
    PIXELFORMATDESCRIPTOR pfd = {0};
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    SetPixelFormat(w->dc, ChoosePixelFormat(w->dc, &pfd), &pfd);
    HGLRC tmp = wglCreateContext(w->dc);
    wglMakeCurrent(w->dc, tmp);
    PFNWGLCREATECONTEXTATTRIBSARB create = (PFNWGLCREATECONTEXTATTRIBSARB)gl_loader("wglCreateContextAttribsARB");
    static const int attribs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
                                  WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
    w->rc = create ? create(w->dc, NULL, attribs) : NULL;
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(tmp);
    if (!w->rc) { Z_ERROR("WGL: failed to create OpenGL 3.3 core context"); DestroyWindow(w->hwnd); z_free(w); return NULL; }
    wglMakeCurrent(w->dc, w->rc);
    if (!z_gl_load(gl_loader)) { Z_ERROR("OpenGL loader failed"); z_window_destroy(w); return NULL; }
    Z_INFO("OpenGL %s | %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    static LPCWSTR shapes[] = {IDC_ARROW, IDC_IBEAM, IDC_HAND, IDC_SIZEWE, IDC_SIZENS, IDC_SIZEALL, IDC_CROSS, IDC_NO};
    for (int i = 0; i < 8; i++) w->cursors[i] = LoadCursorW(NULL, shapes[i]);

    ShowWindow(w->hwnd, SW_SHOW);
    RECT cr;
    GetClientRect(w->hwnd, &cr);
    w->width = cr.right; w->height = cr.bottom;
    typedef UINT (WINAPI *DpiForWindow)(HWND);
    DpiForWindow dpi_for_window = (DpiForWindow)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    float dpi = dpi_for_window ? (float)dpi_for_window(w->hwnd) : (float)GetDeviceCaps(w->dc, LOGPIXELSX);
    if (dpi < 48 || dpi > 768) dpi = 96;
    push(w, (ZEvent){.type = Z_EVENT_DPI, .x = dpi/96.0f, .y = dpi/96.0f});
    return w;
}

void z_window_destroy(ZWindow *w) {
    if (!w) return;
    wglMakeCurrent(NULL, NULL);
    if (w->rc) wglDeleteContext(w->rc);
    ReleaseDC(w->hwnd, w->dc);
    DestroyWindow(w->hwnd);
    if (w->custom_icon) DestroyIcon(w->custom_icon);
    z_free(w->clip);
    z_free(w);
}

void z_window_set_title(ZWindow *w, const char *title) {
    wchar_t *t = widen(title);
    SetWindowTextW(w->hwnd, t);
    z_free(t);
}

void z_window_size(ZWindow *w, int *width, int *height) {
    if (width) *width = w->width;
    if (height) *height = w->height;
}

void z_window_swap(ZWindow *w) { SwapBuffers(w->dc); }

void z_window_set_vsync(ZWindow *w, bool on) {
    (void)w;
    PFNWGLSWAPINTERVALEXT f = (PFNWGLSWAPINTERVALEXT)gl_loader("wglSwapIntervalEXT");
    if (f) f(on ? 1 : 0);
}

void z_window_set_fullscreen(ZWindow *w, bool on) {
    if (w->fullscreen == on) return;
    w->fullscreen = on;
    if (on) {
        w->saved_style = GetWindowLong(w->hwnd, GWL_STYLE);
        GetWindowRect(w->hwnd, &w->saved_rect);
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        GetMonitorInfo(MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLong(w->hwnd, GWL_STYLE, (w->saved_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(w->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        SetWindowLong(w->hwnd, GWL_STYLE, w->saved_style);
        SetWindowPos(w->hwnd, NULL, w->saved_rect.left, w->saved_rect.top, w->saved_rect.right - w->saved_rect.left,
                     w->saved_rect.bottom - w->saved_rect.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_SHOWWINDOW);
    }
}

bool z_window_is_fullscreen(const ZWindow *w) { return w->fullscreen; }

void z_window_resize(ZWindow *w, int width, int height) {
    if (!w || width < 1 || height < 1) return;
    RECT rect = {0, 0, width, height};
    DWORD style = (DWORD)GetWindowLongPtrW(w->hwnd, GWL_STYLE);
    DWORD extended = (DWORD)GetWindowLongPtrW(w->hwnd, GWL_EXSTYLE);
    typedef BOOL (WINAPI *AdjustForDpi)(LPRECT, DWORD, BOOL, DWORD, UINT);
    typedef UINT (WINAPI *WindowDpi)(HWND);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    AdjustForDpi adjust = (AdjustForDpi)(void *)GetProcAddress(user32, "AdjustWindowRectExForDpi");
    WindowDpi dpi = (WindowDpi)(void *)GetProcAddress(user32, "GetDpiForWindow");
    if (!adjust || !dpi || !adjust(&rect, style, FALSE, extended, dpi(w->hwnd))) AdjustWindowRectEx(&rect, style, FALSE, extended);
    SetWindowPos(w->hwnd, NULL, 0, 0, rect.right-rect.left, rect.bottom-rect.top, SWP_NOMOVE | SWP_NOZORDER);
}
void z_window_set_resizable(ZWindow *w, bool on) {
    LONG style = GetWindowLong(w->hwnd, GWL_STYLE);
    if (on) style |= WS_THICKFRAME | WS_MAXIMIZEBOX; else style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    SetWindowLong(w->hwnd, GWL_STYLE, style);
    SetWindowPos(w->hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void z_window_set_icon(ZWindow *w, const unsigned char *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return;
    size_t n = (size_t)width * (size_t)height;
    unsigned char *bgra = z_alloc(n * 4), *mask = z_alloc(((size_t)width + 7) / 8 * (size_t)height);
    for (size_t i = 0; i < n; i++) { bgra[i * 4] = rgba[i * 4 + 2]; bgra[i * 4 + 1] = rgba[i * 4 + 1]; bgra[i * 4 + 2] = rgba[i * 4]; bgra[i * 4 + 3] = rgba[i * 4 + 3]; }
    HICON icon = CreateIcon(GetModuleHandleW(NULL), width, height, 1, 32, mask, bgra);
    if (icon) { if (w->custom_icon) DestroyIcon(w->custom_icon); w->custom_icon = icon; SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon); SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon); }
    z_free(bgra);
    z_free(mask);
}

void z_window_set_cursor(ZWindow *w, ZCursor c) { w->cursor = c; SetCursor(w->cursors[c]); }
void z_window_new_frame(ZWindow *w) { z_input_new_frame(&w->input); }
const ZInput *z_window_input(const ZWindow *w) { return &w->input; }

bool z_window_poll(ZWindow *w, ZEvent *out) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (!z_queue_pop(&w->queue, out)) return false;
    z_input_apply(&w->input, out);
    return true;
}

void z_clipboard_set(ZWindow *w, const char *text) {
    if (!OpenClipboard(w->hwnd)) return;
    EmptyClipboard();
    wchar_t *wide = widen(text);
    size_t bytes = (wcslen(wide) + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    memcpy(GlobalLock(mem), wide, bytes);
    GlobalUnlock(mem);
    SetClipboardData(CF_UNICODETEXT, mem);
    CloseClipboard();
    z_free(wide);
}

const char *z_clipboard_get(ZWindow *w) {
    z_free(w->clip);
    w->clip = NULL;
    if (!OpenClipboard(w->hwnd)) return "";
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *wide = GlobalLock(h);
        int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
        w->clip = z_alloc((size_t)n);
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, w->clip, n, NULL, NULL);
        GlobalUnlock(h);
    }
    CloseClipboard();
    return w->clip ? w->clip : "";
}


bool z_window_bind_context(ZWindow *owner, ZWindow *drawable) {
    return owner && drawable && wglMakeCurrent(drawable->dc, owner->rc) != 0;
}
void z_window_set_owner(ZWindow *w, ZWindow *owner) {
    if (w) SetWindowLongPtrW(w->hwnd, GWLP_HWNDPARENT, owner ? (LONG_PTR)owner->hwnd : 0);
}
void z_window_focus(ZWindow *w) {
    if (w) { ShowWindow(w->hwnd, IsIconic(w->hwnd) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(w->hwnd); }
}
void z_window_show(ZWindow *w, bool visible) { if (w) ShowWindow(w->hwnd, visible ? SW_SHOW : SW_HIDE); }
bool z_window_get_placement(ZWindow *w, ZWindowPlacement *p) {
    if (!w || !p || IsIconic(w->hwnd)) return false;
    RECT r; GetWindowRect(w->hwnd, &r);
    p->x = r.left; p->y = r.top; p->width = w->width; p->height = w->height;
    return p->width > 0 && p->height > 0;
}
void z_window_set_placement(ZWindow *w, const ZWindowPlacement *p) {
    if (!w || !p) return;
    RECT r = {p->x, p->y, p->x + p->width, p->y + p->height};
    MONITORINFO monitor = {0}; monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &monitor);
    int width = p->width, height = p->height;
    if (width < 480) width = 480;
    if (height < 320) height = 320;
    if (width > monitor.rcWork.right-monitor.rcWork.left) width = monitor.rcWork.right-monitor.rcWork.left;
    if (height > monitor.rcWork.bottom-monitor.rcWork.top) height = monitor.rcWork.bottom-monitor.rcWork.top;
    int x = p->x, y = p->y;
    if (x < monitor.rcWork.left || x > monitor.rcWork.right - 64) x = monitor.rcWork.left;
    if (y < monitor.rcWork.top || y > monitor.rcWork.bottom - 64) y = monitor.rcWork.top;
    SetWindowPos(w->hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    /* Position first: a monitor-DPI transition may resize the window synchronously. */
    z_window_resize(w, width, height);
}
ZWindowState z_window_state(ZWindow *w) {
    if (!w) return Z_WINDOW_NORMAL;
    if (IsIconic(w->hwnd)) return Z_WINDOW_MINIMIZED;
    return IsZoomed(w->hwnd) ? Z_WINDOW_MAXIMIZED : Z_WINDOW_NORMAL;
}
void z_window_set_state(ZWindow *w, ZWindowState state) {
    if (w) ShowWindow(w->hwnd, state == Z_WINDOW_MINIMIZED ? SW_MINIMIZE : state == Z_WINDOW_MAXIMIZED ? SW_MAXIMIZE : SW_RESTORE);
}
bool z_window_pointer(ZWindow *w, float *x, float *y, bool *down) {
    if (!w || !x || !y || !down) return false;
    POINT screen, client;
    if (!GetCursorPos(&screen)) return false;
    client = screen; if (!ScreenToClient(w->hwnd, &client)) return false;
    *x = (float)client.x; *y = (float)client.y; *down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON)&0x8000) != 0;
    HWND hit = WindowFromPoint(screen);
    return IsWindowVisible(w->hwnd) && !IsIconic(w->hwnd) && (hit == w->hwnd || IsChild(w->hwnd, hit)) &&
        client.x >= 0 && client.y >= 0 && client.x < w->width && client.y < w->height;
}

void z_window_set_decorated(ZWindow *w, bool decorated) {
    if (!w) return;
    w->custom_chrome = !decorated;
    SetWindowPos(w->hwnd,NULL,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
}
void z_window_begin_move(ZWindow *w) { if(w) { ReleaseCapture(); SendMessageW(w->hwnd,WM_SYSCOMMAND,SC_MOVE|HTCAPTION,0); } }
void z_window_begin_resize(ZWindow *w) { if(w) { ReleaseCapture(); SendMessageW(w->hwnd,WM_SYSCOMMAND,SC_SIZE|WMSZ_BOTTOMRIGHT,0); } }

void z_window_ime_position(ZWindow *w,int x,int y,int line_height) {
    if(!w)return;
    HIMC context=ImmGetContext(w->hwnd);if(!context)return;
    COMPOSITIONFORM composition={.dwStyle=CFS_POINT,.ptCurrentPos={x,y}};
    CANDIDATEFORM candidate={.dwIndex=0,.dwStyle=CFS_EXCLUDE,.ptCurrentPos={x,y+line_height},.rcArea={x,y,x+1,y+line_height}};
    ImmSetCompositionWindow(context,&composition);ImmSetCandidateWindow(context,&candidate);ImmReleaseContext(w->hwnd,context);
}
#endif /* _WIN32 client chrome */
