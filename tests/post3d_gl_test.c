#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures,errors;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
static void logger(ZLogLevel l,const char *m,void *u){if(l==Z_LOG_ERROR){errors++;fprintf(stderr,"%s\n",m);}}
static unsigned char a[128*128*4],b[128*128*4];
static void render(ZScene *s,ZRenderView3D *v,unsigned char *pixels){z_render3d_scene(s,v,128,128);glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,pixels);CHECK(glGetError()==0);}
static long difference(void){long sum=0;for(int i=0;i<128*128*4;i++)sum+=abs(a[i]-b[i]);return sum;}
static float captured_motion[4];
static void read_motion(const ZRenderPipelineContext *c,void *user) {
 glBindFramebuffer(GL_READ_FRAMEBUFFER,c->hdr_fbo);glReadBuffer(GL_COLOR_ATTACHMENT2);
 glReadPixels(64,64,1,1,GL_RGBA,GL_FLOAT,captured_motion);glReadBuffer(GL_COLOR_ATTACHMENT0);
}
static void make_skin(void) {
 float pos[12]={-.5f,-.5f,0,.5f,-.5f,0,.5f,.5f,0,-.5f,.5f,0};
 float normal[12]={0,0,1,0,0,1,0,0,1,0,0,1},uv[8]={0,0,1,0,1,1,0,1};
 unsigned char joints[16]={0};float weights[16]={1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0};
 unsigned short indices[6]={0,1,2,0,2,3};ZMat4 inverse=z_mat4_identity();float times[2]={0,1},values[6]={0,0,0,1,0,0};
 FILE *f=fopen("post3d-skin.bin","wb");fwrite(pos,1,sizeof pos,f);fwrite(normal,1,sizeof normal,f);fwrite(uv,1,sizeof uv,f);fwrite(joints,1,sizeof joints,f);fwrite(weights,1,sizeof weights,f);fwrite(indices,1,sizeof indices,f);fwrite(inverse.m,1,sizeof inverse,f);fwrite(times,1,sizeof times,f);fwrite(values,1,sizeof values,f);fclose(f);
 f=fopen("post3d-skin.gltf","wb");fputs(
 "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"uri\":\"post3d-skin.bin\",\"byteLength\":316}],"
 "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":96,\"byteLength\":32},{\"buffer\":0,\"byteOffset\":128,\"byteLength\":16},{\"buffer\":0,\"byteOffset\":144,\"byteLength\":64},{\"buffer\":0,\"byteOffset\":208,\"byteLength\":12},{\"buffer\":0,\"byteOffset\":220,\"byteLength\":64},{\"buffer\":0,\"byteOffset\":284,\"byteLength\":8},{\"buffer\":0,\"byteOffset\":292,\"byteLength\":24}],"
 "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},{\"bufferView\":3,\"componentType\":5121,\"count\":4,\"type\":\"VEC4\"},{\"bufferView\":4,\"componentType\":5126,\"count\":4,\"type\":\"VEC4\"},{\"bufferView\":5,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},{\"bufferView\":6,\"componentType\":5126,\"count\":1,\"type\":\"MAT4\"},{\"bufferView\":7,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},{\"bufferView\":8,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}],"
 "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2,\"JOINTS_0\":3,\"WEIGHTS_0\":4},\"indices\":5}]}],\"nodes\":[{\"mesh\":0,\"skin\":0},{}],\"skins\":[{\"joints\":[1],\"inverseBindMatrices\":6}],"
 "\"animations\":[{\"name\":\"move\",\"samplers\":[{\"input\":7,\"output\":8}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"translation\"}}]}]}",f);fclose(f);
}
int main(void){
 z_log_set_callback(logger,NULL);ZWindow *w=z_window_create("Post3D regression",128,128);if(!w)return 77;CHECK(z_renderer_init());
 ZRenderTarget target={0};z_rt_set_depth(&target,true);CHECK(z_rt_create(&target,128,128));z_rt_bind(&target,128,128);
 ZScene s;z_scene_init(&s,"post");s.lighting3d.ssao=false;
 ZRenderPipeline p;z_render_pipeline_init(&p);p.settings.shadows=false;
 ZRenderView3D v={0};v.pipeline=&p;v.history_id=42;v.eye=z_v3(0,0,3);v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0));v.proj=z_mat4_perspective(60*Z_DEG2RAD,1,.1f,100);v.clear=(ZColor){0,0,0,1};
 ZEntity cube=z_entity_create(&s,"red",0);ZEntityData *d=z_entity_get(&s,cube);z_entity_add_mesh(d,"primitive:cube");d->mesh.unlit=true;d->mesh.color=(ZColor){1,0,0,1};d->transform.rotation=17;
 render(&s,&v,a);CHECK(a[(64*128+64)*4]>220);
 p.settings.post.aa=Z_AA_FXAA;render(&s,&v,b);CHECK(difference()>100);
 p.settings.post.aa=Z_AA_MSAA;p.settings.post.msaa_samples=4;render(&s,&v,b);CHECK(z_render3d_stats().msaa_samples>=2);CHECK(difference()>100);CHECK(b[(64*128+64)*4]>220);
 p.settings.post.aa=Z_AA_TAA;v.reset_history=true;render(&s,&v,b);CHECK(!z_render3d_stats().temporal_history_used);
 v.reset_history=false;render(&s,&v,b);CHECK(z_render3d_stats().temporal_history_used);
 v.history_id=43;render(&s,&v,b);CHECK(!z_render3d_stats().temporal_history_used);v.history_id=42;
 p.settings.post.aa=Z_AA_NONE;p.settings.post.fog=true;p.settings.post.fog_density=0;render(&s,&v,b);CHECK(difference()<100);
 p.settings.post.fog_density=.5f;render(&s,&v,b);CHECK(b[(64*128+64)*4]<a[(64*128+64)*4]-20);CHECK(b[(64*128+64)*4+1]>15);
 p.settings.post.fog=false;p.settings.post.dof=true;p.settings.post.focus_distance=20;p.settings.post.aperture=16;render(&s,&v,b);CHECK(difference()>1000);
 p.settings.post.dof=false;p.settings.post.motion_blur=true;render(&s,&v,b);z_entity_get(&s,cube)->transform.position.x=.4f;render(&s,&v,b);
 p.settings.post.motion_blur=false;render(&s,&v,a);CHECK(difference()>1000);
 // CUBE channel order and grading after tone mapping: red -> blue.
 FILE *file=fopen("post3d-gl.cube","wb");fprintf(file,"LUT_3D_SIZE 2\n");for(int blue=0;blue<2;blue++)for(int green=0;green<2;green++)for(int red=0;red<2;red++)fprintf(file,"%d %d %d\n",blue,green,red);fclose(file);
 snprintf(p.settings.post.lut,sizeof p.settings.post.lut,"post3d-gl.cube");render(&s,&v,b);CHECK(b[(64*128+64)*4]<3&&b[(64*128+64)*4+2]>220);p.settings.post.lut[0]=0;remove("post3d-gl.cube");
 // Screen-space reflection ray intersection on a smooth floor.
 z_entity_get(&s,cube)->transform.position.x=0;z_entity_get(&s,cube)->transform.position.y=.4f;
 ZEntity floor=z_entity_create(&s,"mirror",0);d=z_entity_get(&s,floor);z_entity_add_mesh(d,"primitive:plane");d->mesh.unlit=true;d->mesh.color=(ZColor){.05f,.05f,.05f,1};d->mesh.metallic=1;d->mesh.roughness=.04f;d->transform.position.y=-.6f;d->transform.scale=(ZVec2){8,8};d->transform.scale_z=8;
 v.eye=z_v3(0,2,5);v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0));render(&s,&v,a);p.settings.post.ssr=true;p.settings.post.ssr_strength=1;render(&s,&v,b);CHECK(difference()>100);
 p.settings.post.aa=Z_AA_MSAA;p.settings.post.fog=true;p.settings.post.motion_blur=true;p.settings.post.dof=true;render(&s,&v,b);CHECK(z_render3d_stats().post_passes==4);
 // Previous-time vertex deformation and previous skin pose must produce real velocity.
 z_entity_get(&s,floor)->active=false;z_entity_get(&s,cube)->active=false;
 p.settings.post.aa=Z_AA_NONE;p.settings.post.fog=p.settings.post.dof=p.settings.post.ssr=false;
 p.settings.post.motion_blur=true;v.eye=z_v3(0,0,3);v.view=z_mat4_look_at(v.eye,z_v3(0,0,0),z_v3(0,1,0));
 ZRenderPipelinePass capture={0};snprintf(capture.name,sizeof capture.name,"inspect motion");capture.stage=Z_RENDER_AFTER_OPAQUE;capture.reads=Z_RENDER_HDR;capture.execute=read_motion;CHECK(z_render_pipeline_add(&p,&capture));
 ZMaterial material;z_material_defaults(&material);material.shader_kind=Z_MATERIAL_GLSL;snprintf(material.shader,sizeof material.shader,"post3d-motion.glsl");material.unlit=true;
 FILE *shader=fopen("post3d-motion.glsl","wb");fputs("void zMaterialVertex(inout vec3 p,inout vec3 n,vec2 uv){p.x+=uZMTime;}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){}\n",shader);fclose(shader);
 CHECK(z_material_save(&material,"post3d-motion.zmat"));ZEntity hook=z_entity_create(&s,"moving hook",0);d=z_entity_get(&s,hook);z_entity_add_mesh(d,"primitive:quad");snprintf(d->mesh.material,sizeof d->mesh.material,"post3d-motion.zmat");
 v.time=0;v.reset_history=true;render(&s,&v,b);v.reset_history=false;v.time=.2f;render(&s,&v,b);CHECK(captured_motion[0]>.04f&&captured_motion[0]<.08f);
 z_entity_get(&s,hook)->active=false;make_skin();ZEntity skin=z_entity_create(&s,"skin",0);d=z_entity_get(&s,skin);z_entity_add_mesh(d,"post3d-skin.gltf");snprintf(d->mesh.anim,sizeof d->mesh.anim,"move");d->mesh.unlit=true;d->mesh.anim_time=0;
 v.reset_history=true;render(&s,&v,b);v.reset_history=false;z_entity_get(&s,skin)->mesh.anim_time=.2f;render(&s,&v,b);CHECK(captured_motion[0]>.04f&&captured_motion[0]<.08f);
 remove("post3d-motion.glsl");remove("post3d-motion.zmat");remove("post3d-skin.gltf");remove("post3d-skin.bin");
 // No depth prepass, resized targets and a cut must remain valid with postprocessing.
 p.pass_count=0;p.settings.depth_prepass=false;p.settings.post.aa=Z_AA_TAA;v.reset_history=true;render(&s,&v,b);
 z_render3d_reload_postfx();v.reset_history=false;render(&s,&v,b);CHECK(!z_render3d_stats().temporal_history_used);
 glViewport(16,16,96,96);z_render3d_scene(&s,&v,96,96);CHECK(!z_render3d_stats().temporal_history_used);CHECK(glGetError()==0);
 CHECK(errors==0);z_scene_free(&s);z_render3d_shutdown();z_model_cache_clear();z_rt_destroy(&target);z_renderer_shutdown();z_window_destroy(w);
 printf("Post3D GL: %d failures\n",failures);return failures?1:0;
}
