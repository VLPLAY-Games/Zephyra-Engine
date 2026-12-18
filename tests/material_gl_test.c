#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures,errors;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while(0)
static void logger(ZLogLevel level,const char *message,void *user) { if(level==Z_LOG_ERROR) { errors++; fprintf(stderr,"Engine: %s\n",message); } }
static int red(int x,int y) { unsigned char p[4]; glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p); return p[0]; }
static void draw(ZScene *s,ZRenderView3D *v) { z_render3d_scene(s,v,128,128); CHECK(glGetError()==0); }
static ZEntity add(ZScene *s,const char *shape,float x,float y,float scale) {
    ZEntity e=z_entity_create(s,"mesh",0); ZEntityData *d=z_entity_get(s,e); z_entity_add_mesh(d,shape); d->mesh.unlit=true;
    d->transform.position=(ZVec2){x,y}; d->transform.scale=(ZVec2){scale,scale}; d->transform.scale_z=scale; return e;
}
static void custom_pass(const ZRenderPipelineContext *c,void *user) {
    int *counter=user; (*counter)++; CHECK(c->width==128&&c->hdr_color&&c->depth);
    if(*counter==1) {
        CHECK(c->scratch_fbo&&c->scratch_color);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,c->hdr_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,c->scratch_fbo);
        glBlitFramebuffer(0,0,128,128,0,0,128,128,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER,c->scratch_fbo); const float green[4]={0,1,0,1}; glClearBufferfv(0x1800,0,green);
    } else if(*counter==2) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,c->scratch_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,c->hdr_fbo);
        glBlitFramebuffer(0,0,128,128,0,0,128,128,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER,c->output_fbo); const float blue[4]={0,0,1,1}; glClearBufferfv(0x1800,0,blue);
    }
}
int main(void) {
    z_log_set_callback(logger,NULL); ZWindow *window=z_window_create("Material regression",128,128); if(!window) return 77;
    CHECK(z_renderer_init()); ZRenderTarget target={0}; z_rt_set_depth(&target,true); CHECK(z_rt_create(&target,128,128)); z_rt_bind(&target,128,128);
    ZRenderPipeline pipeline; z_render_pipeline_init(&pipeline); pipeline.settings.shadows=false; pipeline.settings.ssao=false;
    ZRenderView3D view={0}; view.eye=z_v3(0,0,3); view.view=z_mat4_look_at(view.eye,z_v3(0,0,0),z_v3(0,1,0)); view.proj=z_mat4_perspective(60*Z_DEG2RAD,1,0.1f,50); view.clear=(ZColor){0,0,0,1}; view.pipeline=&pipeline;
    ZScene scene; z_scene_init(&scene,"materials"); scene.lighting3d.ssao=false;
    ZEntity quad=add(&scene,"primitive:quad",0,0,1); snprintf(z_entity_get(&scene,quad)->mesh.material,256,"material_gl.zmat");
    ZMaterialGraph graph; z_material_graph_init(&graph,"parameters"); int output=graph.nodes[0].id,param=z_material_graph_add(&graph,ZMN_PARAMETER,0,0);
    ZMaterialNode *n=z_material_graph_node(&graph,param); n->slot=2; n->value[0]=1; n->value[1]=0; n->value[2]=0;
    char error[Z_MATERIAL_ERROR]={0}; CHECK(z_material_graph_connect(&graph,param,output,0,error)); CHECK(z_material_graph_save(&graph,"material_gl.zshadergraph"));
    ZMaterial material; z_material_defaults(&material); material.unlit=true; material.shader_kind=Z_MATERIAL_GRAPH; snprintf(material.shader,256,"material_gl.zshadergraph"); CHECK(z_material_save(&material,"material_gl.zmat"));
    draw(&scene,&view); CHECK(red(64,64)>220&&z_render3d_stats().shader_compiles==1); CHECK(errors==0);
    ZEntityData *d=z_entity_get(&scene,quad); d->mesh.material_overrides=1u<<2; d->mesh.material_parameters[2][1]=1; d->mesh.material_parameters[2][3]=1;
    draw(&scene,&view); CHECK(red(64,64)<3); unsigned char pixel[4]; glReadPixels(64,64,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel); CHECK(pixel[1]>220);
    d->mesh.material_overrides=0;
    /* Every operator compiles in the real GLSL 330 backend, including depth variants. */
    for(int type=ZMN_CONSTANT;type<ZMN_COUNT;type++) {
        z_material_graph_init(&graph,"operator"); int node=z_material_graph_add(&graph,(ZMaterialNodeType)type,0,0);
        CHECK(z_material_graph_connect(&graph,node,graph.nodes[0].id,0,error)); CHECK(z_material_graph_save(&graph,"material_gl.zshadergraph")); draw(&scene,&view);
        CHECK(z_render3d_stats().shader_errors==0); CHECK(!z_render3d_material_error("material_gl.zmat")[0]);
    }
    /* GLSL deformation and alpha clipping are identical with and without prepass. */
    const char *hooks="void zMaterialVertex(inout vec3 p,inout vec3 n,vec2 uv){p.x+=0.6;}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){m.color=vec4(1,0,0,step(0.5,i.uv.x));}\n";
    z_write_file("material_gl.glsl",hooks,strlen(hooks)); material.shader_kind=Z_MATERIAL_GLSL; material.mode=Z_MATERIAL_MASKED; snprintf(material.shader,256,"material_gl.glsl"); CHECK(z_material_save(&material,"material_gl.zmat"));
    draw(&scene,&view); CHECK(red(94,64)>220&&red(74,64)<3); float depth=0; glReadPixels(74,64,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth); CHECK(depth==1);
    unsigned char before[128*128*4],after[128*128*4]; glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,before);
    pipeline.settings.depth_prepass=false; draw(&scene,&view); glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,after); CHECK(!memcmp(before,after,sizeof before)); pipeline.settings.depth_prepass=true;
    int old_errors=errors; const char *broken="void zMaterialVertex( broken GLSL"; z_write_file("material_gl.glsl",broken,strlen(broken));
    draw(&scene,&view); CHECK(red(94,64)>220); CHECK(z_render3d_stats().shader_errors==1&&errors>old_errors&&z_render3d_material_error("material_gl.zmat")[0]);
    old_errors=errors; draw(&scene,&view); CHECK(errors==old_errors&&z_render3d_stats().shader_errors==0); /* no repeated recompilation */
    z_write_file("material_gl.glsl",hooks,strlen(hooks)); draw(&scene,&view); CHECK(!z_render3d_material_error("material_gl.zmat")[0]);
    z_scene_clear(&scene); scene.lighting3d.ssao=false;
    /* Different per-instance tints share one matrix/color stream. */
    for(int i=0;i<100;i++) { ZEntity e=add(&scene,"primitive:cube",((float)(i%10)-4.5f)*0.15f,((float)(i/10)-4.5f)*0.15f,0.08f); z_entity_get(&scene,e)->mesh.color=i%2?(ZColor){1,0,0,1}:(ZColor){0,0,1,1}; }
    pipeline.settings.instancing=false; draw(&scene,&view); int unbatched=z_render3d_stats().mesh_draw_calls; glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,before);
    pipeline.settings.instancing=true; draw(&scene,&view); CHECK(z_render3d_stats().instance_draw_calls==2&&z_render3d_stats().instances==200&&z_render3d_stats().mesh_draw_calls<unbatched/10);
    glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,after); CHECK(!memcmp(before,after,sizeof before));
    pipeline.settings.batch_limit=32; draw(&scene,&view); CHECK(z_render3d_stats().instance_draw_calls==8); pipeline.settings.batch_limit=1024;
    z_scene_clear(&scene); scene.lighting3d.ssao=false;
    ZEntity cube=add(&scene,"primitive:cube",-0.6f,0,0.6f),other=add(&scene,"primitive:quad",0.6f,0,0.6f); z_entity_get(&scene,cube)->mesh.static_batch=z_entity_get(&scene,other)->mesh.static_batch=true;
    pipeline.settings.instancing=false; pipeline.settings.static_batching=false; draw(&scene,&view); glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,before);
    pipeline.settings.static_batching=true; draw(&scene,&view); CHECK(z_render3d_stats().batch_draw_calls==2&&z_render3d_stats().batched_meshes==4); glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,after); CHECK(!memcmp(before,after,sizeof before));
    /* Runtime changes invalidate the static transform cache. */
    z_entity_get(&scene,other)->transform.position.x=0; draw(&scene,&view); CHECK(red(64,64)>220&&red(88,64)<3);
    int callbacks=0; ZRenderPipelinePass a={"copy",Z_RENDER_BEFORE_POST,Z_RENDER_HDR,Z_RENDER_SCRATCH,custom_pass,&callbacks};
    ZRenderPipelinePass b={"replace",Z_RENDER_BEFORE_POST,Z_RENDER_SCRATCH,Z_RENDER_HDR,custom_pass,&callbacks};
    CHECK(z_render_pipeline_add(&pipeline,&a)&&z_render_pipeline_add(&pipeline,&b)); draw(&scene,&view); glReadPixels(64,64,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel); CHECK(callbacks==2&&pixel[1]>220&&pixel[0]<3);
    ZRenderPipelinePass c={"after present",Z_RENDER_AFTER_POST,0,Z_RENDER_OUTPUT,custom_pass,&callbacks}; CHECK(z_render_pipeline_add(&pipeline,&c)); callbacks=0; draw(&scene,&view); glReadPixels(64,64,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel); CHECK(callbacks==3&&pixel[2]==255&&pixel[0]==0&&pixel[1]==0);
    pipeline.pass_count=1; pipeline.passes[0]=b; callbacks=0; old_errors=errors; draw(&scene,&view); CHECK(callbacks==0&&z_render3d_stats().passes==0&&errors==old_errors+1); /* read-before-write rejected before any pass runs */
    z_scene_free(&scene); z_rt_destroy(&target); z_render3d_shutdown(); z_renderer_shutdown(); z_window_destroy(window);
    remove("material_gl.zmat"); remove("material_gl.zshadergraph"); remove("material_gl.glsl");
    printf("Material GL tests: %d failures\n",failures); return failures?1:0;
}
