/* Zephyra Engine - window, OpenGL context and input. X11/GLX and Win32/WGL. */
#ifndef ZEPHYRA_PLATFORM_H
#define ZEPHYRA_PLATFORM_H

#include "zephyra/core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZWindow ZWindow;

typedef enum ZKey {
    Z_KEY_UNKNOWN = 0,
    Z_KEY_SPACE = 32, Z_KEY_APOSTROPHE = 39, Z_KEY_COMMA = 44, Z_KEY_MINUS = 45, Z_KEY_PERIOD = 46,
    Z_KEY_SLASH = 47, Z_KEY_0 = 48, /* ... Z_KEY_9 = 57 */ Z_KEY_SEMICOLON = 59, Z_KEY_EQUAL = 61,
    Z_KEY_A = 65, /* ... Z_KEY_Z = 90 */ Z_KEY_LBRACKET = 91, Z_KEY_BACKSLASH = 92,
    Z_KEY_RBRACKET = 93, Z_KEY_GRAVE = 96,
    Z_KEY_ESCAPE = 256, Z_KEY_ENTER, Z_KEY_TAB, Z_KEY_BACKSPACE, Z_KEY_INSERT, Z_KEY_DELETE,
    Z_KEY_RIGHT, Z_KEY_LEFT, Z_KEY_DOWN, Z_KEY_UP, Z_KEY_PAGE_UP, Z_KEY_PAGE_DOWN,
    Z_KEY_HOME, Z_KEY_END, Z_KEY_CAPS_LOCK,
    Z_KEY_F1, Z_KEY_F2, Z_KEY_F3, Z_KEY_F4, Z_KEY_F5, Z_KEY_F6,
    Z_KEY_F7, Z_KEY_F8, Z_KEY_F9, Z_KEY_F10, Z_KEY_F11, Z_KEY_F12,
    Z_KEY_LSHIFT, Z_KEY_RSHIFT, Z_KEY_LCTRL, Z_KEY_RCTRL, Z_KEY_LALT, Z_KEY_RALT,
    Z_KEY_LSUPER, Z_KEY_RSUPER, Z_KEY_MENU,
    Z_KEY_COUNT = 512
} ZKey;

#define Z_KEY_D (Z_KEY_A + 3)
#define Z_KEY_E (Z_KEY_A + 4)
#define Z_KEY_S (Z_KEY_A + 18)
#define Z_KEY_W (Z_KEY_A + 22)

enum { Z_MOD_SHIFT = 1, Z_MOD_CTRL = 2, Z_MOD_ALT = 4, Z_MOD_SUPER = 8 };
enum { Z_MOUSE_LEFT = 0, Z_MOUSE_RIGHT = 1, Z_MOUSE_MIDDLE = 2, Z_MOUSE_COUNT = 8 };

typedef enum ZEventType {
    Z_EVENT_NONE = 0,
    Z_EVENT_CLOSE,
    Z_EVENT_RESIZE,       /* x,y = new client size in pixels */
    Z_EVENT_KEY,          /* key, down, repeat, mods */
    Z_EVENT_CHAR,         /* codepoint */
    Z_EVENT_MOUSE_MOVE,   /* x,y */
    Z_EVENT_MOUSE_BUTTON, /* button, down */
    Z_EVENT_SCROLL,       /* x,y = horizontal / vertical wheel steps */
    Z_EVENT_FOCUS,        /* down = focused */
    Z_EVENT_COMPOSITION,  /* text = UTF-8 preedit; down = active; cursor = codepoint index */
    Z_EVENT_DPI           /* x,y = content scale relative to 96 DPI */
} ZEventType;

typedef struct ZEvent {
    ZEventType type;
    int key, button, mods;
    bool down, repeat;
    uint32_t codepoint;
    float x, y;
    char text[256];
    int cursor;
} ZEvent;

/* Polled input state; updated by z_window_poll(). Call z_window_new_frame()
 * once per frame before polling to reset the pressed/released edges. */
typedef struct ZInput {
    bool key_down[Z_KEY_COUNT], key_pressed[Z_KEY_COUNT], key_released[Z_KEY_COUNT];
    bool key_typed[Z_KEY_COUNT];    /* pressed or auto-repeating this frame (text editing) */
    uint32_t chars[64];             /* characters typed this frame (Unicode code points) */
    int char_count;
    char composition[256];
    int composition_cursor;
    bool composing, composition_changed;
    bool mouse_down[Z_MOUSE_COUNT], mouse_pressed[Z_MOUSE_COUNT], mouse_released[Z_MOUSE_COUNT];
    float mouse_x, mouse_y, scroll_x, scroll_y;
    int mods;
} ZInput;

typedef enum ZCursor { Z_CURSOR_ARROW, Z_CURSOR_IBEAM, Z_CURSOR_HAND, Z_CURSOR_RESIZE_EW,
                       Z_CURSOR_RESIZE_NS, Z_CURSOR_RESIZE_ALL, Z_CURSOR_CROSSHAIR,
                       Z_CURSOR_NOT_ALLOWED } ZCursor;

/* Creates a window with a current OpenGL 3.3 core context and loads GL. */
ZWindow *z_window_create(const char *title, int width, int height);
void     z_window_destroy(ZWindow *w);
/* Auxiliary native windows may render with the owner's GL context. */
bool     z_window_bind_context(ZWindow *owner, ZWindow *drawable);
void     z_window_set_owner(ZWindow *w, ZWindow *owner);
void     z_window_focus(ZWindow *w);
/* Client-relative pointer state, including while another window owns capture. */
bool     z_window_pointer(ZWindow *w, float *x, float *y, bool *left_down);
void     z_window_show(ZWindow *w, bool visible);
typedef enum ZWindowState { Z_WINDOW_NORMAL, Z_WINDOW_MINIMIZED, Z_WINDOW_MAXIMIZED } ZWindowState;
ZWindowState z_window_state(ZWindow *w);
void z_window_set_state(ZWindow *w, ZWindowState state);
typedef struct ZWindowPlacement { int x, y, width, height; } ZWindowPlacement;
bool     z_window_get_placement(ZWindow *w, ZWindowPlacement *placement);
void     z_window_set_placement(ZWindow *w, const ZWindowPlacement *placement);
/* Client-drawn chrome; normal runtime windows retain native decorations. */
void z_window_set_decorated(ZWindow *w, bool decorated);
void z_window_begin_move(ZWindow *w);
/* IME candidate/composition anchor in client coordinates. */
void z_window_ime_position(ZWindow *w,int x,int y,int line_height);
void z_window_begin_resize(ZWindow *w);
void     z_window_set_title(ZWindow *w, const char *title);
void     z_window_resize(ZWindow *w,int width,int height);
void     z_window_size(ZWindow *w, int *width, int *height);
void     z_window_swap(ZWindow *w);
void     z_window_set_vsync(ZWindow *w, bool on);
void     z_window_set_cursor(ZWindow *w, ZCursor c);
void     z_window_set_fullscreen(ZWindow *w, bool on);
bool     z_window_is_fullscreen(const ZWindow *w);
void     z_window_set_resizable(ZWindow *w, bool on);
void     z_window_set_icon(ZWindow *w, const unsigned char *rgba, int width, int height);   /* 8-bit RGBA, top row first */
void     z_window_new_frame(ZWindow *w);
bool     z_window_poll(ZWindow *w, ZEvent *out); /* false when the queue is empty */
const ZInput *z_window_input(const ZWindow *w);

/* Clipboard (UTF-8). get returns a string valid until the next call. */
const char *z_clipboard_get(ZWindow *w);
void        z_clipboard_set(ZWindow *w, const char *text);

/* Native file dialogs are intentionally not part of the core. */

#ifdef __cplusplus
}
#endif
#endif
