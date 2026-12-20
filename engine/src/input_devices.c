/* Optional SDL2 game-controller ABI: no window subsystem or compile dependency.
 * Public ABI declarations mirror SDL2's zlib-licensed controller API. */
#include "zephyra/input.h"
#include <stdio.h>
#ifndef __SWITCH__
#ifdef _WIN32
#include <windows.h>
#define LIB void *
#define SYM(h, n) ((void *)GetProcAddress((HMODULE)(h), (n)))
#define CLOSE(h) FreeLibrary((HMODULE)(h))
#else
#include <dlfcn.h>
#define LIB void *
#define SYM(h, n) dlsym((h), (n))
#define CLOSE(h) dlclose(h)
#endif

typedef struct SDLGuid {
    unsigned char bytes[16];
} SDLGuid;
typedef struct SDLPadBackend {
    LIB lib;
    void *pads[4];
    int ids[4];
    unsigned serial;
    bool owns;
    int (*InitSubSystem)(unsigned);
    void (*QuitSubSystem)(unsigned);
    void (*PumpEvents)(void);
    void (*GameControllerUpdate)(void);
    int (*NumJoysticks)(void);
    int (*IsGameController)(int);
    void *(*GameControllerOpen)(int);
    void (*GameControllerClose)(void *);
    int (*GameControllerGetAttached)(void *);
    void *(*GameControllerGetJoystick)(void *);
    int (*JoystickInstanceID)(void *);
    int (*JoystickGetDeviceInstanceID)(int);
    const char *(*GameControllerName)(void *);
    SDLGuid (*JoystickGetGUID)(void *);
    void (*JoystickGetGUIDString)(SDLGuid, char *, int);
    unsigned char (*GameControllerGetButton)(void *, int);
    short (*GameControllerGetAxis)(void *, int);
    int (*GameControllerRumble)(void *, unsigned short, unsigned short, unsigned);
    int (*GameControllerHasRumble)(void *);
} SDLPadBackend;
static bool sdl_init(void *user) {
    SDLPadBackend *b = user;
#ifdef _WIN32
    b->lib = (void *)LoadLibraryA("SDL2.dll");
#else
    b->lib = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!b->lib)
        return false;
#define LOAD(n)                                                                                                        \
    do {                                                                                                               \
        *(void **)(&b->n) = SYM(b->lib, "SDL_" #n);                                                                    \
        if (!b->n)                                                                                                     \
            goto fail;                                                                                                 \
    } while (0)
    LOAD(InitSubSystem);
    LOAD(QuitSubSystem);
    LOAD(PumpEvents);
    LOAD(GameControllerUpdate);
    LOAD(NumJoysticks);
    LOAD(IsGameController);
    LOAD(GameControllerOpen);
    LOAD(GameControllerClose);
    LOAD(GameControllerGetAttached);
    LOAD(GameControllerGetJoystick);
    LOAD(JoystickInstanceID);
    LOAD(JoystickGetGUID);
    LOAD(JoystickGetGUIDString);
    LOAD(JoystickGetDeviceInstanceID);
    LOAD(GameControllerName);
    LOAD(GameControllerGetButton);
    LOAD(GameControllerGetAxis);
    *(void **)(&b->GameControllerRumble) = SYM(b->lib, "SDL_GameControllerRumble");
    *(void **)(&b->GameControllerHasRumble) = SYM(b->lib, "SDL_GameControllerHasRumble");
#undef LOAD
    if (b->InitSubSystem(0x2000u) != 0)
        goto fail;
    /* SDL_INIT_GAMECONTROLLER */
    b->owns = true;
    return true;
fail:
    CLOSE(b->lib);
    b->lib = NULL;
    return false;
}
static void sdl_poll(void *user, ZInputDevice out[4]) {
    SDLPadBackend *b = user;
    b->PumpEvents();
    b->GameControllerUpdate();
    for (int k = 0; k < 4; k++)
        if (b->pads[k] && !b->GameControllerGetAttached(b->pads[k])) {
            if (b->GameControllerRumble)
                b->GameControllerRumble(b->pads[k], 0, 0, 0);
            b->GameControllerClose(b->pads[k]);
            b->pads[k] = NULL;
        }
    for (int i = 0; i < b->NumJoysticks(); i++) {
        if (!b->IsGameController(i))
            continue;
        int id = b->JoystickGetDeviceInstanceID(i), slot = -1;
        bool open = false;
        for (int k = 0; k < 4; k++) {
            if (b->pads[k] && b->ids[k] == id)
                open = true;
            if (!b->pads[k] && slot < 0)
                slot = k;
        }
        if (open || slot < 0)
            continue;
        void *pad = b->GameControllerOpen(i);
        if (!pad)
            continue;
        b->pads[slot] = pad;
        b->ids[slot] = id;
    }
    /* Engine A/B/X/Y correspond to physical south/east/west/north. */
    const int buttons[Z_PAD_BUTTON_COUNT] = {0, 1, 2, 3, 9, 10, 4, 6, 5, 7, 8, 11, 12, 13, 14};
    for (int k = 0; k < 4; k++) {
        memset(&out[k], 0, sizeof out[k]);
        out[k].player = -1;
        if (!b->pads[k])
            continue;
        void *pad = b->pads[k];
        out[k].connected = true;
        out[k].id = (uint64_t)(unsigned)b->ids[k] + 1;
        const char *name = b->GameControllerName(pad);
        snprintf(out[k].name, sizeof out[k].name, "%s", name ? name : "Gamepad");
        /* Stable mapping identity, not a fabricated per-unit serial. */
        b->JoystickGetGUIDString(b->JoystickGetGUID(b->GameControllerGetJoystick(pad)), out[k].guid,
                                 sizeof out[k].guid);
        out[k].rumble = b->GameControllerRumble && b->GameControllerHasRumble && b->GameControllerHasRumble(pad);
        for (int i = 0; i < Z_PAD_BUTTON_COUNT; i++)
            out[k].button[i] = b->GameControllerGetButton(pad, buttons[i]) != 0;
        const int axes[6] = {0, 1, 4, 2, 3, 5};
        for (int i = 0; i < 6; i++) {
            float v = b->GameControllerGetAxis(pad, axes[i]) / 32767.f;
            out[k].axis[i] =
                z_clamp((i == Z_PAD_LY || i == Z_PAD_RY) ? -v : v, i == Z_PAD_LT || i == Z_PAD_RT ? 0 : -1, 1);
        }
    }
}
static bool sdl_rumble(void *user, int slot, ZRumble v) {
    SDLPadBackend *b = user;
    return b->pads[slot] && b->GameControllerRumble &&
           b->GameControllerRumble(b->pads[slot], (unsigned short)(v.low * 65535), (unsigned short)(v.high * 65535),
                                   v.milliseconds) == 0;
}
static void sdl_free(void *user) {
    SDLPadBackend *b = user;
    if (b->lib) {
        for (int k = 0; k < 4; k++)
            if (b->pads[k]) {
                if (b->GameControllerRumble)
                    b->GameControllerRumble(b->pads[k], 0, 0, 0);
                b->GameControllerClose(b->pads[k]);
            }
        if (b->owns)
            b->QuitSubSystem(0x2000u);
        CLOSE(b->lib);
    }
    z_free(b);
}
#endif /* desktop SDL adapter */

ZVec2 z_input_deadzone(ZVec2 v, float inner, float outer, float exponent, bool radial) {
    if (!isfinite(v.x) || !isfinite(v.y))
        return z_v2(0, 0);
    inner = isfinite(inner) ? z_clamp(inner, 0, .99f) : .2f;
    outer = isfinite(outer) ? z_clamp(outer, inner + .001f, 1) : 1;
    exponent = isfinite(exponent) ? z_clamp(exponent, .05f, 8) : 1;
    if (radial) {
        float len = sqrtf(v.x * v.x + v.y * v.y);
        if (len <= inner)
            return z_v2(0, 0);
        float a = powf(z_clamp((len - inner) / (outer - inner), 0, 1), exponent) / len;
        return z_v2(v.x * a, v.y * a);
    }
    float *p[2] = {&v.x, &v.y};
    for (int i = 0; i < 2; i++) {
        float x = *p[i];
        *p[i] = copysignf(powf(z_clamp((fabsf(x) - inner) / (outer - inner), 0, 1), exponent), x);
    }
    return v;
}
bool z_input_system_init(ZInputSystem *s, const ZInputBackend *backend) {
    if (!s)
        return false;
    memset(s, 0, sizeof *s);
    s->deadzone = .2f;
    s->trigger_deadzone = .05f;
    s->exponent = 1;
    s->radial = true;
    for (int i = 0; i < 4; i++)
        s->devices[i].player = -1;
    if (backend)
        s->backend = *backend;
    else {
#ifdef __SWITCH__
        if (!z_input_backend_libnx(&s->backend))
            return false;
#else
        s->backend = (ZInputBackend){z_alloc(sizeof(SDLPadBackend)), sdl_init, sdl_poll, sdl_rumble, sdl_free};
#endif
    }
    if (!s->backend.poll || (s->backend.init && !s->backend.init(s->backend.user))) {
        if (s->backend.shutdown)
            s->backend.shutdown(s->backend.user);
        memset(&s->backend, 0, sizeof s->backend);
        return false;
    }
    s->initialized = true;
    return true;
}
void z_input_system_update(ZInputSystem *s) {
    if (!s || !s->initialized)
        return;
    ZInputDevice next[4] = {0};
    s->backend.poll(s->backend.user, next);
    bool used[4] = {0};
    for (int k = 0; k < 4; k++) {
        ZInputDevice *d = &next[k];
        d->player = -1;
        d->added = d->removed = false;
        if (!d->connected) {
            memset(d->axis, 0, sizeof d->axis);
            memset(d->button, 0, sizeof d->button);
            continue;
        }
        for (int j = 0; j < 4; j++)
            if (s->devices[j].connected && s->devices[j].id == d->id) {
                d->player = s->devices[j].player;
                break;
            }
        if (d->player >= 0 && d->player < 4)
            used[d->player] = true;
    }
    for (int k = 0; k < 4; k++) {
        ZInputDevice *d = &next[k];
        const ZInputDevice *old = &s->devices[k];
        if (d->connected) {
            d->added = !old->connected || old->id != d->id;
            if (d->player < 0)
                for (int p = 0; p < 4; p++)
                    if (!used[p]) {
                        d->player = p;
                        used[p] = true;
                        break;
                    }
            ZVec2 l = z_input_deadzone(z_v2(d->axis[0], d->axis[1]), s->deadzone, 1, s->exponent, s->radial);
            ZVec2 r = z_input_deadzone(z_v2(d->axis[3], d->axis[4]), s->deadzone, 1, s->exponent, s->radial);
            d->axis[0] = l.x;
            d->axis[1] = l.y;
            d->axis[3] = r.x;
            d->axis[4] = r.y;
            d->axis[2] = z_input_deadzone(z_v2(d->axis[2], 0), s->trigger_deadzone, 1, 1, false).x;
            d->axis[5] = z_input_deadzone(z_v2(d->axis[5], 0), s->trigger_deadzone, 1, 1, false).x;
        } else if (old->connected) {
            d->removed = true;
            d->id = old->id;
            d->player = old->player;
        }
    }
    memcpy(s->devices, next, sizeof next);
}
const ZInputDevice *z_input_player_device(const ZInputSystem *s, int player) {
    if (!s || player < 0 || player >= 4)
        return NULL;
    for (int i = 0; i < 4; i++)
        if (s->devices[i].connected && s->devices[i].player == player)
            return &s->devices[i];
    return NULL;
}
bool z_input_assign_player(ZInputSystem *s, uint64_t id, int player) {
    if (!s || player < 0 || player >= 4)
        return false;
    int slot = -1;
    for (int i = 0; i < 4; i++)
        if (s->devices[i].connected && s->devices[i].id == id)
            slot = i;
    if (slot < 0)
        return false;
    int old = s->devices[slot].player;
    for (int i = 0; i < 4; i++)
        if (i != slot && s->devices[i].player == player)
            s->devices[i].player = old;
    s->devices[slot].player = player;
    return true;
}
bool z_input_rumble(ZInputSystem *s, int player, ZRumble v) {
    if (!s || !s->initialized || !s->backend.rumble || !isfinite(v.low) || !isfinite(v.high) || !isfinite(v.low_hz) ||
        !isfinite(v.high_hz))
        return false;
    v.low = z_clamp(v.low, 0, 1);
    v.high = z_clamp(v.high, 0, 1);
    if (v.milliseconds > 60000)
        v.milliseconds = 60000;
    for (int i = 0; i < 4; i++)
        if (s->devices[i].connected && s->devices[i].player == player && s->devices[i].rumble)
            return s->backend.rumble(s->backend.user, i, v);
    return false;
}
void z_input_system_free(ZInputSystem *s) {
    if (!s)
        return;
    if (s->initialized) {
        for (int p = 0; p < 4; p++)
            z_input_rumble(s, p, (ZRumble){0});
        if (s->backend.shutdown)
            s->backend.shutdown(s->backend.user);
    }
    memset(s, 0, sizeof *s);
}
