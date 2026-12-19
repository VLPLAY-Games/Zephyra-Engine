#include "zephyra/zephyra.h"
#include <stdio.h>
static ZEntityData *sprite(ZScene *s,const char *name,float x,float y,const char *region,ZVec2 size){
    ZEntity e=z_entity_create(s,name,0);ZEntityData *d=z_entity_get(s,e);d->mask|=Z_COMP_SPRITE;d->sprite.color=Z_COLOR_WHITE;d->sprite.pixels_per_unit=32;d->sprite.size=size;d->sprite.unlit=true;d->transform.position=z_v2(x,y);
    snprintf(d->sprite.advanced.atlas,256,"examples/sprite2d/Demo.zatlas");snprintf(d->sprite.advanced.region,64,"%s",region);return d;
}
int main(int argc,char **argv){
    ZScene s;z_scene_init(&s,"2D sprites, sliced panels and skinned meshes");
    ZEntity e=z_entity_create(&s,"Camera",0);ZEntityData *d=z_entity_get(&s,e);d->mask|=Z_COMP_CAMERA;d->camera.primary=true;d->camera.ortho_size=6;d->camera.clear_color=(ZColor){.025f,.035f,.065f,1};
    d=sprite(&s,"9-Slice Panel",-3.5f,1.5f,"panel",z_v2(5,3));d->sprite.advanced.slice=(ZSliceBorders){12,12,12,12};
    d=sprite(&s,"Small 9-Slice",-3.5f,-1,"panel",z_v2(2.2f,.6f));d->sprite.advanced.slice=(ZSliceBorders){12,12,12,12};
    d=sprite(&s,"Atlas Badge",-3.5f,1.5f,"badge",z_v2(1.6f,1.6f));d->sprite.layer=1;
    for(int i=0;i<4;i++){
        char name[64];snprintf(name,sizeof name,"Effect %d",i);d=sprite(&s,name,-5.5f+i*1.35f,-2.5f,"badge",z_v2(1.1f,1.1f));snprintf(d->sprite.advanced.effect.shader,256,"examples/sprite2d/Effects.spriteglsl");d->sprite.advanced.effect.params[i]=i==1?.45f:.8f;
    }
    d=sprite(&s,"Skinned Robot",2.2f,-2.5f,"",z_v2(0,0));d->sprite.advanced.atlas[0]=0;snprintf(d->sprite.advanced.skeleton,256,"examples/sprite2d/Robot.zskel2d");snprintf(d->sprite.advanced.clip,64,"sway");d->sprite.advanced.time=.5f;
    d=sprite(&s,"Robot Alternate Skin",5.2f,-2.5f,"",z_v2(0,0));d->sprite.advanced.atlas[0]=0;snprintf(d->sprite.advanced.skeleton,256,"examples/sprite2d/Robot.zskel2d");snprintf(d->sprite.advanced.clip,64,"wave");snprintf(d->sprite.advanced.skin,64,"night");d->sprite.advanced.time=.8f;
    bool ok=z_scene_save(&s,argc>1?argv[1]:"examples/sprite2d/Demo.zscene");z_scene_free(&s);return ok?0:1;
}
