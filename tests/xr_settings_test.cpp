#include "zephyra/xr_app.h"
#include "zephyra/audio.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>
#define CHECK(c)                                                                                                       \
    do {                                                                                                               \
        if (!(c)) {                                                                                                    \
            fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c);                                                            \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)
int main() {
    ZXrSettings s;
    z_xr_settings_defaults(&s);
    CHECK(z_xr_settings_validate(&s));
    s.enabled = s.stage = s.world_ui = true;
    s.origin = z_v3(3, 0, 4);
    s.render.post.aa = Z_AA_TAA;
    s.render.post.ssr = s.render.post.fog = s.render.post.dof = s.render.post.motion_blur = true;
    s.render.tone_mapping = Z_TONEMAP_LINEAR;
    s.render.static_batching = false;
    s.render.batch_limit = 37;
    strcpy(s.left_actions, "Assets/Left.zinput");
    CHECK(z_xr_settings_save(&s, "xr-settings-test.zxr"));
    ZXrSettings loaded;
    char error[512];
    CHECK(z_xr_settings_load(&loaded, "xr-settings-test.zxr", error, sizeof error));
    CHECK(loaded.enabled && loaded.world_ui && loaded.origin.x == 3 && loaded.render.post.aa == Z_AA_TAA &&
          loaded.render.post.ssr && loaded.render.post.motion_blur && loaded.render.batch_limit == 37 &&
          loaded.render.tone_mapping == Z_TONEMAP_LINEAR && !loaded.render.static_batching &&
          !strcmp(loaded.left_actions, s.left_actions));
    ZXrSettings before = loaded;
    const char *future = "{\"format\":\"ZXR\",\"version\":2,\"enabled\":true}";
    CHECK(z_write_file("xr-settings-future.zxr", future, strlen(future)));
    CHECK(!z_xr_settings_load(&loaded, "xr-settings-future.zxr", error, sizeof error));
    CHECK(!memcmp(&before, &loaded, sizeof loaded));
    s.near_z = -1;
    CHECK(!z_xr_settings_save(&s, "xr-invalid.zxr"));
    CHECK(!z_file_exists("xr-invalid.zxr"));
    s.near_z = .05f;
    s.origin.x = NAN;
    CHECK(!z_xr_settings_validate(&s));
    ZXrView v{};
    v.left = -.6f;
    v.right = .7f;
    v.up = .8f;
    v.down = -.7f;
    auto m = z_xr_projection(&v, .05f, 500);
    CHECK(m.m[0] > 0 && m.m[5] > 0 && m.m[11] == -1);
    CHECK(z_xr_projection(&v, 1, .5f).m[0] == 0);
    ZScene scene;
    z_scene_init(&scene, "Listener override");
    ZVec3 p, r, u;
    z_audio_listener_set(&scene, z_v3(1, 2, 3), z_v3(1, 0, 0), z_v3(0, 1, 0));
    CHECK(z_audio_listener_get(&scene, &p, &r, &u) && p.y == 2);
    z_audio_listener_set(nullptr, z_v3(0, 0, 0), r, u);
    CHECK(!z_audio_listener_get(&scene, &p, &r, &u));
    z_scene_free(&scene);
    std::filesystem::remove("xr-settings-test.zxr");
    std::filesystem::remove("xr-settings-future.zxr");
    puts("XR settings/version/transaction/listener/projection checks passed");
    return 0;
}
