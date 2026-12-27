#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while(0)
#define NEAR(a,b,e) (fabsf((a)-(b))<(e))
static void hdr_fixture(const char *path) {
    FILE *f=fopen(path,"wb"); CHECK(f!=NULL); if(!f) return;
    fputs("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 16 +X 32\n",f);
    unsigned char rgb[4]={128,128,128,131}; for(int i=0;i<32*16;i++) fwrite(rgb,4,1,f); fclose(f);
}
int main(void) {
    hdr_fixture("lighting_test.hdr"); ZEnvironment3D env={0}; CHECK(z_environment_load(&env,"lighting_test.hdr"));
    CHECK(env.width==32 && env.height==16);
    if (env.rgb) for(int i=0;i<env.width*env.height*3;i++) {
        if(env.rgb[i] != 4) { fprintf(stderr,"HDR mismatch at %d: %g\n",i,env.rgb[i]); break; }
    }
    ZVec3 c=z_environment_sample(&env,z_v3(1,0,0)); fprintf(stderr,"HDR sample %g %g %g SH %g\n", c.x,c.y,c.z,env.sh[0].x); CHECK(NEAR(c.x,4,0.001f));
    c=z_sh_irradiance(env.sh,z_v3(0,1,0)); CHECK(NEAR(c.x,4*Z_PI,0.1f));
    c=z_environment_prefilter(&env,z_v3(0,0,1),0.7f,64); CHECK(NEAR(c.x,4,0.001f));
    for(int y=0;y<8;y++) for(int x=0;x<8;x++) { ZVec2 v=z_environment_brdf((x+0.5f)/8,(y+0.5f)/8,64); CHECK(isfinite(v.x)&&isfinite(v.y)&&v.x>=0&&v.y>=0&&v.x+v.y<1.1f); }
    z_environment_free(&env);
    ZMat4 view=z_mat4_look_at(z_v3(0,2,5),z_v3(0,2,0),z_v3(0,1,0)),projection=z_mat4_perspective(60*Z_DEG2RAD,1.5f,0.1f,200),maps[4],moved[4]; float splits[4],other[4];
    CHECK(z_csm_build(view,projection,z_v3(0,-1,0),80,0.65f,1024,z_v3(-10,-10,-10),z_v3(10,10,10),maps,splits));
    CHECK(splits[0]>0.1f && splits[1]>splits[0] && splits[2]>splits[1] && NEAR(splits[3],80,0.01f));
    ZMat4 translated=z_mat4_look_at(z_v3(0.00001f,2,5),z_v3(0.00001f,2,0),z_v3(0,1,0));
    CHECK(z_csm_build(translated,projection,z_v3(0,-1,0),80,0.65f,1024,z_v3(-10,-10,-10),z_v3(10,10,10),moved,other));
    for(int i=0;i<4;i++) { CHECK(NEAR(maps[i].m[12],moved[i].m[12],1e-5f)); CHECK(NEAR(maps[i].m[13],moved[i].m[13],1e-5f)); }
    CHECK(!z_csm_build(view,projection,z_v3(0,0,0),80,0.5f,1024,z_v3(0,0,0),z_v3(1,1,1),maps,splits));
    ZScene s; z_scene_init(&s,"lighting"); snprintf(s.lighting3d.environment,256,"lighting_test.hdr");
    ZLightingBakeOptions options; z_lighting_bake_defaults(&options); options.samples=64; options.atlas_size=32; options.bounce=false;
    ZEntity probe=z_entity_create(&s,"probe",0); z_entity_add_light_probe(z_entity_get(&s,probe));
    CHECK(z_lighting_bake_probes(&s,&options)); c=z_sh_irradiance(z_entity_get(&s,probe)->light_probe.sh,z_v3(0,1,0)); CHECK(NEAR(c.x,4*Z_PI,0.4f));
    ZEntity enclosure=z_entity_create(&s,"enclosure",0); ZEntityData *d=z_entity_get(&s,enclosure); z_entity_add_mesh(d,"primitive:cube"); d->transform.scale=(ZVec2){10,10}; d->transform.scale_z=10;
    CHECK(z_lighting_bake_probes(&s,&options)); c=z_sh_irradiance(z_entity_get(&s,probe)->light_probe.sh,z_v3(0,1,0)); CHECK(c.x<0.001f);
    z_entity_get(&s,enclosure)->active=false; s.lighting3d.environment_intensity=0;
    ZEntity plane=z_entity_create(&s,"plane",0); z_entity_add_mesh(z_entity_get(&s,plane),"primitive:plane");
    ZEntity sun=z_entity_create(&s,"sun",0); d=z_entity_get(&s,sun); z_entity_add_light(d,Z_LIGHT_DIRECTIONAL); d->transform.rot_x=-90;
    d->light.color=Z_COLOR_WHITE; d->light.intensity=2; d->light.bake_only=true; d->light.shadows=true;
    CHECK(z_lighting_bake_lightmap(&s,plane,"lighting_test.zlm",&options));
    ZLightmap3D lm={0}; const ZMesh *source=z_mesh_get("primitive:plane");
    CHECK(z_lightmap_load(&lm,"lighting_test.zlm",source,z_entity_world_matrix(&s,plane)));
    CHECK(lm.mesh && lm.mesh->vertex_count==source->index_count && lm.size==32);
    CHECK(NEAR(lm.rgb[(4*32+4)*3],2,0.02f));
    CHECK(!z_lightmap_load(&lm,"lighting_test.zlm",source,z_mat4_trs3(z_v3(1,0,0),z_v3(0,0,0),z_v3(1,1,1))));
    CHECK(lm.mesh!=NULL); z_lightmap_free(&lm);
    ZEntity blocker=z_entity_create(&s,"blocker",0); d=z_entity_get(&s,blocker); z_entity_add_mesh(d,"primitive:cube"); d->transform.position.y=2; d->transform.scale=(ZVec2){4,1}; d->transform.scale_z=4;
    CHECK(z_lighting_bake_lightmap(&s,plane,"lighting_test.zlm",&options));
    CHECK(z_lightmap_load(&lm,"lighting_test.zlm",source,z_entity_world_matrix(&s,plane))); CHECK(lm.rgb[(4*32+4)*3]<0.001f); z_lightmap_free(&lm);
    /* A multi-node glTF receiver uses one atlas with independently validated parts. */
    const float positions[9] = {0,0,0, 1,0,0, 0,1,0};
    z_write_file("lighting_mesh.bin", positions, sizeof positions);
    const char *json = "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"uri\":\"lighting_mesh.bin\",\"byteLength\":36}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],\"nodes\":[{\"mesh\":0},{\"mesh\":0,\"translation\":[2,0,0]}],\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0}";
    z_write_file("lighting_mesh.gltf", json, strlen(json));
    ZEntity gltf = z_entity_create(&s,"gltf",0); z_entity_add_mesh(z_entity_get(&s,gltf),"lighting_mesh.gltf");
    CHECK(z_lighting_bake_lightmap(&s,gltf,"lighting_model.zlm",&options));
    ZModel *model = z_model_load_cpu("lighting_mesh.gltf"); CHECK(model && model->part_count==2);
    if(model && model->part_count==2) {
        ZMat4 *pose = z_alloc(sizeof(ZMat4)*(size_t)model->node_count); z_model_pose(model,-1,0,false,pose);
        for(int i=0;i<2;i++) { CHECK(z_lightmap_load(&lm,"lighting_model.zlm",model->parts[i].mesh,pose[model->parts[i].node])); CHECK(lm.mesh && lm.mesh->vertex_count==3); z_lightmap_free(&lm); }
        z_free(pose);
    }
    z_model_free(model);
    /* Dense heightfields reuse their existing unique UV domain, independent of atlas resolution. */
    ZEntity terrain = z_entity_create(&s,"terrain",0); d=z_entity_get(&s,terrain); z_entity_add_terrain(d); d->terrain.res=17; d->terrain.size=(ZVec2){1,1}; d->terrain.height=0;
    options.samples=16;
    CHECK(z_lighting_bake_lightmap(&s,terrain,"lighting_terrain.zlm",&options));
    ZMesh *terrain_source=z_terrain_build_mesh(&z_entity_get(&s,terrain)->terrain);
    CHECK(z_lightmap_load(&lm,"lighting_terrain.zlm",terrain_source,z_entity_world_matrix(&s,terrain))); CHECK(lm.size==32); z_lightmap_free(&lm); z_mesh_free(terrain_source);
    CHECK(!z_lighting_bake_lightmap(&s,plane,"lighting_test.zlm",&(ZLightingBakeOptions){16,33,0.01f,10,false}));
    s.lighting3d.environment_rotation=37; s.lighting3d.ssao_radius=1.2f;
    CHECK(z_scene_save(&s,"lighting_test.zscene")); ZScene loaded; z_scene_init(&loaded,"load"); CHECK(z_scene_load(&loaded,"lighting_test.zscene"));
    d=z_entity_get(&loaded,z_scene_find_name(&loaded,"terrain")); CHECK(d&&!strcmp(d->terrain.lightmap,"lighting_terrain.zlm"));
    CHECK(!strcmp(loaded.lighting3d.environment,"lighting_test.hdr") && loaded.lighting3d.environment_rotation==37 && loaded.lighting3d.ssao_radius==1.2f);
    d=z_entity_get(&loaded,z_scene_find_name(&loaded,"probe")); CHECK(d&&(d->mask&Z_COMP_LIGHT_PROBE)&&d->light_probe.baked);
    d=z_entity_get(&loaded,z_scene_find_name(&loaded,"sun")); CHECK(d&&d->light.bake_only);
    d=z_entity_get(&loaded,z_scene_find_name(&loaded,"plane")); CHECK(d&&!strcmp(d->mesh.lightmap,"lighting_test.zlm"));
    ZEntity duplicate=z_entity_duplicate(&s,probe); CHECK(z_entity_get(&s,duplicate)->light_probe.baked);
    z_write_file("lighting_test.zlm","bad",3); CHECK(!z_lightmap_load(&lm,"lighting_test.zlm",source,z_mat4_identity()));
    z_scene_free(&loaded); z_scene_free(&s); z_mesh_cache_clear(); z_model_cache_clear(); z_terrain_cache_clear();
    remove("lighting_mesh.bin"); remove("lighting_mesh.gltf"); remove("lighting_model.zlm"); remove("lighting_terrain.zlm");
    remove("lighting_test.hdr"); remove("lighting_test.zlm"); remove("lighting_test.zscene");
    printf("Lighting 3D CPU tests: %d failures\n",failures); return failures?1:0;
}
