#include "zephyra/zephyra.h"
#include "zephyra/gl.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
static unsigned char pixels[128*128*4],saved[128*128*4];
static const ZRect full={0,0,1,1};
static void begin(void){z_renderer_clear((ZColor){0,0,0,0});z_renderer_begin(z_mat4_ortho(0,128,0,128,-1,1));}
static void end(void){z_renderer_end();glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,pixels);CHECK(glGetError()==0);}
static unsigned char *at(int x,int y){return pixels+(y*128+x)*4;}
static ZMat4 center(float x,float y){return z_mat4_trs(z_v2(x,y),0,z_v2(1,1));}
static void write_text(const char *path,const char *text){CHECK(z_write_file(path,text,strlen(text)));}
static void tga(const char *path,const unsigned char *rgba,int w,int h){
 FILE *f=fopen(path,"wb");CHECK(f!=NULL);if(!f)return;unsigned char header[18]={0};header[2]=2;header[12]=w&255;header[13]=w>>8;header[14]=h&255;header[15]=h>>8;header[16]=32;header[17]=40;fwrite(header,1,18,f);
 for(int i=0;i<w*h;i++){const unsigned char *s=rgba+i*4;unsigned char p[4]={s[2],s[1],s[0],s[3]};fwrite(p,1,4,f);}fclose(f);
}
int main(int argc,char **argv){
 ZWindow *window=z_window_create("2D rendering regression",128,128);if(!window)return 77;CHECK(z_renderer_init());ZRenderTarget rt={0};CHECK(z_rt_create(&rt,128,128));z_rt_bind(&rt,128,128);
 unsigned char image[4*4*4];for(int y=0;y<4;y++)for(int x=0;x<4;x++){
   unsigned char *p=image+(y*4+x)*4;p[0]=p[1]=p[2]=p[3]=255;
   if(x==0){p[1]=p[2]=0;}else if(x==3){p[0]=p[1]=0;}
   if(y==0){p[0]=p[2]=0;p[1]=255;}else if(y==3){p[2]=0;p[0]=p[1]=255;}
 }
 ZTexture tex=z_texture_create(image,4,4,false);begin();z_draw_nine_slice(&tex,center(64,64),z_v2(80,60),Z_COLOR_WHITE,full,(ZSliceBorders){1,1,1,1},.1f,false,false);end();
 CHECK(z_renderer_stats().quads==9&&z_renderer_stats().draw_calls==1);CHECK(at(28,64)[0]>250&&at(28,64)[2]<5);CHECK(at(99,64)[2]>250&&at(99,64)[0]<5);CHECK(at(64,90)[1]>250&&at(64,90)[0]<5);CHECK(at(64,38)[0]>250&&at(64,38)[1]>250&&at(64,38)[2]<5);CHECK(at(64,64)[0]>250&&at(64,64)[2]>250);
 begin();z_draw_nine_slice(&tex,center(64,64),z_v2(80,60),Z_COLOR_WHITE,full,(ZSliceBorders){1,1,1,1},.1f,true,true);end();CHECK(at(28,64)[2]>250&&at(99,64)[0]>250);CHECK(at(64,90)[0]>250&&at(64,38)[0]<5);
 ZVec2 p[3]={{30,30},{100,30},{30,100}},uv[3]={{0,0},{1,0},{0,1}};uint16_t idx[]={0,1,2},bad[]={0,1,9};begin();CHECK(!z_draw_sprite_mesh(NULL,z_mat4_identity(),p,uv,3,bad,3,Z_COLOR_WHITE));CHECK(z_draw_sprite_mesh(NULL,z_mat4_identity(),p,uv,3,idx,3,(ZColor){1,0,0,1}));end();CHECK(z_renderer_stats().triangles==1);CHECK(at(40,40)[0]>250&&at(90,90)[3]<5);
 /* Named atlas regions share one page/draw, with correct top-origin UVs. */
 tga("sprite2d-gl-page.tga",image,4,4);unsigned char normal[64];for(int i=0;i<16;i++){normal[i*4]=128;normal[i*4+1]=128;normal[i*4+2]=255;normal[i*4+3]=255;}tga("sprite2d-gl-normal.tga",normal,4,4);
 write_text("sprite2d-gl.zatlas","zatlas 1 4 4\ntexture \"sprite2d-gl-page.tga\"\nnormal \"sprite2d-gl-normal.tga\"\nregion \"left\" 0 0 1 4\nregion \"right\" 3 0 1 4\n");
 ZScene scene;z_scene_init(&scene,"atlas");ZEntity entities[2];
 for(int i=0;i<2;i++){entities[i]=z_entity_create(&scene,"atlas sprite",0);ZEntityData *d=z_entity_get(&scene,entities[i]);d->mask|=Z_COMP_SPRITE;d->sprite.color=Z_COLOR_WHITE;d->sprite.size=z_v2(40,80);d->transform.position=z_v2(32+64*i,64);snprintf(d->sprite.advanced.atlas,256,"sprite2d-gl.zatlas");snprintf(d->sprite.advanced.region,64,"%s",i?"right":"left");}
 begin();z_scene_render(&scene);end();CHECK(z_renderer_stats().draw_calls==1);CHECK(at(32,64)[0]>250&&at(32,64)[2]<5&&at(96,64)[2]>250);CHECK(at(32,95)[1]>250&&at(32,95)[0]<5);CHECK(at(32,33)[0]>250&&at(32,33)[1]>250);
 /* Shader state batching, atlas-safe sample, and last-good reload. */
 write_text("sprite2d-gl.spriteglsl","vec4 z_sprite_effect(vec4 c,vec2 uv,vec2 localUV,float time,vec4 params){return vec4(params.xyz,c.a*step(.5,localUV.x));}\n");
 ZSpriteEffect effect={0};snprintf(effect.shader,256,"sprite2d-gl.spriteglsl");effect.params[1]=1;
 begin();z_draw_set_sprite_effect(&effect,full);z_draw_sprite(NULL,center(40,64),z_v2(40,60),Z_COLOR_WHITE,full,false,false);z_draw_set_sprite_effect(&effect,full);z_draw_sprite(NULL,center(90,64),z_v2(40,60),Z_COLOR_WHITE,full,false,false);end();
 CHECK(z_renderer_stats().draw_calls==1);CHECK(at(28,64)[3]<5&&at(50,64)[1]>250);memcpy(saved,pixels,sizeof pixels);
 write_text(effect.shader,"BROKEN GLSL\n");CHECK(!z_sprite_effect_reload(effect.shader));begin();z_draw_set_sprite_effect(&effect,full);z_draw_sprite(NULL,center(40,64),z_v2(40,60),Z_COLOR_WHITE,full,false,false);z_draw_sprite(NULL,center(90,64),z_v2(40,60),Z_COLOR_WHITE,full,false,false);end();CHECK(!memcmp(pixels,saved,sizeof pixels));
 write_text(effect.shader,"vec4 z_sprite_effect(vec4 c,vec2 uv,vec2 localUV,float time,vec4 params){return vec4(1,0,0,c.a);}\n");CHECK(z_sprite_effect_reload(effect.shader));begin();z_draw_set_sprite_effect(&effect,full);z_draw_sprite(NULL,center(64,64),z_v2(60,60),Z_COLOR_WHITE,full,false,false);end();CHECK(at(64,64)[0]>250&&at(64,64)[1]<5);
 /* First compile failure falls back; fixing the currently selected effect updates its binding. */
 ZSpriteEffect first={0};snprintf(first.shader,256,"sprite2d-first.spriteglsl");write_text(first.shader,"broken\n");
 begin();z_draw_set_sprite_effect(&first,full);z_draw_sprite(NULL,center(30,64),z_v2(30,30),Z_COLOR_WHITE,full,false,false);
 write_text(first.shader,"vec4 z_sprite_effect(vec4 c,vec2 uv,vec2 localUV,float time,vec4 params){return vec4(1,0,0,c.a); }\n");CHECK(z_sprite_effect_reload(first.shader));
 z_draw_set_sprite_effect(&first,full);z_draw_sprite(NULL,center(90,64),z_v2(30,30),Z_COLOR_WHITE,full,false,false);end();CHECK(at(30,64)[1]>250&&at(90,64)[0]>250&&at(90,64)[1]<5);
 /* Albedo/effect alpha masks normals, without coloring normal RGB. */
 write_text(effect.shader,"vec4 z_sprite_effect(vec4 c,vec2 uv,vec2 localUV,float time,vec4 params){return vec4(1,0,0,c.a*step(.5,localUV.y));}\n");CHECK(z_sprite_effect_reload(effect.shader));
 for(int i=0;i<2;i++){ZEntityData *d=z_entity_get(&scene,entities[i]);d->sprite.advanced.effect=effect;}
 CHECK(z_scene_has_normal_maps(&scene));begin();z_scene_render_pass(&scene,Z_PASS_NORMALS);end();CHECK(at(32,90)[3]<5&&at(32,40)[3]>250);CHECK(at(32,40)[2]>250&&at(32,40)[0]>=127&&at(32,40)[0]<=129);
 /* Coverage source also preserves original transparent pixels without a shader. */
 image[0]=255;image[1]=0;image[2]=0;image[3]=0;ZTexture coverage=z_texture_create(image,4,4,false),nt=z_texture_create(normal,4,4,false);
 begin();z_draw_set_sprite_normal_source(&coverage);z_draw_sprite(&nt,center(64,64),z_v2(80,80),Z_COLOR_WHITE,full,false,false);z_draw_set_sprite_normal_source(NULL);end();CHECK(at(30,95)[3]<5&&at(95,95)[3]>250);
 write_text(effect.shader,"vec4 z_sprite_effect(vec4 c,vec2 uv,vec2 localUV,float time,vec4 params){return z_sprite_sample(uv+vec2(.4,0));}\n");CHECK(z_sprite_effect_reload(effect.shader));begin();z_draw_set_sprite_effect(&effect,(ZRect){0,0,.25f,1});z_draw_sprite(&tex,center(64,64),z_v2(80,80),Z_COLOR_WHITE,(ZRect){0,0,.25f,1},false,false);end();CHECK(at(64,64)[3]==0); // never samples adjacent atlas region
 /* Real weighted mesh deforms on GPU upload; alternate skin and triangle picking. */
 if(argc>1){char path[1024];snprintf(path,sizeof path,"%s/examples/sprite2d/Robot.zskel2d",argv[1]);const ZSkeleton2D *asset=z_skeleton2d_get(path);CHECK(asset!=NULL);
   if(asset){ZSkeleton2D *rig=z_alloc(sizeof *rig);*rig=*asset;snprintf(rig->texture,256,"%s/examples/sprite2d/Robot.tga",argv[1]);ZSprite2D state={0};snprintf(state.clip,64,"wave");ZMat4 model=z_mat4_trs(z_v2(64,20),0,z_v2(20,20));
     state.time=0;begin();z_draw_skeleton2d(rig,&state,model,Z_COLOR_WHITE,false,false,false);end();CHECK(z_renderer_stats().triangles==24&&z_renderer_stats().draw_calls==1);memcpy(saved,pixels,sizeof pixels);
     state.time=1;begin();z_draw_skeleton2d(rig,&state,model,Z_COLOR_WHITE,false,false,false);end();CHECK(memcmp(saved,pixels,sizeof pixels)!=0);
     unsigned long sum0=0,sum1=0;for(int i=0;i<128*128;i++)sum0+=pixels[i*4+1];snprintf(state.skin,64,"night");begin();z_draw_skeleton2d(rig,&state,model,Z_COLOR_WHITE,false,false,false);end();for(int i=0;i<128*128;i++)sum1+=pixels[i*4+1];CHECK(sum1<sum0*.6f);z_free(rig);
   }
 }
 z_scene_free(&scene);z_texture_destroy(&tex);z_texture_destroy(&coverage);z_texture_destroy(&nt);z_rt_destroy(&rt);z_renderer_shutdown();z_window_destroy(window);
 const char *files[]={"sprite2d-gl-page.tga","sprite2d-gl-normal.tga","sprite2d-gl.zatlas","sprite2d-gl.spriteglsl","sprite2d-first.spriteglsl"};for(unsigned i=0;i<Z_ARRAY_LEN(files);i++)remove(files[i]);printf("sprite2d GL: %d failures\n",failures);return failures?1:0;
}
