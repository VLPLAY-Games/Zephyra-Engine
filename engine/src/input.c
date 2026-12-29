#include "zephyra/input.h"
#include "text_asset.h"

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

static const struct {
    int key;
    const char *name;
} k_names[] = {
    {Z_KEY_SPACE, "Space"},
    {Z_KEY_ENTER, "Enter"},
    {Z_KEY_ESCAPE, "Escape"},
    {Z_KEY_TAB, "Tab"},
    {Z_KEY_BACKSPACE, "Backspace"},
    {Z_KEY_LEFT, "Left"},
    {Z_KEY_RIGHT, "Right"},
    {Z_KEY_UP, "Up"},
    {Z_KEY_DOWN, "Down"},
    {Z_KEY_LSHIFT, "Left Shift"},
    {Z_KEY_RSHIFT, "Right Shift"},
    {Z_KEY_LCTRL, "Left Ctrl"},
    {Z_KEY_RCTRL, "Right Ctrl"},
    {Z_KEY_LALT, "Left Alt"},
    {Z_KEY_RALT, "Right Alt"},
    {Z_KEY_INSERT, "Insert"},
    {Z_KEY_DELETE, "Delete"},
    {Z_KEY_HOME, "Home"},
    {Z_KEY_END, "End"},
    {Z_KEY_PAGE_UP, "Page Up"},
    {Z_KEY_PAGE_DOWN, "Page Down"},
};

const char *z_key_name(int key) {
    static char buf[4][16];
    static unsigned slot;
    for (size_t i = 0; i < Z_ARRAY_LEN(k_names); i++)
        if (k_names[i].key == key)
            return k_names[i].name;
    char *b = buf[slot++ & 3];
    if ((key >= Z_KEY_A && key <= Z_KEY_A + 25) || (key >= Z_KEY_0 && key <= Z_KEY_0 + 9)) {
        b[0] = (char)key;
        b[1] = 0;
        return b;
    }
    if (key >= Z_KEY_F1 && key <= Z_KEY_F12) {
        snprintf(b, sizeof buf[0], "F%d", key - Z_KEY_F1 + 1);
        return b;
    }
    snprintf(b, sizeof buf[0], "#%d", key);
    return b;
}

int z_key_from_name(const char *name) {
    for (size_t i = 0; i < Z_ARRAY_LEN(k_names); i++)
        if (strcmp(k_names[i].name, name) == 0)
            return k_names[i].key;
    if (name[0] && !name[1]) {
        char c = name[0];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return c;
    }
    int n;
    if (name[0] == 'F' && sscanf(name + 1, "%d", &n) == 1 && n >= 1 && n <= 12)
        return Z_KEY_F1 + n - 1;
    if (name[0] == '#' && sscanf(name + 1, "%d", &n) == 1)
        return n;
    return Z_KEY_UNKNOWN;
}

/* ------------------------------------------------------------------ gamepad */

void z_gamepad_init(ZGamepad *g) {
    memset(g, 0, sizeof *g);
    g->fd = -1;
}

void z_gamepad_close(ZGamepad *g) {
#ifdef __linux__
    if (g->fd >= 0)
        close(g->fd);
#endif
    z_gamepad_init(g);
}

#ifdef __linux__
static void pad_event(ZGamepad *g, const struct js_event *e) {
    int type = e->type & ~JS_EVENT_INIT;
    if (type == JS_EVENT_BUTTON && e->number < 11)
        g->button[e->number] = e->value != 0;
    else if (type == JS_EVENT_AXIS) {
        float v = (float)e->value / 32767.0f;
        switch (e->number) { /* Xbox-style layout of the kernel joystick driver */
        case 0:
            g->axis[Z_PAD_LX] = v;
            break;
        case 1:
            g->axis[Z_PAD_LY] = -v;
            break;
        case 2:
            g->axis[Z_PAD_LT] = (v + 1.0f) * 0.5f;
            break;
        case 3:
            g->axis[Z_PAD_RX] = v;
            break;
        case 4:
            g->axis[Z_PAD_RY] = -v;
            break;
        case 5:
            g->axis[Z_PAD_RT] = (v + 1.0f) * 0.5f;
            break;
        case 6:
            g->button[Z_PAD_DPAD_LEFT] = v < -0.5f;
            g->button[Z_PAD_DPAD_RIGHT] = v > 0.5f;
            break;
        case 7:
            g->button[Z_PAD_DPAD_UP] = v < -0.5f;
            g->button[Z_PAD_DPAD_DOWN] = v > 0.5f;
            break;
        }
    }
}
#endif

void z_gamepad_poll(ZGamepad *g) {
#ifdef __linux__
    if (g->fd < 0) {
        double now = z_time_now();
        if (now < g->retry_at)
            return;
        g->retry_at = now + 1.0;
        g->fd = open("/dev/input/js0", O_RDONLY | O_NONBLOCK);
        g->connected = g->fd >= 0;
        if (g->fd < 0)
            return;
    }
    struct js_event e;
    for (;;) {
        ssize_t n = read(g->fd, &e, sizeof e);
        if (n == (ssize_t)sizeof e) {
            pad_event(g, &e);
            continue;
        }
        if (n < 0 && errno != EAGAIN) { /* unplugged */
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
    if (joyGetPosEx(JOYSTICKID1, &ji) != JOYERR_NOERROR) {
        g->connected = false;
        memset(g->button, 0, sizeof g->button);
        memset(g->axis, 0, sizeof g->axis);
        return;
    }
    g->connected = true;
#define WIN_AXIS(v) (((float)(v) - 32767.5f) / 32767.5f)
    g->axis[Z_PAD_LX] = WIN_AXIS(ji.dwXpos);
    g->axis[Z_PAD_LY] = -WIN_AXIS(ji.dwYpos);
    g->axis[Z_PAD_RX] = WIN_AXIS(ji.dwUpos);
    g->axis[Z_PAD_RY] = -WIN_AXIS(ji.dwRpos);
    g->axis[Z_PAD_LT] = g->axis[Z_PAD_RT] = 0;
    for (int i = 0; i < 11; i++)
        g->button[i] = (ji.dwButtons >> i) & 1u;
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
    z_input_context_add(m, "Default", 0, false);
}

void z_input_map_free(ZInputMap *m) {
    if (m->context_count)
        z_gamepad_close(&m->pad);
}

ZInputAction *z_input_action_find(ZInputMap *m, const char *name) {
    for (int i = 0; i < m->count; i++)
        if (strcmp(m->actions[i].name, name) == 0)
            return &m->actions[i];
    return NULL;
}

ZInputAction *z_input_action_add(ZInputMap *m, const char *name) {
    if (!m || !name || !name[0] || strlen(name) >= 32 || strpbrk(name, "\"\r\n"))
        return NULL;
    ZInputAction *a = z_input_action_find(m, name);
    if (a || m->count >= Z_ACTION_MAX)
        return a;
    a = &m->actions[m->count++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    return a;
}

bool z_input_action_bind(ZInputAction *a, ZBindType type, int code) {
    if (!a || type < Z_BIND_KEY || type > Z_BIND_MOUSE_WHEEL_Y || code < 0 ||
        (type == Z_BIND_KEY && (code == 0 || code >= Z_KEY_COUNT)) || (type == Z_BIND_MOUSE && code >= Z_MOUSE_COUNT) ||
        (type == Z_BIND_PAD_BUTTON && code >= Z_PAD_BUTTON_COUNT) ||
        ((type == Z_BIND_PAD_AXIS_POS || type == Z_BIND_PAD_AXIS_NEG) && code >= Z_PAD_AXIS_COUNT) ||
        (type >= Z_BIND_MOUSE_DELTA_X && code != 0))
        return false;
    for (int i = 0; i < a->binding_count; i++)
        if (a->bindings[i].type == (int)type && a->bindings[i].code == code)
            return true;
    if (a->binding_count >= Z_ACTION_MAX_BINDINGS)
        return false;
    a->bindings[a->binding_count++] = (ZBinding){(int)type, code};
    return true;
}

static float binding_value(const ZInputMap *m, ZBinding b) {
    const ZInput *in = m->input;
    const ZInputDevice *dev = z_input_player_device(m->system, m->player);
    const bool *buttons = m->system ? (dev ? dev->button : NULL) : m->pad.button;
    const float *axes = m->system ? (dev ? dev->axis : NULL) : m->pad.axis;
    switch (b.type) {
    case Z_BIND_MOUSE_DELTA_X:
        return m->mouse_delta.x;
    case Z_BIND_MOUSE_DELTA_Y:
        return m->mouse_delta.y;
    case Z_BIND_MOUSE_WHEEL_X:
        return in && isfinite(in->scroll_x) ? in->scroll_x : 0;
    case Z_BIND_MOUSE_WHEEL_Y:
        return in && isfinite(in->scroll_y) ? in->scroll_y : 0;
    case Z_BIND_KEY:
        return in && b.code > 0 && b.code < Z_KEY_COUNT && in->key_down[b.code] ? 1.0f : 0.0f;
    case Z_BIND_MOUSE:
        return in && b.code >= 0 && b.code < Z_MOUSE_COUNT && in->mouse_down[b.code] ? 1.0f : 0.0f;
    case Z_BIND_PAD_BUTTON:
        return b.code >= 0 && b.code < Z_PAD_BUTTON_COUNT && buttons && buttons[b.code] ? 1.0f : 0.0f;
    case Z_BIND_PAD_AXIS_POS:
    case Z_BIND_PAD_AXIS_NEG: {
        if (!axes || b.code < 0 || b.code >= Z_PAD_AXIS_COUNT)
            return 0;
        float v = axes[b.code] * (b.type == Z_BIND_PAD_AXIS_NEG ? -1.0f : 1.0f);
        float dz = m->system ? 0 : z_clamp(m->deadzone, 0, .99f);
        if (!isfinite(v) || v <= dz)
            return 0;
        return z_clamp((v - dz) / (1.0f - dz), 0, 1);
    }
    }
    return 0;
}

static void rebind_update(ZInputMap *m);
void z_input_map_update(ZInputMap *m) {
    m->mouse_delta = z_v2(0, 0);
    if (m->input && isfinite(m->input->mouse_x) && isfinite(m->input->mouse_y)) {
        ZVec2 current = z_v2(m->input->mouse_x, m->input->mouse_y);
        if (m->mouse_initialized)
            m->mouse_delta = z_v2_sub(current, m->mouse_previous);
        m->mouse_previous = current;
        m->mouse_initialized = true;
    }
    if (!m->system)
        z_gamepad_poll(&m->pad);
    rebind_update(m);
    for (int i = 0; i < m->count; i++) {
        ZInputAction *a = &m->actions[i];
        ZVec2 v = {0};
        bool enabled = a->context >= 0 && a->context < m->context_count && m->contexts[a->context].enabled;
        if (enabled && m->rebind.status != Z_REBIND_WAITING && m->rebind.status != Z_REBIND_CONFLICT)
            for (int k = 0; k < a->binding_count; k++) {
                ZBinding bind = a->bindings[k];
                if (m->rebind.suppress && bind.type == m->rebind.candidate.type &&
                    bind.code == m->rebind.candidate.code)
                    continue;
                float f = binding_value(m, bind);
                bool blocked = false;
                for (int j = 0; j < m->count && !blocked; j++) {
                    const ZInputAction *h = &m->actions[j];
                    int c = h->context;
                    if (c < 0 || c >= m->context_count || !m->contexts[c].enabled || !m->contexts[c].consume ||
                        m->contexts[c].priority <= m->contexts[a->context].priority)
                        continue;
                    for (int q = 0; q < h->binding_count; q++)
                        if (h->bindings[q].type == bind.type && h->bindings[q].code == bind.code) {
                            blocked = true;
                            break;
                        }
                }
                if (blocked)
                    continue;
                ZVec2 scale = a->scales[k];
                if (scale.x == 0 && scale.y == 0)
                    scale.x = 1;
                if (a->type == Z_ACTION_BUTTON)
                    v.x = fmaxf(v.x, f);
                else {
                    v.x += f * scale.x;
                    v.y += f * scale.y;
                }
            }
        if (a->type == Z_ACTION_VECTOR2) {
            float len = sqrtf(v.x * v.x + v.y * v.y);
            if (len > 1) {
                v.x /= len;
                v.y /= len;
            }
        } else {
            v.x = z_clamp(v.x, -1, 1);
            v.y = 0;
        }
        bool was = a->down;
        a->vector = v;
        a->value = v.x;
        float magnitude = a->type == Z_ACTION_VECTOR2 ? sqrtf(v.x * v.x + v.y * v.y) : fabsf(v.x);
        a->down = magnitude > (a->threshold > 0 ? a->threshold : .5f);
        a->pressed = a->down && !was;
        a->released = !a->down && was;
    }
}

float z_input_value(ZInputMap *m, const char *n) {
    ZInputAction *a = z_input_action_find(m, n);
    return a ? a->value : 0;
}
bool z_input_down(ZInputMap *m, const char *n) {
    ZInputAction *a = z_input_action_find(m, n);
    return a && a->down;
}
bool z_input_pressed(ZInputMap *m, const char *n) {
    ZInputAction *a = z_input_action_find(m, n);
    return a && a->pressed;
}
bool z_input_released(ZInputMap *m, const char *n) {
    ZInputAction *a = z_input_action_find(m, n);
    return a && a->released;
}
float z_input_axis(ZInputMap *m, const char *neg, const char *pos) {
    return z_input_value(m, pos) - z_input_value(m, neg);
}

/* Version 2 preserves contexts, action types and vector composite scales.
 * Parsing is transactional, including errors in the last binding. */
static bool input_map_valid(const ZInputMap *m) {
    if (!m || m->count < 0 || m->count > Z_ACTION_MAX || m->context_count < 1 || m->context_count > Z_INPUT_CONTEXTS ||
        !isfinite(m->deadzone) || m->deadzone < 0 || m->deadzone >= 1)
        return false;
    for (int i = 0; i < m->context_count; i++)
        if (!memchr(m->contexts[i].name, 0, 32) || strpbrk(m->contexts[i].name, "\"\r\n"))
            return false;
    for (int i = 0; i < m->count; i++) {
        const ZInputAction *a = &m->actions[i];
        if (!memchr(a->name, 0, 32) || !a->name[0] || strpbrk(a->name, "\"\r\n") || a->binding_count < 0 ||
            a->binding_count > Z_ACTION_MAX_BINDINGS || a->type < 0 || a->type > Z_ACTION_VECTOR2 || a->context < 0 ||
            a->context >= m->context_count || !isfinite(a->threshold) || a->threshold < 0 || a->threshold > 1)
            return false;
        for (int j = 0; j < i; j++)
            if (!strcmp(a->name, m->actions[j].name))
                return false;
        for (int j = 0; j < a->binding_count; j++) {
            ZInputAction tmp = {0};
            if (!z_input_action_bind_vector(&tmp, (ZBindType)a->bindings[j].type, a->bindings[j].code, a->scales[j].x,
                                            a->scales[j].y))
                return false;
        }
    }
    return true;
}
bool z_input_map_save(const ZInputMap *m, const char *path) {
    if (!input_map_valid(m))
        return false;
    size_t cap = 65536, n = 0;
    char *buf = z_alloc(cap);
    n += (size_t)snprintf(buf + n, cap - n, "ZINPUT 2\ndeadzone %.9g\n", m->deadzone);
    for (int i = 0; i < m->context_count; i++) {
        const ZInputContext *c = &m->contexts[i];
        n += (size_t)snprintf(buf + n, cap - n, "context %d %d %d \"%s\"\n", c->priority, c->enabled, c->consume,
                              c->name);
    }
    for (int i = 0; i < m->count; i++) {
        const ZInputAction *a = &m->actions[i];
        n += (size_t)snprintf(buf + n, cap - n, "action \"%s\"\nconfig %d %d %.9g\n", a->name, a->type, a->context,
                              a->threshold);
        for (int j = 0; j < a->binding_count; j++)
            n += (size_t)snprintf(buf + n, cap - n, "bind %d %d %.9g %.9g\n", a->bindings[j].type, a->bindings[j].code,
                                  a->scales[j].x, a->scales[j].y);
    }
    bool ok = n < cap && z_write_file(path, buf, n);
    z_free(buf);
    return ok;
}
bool z_input_map_load(ZInputMap *m, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text)
        return false;
    ZInputMap *tmp = z_alloc(sizeof *tmp);
    z_input_map_init(tmp, m->input);
    bool ok = true;
    int ver = 0;
    ZInputAction *cur = NULL;
    char *save = NULL;
    char *line = strtok_r(text, "\r\n", &save);
    char header_extra;
    if (!line || sscanf(line, "ZINPUT %d %c", &ver, &header_extra) != 1 || (ver != 1 && ver != 2))
        ok = false;
    if (ver == 2)
        tmp->context_count = 0;
    while (ok && (line = strtok_r(NULL, "\r\n", &save))) {
        if (!z_asset_quotes_valid(line, 31, 31)) {
            ok = false;
            break;
        }
        int t, c, enabled, consume;
        float x, y;
        char name[32], extra;
        if (line[0] == '#' || !line[0])
            continue;
        if (sscanf(line, "deadzone %f %c", &x, &extra) == 1) {
            if (!isfinite(x) || x < 0 || x >= 1)
                ok = false;
            else
                tmp->deadzone = x;
        } else if (ver == 2 &&
                   sscanf(line, "context %d %d %d \"%31[^\"]\" %c", &t, &enabled, &consume, name, &extra) == 4) {
            c = z_input_context_add(tmp, name, t, consume != 0);
            if (c < 0)
                ok = false;
            else
                tmp->contexts[c].enabled = enabled != 0;
        } else if (sscanf(line, "action \"%31[^\"]\" %c", name, &extra) == 1) {
            if (z_input_action_find(tmp, name))
                ok = false;
            else {
                cur = z_input_action_add(tmp, name);
                if (!cur)
                    ok = false;
            }
        } else if (ver == 2 && cur && sscanf(line, "config %d %d %f %c", &t, &c, &x, &extra) == 3) {
            if (t < 0 || t > Z_ACTION_VECTOR2 || c < 0 || c >= tmp->context_count || !isfinite(x) || x < 0 || x > 1)
                ok = false;
            else {
                cur->type = t;
                cur->context = c;
                cur->threshold = x;
            }
        } else if (ver == 2 && cur && sscanf(line, "bind %d %d %f %f %c", &t, &c, &x, &y, &extra) == 4) {
            if (!isfinite(x) || !isfinite(y) || !z_input_action_bind_vector(cur, (ZBindType)t, c, x, y))
                ok = false;
        } else if (ver == 1 && cur) {
            char *key = line;
            while (*key == ' ' || *key == '\t')
                key++;
            if (!strncmp(key, "key ", 4)) {
                t = Z_BIND_KEY;
                c = z_key_from_name(key + 4);
            } else if (sscanf(key, "mouse %d %c", &c, &extra) == 1)
                t = Z_BIND_MOUSE;
            else if (sscanf(key, "pad %d %c", &c, &extra) == 1)
                t = Z_BIND_PAD_BUTTON;
            else if (sscanf(key, "axis+ %d %c", &c, &extra) == 1)
                t = Z_BIND_PAD_AXIS_POS;
            else if (sscanf(key, "axis- %d %c", &c, &extra) == 1)
                t = Z_BIND_PAD_AXIS_NEG;
            else {
                ok = false;
                continue;
            }
            if (!z_input_action_bind(cur, (ZBindType)t, c))
                ok = false;
        } else
            ok = false;
    }
    if (!tmp->context_count)
        ok = false;
    if (ok) {
        m->count = tmp->count;
        m->context_count = tmp->context_count;
        m->deadzone = tmp->deadzone;
        memcpy(m->contexts, tmp->contexts, sizeof m->contexts);
        memcpy(m->actions, tmp->actions, sizeof m->actions);
        memset(&m->rebind, 0, sizeof m->rebind);
        z_input_defaults_capture(m);
    }
    z_input_map_free(tmp);
    z_free(tmp);
    z_free(text);
    return ok;
}

void z_input_map_attach(ZInputMap *m, ZInputSystem *s, int player) {
    z_gamepad_close(&m->pad);
    m->system = s;
    m->player = player;
}
int z_input_context_add(ZInputMap *m, const char *name, int priority, bool consume) {
    if (!m || !name || !name[0] || strlen(name) >= 32 || strpbrk(name, "\"\r\n"))
        return -1;
    for (int i = 0; i < m->context_count; i++)
        if (!strcmp(m->contexts[i].name, name))
            return i;
    if (m->context_count >= Z_INPUT_CONTEXTS)
        return -1;
    int i = m->context_count++;
    ZInputContext *c = &m->contexts[i];
    snprintf(c->name, sizeof c->name, "%s", name);
    c->priority = priority;
    c->consume = consume;
    c->enabled = true;
    return i;
}
bool z_input_context_enable(ZInputMap *m, int c, bool enabled) {
    if (c < 0 || c >= m->context_count)
        return false;
    m->contexts[c].enabled = enabled;
    return true;
}
bool z_input_action_bind_vector(ZInputAction *a, ZBindType t, int code, float x, float y) {
    if (!isfinite(x) || !isfinite(y) || fabsf(x) > 1 || fabsf(y) > 1)
        return false;
    if (!z_input_action_bind(a, t, code))
        return false;
    for (int i = 0; i < a->binding_count; i++)
        if (a->bindings[i].type == (int)t && a->bindings[i].code == code) {
            a->scales[i] = z_v2(x, y);
            return true;
        }
    return false;
}
ZVec2 z_input_vector(ZInputMap *m, const char *name) {
    ZInputAction *a = z_input_action_find(m, name);
    return a ? a->vector : z_v2(0, 0);
}
void z_input_defaults_capture(ZInputMap *m) {
    for (int i = 0; i < m->count; i++) {
        ZInputAction *a = &m->actions[i];
        memcpy(a->defaults, a->bindings, sizeof a->bindings);
        memcpy(a->default_scales, a->scales, sizeof a->scales);
        a->default_count = a->binding_count;
        a->has_defaults = true;
    }
}
void z_input_defaults_restore(ZInputMap *m) {
    z_input_rebind_cancel(m);
    for (int i = 0; i < m->count; i++) {
        ZInputAction *a = &m->actions[i];
        if (!a->has_defaults)
            continue;
        memcpy(a->bindings, a->defaults, sizeof a->bindings);
        memcpy(a->scales, a->default_scales, sizeof a->scales);
        a->binding_count = a->default_count;
    }
}
bool z_input_overrides_save(const ZInputMap *m, const char *path) {
    if (!input_map_valid(m))
        return false;
    size_t n = 0, cap = 65536;
    char *text = z_alloc(cap);
    n += (size_t)snprintf(text + n, cap - n, "ZOVERRIDES 1\n");
    for (int i = 0; i < m->count; i++) {
        const ZInputAction *a = &m->actions[i];
        n += (size_t)snprintf(text + n, cap - n, "action \"%s\"\n", a->name);
        for (int k = 0; k < a->binding_count; k++)
            n += (size_t)snprintf(text + n, cap - n, "bind %d %d %.9g %.9g\n", a->bindings[k].type, a->bindings[k].code,
                                  a->scales[k].x, a->scales[k].y);
    }
    bool ok = n < cap && z_write_file(path, text, n);
    z_free(text);
    return ok;
}
bool z_input_overrides_load(ZInputMap *m, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text)
        return false;
    ZInputAction *a = z_alloc(sizeof m->actions);
    memcpy(a, m->actions, sizeof m->actions);
    char *save = NULL, *line = strtok_r(text, "\r\n", &save);
    bool ok = line && !strcmp(line, "ZOVERRIDES 1");
    bool seen[Z_ACTION_MAX] = {0};
    int cur = -1;
    while (ok && (line = strtok_r(NULL, "\r\n", &save))) {
        char name[32], extra;
        if (!z_asset_quotes_valid(line, 31, 31)) {
            ok = false;
            break;
        }
        int t, c;
        float x, y;
        if (sscanf(line, "action \"%31[^\"]\" %c", name, &extra) == 1) {
            cur = -1;
            for (int i = 0; i < m->count; i++)
                if (!strcmp(name, a[i].name)) {
                    cur = i;
                    break;
                }
            if (cur < 0 || seen[cur]) {
                ok = false;
                break;
            }
            seen[cur] = true;
            a[cur].binding_count = 0;
        } else if (cur >= 0 && sscanf(line, "bind %d %d %f %f %c", &t, &c, &x, &y, &extra) == 4) {
            if (!z_input_action_bind_vector(&a[cur], (ZBindType)t, c, x, y))
                ok = false;
        } else
            ok = false;
    }
    if (ok)
        memcpy(m->actions, a, sizeof m->actions);
    z_free(a);
    z_free(text);
    return ok;
}
static void rebind_snapshot(ZInputMap *m) {
    if (m->input) {
        memcpy(m->rebind.keys, m->input->key_down, sizeof m->rebind.keys);
        memcpy(m->rebind.mouse, m->input->mouse_down, sizeof m->rebind.mouse);
    }
    const ZInputDevice *d = z_input_player_device(m->system, m->player);
    const bool *b = m->system ? (d ? d->button : NULL) : m->pad.button;
    const float *ax = m->system ? (d ? d->axis : NULL) : m->pad.axis;
    if (b)
        memcpy(m->rebind.buttons, b, sizeof m->rebind.buttons);
    else
        memset(m->rebind.buttons, 0, sizeof m->rebind.buttons);
    if (ax)
        memcpy(m->rebind.axes, ax, sizeof m->rebind.axes);
    else
        memset(m->rebind.axes, 0, sizeof m->rebind.axes);
}
bool z_input_rebind_begin(ZInputMap *m, const char *name, int slot) {
    ZInputAction *a = z_input_action_find(m, name);
    if (!a || slot < 0 || slot > a->binding_count || slot >= Z_ACTION_MAX_BINDINGS)
        return false;
    if (!a->has_defaults)
        z_input_defaults_capture(m);
    memset(&m->rebind, 0, sizeof m->rebind);
    m->rebind.status = Z_REBIND_WAITING;
    m->rebind.action = (int)(a - m->actions);
    m->rebind.slot = slot;
    rebind_snapshot(m);
    return true;
}
void z_input_rebind_cancel(ZInputMap *m) { m->rebind.status = Z_REBIND_CANCELLED; }
static bool binding_equal(ZBinding a, ZBinding b) { return a.type == b.type && a.code == b.code; }
bool z_input_rebind_accept(ZInputMap *m, bool replace) {
    if (m->rebind.status != Z_REBIND_CONFLICT && m->rebind.status != Z_REBIND_WAITING)
        return false;
    ZInputAction *a = &m->actions[m->rebind.action];
    ZBinding b = m->rebind.candidate;
    if (b.type == Z_BIND_KEY && b.code == 0)
        return false;
    for (int i = 0; i < m->count; i++)
        if (i != m->rebind.action && m->actions[i].context == a->context) {
            ZInputAction *other = &m->actions[i];
            for (int j = 0; j < other->binding_count; j++)
                if (binding_equal(b, other->bindings[j])) {
                    if (!replace) {
                        m->rebind.status = Z_REBIND_CONFLICT;
                        return false;
                    }
                    memmove(other->bindings + j, other->bindings + j + 1,
                            sizeof(ZBinding) * (size_t)(other->binding_count - j - 1));
                    memmove(other->scales + j, other->scales + j + 1,
                            sizeof(ZVec2) * (size_t)(other->binding_count - j - 1));
                    other->binding_count--;
                    j--;
                }
        }
    int slot = m->rebind.slot;
    for (int j = 0; j < a->binding_count; j++)
        if (j != slot && binding_equal(b, a->bindings[j]))
            return false;
    a->bindings[slot] = b;
    if (slot == a->binding_count) {
        a->binding_count++;
        a->scales[slot] = z_v2(1, 0);
    }
    m->rebind.status = Z_REBIND_DONE;
    m->rebind.suppress = true;
    return true;
}
static void rebind_update(ZInputMap *m) {
    if (m->rebind.suppress && fabsf(binding_value(m, m->rebind.candidate)) < .2f)
        m->rebind.suppress = false;
    if (m->rebind.status != Z_REBIND_WAITING)
        return;
    ZBinding candidate = {-1, 0};
    const ZInput *in = m->input;
    if (in) {
        if (in->key_down[Z_KEY_ESCAPE] && !m->rebind.keys[Z_KEY_ESCAPE]) {
            z_input_rebind_cancel(m);
            return;
        }
        for (int i = 1; i < Z_KEY_COUNT; i++)
            if (in->key_down[i] && !m->rebind.keys[i]) {
                candidate = (ZBinding){Z_BIND_KEY, i};
                break;
            }
        if (candidate.type < 0)
            for (int i = 0; i < Z_MOUSE_COUNT; i++)
                if (in->mouse_down[i] && !m->rebind.mouse[i]) {
                    candidate = (ZBinding){Z_BIND_MOUSE, i};
                    break;
                }
    }
    const ZInputDevice *d = z_input_player_device(m->system, m->player);
    const bool *b = m->system ? (d ? d->button : NULL) : m->pad.button;
    const float *ax = m->system ? (d ? d->axis : NULL) : m->pad.axis;
    if (candidate.type < 0 && b)
        for (int i = 0; i < Z_PAD_BUTTON_COUNT; i++)
            if (b[i] && !m->rebind.buttons[i]) {
                candidate = (ZBinding){Z_BIND_PAD_BUTTON, i};
                break;
            }
    if (candidate.type < 0 && ax)
        for (int i = 0; i < Z_PAD_AXIS_COUNT; i++)
            if (fabsf(ax[i]) > .65f && fabsf(m->rebind.axes[i]) <= .65f) {
                candidate = (ZBinding){ax[i] > 0 ? Z_BIND_PAD_AXIS_POS : Z_BIND_PAD_AXIS_NEG, i};
                break;
            }
    rebind_snapshot(m);
    if (candidate.type >= 0) {
        m->rebind.candidate = candidate;
        z_input_rebind_accept(m, false);
    }
}
