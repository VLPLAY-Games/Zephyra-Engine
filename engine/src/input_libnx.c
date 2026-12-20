#include "zephyra/input.h"
#include <stdio.h>
#ifdef __SWITCH__
#include <switch.h>
typedef struct NXInput {
    PadState pads[4];
    HidVibrationDeviceHandle handles[4][2];
    int handle_count[4];
    u32 style[4];
    u64 generation[4];
    double stop_at[4];
    bool connected[4];
} NXInput;
static bool nx_init(void *u) {
    NXInput *n = u;
    padConfigureInput(4, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&n->pads[0]);
    for (int i = 1; i < 4; i++)
        padInitialize(&n->pads[i], (HidNpadIdType)i);
    return true;
}
static void nx_stop(NXInput *n, int i) {
    HidVibrationValue v[2] = {{0, 160, 0, 320}, {0, 160, 0, 320}};
    if (n->handle_count[i])
        hidSendVibrationValues(n->handles[i], v, n->handle_count[i]);
    n->stop_at[i] = 0;
}
static void nx_poll(void *u, ZInputDevice out[4]) {
    NXInput *n = u;
    const u64 mask[Z_PAD_BUTTON_COUNT] = {HidNpadButton_B,      HidNpadButton_A,      HidNpadButton_Y,
                                          HidNpadButton_X,      HidNpadButton_L,      HidNpadButton_R,
                                          HidNpadButton_Minus,  HidNpadButton_Plus,   0,
                                          HidNpadButton_StickL, HidNpadButton_StickR, HidNpadButton_Up,
                                          HidNpadButton_Down,   HidNpadButton_Left,   HidNpadButton_Right};
    for (int i = 0; i < 4; i++) {
        padUpdate(&n->pads[i]);
        bool connected = padIsConnected(&n->pads[i]);
        u32 style = padGetStyleSet(&n->pads[i]);
        memset(&out[i], 0, sizeof out[i]);
        out[i].player = -1;
        if (connected != n->connected[i] || style != n->style[i]) {
            nx_stop(n, i);
            n->handle_count[i] = 0;
            n->style[i] = style;
            n->connected[i] = connected;
            if (connected) {
                n->generation[i]++;
                HidNpadStyleTag tag = (HidNpadStyleTag)style;
                int count = (style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight)) ? 1 : 2;
                HidNpadIdType id = (i == 0 && padIsHandheld(&n->pads[i])) ? HidNpadIdType_Handheld : (HidNpadIdType)i;
                if (R_SUCCEEDED(hidInitializeVibrationDevices(n->handles[i], count, id, tag)))
                    n->handle_count[i] = count;
            }
        }
        if (!connected)
            continue;
        out[i].connected = true;
        out[i].id = (n->generation[i] << 8) | (unsigned)(i + 1);
        snprintf(out[i].guid, sizeof out[i].guid, "libnx:%u", style);
        snprintf(out[i].name, sizeof out[i].name, "Nintendo controller %d", i + 1);
        out[i].rumble = out[i].hd_rumble = n->handle_count[i] > 0;
        u64 buttons = padGetButtons(&n->pads[i]);
        for (int j = 0; j < Z_PAD_BUTTON_COUNT; j++)
            out[i].button[j] = (buttons & mask[j]) != 0;
        HidAnalogStickState l = padGetStickPos(&n->pads[i], 0), r = padGetStickPos(&n->pads[i], 1);
        out[i].axis[0] = l.x / 32767.f;
        out[i].axis[1] = l.y / 32767.f;
        out[i].axis[3] = r.x / 32767.f;
        out[i].axis[4] = r.y / 32767.f;
        out[i].axis[2] = (buttons & HidNpadButton_ZL) ? 1 : 0;
        out[i].axis[5] = (buttons & HidNpadButton_ZR) ? 1 : 0;
        if (n->stop_at[i] > 0 && z_time_now() >= n->stop_at[i])
            nx_stop(n, i);
    }
}
static bool nx_rumble(void *u, int slot, ZRumble v) {
    NXInput *n = u;
    if (!n->handle_count[slot])
        return false;
    HidVibrationValue a = {v.low, v.low_hz > 0 ? z_clamp(v.low_hz, 40, 1250) : 160, v.high,
                           v.high_hz > 0 ? z_clamp(v.high_hz, 40, 1250) : 320};
    HidVibrationValue values[2] = {a, a};
    if (!v.milliseconds)
        values[0].amp_low = values[0].amp_high = values[1].amp_low = values[1].amp_high = 0;
    n->stop_at[slot] = v.milliseconds ? z_time_now() + v.milliseconds / 1000. : 0;
    return R_SUCCEEDED(hidSendVibrationValues(n->handles[slot], values, n->handle_count[slot]));
}
static void nx_free(void *u) {
    NXInput *n = u;
    for (int i = 0; i < 4; i++)
        nx_stop(n, i);
    z_free(n);
}
bool z_input_backend_libnx(ZInputBackend *out) {
    if (!out)
        return false;
    *out = (ZInputBackend){z_alloc(sizeof(NXInput)), nx_init, nx_poll, nx_rumble, nx_free};
    return true;
}
#else
bool z_input_backend_libnx(ZInputBackend *out) {
    (void)out;
    return false;
}
#endif
