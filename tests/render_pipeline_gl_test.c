/* Real OpenGL regression: shader compilation, linear HDR alpha blending,
 * HDR bloom, depth transfer, offset viewport, resize and many-light overflow. */
#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures, errors;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while (0)
static void logger(ZLogLevel level,const char *message,void *user) {
    if(level==Z_LOG_ERROR) { errors++; fprintf(stderr,"Engine error: %s\n",message); }
}
static float mapped(float c) { c=(c*(2.51f*c+0.03f))/(c*(2.43f*c+0.59f)+0.14f); return powf(z_clamp(c,0,1),1/2.2f)*255; }
static void pixel(int x,int y,unsigned char p[4]) { glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p); }
int main(void) {
    z_log_set_callback(logger,NULL);
    ZWindow *window=z_window_create("Render pipeline regression",128,128);
    if(!window) return 77;
    CHECK(z_renderer_init());
    GLint window_depth = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, 0x1801 /* GL_DEPTH */,
        0x8216 /* GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE */, &window_depth);
    CHECK(window_depth >= 24);
    ZRenderTarget target={0}; z_rt_set_depth(&target,true); CHECK(z_rt_create(&target,128,128));
    ZScene s; z_scene_init(&s,"pipeline");
    ZEntity red=z_entity_create(&s,"HDR red",0); ZEntityData *d=z_entity_get(&s,red);
    z_entity_add_mesh(d,"primitive:cube"); d->mesh.unlit=true; d->mesh.color=(ZColor){0,0,0,1}; d->mesh.emissive=(ZColor){4,0,0,1};
    ZRenderView3D v={0}; v.eye=z_v3(0,0,3); v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0));
    v.proj=z_mat4_perspective(60*Z_DEG2RAD,1,0.1f,100); v.clear=(ZColor){0,0,0,1};
    z_rt_bind(&target,128,128); glViewport(32,32,64,64); glScissor(0,0,1,1); glEnable(GL_SCISSOR_TEST);
    z_render3d_scene(&s,&v,64,64);
    CHECK(glIsEnabled(GL_SCISSOR_TEST)); glDisable(GL_SCISSOR_TEST);
    GLint viewport[4]; glGetIntegerv(GL_VIEWPORT,viewport); CHECK(viewport[0]==32 && viewport[2]==64);
    unsigned char p[4]; pixel(64,64,p); CHECK(abs((int)p[0]-(int)mapped(4))<=2 && p[1]==0 && p[2]==0);
    float depth=1; glReadPixels(64,64,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth); CHECK(depth<1 && depth>0);
    CHECK(z_render3d_stats().passes==9); CHECK(glGetError()==0);
    ZEntity blue=z_entity_create(&s,"transparent HDR blue",0); d=z_entity_get(&s,blue);
    z_entity_add_mesh(d,"primitive:cube"); d->transform.z=1; d->mesh.unlit=true;
    d->mesh.color=(ZColor){0,0,0,0.5f}; d->mesh.emissive=(ZColor){0,0,4,1};
    z_render3d_scene(&s,&v,64,64); pixel(64,64,p);
    CHECK(abs((int)p[0]-(int)mapped(2))<=2 && abs((int)p[2]-(int)mapped(2))<=2);
    /* Remove transparent geometry; bloom must spread energy beyond red silhouette. */
    z_entity_get(&s,blue)->mesh.color.a=0;
    z_render3d_scene(&s,&v,64,64); unsigned char before[4]; pixel(78,64,before);
    v.bloom_intensity=1; v.bloom_threshold=1;
    z_render3d_scene(&s,&v,64,64); pixel(78,64,p); CHECK(p[0]>before[0]+5); CHECK(z_render3d_stats().passes==11);
    v.bloom_intensity=0;
    ZEntity ninth = Z_NULL_ENTITY;
    for(int i=0;i<257;i++) { ZEntity light=z_entity_create(&s,"point",0); d=z_entity_get(&s,light); z_entity_add_light(d,Z_LIGHT_POINT); d->transform.z=1; d->light.radius=5; d->light.intensity = i==8 ? 5 : 0; if (i==8) ninth=light; }
    z_rt_bind(&target,128,128); z_render3d_scene(&s,&v,128,128);
    CHECK(z_render3d_stats().lights==256 && z_render3d_stats().dropped_lights==1);
    CHECK(z_render3d_stats().max_lights_per_tile==256);
    d=z_entity_get(&s,red); d->mesh.unlit=false; d->mesh.color=(ZColor){1,1,1,1}; d->mesh.emissive=(ZColor){0,0,0,0};
    z_render3d_scene(&s,&v,128,128); pixel(64,64,p);
    CHECK(p[0]>30 && p[1]>30 && p[2]>30); /* Ninth light is evaluated in the material shader. */
    z_entity_get(&s,ninth)->light.intensity=0;
    z_render3d_scene(&s,&v,128,128); pixel(64,64,p); CHECK(p[0]<3 && p[1]<3 && p[2]<3);
    /* Both shadow implementations execute, including on resized surface storage. */
    z_entity_get(&s,ninth)->light.shadows=true;
    ZEntity sun=z_entity_create(&s,"sun",0); d=z_entity_get(&s,sun); z_entity_add_light(d,Z_LIGHT_DIRECTIONAL); d->light.shadows=true;
    /* Free a slot so sun participates rather than being dropped by capacity. */
    int converted=0;
    for(int i=0;i<s.count && converted<2;i++) if(s.slots[i].alive && (s.slots[i].mask & Z_COMP_LIGHT) && z_entity_handle(&s.slots[i],i)!=ninth && z_entity_handle(&s.slots[i],i)!=sun) { s.slots[i].light.type=Z_LIGHT_GLOBAL; converted++; }
    z_render3d_scene(&s,&v,128,128);
    CHECK(glGetError()==0); CHECK(errors==0);
    z_rt_bind(NULL,128,128); v.sky=true; v.default_light=true;
    z_render3d_scene(&s,&v,128,128); CHECK(glGetError()==0);
    /* Camera FX wrapper delegates 3D bloom to HDR and retains colour grading. */
    ZEntity cam=z_entity_create(&s,"camera",0); d=z_entity_get(&s,cam); d->mask |= Z_COMP_CAMERA;
    z_camera_defaults(&d->camera); d->camera.perspective=true; d->transform.z=3;
    z_postfx_defaults(&d->camera.fx); d->camera.fx.enabled=true; d->camera.fx.bloom=true;
    z_rt_bind(&target,128,128); z_scene_render_final(&s,cam,128,128);
    CHECK(z_render3d_stats().passes==11); CHECK(glGetError()==0); CHECK(errors==0);
    /* Diagnostic policies are view local and work through the same render graph.
     * Verify the actual pixels and absence of expensive shadow/temporal passes. */
    ZScene diagnostic;z_scene_init(&diagnostic,"Diagnostic views");diagnostic.lighting3d.environment_intensity=0;
    ZEntity mesh=z_entity_create(&diagnostic,"Cost cube",0);ZEntityData *cost=z_entity_get(&diagnostic,mesh);
    z_entity_add_mesh(cost,"primitive:cube");cost->mesh.color=(ZColor){.8f,.1f,.05f,1};
    ZMeshRenderer original=cost->mesh;ZRenderPipelineSettings policy=diagnostic.render_settings;
    ZRenderPipeline preview;z_render_pipeline_init(&preview);preview.settings.shadows=preview.settings.ssao=preview.settings.bloom=false;preview.settings.post.aa=Z_AA_NONE;
    ZRenderView3D debug=v;debug.pipeline=&preview;debug.sky=debug.default_light=false;debug.history_id=0;
    for(int mode=1;mode<=3;++mode){debug.debug_view=mode;z_rt_bind(&target,128,128);z_render3d_scene(&diagnostic,&debug,128,128);pixel(64,64,p);
        CHECK(p[3]>250);if(mode==1)CHECK(p[0]>p[1]+20);if(mode==2)CHECK(p[2]>p[0]+20);if(mode==3)CHECK(p[1]>p[0]+20);
        CHECK(z_render3d_stats().shadow_maps==0&&!z_render3d_stats().temporal_history_used);CHECK(glGetError()==0);
    }
    debug.debug_view=0;z_render3d_scene(&diagnostic,&debug,128,128);pixel(64,64,p);CHECK(p[0]<5&&p[1]<5&&p[2]<5);
    CHECK(!memcmp(&cost->mesh,&original,sizeof original));CHECK(!memcmp(&diagnostic.render_settings,&policy,sizeof policy));z_scene_free(&diagnostic);
    /* Zero dimensions leave the caller target and viewport intact. */
    z_render3d_scene(&s,&v,0,0); glGetIntegerv(GL_VIEWPORT,viewport); CHECK(viewport[2]==128);
    z_scene_free(&s); z_rt_destroy(&target); z_postfx_shutdown(); z_render3d_shutdown(); z_renderer_shutdown(); z_window_destroy(window);
    printf("Render pipeline GL tests: %d failures\n",failures); return failures?1:0;
}
