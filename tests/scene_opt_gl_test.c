#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
static void finish(const ZRenderPipelineContext *c,void *u){glFinish();} /* Tests only: deterministic query completion. */
static unsigned char image[128*128*4],reference[128*128*4];
static void render(ZScene *s,ZRenderView3D *v){z_render3d_scene(s,v,128,128);glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,image);CHECK(glGetError()==0);}
static void texture(const char *path,int size){
 FILE *f=fopen(path,"wb");unsigned char header[18]={0};header[2]=2;header[12]=size&255;header[13]=size>>8;header[14]=size&255;header[15]=size>>8;header[16]=32;header[17]=8;fwrite(header,1,18,f);
 for(int y=0;y<size;y++)for(int x=0;x<size;x++){unsigned char p[4]={0,0,255,(x<size/4||x>=size*3/4||y<size/4)?0:255};fwrite(p,1,4,f);}fclose(f);
}
static void big_texture(const char *path) {
 FILE *f=fopen(path,"wb");unsigned char header[18]={0};header[2]=10;header[13]=header[15]=8;header[16]=32;header[17]=8;fwrite(header,1,18,f);
 const unsigned char run[5]={255,0,0,255,255};for(int i=0;i<2048*2048/128;i++)fwrite(run,1,5,f);fclose(f);
}
int main(void){
 ZWindow *window=z_window_create("Scene optimization regression",128,128);if(!window)return 77;CHECK(z_renderer_init());
 ZRenderTarget target={0};z_rt_set_depth(&target,true);CHECK(z_rt_create(&target,128,128));z_rt_bind(&target,128,128);
 ZScene s;z_scene_init(&s,"culling");s.lighting3d.ssao=false;ZRenderPipeline p;z_render_pipeline_init(&p);p.settings.shadows=false;
 ZRenderView3D v={0};v.pipeline=&p;v.eye=z_v3(0,0,5);v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0));v.proj=z_mat4_perspective(60*Z_DEG2RAD,1,.1f,100);v.clear=(ZColor){0,0,0,1};v.history_id=18;
 ZEntity front=z_entity_create(&s,"front",0);ZEntityData *d=z_entity_get(&s,front);z_entity_add_mesh(d,"primitive:cube");d->mesh.unlit=true;d->mesh.color=(ZColor){0,1,0,1};d->transform.scale=z_v2(3,3);d->transform.scale_z=1;
 ZEntity back=z_entity_create(&s,"back",0);d=z_entity_get(&s,back);z_entity_add_mesh(d,"primitive:cube");d->mesh.unlit=true;d->mesh.color=(ZColor){1,0,0,1};d->transform.z=-3;
 ZEntity outside=z_entity_create(&s,"outside",0);d=z_entity_get(&s,outside);z_entity_add_mesh(d,"primitive:cube");d->transform.position.x=100;
 render(&s,&v);CHECK(z_render3d_stats().frustum_culled==1);memcpy(reference,image,sizeof image);
 z_entity_get(&s,back)->mesh.optimization.occlusion=true;
 ZRenderPipelinePass barrier={0};snprintf(barrier.name,sizeof barrier.name,"test completion");barrier.stage=Z_RENDER_AFTER_DEPTH;barrier.reads=Z_RENDER_DEPTH;barrier.execute=finish;CHECK(z_render_pipeline_add(&p,&barrier));
 render(&s,&v);CHECK(z_render3d_stats().occlusion_queries==1);CHECK(z_render3d_stats().occlusion_culled==1);CHECK(!memcmp(reference,image,sizeof image));
 p.settings.post.aa=Z_AA_MSAA;p.settings.post.msaa_samples=4;render(&s,&v);CHECK(z_render3d_stats().occlusion_culled==1);p.settings.post.aa=Z_AA_NONE;
 v.wireframe=true;render(&s,&v);CHECK(z_render3d_stats().occlusion_queries==0);v.wireframe=false;
 p.passes[0].writes=Z_RENDER_DEPTH;render(&s,&v);CHECK(z_render3d_stats().occlusion_queries==0);p.passes[0].writes=0;
 // No stale-query reuse: moving the occludee into the clear must reveal it immediately.
 z_entity_get(&s,back)->transform.position.x=3;render(&s,&v);CHECK(z_render3d_stats().occlusion_culled==0);
 p.settings.depth_prepass=false;render(&s,&v);CHECK(z_render3d_stats().occlusion_queries==0);p.settings.depth_prepass=true;
 // Distance culling, orthographic and explicit opt-out.
 d=z_entity_get(&s,outside);d->mesh.optimization.disable_frustum=true;d->mesh.optimization.max_distance=20;render(&s,&v);CHECK(z_render3d_stats().distance_culled==1);
 d->mesh.optimization.max_distance=0;render(&s,&v);CHECK(z_render3d_stats().frustum_culled==0);
 d->mesh.optimization.disable_frustum=false;v.proj=z_mat4_ortho(-5,5,-5,5,.1f,100);render(&s,&v);CHECK(z_render3d_stats().frustum_culled==1);v.proj=z_mat4_perspective(60*Z_DEG2RAD,1,.1f,100);
 z_entity_get(&s,front)->active=false;z_entity_get(&s,outside)->active=false;d=z_entity_get(&s,back);d->transform.position.x=0;d->transform.z=0;
 snprintf(d->mesh.optimization.lod_mesh[0],256,"primitive:sphere");d->mesh.optimization.lod_distance[0]=4;render(&s,&v);CHECK(z_render3d_stats().lod_items==1);
 texture("scene-opt-impostor.tga",16);snprintf(d->mesh.optimization.impostor,256,"scene-opt-impostor.tga");d->mesh.optimization.impostor_distance=4;d->mesh.optimization.impostor_width=2;d->mesh.optimization.impostor_height=2;
 render(&s,&v);CHECK(z_render3d_stats().impostors==1);CHECK(image[(64*128+64)*4]>200);CHECK(image[(64*128+45)*4]<5);CHECK(image[(48*128+64)*4]<5);CHECK(image[(80*128+64)*4]>200); // RGBA cutout leaves background, not an opaque rectangle.
 // Instanced vegetation is culled / LOD-selected per instance, including temporal views.
 memset(&d->mesh.optimization,0,sizeof d->mesh.optimization);d->mesh.optimization.vegetation_count=200;d->mesh.optimization.vegetation_area=z_v2(2,2);d->mesh.optimization.vegetation_scale_min=.1f;d->mesh.optimization.vegetation_scale_max=.2f;
 p.settings.depth_prepass=false;render(&s,&v);CHECK(z_render3d_stats().vegetation_items==200);CHECK(z_render3d_stats().instances==200);CHECK(z_render3d_stats().instance_draw_calls==1);
 p.settings.post.aa=Z_AA_TAA;render(&s,&v);render(&s,&v);CHECK(z_render3d_stats().instances==200);CHECK(z_render3d_stats().temporal_history_used);
 // Streamed textures: worker decode, projected resolution, stable fallback/residency,
 // two-step downgrade hysteresis, failures and LRU budget enforced on real GL.
 texture("scene-opt-stream.tga",1024);z_texture_stream_clear();z_texture_stream_budget(32*1024*1024);
 z_texture_stream_begin();CHECK(z_texture_stream_request("scene-opt-stream.tga",128)==NULL);
 const ZTexture *stream=NULL;double deadline=z_time_now()+10;
 while(!stream&&z_time_now()<deadline){z_sleep_ms(5);z_texture_stream_begin();stream=z_texture_stream_request("scene-opt-stream.tga",128);}
 CHECK(stream&&stream->width==128);CHECK(z_texture_stream_stats().resident_bytes>0);
 deadline=z_time_now()+10;while(stream&&stream->width!=1024&&z_time_now()<deadline){z_texture_stream_request("scene-opt-stream.tga",1024);z_sleep_ms(5);z_texture_stream_begin();stream=z_texture_stream_request("scene-opt-stream.tga",1024);}
 CHECK(stream&&stream->width==1024);
 deadline=z_time_now()+10;while(stream&&stream->width!=128&&z_time_now()<deadline){z_sleep_ms(5);z_texture_stream_begin();stream=z_texture_stream_request("scene-opt-stream.tga",128);}
 CHECK(stream&&stream->width==128);
 z_texture_stream_request("scene-opt-missing.tga",128);deadline=z_time_now()+5;while(!z_texture_stream_stats().failed&&z_time_now()<deadline){z_sleep_ms(5);z_texture_stream_begin();}CHECK(z_texture_stream_stats().failed==1);
 CHECK(z_texture_stream_stats().resident_bytes<=z_texture_stream_stats().budget_bytes);
 int evictions=0;
 for(int asset=0;asset<3;asset++) {
     char path[64];snprintf(path,sizeof path,"scene-opt-budget-%d.tga",asset);big_texture(path);
     stream=NULL;deadline=z_time_now()+10;
     while(!stream&&z_time_now()<deadline){z_texture_stream_begin();evictions+=z_texture_stream_stats().evictions;stream=z_texture_stream_request(path,2048);if(!stream)z_sleep_ms(5);}
     CHECK(stream&&stream->width==2048);CHECK(z_texture_stream_stats().resident_bytes<=z_texture_stream_stats().budget_bytes);
     remove(path);
 }
 CHECK(evictions>=2);

 // Integration: the renderer requests and binds a streamed material texture.
 d=z_entity_get(&s,back);memset(&d->mesh.optimization,0,sizeof d->mesh.optimization);d->mesh.optimization.stream_textures=true;snprintf(d->mesh.texture,256,"scene-opt-stream.tga");p.settings.post.aa=Z_AA_NONE;
 deadline=z_time_now()+10;do{render(&s,&v);if(z_texture_stream_request("scene-opt-stream.tga",128))break;z_sleep_ms(5);}while(z_time_now()<deadline);CHECK(image[(64*128+64)*4]>200);CHECK(glGetError()==0);
 remove("scene-opt-stream.tga");remove("scene-opt-impostor.tga");z_scene_free(&s);z_render3d_shutdown();z_rt_destroy(&target);z_renderer_shutdown();z_window_destroy(window);
 printf("Scene optimization GL: %d failures\n",failures);return failures?1:0;
}
