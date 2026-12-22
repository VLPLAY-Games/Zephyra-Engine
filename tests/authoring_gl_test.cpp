#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <cassert>
#include <cstdio>
int main() {
    ZWindow *w = z_window_create("Animation authoring render", 160, 160);
    if (!w)
        return 77;
    assert(z_renderer_init());
    ZModel *m = z_model_authoring_new();
    assert(m && z_model_export_gltf(m, "authoring-render.gltf"));
    z_model_free(m);
    ZScene s;
    z_scene_init(&s, "Rig");
    auto e = z_entity_create(&s, "Skinned", 0);
    z_entity_add_mesh(z_entity_get(&s, e), "authoring-render.gltf");
    ZRenderTarget target{};
    z_rt_set_depth(&target, true);
    assert(z_rt_create(&target, 160, 160));
    ZRenderView3D v{};
    v.eye = z_v3(0, 1, 4);
    v.view = z_mat4_look_at(v.eye, z_v3(0, .5f, 0), z_v3(0, 1, 0));
    v.proj = z_mat4_perspective(60 * Z_DEG2RAD, 1, .1f, 100);
    v.default_light = true;
    v.clear = {0, 0, 0, 1};
    for (int mode = 0; mode < 4; mode++) {
        assert(z_runtime_render_set(&s, "aa", (float)mode));
        z_rt_bind(&target, 160, 160);
        z_render3d_scene(&s, &v, 160, 160);
        assert(z_render3d_stats().mesh_draw_calls > 0);
        unsigned char pixel[4];
        glReadPixels(80, 80, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        assert(pixel[0] + pixel[1] + pixel[2] > 15);
        assert(glGetError() == 0);
    }
    z_debug_capture(true,false);
    for(int frame=0;frame<10;frame++){z_rt_bind(&target,160,160);z_render3d_scene(&s,&v,160,160);glFlush();}
    auto *capture=z_debug_frame();assert(capture->graph.pass_count>0&&capture->graph.resource_count>0&&capture->draw_count>0);
    int frozen_draws=capture->draw_count;z_debug_capture(true,true);z_render3d_scene(&s,&v,160,160);assert(z_debug_frame()->draw_count==frozen_draws);assert(glGetError()==0);
    z_debug_capture(false,false);
    z_rt_resize(&target, 128, 96);
    z_rt_bind(&target, 128, 96);
    v.proj = z_mat4_perspective(60 * Z_DEG2RAD, 128.f / 96, .1f, 100);
    z_render3d_scene(&s, &v, 128, 96);
    assert(glGetError() == 0);
    z_rt_bind(nullptr, 160, 160);
    z_rt_destroy(&target);
    z_scene_free(&s);
    z_debug_shutdown();
    z_render3d_shutdown();
    z_model_cache_clear();
    z_mesh_cache_clear();
    z_renderer_shutdown();
    z_window_destroy(w);
    puts("Authored glTF renders; AA transitions and target resize passed");
}
