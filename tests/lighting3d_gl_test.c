#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures,errors;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while(0)
static void logger(ZLogLevel level,const char *message,void *user) { if(level==Z_LOG_ERROR) { errors++; fprintf(stderr,"Engine: %s\n",message); } }
static int red(int x,int y) { unsigned char p[4]; glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p); return p[0]; }
static void render(ZScene *s,ZRenderView3D *v) { z_render3d_scene(s,v,128,128); CHECK(glGetError()==0); CHECK(errors==0); }
static ZEntity mesh(ZScene *s,const char *name,const char *path,ZVec3 position,ZVec3 scale) {
    ZEntity e=z_entity_create(s,name,0); ZEntityData *d=z_entity_get(s,e); z_entity_add_mesh(d,path); d->transform.position=(ZVec2){position.x,position.y}; d->transform.z=position.z;
    d->transform.scale=(ZVec2){scale.x,scale.y}; d->transform.scale_z=scale.z; d->mesh.roughness=1; return e;
}
static ZEntity light(ZScene *s,int type,ZVec3 position,float rotation) {
    ZEntity e=z_entity_create(s,"light",0); ZEntityData *d=z_entity_get(s,e); z_entity_add_light(d,(ZLightType)type);
    d->light.color=Z_COLOR_WHITE; d->light.intensity=2; d->light.radius=10; d->light.shadows=true;
    d->transform.position=(ZVec2){position.x,position.y}; d->transform.z=position.z; d->transform.rot_y=rotation; return e;
}
static void fixture(void) {
    FILE *f=fopen("lighting_gl.hdr","wb"); CHECK(f); if(!f) return;
    fputs("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 16 +X 32\n",f); unsigned char p[4]={128,128,128,131};
    for(int i=0;i<32*16;i++) fwrite(p,4,1,f); fclose(f);
}
int main(void) {
    z_log_set_callback(logger,NULL); ZWindow *window=z_window_create("Lighting regression",128,128); if(!window) return 77;
    CHECK(z_renderer_init()); ZRenderTarget target={0}; z_rt_set_depth(&target,true); CHECK(z_rt_create(&target,128,128)); z_rt_bind(&target,128,128);
    ZRenderView3D v={0}; v.eye=z_v3(0,0,5); v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0)); v.proj=z_mat4_perspective(60*Z_DEG2RAD,1,0.1f,100); v.clear=(ZColor){0,0,0,1};
    ZScene s; z_scene_init(&s,"lighting"); s.lighting3d.environment_intensity=0; s.lighting3d.ssao=false; s.lighting3d.shadow_resolution=512; s.lighting3d.shadow_distance=20;
    ZEntity receiver=mesh(&s,"receiver","primitive:quad",z_v3(0,0,0),z_v3(4,4,1));
    ZEntity blocker=mesh(&s,"blocker","primitive:cube",z_v3(0,0,1.5f),z_v3(0.5f,0.5f,0.5f));
    ZEntity sun=light(&s,Z_LIGHT_DIRECTIONAL,z_v3(0,0,0),30);
    render(&s,&v); int shadowed=red(44,64); CHECK(z_render3d_stats().shadow_maps==4 && z_render3d_stats().shadow_lights==1);
    z_entity_get(&s,sun)->light.shadows=false; render(&s,&v); int lit=red(44,64); CHECK(lit>shadowed+30);
    z_entity_get(&s,sun)->light.shadows=true;
    light(&s,Z_LIGHT_DIRECTIONAL,z_v3(0,0,0),-30); light(&s,Z_LIGHT_POINT,z_v3(-2,1,3),0); light(&s,Z_LIGHT_POINT,z_v3(2,1,3),0); light(&s,Z_LIGHT_SPOT,z_v3(0,2,3),0);
    render(&s,&v); CHECK(z_render3d_stats().shadow_lights==5 && z_render3d_stats().shadow_maps==21);
    for(int i=0;i<s.count;i++) if(s.slots[i].mask&Z_COMP_LIGHT) s.slots[i].active=false;
    z_entity_get(&s,blocker)->active=false;
    fixture(); snprintf(s.lighting3d.environment,256,"lighting_gl.hdr"); s.lighting3d.environment_intensity=1;
    render(&s,&v); CHECK(red(64,64)>200); /* SH diffuse from HDR environment. */
    ZEntityData *d=z_entity_get(&s,receiver); d->mesh.metallic=1; d->mesh.roughness=0.05f; render(&s,&v); CHECK(red(64,64)>200); /* GGX reflection + BRDF LUT. */
    d->mesh.metallic=0; d->mesh.roughness=1; s.lighting3d.environment_intensity=0;
    ZEntity probe=z_entity_create(&s,"probe",0); d=z_entity_get(&s,probe); z_entity_add_light_probe(d); d->light_probe.baked=true; d->light_probe.radius=20;
    d->light_probe.sh[0]=z_v3(3.5449077f,0,0); render(&s,&v); CHECK(red(64,64)>150 && z_render3d_stats().probes==1);
    d->active=false;
    /* Bake-only light is absent from runtime lists; a lightmap restores its irradiance. */
    ZEntity static_light=light(&s,Z_LIGHT_DIRECTIONAL,z_v3(0,0,0),0); z_entity_get(&s,static_light)->light.bake_only=true;
    ZLightingBakeOptions options; z_lighting_bake_defaults(&options); options.atlas_size=32; options.samples=16; options.bounce=false;
    CHECK(z_lighting_bake_lightmap(&s,receiver,"lighting_gl.zlm",&options)); render(&s,&v);
    CHECK(z_render3d_stats().lights==0 && z_render3d_stats().lightmapped_meshes==1); CHECK(red(64,64)>150);
    z_entity_get(&s,receiver)->transform.position.x=0.01f; render(&s,&v); CHECK(z_render3d_stats().lightmapped_meshes==0); CHECK(red(64,64)<3);
    z_entity_get(&s,receiver)->mesh.lightmap[0]=0; z_entity_get(&s,receiver)->transform.position.x=0;
    z_entity_get(&s,static_light)->active=false;
    /* SSAO affects indirect lighting: inspect the receiver beside the blocker. */
    s.lighting3d.environment_intensity=1; s.lighting3d.ssao_radius=1.5f; s.lighting3d.ssao_strength=2; z_entity_get(&s,blocker)->active=true; z_entity_get(&s,blocker)->transform.z=0.25f;
    render(&s,&v); unsigned char before[128*128*4]; glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,before);
    s.lighting3d.ssao=true; render(&s,&v); unsigned char after[128*128*4]; glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,after);
    int darker=0; for(int i=0;i<128*128;i++) if((int)before[i*4]-(int)after[i*4]>3) darker++;
    CHECK(darker>10);
    /* Capacity fallback remains deterministic and reports omitted shadow lights. */
    for(int i=0;i<8;i++) light(&s,Z_LIGHT_POINT,z_v3((float)i,2,3),0);
    render(&s,&v); CHECK(z_render3d_stats().shadow_maps<=32 && z_render3d_stats().dropped_shadow_lights>0);
    z_scene_free(&s); z_rt_destroy(&target); z_render3d_shutdown(); z_renderer_shutdown(); z_window_destroy(window);
    remove("lighting_gl.hdr"); remove("lighting_gl.zlm"); printf("Lighting 3D GL tests: %d failures\n",failures); return failures?1:0;
}
