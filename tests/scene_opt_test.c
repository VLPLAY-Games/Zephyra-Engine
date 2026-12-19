#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
int main(void) {
    ZMat4 vp=z_mat4_perspective(60*Z_DEG2RAD,1,.1f,100);ZFrustum f=z_frustum_from_matrix(vp);
    CHECK(z_frustum_aabb(&f,z_v3(-1,-1,-5),z_v3(1,1,-3)));
    CHECK(!z_frustum_aabb(&f,z_v3(20,-1,-5),z_v3(21,1,-3)));
    CHECK(!z_frustum_aabb(&f,z_v3(-1,-1,1),z_v3(1,1,2)));
    CHECK(!z_frustum_aabb(&f,z_v3(-1,-1,-110),z_v3(1,1,-101)));
    CHECK(z_frustum_aabb(&f,z_v3(-1,-1,-1),z_v3(1,1,1))); /* near-plane intersection */
    f=z_frustum_from_matrix(z_mat4_ortho(-2,2,-2,2,.1f,10));
    CHECK(z_frustum_aabb(&f,z_v3(-2,-1,-3),z_v3(-1,1,-2)));
    CHECK(!z_frustum_aabb(&f,z_v3(3,-1,-3),z_v3(4,1,-2)));
    ZVec3 lo,hi;z_bounds_transform(z_mat4_trs3(z_v3(3,4,5),z_v3(0,90,0),z_v3(-2,3,4)),z_v3(-.5f,-.5f,-.5f),z_v3(.5f,.5f,.5f),.1f,&lo,&hi);
    CHECK(fabsf(lo.x-.9f)<.001f&&fabsf(hi.x-5.1f)<.001f&&fabsf(lo.y-2.4f)<.001f&&fabsf(hi.z-6.1f)<.001f);
    ZSceneOptimization opt={0};CHECK(z_scene_lod(&opt,100)==-1);
    snprintf(opt.lod_mesh[0],256,"primitive:cube");opt.lod_distance[0]=20;
    snprintf(opt.lod_mesh[2],256,"primitive:quad");opt.lod_distance[2]=50;
    CHECK(z_scene_lod(&opt,19)==-1&&z_scene_lod(&opt,20)==0&&z_scene_lod(&opt,100)==2);
    opt.vegetation_seed=42;opt.vegetation_area=z_v2(100,50);opt.vegetation_scale_min=.5f;opt.vegetation_scale_max=2;
    ZMat4 a=z_vegetation_transform(&opt,99),b=z_vegetation_transform(&opt,99),c=z_vegetation_transform(&opt,100);
    CHECK(!memcmp(&a,&b,sizeof a)&&memcmp(&a,&c,sizeof a));
    for(int i=0;i<1000;i++){a=z_vegetation_transform(&opt,i);CHECK(fabsf(a.m[12])<=50&&fabsf(a.m[14])<=25&&a.m[5]>=.5f&&a.m[5]<=2);}
    ZScene s,t;z_scene_init(&s,"optimization");z_scene_init(&t,"roundtrip");ZEntity e=z_entity_create(&s,"trees",0);ZEntityData *d=z_entity_get(&s,e);z_entity_add_mesh(d,"primitive:cone");
    opt.vegetation_count=1000;opt.occlusion=opt.stream_textures=true;opt.max_distance=300;
    snprintf(opt.impostor,256,"tree distant.png");opt.impostor_distance=100;opt.impostor_width=4;opt.impostor_height=7;d->mesh.optimization=opt;
    CHECK(z_scene_save(&s,"scene-opt-test.zscene"));CHECK(z_scene_load(&t,"scene-opt-test.zscene"));
    ZEntity copy=z_scene_find_name(&t,"trees");CHECK(copy!=0);if(copy){ZSceneOptimization *o=&z_entity_get(&t,copy)->mesh.optimization;CHECK(o->vegetation_count==1000&&o->vegetation_seed==42&&o->occlusion&&o->stream_textures&&o->max_distance==300);CHECK(!strcmp(o->impostor,"tree distant.png")&&o->impostor_height==7);CHECK(!strcmp(o->lod_mesh[2],"primitive:quad")&&o->lod_distance[2]==50);}
    CHECK(z_entity_mesh_bounds(&s,e,&lo,&hi));CHECK(lo.x<=-50&&hi.x>=50&&lo.z<=-25&&hi.z>=25);
    a=z_vegetation_transform(&opt,0);ZVec3 eye=z_v3(a.m[12],10,a.m[14]);float hit=0;CHECK(z_scene_pick_mesh(&s,eye,z_v3(0,-1,0),&hit)==e&&hit>0);
    remove("scene-opt-test.zscene");z_scene_free(&s);z_scene_free(&t);
    printf("Scene optimization: %d failures\n",failures);return failures?1:0;
}
