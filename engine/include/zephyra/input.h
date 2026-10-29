/* Zephyra Engine - input actions: named actions bound to keys, mouse buttons and gamepad buttons/axes. */
#ifndef ZEPHYRA_INPUT_H
#define ZEPHYRA_INPUT_H

#include "zephyra/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- gamepad (Linux joystick API; no pad is reported on other platforms yet) ---- */
enum { Z_PAD_A, Z_PAD_B, Z_PAD_X, Z_PAD_Y, Z_PAD_LB, Z_PAD_RB, Z_PAD_BACK, Z_PAD_START, Z_PAD_GUIDE, Z_PAD_L3, Z_PAD_R3,
       Z_PAD_DPAD_UP, Z_PAD_DPAD_DOWN, Z_PAD_DPAD_LEFT, Z_PAD_DPAD_RIGHT, Z_PAD_BUTTON_COUNT };
enum { Z_PAD_LX, Z_PAD_LY, Z_PAD_LT, Z_PAD_RX, Z_PAD_RY, Z_PAD_RT, Z_PAD_AXIS_COUNT };

typedef struct ZGamepad {
    bool connected;
    bool button[Z_PAD_BUTTON_COUNT];
    float axis[Z_PAD_AXIS_COUNT];   /* -1..1 (triggers 0..1); stick Y is up-positive */
    int fd;                         /* platform handle, -1 when closed */
    double retry_at;
} ZGamepad;

void z_gamepad_init(ZGamepad *g);
void z_gamepad_poll(ZGamepad *g);      /* reads pending events; reconnects once a second while unplugged */
void z_gamepad_close(ZGamepad *g);

/* ---- actions ---- */
typedef enum ZBindType {
    Z_BIND_KEY,         /* code = ZKey */
    Z_BIND_MOUSE,       /* code = Z_MOUSE_* */
    Z_BIND_PAD_BUTTON,  /* code = Z_PAD_* button */
    Z_BIND_PAD_AXIS_POS,/* code = Z_PAD_* axis, active when pushed in the positive direction */
    Z_BIND_PAD_AXIS_NEG
} ZBindType;

#define Z_ACTION_MAX_BINDINGS 8
#define Z_ACTION_MAX 48

typedef struct ZBinding { int type, code; } ZBinding;

typedef struct ZInputAction {
    char name[32];
    ZBinding bindings[Z_ACTION_MAX_BINDINGS];
    int binding_count;
    float value;                    /* 0..1, analog for stick bindings */
    bool down, pressed, released;   /* edges are valid for one z_input_map_update call */
} ZInputAction;

typedef struct ZInputMap {
    ZInputAction actions[Z_ACTION_MAX];
    int count;
    float deadzone;                 /* stick dead zone, default 0.2 */
    const ZInput *input;            /* keyboard + mouse source (may be NULL) */
    ZGamepad pad;
} ZInputMap;

void z_input_map_init(ZInputMap *m, const ZInput *input);
void z_input_map_free(ZInputMap *m);
bool z_input_map_load(ZInputMap *m, const char *path);   /* .zinput text file */
bool z_input_map_save(const ZInputMap *m, const char *path);
ZInputAction *z_input_action_add(ZInputMap *m, const char *name);        /* existing action is returned as is */
bool z_input_action_bind(ZInputAction *a, ZBindType type, int code);
ZInputAction *z_input_action_find(ZInputMap *m, const char *name);
/* Polls the gamepad and refreshes every action from the current ZInput. Call once per frame. */
void z_input_map_update(ZInputMap *m);

float z_input_value(ZInputMap *m, const char *action);                   /* 0 for unknown actions */
bool  z_input_down(ZInputMap *m, const char *action);
bool  z_input_pressed(ZInputMap *m, const char *action);
bool  z_input_released(ZInputMap *m, const char *action);
float z_input_axis(ZInputMap *m, const char *negative, const char *positive);

/* Key names used in .zinput files and by the editor ("A", "Space", "Left Shift", "F5" ...). */
const char *z_key_name(int key);
int         z_key_from_name(const char *name);

#ifdef __cplusplus
}
#endif
#endif
