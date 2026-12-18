#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while(0)
static void callback(const ZRenderPipelineContext *c,void *user) { (void)c; (void)user; }
int main(void) {
    char error[Z_MATERIAL_ERROR]={0}; ZMaterialGraph g; z_material_graph_init(&g,"Graph \"quoted\" \\ name");
    int output=g.nodes[0].id,param=z_material_graph_add(&g,ZMN_PARAMETER,5,10); ZMaterialNode *n=z_material_graph_node(&g,param);
    n->slot=3; n->value[0]=0.2f; n->value[1]=0.4f; n->value[2]=0.8f; snprintf(n->name,32,"Tint");
    CHECK(z_material_graph_connect(&g,param,output,0,error));
    int multiply=z_material_graph_add(&g,ZMN_MULTIPLY,20,20); CHECK(z_material_graph_connect(&g,param,multiply,0,error));
    int sine=z_material_graph_add(&g,ZMN_SINE,30,30); CHECK(z_material_graph_connect(&g,multiply,sine,0,error));
    CHECK(!z_material_graph_connect(&g,sine,multiply,1,error)); CHECK(z_material_graph_node(&g,multiply)->input[1]==-1);
    CHECK(z_material_graph_save(&g,"material_graph.zshadergraph")); ZMaterialGraph loaded; z_material_graph_init(&loaded,"old");
    CHECK(z_material_graph_load(&loaded,"material_graph.zshadergraph",error)); CHECK(loaded.count==g.count&&!strcmp(loaded.name,g.name));
    ZMaterialSource source={0}; CHECK(z_material_graph_compile(&loaded,&source,error)); CHECK(strstr(source.glsl,"uZMParameters[3]")); CHECK(source.defaults[3][2]==0.8f&&!source.deforms_vertices);
    uint64_t previous_hash=source.hash;
    int world=z_material_graph_add(&loaded,ZMN_WORLD_POSITION,0,0); CHECK(z_material_graph_connect(&loaded,world,output,7,error));
    CHECK(!z_material_graph_compile(&loaded,&source,error)); CHECK(source.hash==previous_hash); z_material_graph_node(&loaded,output)->input[7]=-1;
    int local=z_material_graph_add(&loaded,ZMN_POSITION,0,0); CHECK(z_material_graph_connect(&loaded,local,output,0,error)); CHECK(z_material_graph_compile(&loaded,&source,error)); CHECK(source.object_space);
    z_material_graph_node(&loaded,output)->input[0]=param;
    CHECK(z_material_graph_connect(&loaded,sine,output,7,error)); CHECK(z_material_graph_compile(&loaded,&source,error)); CHECK(source.deforms_vertices);
    z_material_source_free(&source);
    const char *bad_graph="ZSHADERGRAPH 1\nnode 1 constant 0 0 0 0 nan 0 0 1 \"\"\n";
    z_write_file("material_graph.zshadergraph",bad_graph,strlen(bad_graph));
    int count=loaded.count; CHECK(!z_material_graph_load(&loaded,"material_graph.zshadergraph",error)); CHECK(loaded.count==count);
    /* All graph operators must generate bounded expressions; stage restrictions are checked separately. */
    for(int type=ZMN_CONSTANT;type<ZMN_COUNT;type++) {
        z_material_graph_init(&g,"operator"); int node=z_material_graph_add(&g,(ZMaterialNodeType)type,0,0);
        CHECK(z_material_graph_connect(&g,node,g.nodes[0].id,0,error)); CHECK(z_material_graph_compile(&g,&source,error)); CHECK(source.glsl&&strlen(source.glsl)<65536); z_material_source_free(&source);
    }
    ZMaterial m; z_material_defaults(&m); m.color=(ZColor){0.2f,0.4f,0.6f,0.5f}; m.mode=Z_MATERIAL_TRANSPARENT;
    m.parameter_overrides=1u<<3; m.parameters[3][2]=7; snprintf(m.albedo,256,"a b\\c.png"); snprintf(m.name,64,"Mat \"quoted\"");
    CHECK(z_material_save(&m,"material_test.zmat")); ZMaterial copy; CHECK(z_material_load(&copy,"material_test.zmat",error)); CHECK(copy.color.a==0.5f&&copy.parameters[3][2]==7&&!strcmp(copy.albedo,m.albedo)&&!strcmp(copy.name,m.name));
    CHECK(z_material_source_load(&copy,&source,error)); CHECK(!source.deforms_vertices); z_material_source_free(&source);
    ZRenderPipeline pipeline; z_render_pipeline_init(&pipeline); pipeline.settings.depth_prepass=false; pipeline.settings.tone_mapping=Z_TONEMAP_REINHARD; pipeline.settings.batch_limit=64;
    CHECK(z_render_pipeline_save(&pipeline.settings,"material_test.zpipeline")); ZRenderPipelineSettings policy; CHECK(z_render_pipeline_load(&policy,"material_test.zpipeline")); CHECK(!policy.depth_prepass&&policy.tone_mapping==Z_TONEMAP_REINHARD&&policy.batch_limit==64);
    ZRenderPipelinePass pass={"test",Z_RENDER_AFTER_OPAQUE,Z_RENDER_HDR,Z_RENDER_SCRATCH,callback,NULL}; CHECK(z_render_pipeline_add(&pipeline,&pass)); pass.writes=1u<<20; CHECK(!z_render_pipeline_add(&pipeline,&pass));
    policy.exposure=NAN; CHECK(!z_render_pipeline_validate(&policy));
    const ZMesh *meshes[]={z_mesh_get("primitive:cube"),z_mesh_get("primitive:quad")};
    ZMat4 models[]={z_mat4_trs3(z_v3(2,0,0),z_v3(0,30,0),z_v3(2,3,1)),z_mat4_trs3(z_v3(-2,0,0),z_v3(0,0,0),z_v3(-1,1,1))};
    ZMesh *merged=z_mesh_merge(meshes,models,2); CHECK(merged&&merged->vertex_count==meshes[0]->vertex_count+meshes[1]->vertex_count&&merged->index_count==meshes[0]->index_count+meshes[1]->index_count);
    if(merged) { CHECK(merged->bounds_min.x< -2 && merged->bounds_max.x>3); for(int i=0;i<merged->vertex_count;i++) CHECK(fabsf(z_v3_len(z_v3(merged->verts[i].normal[0],merged->verts[i].normal[1],merged->verts[i].normal[2]))-1)<1e-4f); z_mesh_free(merged); }
    ZScene s; z_scene_init(&s,"materials"); ZEntity entity=z_entity_create(&s,"mesh",0); ZEntityData *d=z_entity_get(&s,entity); z_entity_add_mesh(d,"primitive:cube"); snprintf(d->mesh.material,256,"material_test.zmat"); d->mesh.static_batch=true; d->mesh.material_overrides=1u<<4; d->mesh.material_parameters[4][1]=3;
    s.render_settings=pipeline.settings; snprintf(s.render_pipeline,256,"material_test.zpipeline"); CHECK(z_scene_save(&s,"material_test.zscene")); ZScene l; z_scene_init(&l,"load"); CHECK(z_scene_load(&l,"material_test.zscene"));
    d=z_entity_get(&l,z_scene_find_name(&l,"mesh")); CHECK(d&&d->mesh.static_batch&&!strcmp(d->mesh.material,"material_test.zmat")&&d->mesh.material_overrides==(1u<<4)&&d->mesh.material_parameters[4][1]==3); CHECK(!l.render_settings.depth_prepass&&!strcmp(l.render_pipeline,"material_test.zpipeline"));
    z_scene_free(&s); z_scene_free(&l); z_mesh_cache_clear();
    remove("material_graph.zshadergraph"); remove("material_test.zmat"); remove("material_test.zpipeline"); remove("material_test.zscene");
    printf("Material CPU tests: %d failures\n",failures); return failures?1:0;
}
