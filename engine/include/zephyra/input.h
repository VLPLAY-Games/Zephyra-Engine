/* Zephyra Engine - input actions: named actions bound to keys, mouse buttons and gamepad buttons/axes. */
#ifndef ZEPHYRA_INPUT_H
#define ZEPHYRA_INPUT_H

#include "zephyra/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- legacy single gamepad; new projects use ZInputSystem below ---- */
enum {
    Z_PAD_A,
    Z_PAD_B,
    Z_PAD_X,
    Z_PAD_Y,
    Z_PAD_LB,
    Z_PAD_RB,
    Z_PAD_BACK,
    Z_PAD_START,
    Z_PAD_GUIDE,
    Z_PAD_L3,
    Z_PAD_R3,
    Z_PAD_DPAD_UP,
    Z_PAD_DPAD_DOWN,
    Z_PAD_DPAD_LEFT,
    Z_PAD_DPAD_RIGHT,
    Z_PAD_BUTTON_COUNT
};
enum { Z_PAD_LX, Z_PAD_LY, Z_PAD_LT, Z_PAD_RX, Z_PAD_RY, Z_PAD_RT, Z_PAD_AXIS_COUNT };

typedef struct ZGamepad {
    bool connected;
    bool button[Z_PAD_BUTTON_COUNT];
    float axis[Z_PAD_AXIS_COUNT]; /* -1..1 (triggers 0..1); stick Y is up-positive */
    int fd;                       /* platform handle, -1 when closed */
    double retry_at;
} ZGamepad;

void z_gamepad_init(ZGamepad *g);
void z_gamepad_poll(ZGamepad *g); /* reads pending events; reconnects once a second while unplugged */
void z_gamepad_close(ZGamepad *g);

/* ---- actions ---- */
typedef enum ZBindType {
    Z_BIND_KEY,          /* code = ZKey */
    Z_BIND_MOUSE,        /* code = Z_MOUSE_* */
    Z_BIND_PAD_BUTTON,   /* code = Z_PAD_* button */
    Z_BIND_PAD_AXIS_POS, /* code = Z_PAD_* axis, active when pushed in the positive direction */
    Z_BIND_PAD_AXIS_NEG,
    Z_BIND_MOUSE_DELTA_X,
    Z_BIND_MOUSE_DELTA_Y,
    Z_BIND_MOUSE_WHEEL_X,
    Z_BIND_MOUSE_WHEEL_Y
} ZBindType;

#define Z_ACTION_MAX_BINDINGS 8
#define Z_ACTION_MAX 48

typedef struct ZBinding {
    int type, code;
} ZBinding;

typedef enum ZActionType { Z_ACTION_BUTTON, Z_ACTION_VALUE, Z_ACTION_VECTOR2 } ZActionType;
#define Z_INPUT_CONTEXTS 8
#define Z_INPUT_PLAYERS 4
typedef struct ZInputSystem ZInputSystem;
typedef struct ZInputContext {
    char name[32];
    int priority;
    bool enabled, consume;
} ZInputContext;

typedef struct ZInputAction {
    char name[32];
    ZBinding bindings[Z_ACTION_MAX_BINDINGS];
    int binding_count;
    float value;                  /* 0..1, analog for stick bindings */
    bool down, pressed, released; /* edges are valid for one z_input_map_update call */
    int type, context;
    ZVec2 vector;
    float threshold;                     /* zero uses 0.5 */
    ZVec2 scales[Z_ACTION_MAX_BINDINGS]; /* zero-initialized binding means +X */
    ZBinding defaults[Z_ACTION_MAX_BINDINGS];
    ZVec2 default_scales[Z_ACTION_MAX_BINDINGS];
    int default_count;
    bool has_defaults;
} ZInputAction;

typedef struct ZInputMap {
    ZInputAction actions[Z_ACTION_MAX];
    int count;
    float deadzone;      /* stick dead zone, default 0.2 */
    const ZInput *input; /* keyboard + mouse source (may be NULL) */
    ZGamepad pad;
    ZInputSystem *system; /* borrowed; update once before all maps */
    int player;
    bool mouse_initialized;
    ZVec2 mouse_previous, mouse_delta;
    ZInputContext contexts[Z_INPUT_CONTEXTS];
    int context_count;
    struct {
        int status, action, slot;
        bool suppress;
        bool keys[Z_KEY_COUNT], mouse[Z_MOUSE_COUNT];
        bool buttons[Z_PAD_BUTTON_COUNT];
        float axes[Z_PAD_AXIS_COUNT];
        ZBinding candidate;
    } rebind;
} ZInputMap;

void z_input_map_init(ZInputMap *m, const ZInput *input);
void z_input_map_free(ZInputMap *m);
bool z_input_map_load(ZInputMap *m, const char *path); /* .zinput text file */
bool z_input_map_save(const ZInputMap *m, const char *path);
ZInputAction *z_input_action_add(ZInputMap *m, const char *name); /* existing action is returned as is */
bool z_input_action_bind(ZInputAction *a, ZBindType type, int code);
ZInputAction *z_input_action_find(ZInputMap *m, const char *name);
/* Polls the gamepad and refreshes every action from the current ZInput. Call once per frame. */
void z_input_map_update(ZInputMap *m);

float z_input_value(ZInputMap *m, const char *action); /* 0 for unknown actions */
bool z_input_down(ZInputMap *m, const char *action);
bool z_input_pressed(ZInputMap *m, const char *action);
bool z_input_released(ZInputMap *m, const char *action);
float z_input_axis(ZInputMap *m, const char *negative, const char *positive);

/* Attach does not transfer ownership. NULL restores the legacy pad backend. */
void z_input_map_attach(ZInputMap *m, ZInputSystem *system, int player);
int z_input_context_add(ZInputMap *m, const char *name, int priority, bool consume);
bool z_input_context_enable(ZInputMap *m, int context, bool enabled);
bool z_input_action_bind_vector(ZInputAction *a, ZBindType type, int code, float x, float y);
ZVec2 z_input_vector(ZInputMap *m, const char *name);
void z_input_defaults_capture(ZInputMap *m);
void z_input_defaults_restore(ZInputMap *m);
bool z_input_overrides_save(const ZInputMap *m, const char *path);
bool z_input_overrides_load(ZInputMap *m, const char *path);
enum { Z_REBIND_IDLE, Z_REBIND_WAITING, Z_REBIND_CONFLICT, Z_REBIND_DONE, Z_REBIND_CANCELLED };
bool z_input_rebind_begin(ZInputMap *m, const char *action, int slot);
void z_input_rebind_cancel(ZInputMap *m);
/* Resolve a conflict; replace also removes the binding from competing actions in this context. */
bool z_input_rebind_accept(ZInputMap *m, bool replace);

/* One system owns backend devices. IDs identify a connection, guid identifies a
 * hardware mapping (identical pads may share it). Player assignment survives
 * polling and is explicit; a reconnect is a new connection and emits an edge. */
typedef struct ZInputDevice {
    uint64_t id;
    char guid[64], name[96];
    bool connected, added, removed, rumble, hd_rumble;
    int player;
    bool button[Z_PAD_BUTTON_COUNT];
    float axis[Z_PAD_AXIS_COUNT];
} ZInputDevice;
typedef struct ZRumble {
    float low, high, low_hz, high_hz;
    unsigned milliseconds;
} ZRumble;
typedef struct ZInputBackend {
    void *user;
    bool (*init)(void *user);
    void (*poll)(void *user, ZInputDevice out[Z_INPUT_PLAYERS]);
    bool (*rumble)(void *user, int slot, ZRumble value);
    void (*shutdown)(void *user);
} ZInputBackend;
struct ZInputSystem {
    ZInputDevice devices[Z_INPUT_PLAYERS];
    ZInputBackend backend;
    float deadzone, exponent, trigger_deadzone;
    bool radial, initialized;
};
/* NULL backend selects SDL2 (loaded dynamically) on desktop. No SDL window is
 * created. Unavailable backend reports false rather than pretending a pad exists. */
bool z_input_system_init(ZInputSystem *s, const ZInputBackend *backend);
void z_input_system_update(ZInputSystem *s);
void z_input_system_free(ZInputSystem *s);
bool z_input_assign_player(ZInputSystem *s, uint64_t device, int player);
const ZInputDevice *z_input_player_device(const ZInputSystem *s, int player);
bool z_input_rumble(ZInputSystem *s, int player, ZRumble value);
ZVec2 z_input_deadzone(ZVec2 value, float inner, float outer, float exponent, bool radial);
/* libnx adapter is built only with __SWITCH__; hardware validation belongs to stage 4. */
bool z_input_backend_libnx(ZInputBackend *out);

/* Key names used in .zinput files and by the editor ("A", "Space", "Left Shift", "F5" ...). */
const char *z_key_name(int key);
int z_key_from_name(const char *name);

#ifdef __cplusplus
}
#endif
#endif
