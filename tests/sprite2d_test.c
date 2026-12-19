#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
#define CLOSE(a,b) (fabsf((a)-(b))<.001f)
static const char *rig_text=
 "zskel2d 1\ntexture \"dummy.tga\"\n"
 "bone \"root\" -1 0 0 0 1 1\nbone \"tip\" 0 0 1 0 1 1\n"
 "mesh \"triangle\" \"-\" 0 1 1 1 1\n"
 "v -1 0 0 1 0 1 0 0 0 0 0 0\n"
 "v 1 0 1 1 0 1 0 0 0 0 0 0\n"
 "v 0 2 .5 0 0 1 1 1 0 0 0 0\ntri 0 1 2\n"
 "clip \"move\" 2 0\nclip \"loop\" 2 1\nclip \"turn\" 2 0\n"
 "key 0 1 0 0 1 0 1 1\nkey 0 1 2 2 1 0 1 1\n"
 "key 1 0 .5 1 0 0 1 1\nkey 1 0 1.5 3 0 0 1 1\n"
 "key 2 0 0 0 0 170 1 1\nkey 2 0 2 0 0 -170 1 1\n";
static void write_text(const char *path,const char *text){CHECK(z_write_file(path,text,strlen(text)));}
int main(int argc,char **argv){
 ZSpriteAtlas *a=z_alloc(sizeof *a);ZSkeleton2D *s=z_alloc(sizeof *s);ZSpritePatch p[9];
 write_text("sprite2d-test.zatlas","zatlas 1 128 64\ntexture \"page.png\"\nnormal \"normal.png\"\nregion \"button\" 16 8 32 24\n");
 CHECK(z_sprite_atlas_load(a,"sprite2d-test.zatlas"));CHECK(a->count==1);ZRect uv=z_sprite_atlas_uv(a,z_sprite_atlas_region(a,"button"));CHECK(CLOSE(uv.x,.125f)&&CLOSE(uv.y,.125f)&&CLOSE(uv.w,.25f)&&CLOSE(uv.h,.375f));CHECK(!z_sprite_atlas_region(a,"missing"));
 write_text("sprite2d-bad.zatlas","zatlas 1 128 64\ntexture \"a\"\nregion \"a\" 0 0 2 2\nregion \"a\" 2 2 2 2\n");CHECK(!z_sprite_atlas_load(a,"sprite2d-bad.zatlas"));CHECK(a->count==1&&!strcmp(a->texture,"page.png"));
 write_text("sprite2d-bad.zatlas","zatlas 1 128 64\ntexture \"a\"\nregion \"a\" 127 0 2 2\n");CHECK(!z_sprite_atlas_load(a,"sprite2d-bad.zatlas"));
 write_text("sprite2d-bad.zatlas","zatlas 1 128 64\ntexture \"a\"\nregion \"a\" nan 0 2 2\n");CHECK(!z_sprite_atlas_load(a,"sprite2d-bad.zatlas"));
 CHECK(z_sprite_nine_slice(p,z_v2(10,6),z_v2(100,60),(ZRect){.25f,.25f,.5f,.5f},(ZSliceBorders){10,20,10,10},10)==9);
 CHECK(CLOSE(p[0].size.x,1)&&CLOSE(p[0].size.y,1)&&CLOSE(p[4].size.x,7)&&CLOSE(p[4].size.y,4));CHECK(CLOSE(p[0].uv.y,.25f+.5f*(50.f/60)));
 int n=z_sprite_nine_slice(p,z_v2(1,1),z_v2(100,100),(ZRect){0,0,1,1},(ZSliceBorders){20,30,40,60},10);CHECK(n==4);float area=0;for(int i=0;i<n;i++)area+=p[i].size.x*p[i].size.y;CHECK(CLOSE(area,1));CHECK(CLOSE(p[0].size.x,.4f)&&CLOSE(p[0].size.y,.6f));
 CHECK(z_sprite_nine_slice(p,z_v2(1,1),z_v2(4,4),(ZRect){0,0,1,1},(ZSliceBorders){8,8,8,8},1)==4);
 CHECK(z_sprite_nine_slice(p,z_v2(0,1),z_v2(4,4),uv,(ZSliceBorders){0},1)==0);CHECK(z_sprite_nine_slice(p,z_v2(1,1),z_v2(4,4),uv,(ZSliceBorders){-1,0,0,0},1)==0);
 write_text("sprite2d-test.zskel2d",rig_text);CHECK(z_skeleton2d_load(s,"sprite2d-test.zskel2d"));CHECK(s->bone_count==2&&s->vertex_count==3&&s->clip_count==3);CHECK(CLOSE(s->vertices[2].weights[0],.5f));
 ZMat4 matrices[Z_SKEL2D_BONES];ZVec2 positions[Z_SKEL2D_VERTICES];
 z_skeleton2d_pose(s,-1,0,-1,0,0,matrices);z_skeleton2d_skin(s,matrices,positions);CHECK(CLOSE(positions[2].x,0)&&CLOSE(positions[2].y,2));
 z_skeleton2d_pose(s,0,1,-1,0,0,matrices);z_skeleton2d_skin(s,matrices,positions);CHECK(CLOSE(positions[2].x,.5f)&&CLOSE(positions[2].y,2));
 z_skeleton2d_pose(s,0,1,-1,0,.5f,matrices);z_skeleton2d_skin(s,matrices,positions);CHECK(CLOSE(positions[2].x,.25f));
 z_skeleton2d_pose(s,0,10,-1,0,0,matrices);z_skeleton2d_skin(s,matrices,positions);CHECK(CLOSE(positions[2].x,1));
 z_skeleton2d_pose(s,1,0,-1,0,0,matrices);CHECK(CLOSE(matrices[0].m[12],2));z_skeleton2d_pose(s,1,2,-1,0,0,matrices);CHECK(CLOSE(matrices[0].m[12],2));
 z_skeleton2d_pose(s,2,1,-1,0,0,matrices);CHECK(CLOSE(matrices[0].m[0],-1)&&CLOSE(matrices[0].m[1],0));
 int bones=s->bone_count;write_text("sprite2d-bad.zskel2d","zskel2d 1\ntexture \"a\"\nbone \"cycle\" 0 0 0 0 1 1\n");CHECK(!z_skeleton2d_load(s,"sprite2d-bad.zskel2d")&&s->bone_count==bones);
 write_text("sprite2d-bad.zskel2d","zskel2d 1\ntexture \"a\"\nbone \"root\" -1 0 0 0 1 1\nmesh \"a\" \"-\" 0 1 1 1 1\nv 0\n");CHECK(!z_skeleton2d_load(s,"sprite2d-bad.zskel2d"));
 ZSprite2D state={0};snprintf(state.clip,64,"move");state.time=1;ZRect bounds;CHECK(z_skeleton2d_bounds(s,&state,&bounds));CHECK(CLOSE(bounds.x,-1)&&CLOSE(bounds.h,2));CHECK(z_skeleton2d_hit(s,&state,z_v2(0,.5f)));CHECK(!z_skeleton2d_hit(s,&state,z_v2(2,2)));
 z_sprite2d_play(&state,"turn",.5f);CHECK(!strcmp(state.previous_clip,"move")&&state.previous_time==1&&state.time==0);z_sprite2d_update(&state,.25f);CHECK(CLOSE(state.effect.time,.25f));state.paused=true;z_sprite2d_update(&state,1);CHECK(CLOSE(state.effect.time,.25f));
 write_text("sprite2d-test.zanim","ZANIM 1\natlas \"sprite2d-test.zatlas\"\nregion \"button\"\nregion \"button\"\nfps 4\nloop 1\nframes 1 0 1\n");
 ZAnimClip clip;CHECK(z_anim_clip_load(&clip,"sprite2d-test.zanim"));CHECK(clip.region_count==2&&z_anim_clip_length(&clip)==3&&z_anim_sheet_cell_at(&clip,.26f)==0);ZRect auv=z_anim_cell_uv(&clip,1);CHECK(CLOSE(auv.x,.125f)&&CLOSE(auv.h,.375f));CHECK(!strcmp(z_anim_clip_texture(&clip),"page.png"));
 CHECK(z_anim_clip_save(&clip,"sprite2d-test.zanim"));ZAnimClip again;CHECK(z_anim_clip_load(&again,"sprite2d-test.zanim")&&again.region_count==2&&!strcmp(again.regions[1],"button"));CHECK(z_anim_sheet_cell_at(&again,1e30f)>=0);
 if(argc>1){char path[1024];snprintf(path,sizeof path,"%s/examples/sprite2d/Demo.zatlas",argv[1]);CHECK(z_sprite_atlas_load(a,path));
     snprintf(path,sizeof path,"%s/examples/sprite2d/Demo.png",argv[1]);int w=0,h=0;unsigned char *px=z_image_load_rgba(path,&w,&h);CHECK(px&&w==a->width&&h==a->height);
     if(px){for(int i=0;i<a->count;i++){ZRect r=a->regions[i].pixels;int x=(int)r.x,y=(int)r.y;CHECK(x>=2&&y>=2);CHECK(!memcmp(px+((y*w+x)*4),px+((y*w+x-1)*4),4));CHECK(!memcmp(px+((y*w+x)*4),px+(((y-1)*w+x)*4),4));}z_image_free(px);}
 }
 ZScene scene;z_scene_init(&scene,"2D roundtrip");ZEntity e=z_entity_create(&scene,"sprite",0);ZEntityData *d=z_entity_get(&scene,e);d->mask|=Z_COMP_SPRITE;d->sprite.color=Z_COLOR_WHITE;d->sprite.size=z_v2(4,3);
 ZSprite2D *ad=&d->sprite.advanced;snprintf(ad->atlas,256,"sprite2d-test.zatlas");snprintf(ad->region,64,"button");ad->slice=(ZSliceBorders){1,2,3,4};snprintf(ad->skeleton,256,"sprite2d-test.zskel2d");snprintf(ad->clip,64,"move");snprintf(ad->skin,64,"gold");ad->time=1;ad->speed=-2;ad->paused=true;snprintf(ad->effect.shader,256,"effect.spriteglsl");ad->effect.params[2]=.5f;ad->effect.time=3;
 CHECK(z_scene_save(&scene,"sprite2d-roundtrip.zscene"));ZScene loaded;z_scene_init(&loaded,"loaded");CHECK(z_scene_load(&loaded,"sprite2d-roundtrip.zscene"));ZEntity le=z_scene_find_name(&loaded,"sprite");CHECK(le!=0);const ZSprite2D *ld=&z_entity_get_const(&loaded,le)->sprite.advanced;
 CHECK(!strcmp(ld->atlas,ad->atlas)&&!strcmp(ld->region,ad->region)&&ld->slice.bottom==4&&ld->speed==-2&&ld->paused&&!strcmp(ld->skin,"gold")&&!strcmp(ld->effect.shader,ad->effect.shader)&&ld->effect.params[2]==.5f&&ld->effect.time==3);
 CHECK(z_entity_sprite_bounds(&loaded,le,&bounds)&&CLOSE(bounds.y,0)&&CLOSE(bounds.h,2));CHECK(z_scene_pick(&loaded,z_v2(0,.5f))==le);z_entity_get(&loaded,le)->sprite.flip_y=true;CHECK(z_entity_sprite_bounds(&loaded,le,&bounds)&&CLOSE(bounds.y,-2));CHECK(z_scene_pick(&loaded,z_v2(0,-.5f))==le);
 z_scene_free(&loaded);z_scene_free(&scene);z_sprite2d_cache_clear();z_free(a);z_free(s);
 const char *files[]={"sprite2d-test.zatlas","sprite2d-bad.zatlas","sprite2d-test.zskel2d","sprite2d-bad.zskel2d","sprite2d-roundtrip.zscene","sprite2d-test.zanim"};for(unsigned i=0;i<Z_ARRAY_LEN(files);i++)remove(files[i]);
 printf("sprite2d: %d failures\n",failures);return failures?1:0;
}
