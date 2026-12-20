/* Exercise the actual SDL adapter using SDL virtual gamepads, without hardware. */
#include "zephyra/zephyra.h"
#include <dlfcn.h>
#include <stdio.h>
static int failures;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            printf("FAIL %d: %s\n", __LINE__, #x);                                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)
int main(void) {
    void *lib = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib)
        return 77;
    int (*init)(unsigned) = dlsym(lib, "SDL_InitSubSystem");
    void (*quit)(unsigned) = dlsym(lib, "SDL_QuitSubSystem");
    int (*attach)(int, int, int, int) = dlsym(lib, "SDL_JoystickAttachVirtual");
    int (*detach)(int) = dlsym(lib, "SDL_JoystickDetachVirtual");
    void *(*open_pad)(int) = dlsym(lib, "SDL_JoystickOpen");
    void (*close_pad)(void *) = dlsym(lib, "SDL_JoystickClose");
    int (*axis)(void *, int, short) = dlsym(lib, "SDL_JoystickSetVirtualAxis");
    int (*button)(void *, int, unsigned char) = dlsym(lib, "SDL_JoystickSetVirtualButton");
    if (!init || !quit || !attach || !detach || !open_pad || !close_pad || !axis || !button) {
        dlclose(lib);
        return 77;
    }
    CHECK(init(0x2000u) == 0);
    int index = attach(1, 6, 15, 0);
    CHECK(index >= 0);
    void *pad = open_pad(index);
    CHECK(pad);
    ZInputSystem s;
    CHECK(z_input_system_init(&s, NULL));
    z_input_system_update(&s);
    const ZInputDevice *dev = z_input_player_device(&s, 0);
    CHECK(dev && dev->added && dev->guid[0]);
    uint64_t first = dev ? dev->id : 0;
    CHECK(button(pad, 0, 1) == 0);
    CHECK(axis(pad, 0, 24575) == 0);
    CHECK(axis(pad, 1, -16384) == 0);
    z_input_system_update(&s);
    dev = z_input_player_device(&s, 0);
    CHECK(dev && !dev->added && dev->button[Z_PAD_A] && dev->axis[Z_PAD_LX] > .6f && dev->axis[Z_PAD_LY] > .4f);
    ZInputMap m;
    z_input_map_init(&m, NULL);
    z_input_map_attach(&m, &s, 0);
    z_input_action_bind(z_input_action_add(&m, "Jump"), Z_BIND_PAD_BUTTON, Z_PAD_A);
    z_input_map_update(&m);
    CHECK(z_input_pressed(&m, "Jump"));
    close_pad(pad);
    CHECK(detach(index) == 0);
    z_input_system_update(&s);
    z_input_map_update(&m);
    CHECK(!z_input_player_device(&s, 0) && s.devices[0].removed && z_input_released(&m, "Jump"));
    index = attach(1, 6, 15, 0);
    CHECK(index >= 0);
    z_input_system_update(&s);
    dev = z_input_player_device(&s, 0);
    CHECK(dev && dev->added && dev->id != first);
    CHECK(detach(index) == 0);
    z_input_system_update(&s);
    z_input_map_free(&m);
    z_input_system_free(&s);
    quit(0x2000u);
    dlclose(lib);
    printf("SDL adapter: %d failures\n", failures);
    return failures ? 1 : 0;
}
