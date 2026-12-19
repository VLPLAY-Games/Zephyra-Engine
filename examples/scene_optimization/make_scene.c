/* Run from the repository root: ./build/scene_opt_example <output.zscene> */
#include "zephyra/zephyra.h"
#include <stdio.h>
int main(int argc,char **argv) {
    if(argc!=2){fprintf(stderr,"Usage: scene_opt_example <output.zscene>\n");return 1;}
    ZScene s;z_scene_init(&s,"Instanced forest");s.lighting3d.ssao=true;s.render_settings.post.aa=Z_AA_TAA;
    ZEntity e=z_entity_create(&s,"Ground",0);ZEntityData *d=z_entity_get(&s,e);z_entity_add_mesh(d,"primitive:plane");d->transform.scale=z_v2(160,160);d->transform.scale_z=160;d->mesh.color=(ZColor){.24f,.32f,.16f,1};
    e=z_entity_create(&s,"Tree Patch",0);d=z_entity_get(&s,e);z_entity_add_mesh(d,"examples/scene_optimization/Tree.obj");d->mesh.color=(ZColor){.2f,.46f,.18f,1};
    ZSceneOptimization *o=&d->mesh.optimization;o->vegetation_count=1000;o->vegetation_seed=42;o->vegetation_area=z_v2(120,120);o->vegetation_scale_min=.7f;o->vegetation_scale_max=1.5f;o->occlusion=true;o->stream_textures=true;o->max_distance=180;
    snprintf(o->lod_mesh[0],256,"examples/scene_optimization/TreeLow.obj");o->lod_distance[0]=30;
    snprintf(o->impostor,256,"examples/scene_optimization/Tree.tga");o->impostor_distance=65;o->impostor_width=2.6f;o->impostor_height=4;
    e=z_entity_create(&s,"Grass Patch",0);d=z_entity_get(&s,e);z_entity_add_mesh(d,"examples/scene_optimization/Grass.obj");snprintf(d->mesh.material,256,"examples/scene_optimization/Grass.zmat");
    o=&d->mesh.optimization;o->vegetation_count=6000;o->vegetation_seed=151;o->vegetation_area=z_v2(90,90);o->vegetation_scale_min=.5f;o->vegetation_scale_max=1.4f;o->max_distance=45;o->stream_textures=true;
    e=z_entity_create(&s,"Sun",0);d=z_entity_get(&s,e);z_entity_add_light(d,Z_LIGHT_DIRECTIONAL);d->light.intensity=2;d->light.shadows=true;d->transform.rot_x=-50;d->transform.rot_y=-30;
    e=z_entity_create(&s,"Camera",0);d=z_entity_get(&s,e);d->mask|=Z_COMP_CAMERA;d->camera.primary=true;d->camera.fov=60;d->camera.near_clip=.1f;d->camera.far_clip=250;d->camera.perspective=true;d->transform.position=z_v2(12,8);d->transform.z=20;d->transform.rot_x=-18;d->transform.rot_y=30;
    ZMaterial m;z_material_defaults(&m);snprintf(m.name,sizeof m.name,"Instanced grass with wind");m.mode=Z_MATERIAL_MASKED;m.double_sided=true;m.roughness=.9f;m.shader_kind=Z_MATERIAL_GLSL;m.bounds_padding=.25f;
    snprintf(m.shader,256,"examples/scene_optimization/Grass.glsl");snprintf(m.albedo,256,"examples/scene_optimization/Grass.tga");
    bool ok=z_material_save(&m,"examples/scene_optimization/Grass.zmat")&&z_scene_save(&s,argv[1]);z_scene_free(&s);return ok?0:1;
}
