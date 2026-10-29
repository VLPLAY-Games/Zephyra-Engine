#include "zephyra/input.h"

#include <errno.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#ifdef __linux__
#include <fcntl.h>
#include <unistd.h>
#include <linux/joystick.h>
#endif

/* ----------------------------------------------------------------- key names */

static const struct { int key; const char *name; } k_names[] = {
    {Z_KEY_SPACE, "Space"}, {Z_KEY_ENTER, "Enter"}, {Z_KEY_ESCAPE, "Escape"}, {Z_KEY_TAB, "Tab"}, {Z_KEY_BACKSPACE, "Backspace"},
    {Z_KEY_LEFT, "Left"}, {Z_KEY_RIGHT, "Right"}, {Z_KEY_UP, "Up"}, {Z_KEY_DOWN, "Down"},
    {Z_KEY_LSHIFT, "Left Shift"}, {Z_KEY_RSHIFT, "Right Shift"}, {Z_KEY_LCTRL, "Left Ctrl"}, {Z_KEY_RCTRL, "Right Ctrl"},
    {Z_KEY_LALT, "Left Alt"}, {Z_KEY_RALT, "Right Alt"}, {Z_KEY_INSERT, "Insert"}, {Z_KEY_DELETE, "Delete"},
    {Z_KEY_HOME, "Home"}, {Z_KEY_END, "End"}, {Z_KEY_PAGE_UP, "Page Up"}, {Z_KEY_PAGE_DOWN, "Page Down"},
};

const char *z_key_name(int key) {
    static char buf[4][8];
    static int slot;
    for (size_t i = 0; i < Z_ARRAY_LEN(k_names); i++) if (k_names[i].key == key) return k_names[i].name;
    char *b = buf[slot++ & 3];
    if ((key >= Z_KEY_A && key <= Z_KEY_A + 25) || (key >= Z_KEY_0 && key <= Z_KEY_0 + 9)) { b[0] = (char)key; b[1] = 0; return b; }
    if (key >= Z_KEY_F1 && key <= Z_KEY_F12) { snprintf(b, 8, "F%d", key - Z_KEY_F1 + 1); return b; }
    snprintf(b, 8, "#%d", key);
    return b;
}

int z_key_from_name(const char *name) {
    for (size_t i = 0; i < Z_ARRAY_LEN(k_names); i++) if (strcmp(k_names[i].name, name) == 0) return k_names[i].key;
    if (name[0] && !name[1]) {
        char c = name[0];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    int n;
    if (name[0] == 'F' && sscanf(name + 1, "%d", &n) == 1 && n >= 1 && n <= 12) return Z_KEY_F1 + n - 1;
    if (name[0] == '#' && sscanf(name + 1, "%d", &n) == 1) return n;
    return Z_KEY_UNKNOWN;
}

/* ------------------------------------------------------------------ gamepad */

void z_gamepad_init(ZGamepad *g) { memset(g, 0, sizeof *g); g->fd = -1; }

void z_gamepad_close(ZGamepad *g) {
#ifdef __linux__
    if (g->fd >= 0) close(g->fd);
#endif
    z_gamepad_init(g);
}

#ifdef __linux__
static void pad_event(ZGamepad *g, const struct js_event *e) {
    int type = e->type & ~JS_EVENT_INIT;
    if (type == JS_EVENT_BUTTON && e->number < 11) g->button[e->number] = e->value != 0;
    else if (type == JS_EVENT_AXIS) {
        float v = (float)e->value / 32767.0f;
        switch (e->number) {   /* Xbox-style layout of the kernel joystick driver */
        case 0: g->axis[Z_PAD_LX] = v; break;
        case 1: g->axis[Z_PAD_LY] = -v; break;
        case 2: g->axis[Z_PAD_LT] = (v + 1.0f) * 0.5f; break;
        case 3: g->axis[Z_PAD_RX] = v; break;
        case 4: g->axis[Z_PAD_RY] = -v; break;
        case 5: g->axis[Z_PAD_RT] = (v + 1.0f) * 0.5f; break;
        case 6: g->button[Z_PAD_DPAD_LEFT] = v < -0.5f; g->button[Z_PAD_DPAD_RIGHT] = v > 0.5f; break;
        case 7: g->button[Z_PAD_DPAD_UP] = v < -0.5f; g->button[Z_PAD_DPAD_DOWN] = v > 0.5f; break;
        }
    }
}
#endif

void z_gamepad_poll(ZGamepad *g) {
#ifdef __linux__
    if (g->fd < 0) {
        double now = z_time_now();
        if (now < g->retry_at) return;
        g->retry_at = now + 1.0;
        g->fd = open("/dev/input/js0", O_RDONLY | O_NONBLOCK);
        g->connected = g->fd >= 0;
        if (g->fd < 0) return;
    }
    struct js_event e;
    for (;;) {
        ssize_t n = read(g->fd, &e, sizeof e);
        if (n == (ssize_t)sizeof e) { pad_event(g, &e); continue; }
        if (n < 0 && errno != EAGAIN) {   /* unplugged */
            close(g->fd);
            double retry = g->retry_at;
            z_gamepad_init(g);
            g->retry_at = retry;
        }
        break;
    }
#elif defined(_WIN32)
    /* winmm joystick API (first device). Not verified on a real Windows machine yet. */
    JOYINFOEX ji;
    memset(&ji, 0, sizeof ji);
    ji.dwSize = sizeof ji;
    ji.dwFlags = JOY_RETURNALL;
    if (joyGetPosEx(JOYSTICKID1, &ji) != JOYERR_NOERROR) { g->connected = false; memset(g->button, 0, sizeof g->button); memset(g->axis, 0, sizeof g->axis); return; }
    g->connected = true;
    #define WIN_AXIS(v) (((float)(v) - 32767.5f) / 32767.5f)
    g->axis[Z_PAD_LX] = WIN_AXIS(ji.dwXpos);
    g->axis[Z_PAD_LY] = -WIN_AXIS(ji.dwYpos);
    g->axis[Z_PAD_RX] = WIN_AXIS(ji.dwUpos);
    g->axis[Z_PAD_RY] = -WIN_AXIS(ji.dwRpos);
    g->axis[Z_PAD_LT] = g->axis[Z_PAD_RT] = 0;
    for (int i = 0; i < 11; i++) g->button[i] = (ji.dwButtons >> i) & 1u;
    bool hat = ji.dwPOV != JOY_POVCENTERED && ji.dwPOV != 0xFFFF;
    g->button[Z_PAD_DPAD_UP] = hat && (ji.dwPOV <= 4500 || ji.dwPOV >= 31500);
    g->button[Z_PAD_DPAD_RIGHT] = hat && ji.dwPOV >= 4500 && ji.dwPOV <= 13500;
    g->button[Z_PAD_DPAD_DOWN] = hat && ji.dwPOV >= 13500 && ji.dwPOV <= 22500;
    g->button[Z_PAD_DPAD_LEFT] = hat && ji.dwPOV >= 22500 && ji.dwPOV <= 31500;
    #undef WIN_AXIS
#else
    (void)g;
#endif
}

/* ------------------------------------------------------------------ actions */

void z_input_map_init(ZInputMap *m, const ZInput *input) {
    memset(m, 0, sizeof *m);
    m->input = input;
    m->deadzone = 0.2f;
    z_gamepad_init(&m->pad);
}

void z_input_map_free(ZInputMap *m) { z_gamepad_close(&m->pad); }

ZInputAction *z_input_action_find(ZInputMap *m, const char *name) {
    for (int i = 0; i < m->count; i++) if (strcmp(m->actions[i].name, name) == 0) return &m->actions[i];
    return NULL;
}

ZInputAction *z_input_action_add(ZInputMap *m, const char *name) {
    ZInputAction *a = z_input_action_find(m, name);
    if (a || m->count >= Z_ACTION_MAX) return a;
    a = &m->actions[m->count++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    return a;
}

bool z_input_action_bind(ZInputAction *a, ZBindType type, int code) {
    for (int i = 0; i < a->binding_count; i++) if (a->bindings[i].type == (int)type && a->bindings[i].code == code) return true;
    if (a->binding_count >= Z_ACTION_MAX_BINDINGS) return false;
    a->bindings[a->binding_count++] = (ZBinding){(int)type, code};
    return true;
}

static float binding_value(const ZInputMap *m, ZBinding b) {
    const ZInput *in = m->input;
    switch (b.type) {
    case Z_BIND_KEY: return in && b.code > 0 && b.code < Z_KEY_COUNT && in->key_down[b.code] ? 1.0f : 0.0f;
    case Z_BIND_MOUSE: return in && b.code >= 0 && b.code < Z_MOUSE_COUNT && in->mouse_down[b.code] ? 1.0f : 0.0f;
    case Z_BIND_PAD_BUTTON: return b.code >= 0 && b.code < Z_PAD_BUTTON_COUNT && m->pad.button[b.code] ? 1.0f : 0.0f;
    case Z_BIND_PAD_AXIS_POS:
    case Z_BIND_PAD_AXIS_NEG: {
        if (b.code < 0 || b.code >= Z_PAD_AXIS_COUNT) return 0;
        float v = m->pad.axis[b.code] * (b.type == Z_BIND_PAD_AXIS_NEG ? -1.0f : 1.0f);
        if (v <= m->deadzone) return 0;
        return z_clamp((v - m->deadzone) / (1.0f - m->deadzone), 0, 1);
    }
    }
    return 0;
}

void z_input_map_update(ZInputMap *m) {
    z_gamepad_poll(&m->pad);
    for (int i = 0; i < m->count; i++) {
        ZInputAction *a = &m->actions[i];
        float v = 0;
        for (int k = 0; k < a->binding_count; k++) v = fmaxf(v, binding_value(m, a->bindings[k]));
        bool was = a->down;
        a->value = v;
        a->down = v > 0.5f;
        a->pressed = a->down && !was;
        a->released = !a->down && was;
    }
}

float z_input_value(ZInputMap *m, const char *n) { ZInputAction *a = z_input_action_find(m, n); return a ? a->value : 0; }
bool z_input_down(ZInputMap *m, const char *n) { ZInputAction *a = z_input_action_find(m, n); return a && a->down; }
bool z_input_pressed(ZInputMap *m, const char *n) { ZInputAction *a = z_input_action_find(m, n); return a && a->pressed; }
bool z_input_released(ZInputMap *m, const char *n) { ZInputAction *a = z_input_action_find(m, n); return a && a->released; }
float z_input_axis(ZInputMap *m, const char *neg, const char *pos) { return z_input_value(m, pos) - z_input_value(m, neg); }

/* ---- file: `action <name>` followed by indented `key <Name>`, `mouse <n>`, `pad <n>`, `axis+ <n>`, `axis- <n>` lines ---- */

bool z_input_map_save(const ZInputMap *m, const char *path) {
    size_t cap = 256 + (size_t)m->count * 512, n = 0;
    char *buf = z_alloc(cap);
    n += (size_t)snprintf(buf + n, cap - n, "ZINPUT 1\ndeadzone %g\n", m->deadzone);
    for (int i = 0; i < m->count; i++) {
        const ZInputAction *a = &m->actions[i];
        n += (size_t)snprintf(buf + n, cap - n, "action \"%s\"\n", a->name);
        for (int k = 0; k < a->binding_count; k++) {
            ZBinding b = a->bindings[k];
            switch (b.type) {
            case Z_BIND_KEY: n += (size_t)snprintf(buf + n, cap - n, "key %s\n", z_key_name(b.code)); break;
            case Z_BIND_MOUSE: n += (size_t)snprintf(buf + n, cap - n, "mouse %d\n", b.code); break;
            case Z_BIND_PAD_BUTTON: n += (size_t)snprintf(buf + n, cap - n, "pad %d\n", b.code); break;
            case Z_BIND_PAD_AXIS_POS: n += (size_t)snprintf(buf + n, cap - n, "axis+ %d\n", b.code); break;
            case Z_BIND_PAD_AXIS_NEG: n += (size_t)snprintf(buf + n, cap - n, "axis- %d\n", b.code); break;
            }
        }
    }
    bool ok = z_write_file(path, buf, n);
    z_free(buf);
    return ok;
}

bool z_input_map_load(ZInputMap *m, const char *path) {
    char *txt = z_read_file(path, NULL);
    if (!txt) return false;
    m->count = 0;
    ZInputAction *cur = NULL;
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(txt, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) { if (strncmp(line, "ZINPUT", 6) != 0) { z_free(txt); return false; } header = true; continue; }
        int n;
        if (strncmp(line, "deadzone ", 9) == 0) { m->deadzone = z_clamp((float)atof(line + 9), 0, 0.95f); continue; }
        if (strncmp(line, "action ", 7) == 0) {
            char *q1 = strchr(line, '"'), *q2 = q1 ? strrchr(line, '"') : NULL;
            if (q1 && q2 > q1) { *q2 = 0; cur = z_input_action_add(m, q1 + 1); }
            continue;
        }
        if (!cur) continue;
        if (strncmp(line, "key ", 4) == 0) { int k = z_key_from_name(line + 4); if (k) z_input_action_bind(cur, Z_BIND_KEY, k); }
        else if (sscanf(line, "mouse %d", &n) == 1) z_input_action_bind(cur, Z_BIND_MOUSE, n);
        else if (sscanf(line, "pad %d", &n) == 1) z_input_action_bind(cur, Z_BIND_PAD_BUTTON, n);
        else if (sscanf(line, "axis+ %d", &n) == 1) z_input_action_bind(cur, Z_BIND_PAD_AXIS_POS, n);
        else if (sscanf(line, "axis- %d", &n) == 1) z_input_action_bind(cur, Z_BIND_PAD_AXIS_NEG, n);
    }
    z_free(txt);
    return true;
}
