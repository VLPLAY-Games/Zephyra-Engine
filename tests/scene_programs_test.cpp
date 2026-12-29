#include "zephyra/script.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <chrono>
static int begins[64],updates[64],ends[64];
static float tokens[64];
static char object_id[32];
static void begin(ZGraphCtx *c) {
    auto scope=z_sapi_scene_instance(c);assert(scope<64);assert(c->self==0);
    assert(c->script->vars[0]==0);c->script->vars[0]=++begins[scope];
    tokens[scope]=z_sapi_scene_object(c,object_id);assert(tokens[scope]>0);
    z_sapi_delay(c,8,60); // Must be removed with its scene owner.
}
static void update(ZGraphCtx *c) {++updates[z_sapi_scene_instance(c)];}
static void end(ZGraphCtx *c) {
    auto scope=z_sapi_scene_instance(c);++ends[scope];
    assert(z_sapi_scene_object(c,object_id)>0); // End runs before object destruction.
    assert(!z_runtime_scene_request(c->rt,"layer.zscene"));
}
static void counter_init(ZScript *s) {
    ZValue value{};value.type=Z_VALUE_FLOAT;value.count=1;value.number[0]=10;
    char text[5000];assert(z_value_encode(&value,text,sizeof text));z_script_value_init(s,0,"mark",text);
}
static const ZScriptVTable counter={"compiled:counter",counter_init,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
static const ZScriptVTable compiled={"compiled:scene",nullptr,begin,update,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,end};
int main() {
    z_script_register(&compiled);z_script_register(&counter);
    ZScene world{},layer{};z_scene_init(&world,"Primary");z_scene_init(&layer,"Layer");
    auto actor=z_entity_create(&world,"Primary object",0);
    auto source=z_entity_create(&layer,"Layer object",0);
    auto *data=z_entity_get(&layer,source);data->mask|=Z_COMP_SCRIPT;strcpy(data->script.graph,"compiled:counter");
    // Deliberately identical persistent IDs in different source scenes.
    auto id=z_entity_get(&world,actor)->persistent_id;
    z_entity_get(&layer,source)->persistent_id=id;
    snprintf(object_id,sizeof object_id,"%llu",(unsigned long long)id);
    strcpy(world.scene_script,"compiled:scene");strcpy(layer.scene_script,"compiled:scene");
    assert(z_scene_save(&layer,"layer.zscene"));
    auto a=z_scene_mount(&world,&layer),b=z_scene_mount(&world,&layer);assert(a&&b&&a!=b);
    auto ea=z_scene_resolve_object(&world,a,id),eb=z_scene_resolve_object(&world,b,id);
    assert(ea&&eb&&ea!=eb&&ea!=actor);
    assert(z_scene_resolve_object(&world,0,id)==actor);
    ZScene snapshot{};z_scene_copy(&snapshot,&world);assert(z_scene_resolve_object(&snapshot,a,id)==ea);
    z_scene_free(&snapshot);
    assert(z_scene_save(&world,"primary.zscene"));
    ZScene saved{};assert(z_scene_load(&saved,"primary.zscene"));assert(saved.count==1);
    assert(!strcmp(saved.scene_script,"compiled:scene"));z_scene_free(&saved);
    ZRuntime runtime{};ZInput input{};z_runtime_init(&runtime,&world,&input);
    z_runtime_update(&runtime,.01f);
    assert(begins[0]==1&&begins[a]==1&&begins[b]==1);
    assert(world.count==3); // No hidden entity for any scene program.
    assert(tokens[0]!=tokens[a]&&tokens[a]!=tokens[b]);assert(runtime.timer_count==3);
    z_runtime_update(&runtime,.01f);assert(updates[a]==2&&begins[a]==1);
    // An object from the primary scene temporarily parented to a layer survives unload.
    assert(z_entity_set_parent(&world,actor,ea,0,true));
    assert(z_runtime_scene_unmount(&runtime,a));assert(ends[a]==1);
    assert(!z_entity_valid(&world,ea)&&z_entity_valid(&world,actor)&&z_entity_valid(&world,eb));
    assert(!z_scene_resolve_object(&world,a,id)&&runtime.timer_count==2);
    assert(!z_entity_get(&world,actor)->parent);
    auto request=z_runtime_scene_request(&runtime,"layer.zscene");assert(request);
    uint64_t mount=0;
    for(int i=0;i<5000&&!mount;i++) {z_runtime_update(&runtime,.001f);mount=z_runtime_scene_instance(&runtime,request);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    assert(mount&&begins[mount]==1);
    // Deferred graph unload follows the same End/ownership ordering.
    ZScript local{};ZGraphCtx ctx{&runtime,&world,actor,0,&local,0,0,0};
    assert(z_sapi_scene_object(&ctx,"18446744073709551616")==-1);
    assert(z_sapi_actor_get(&ctx,tokens[b],"mark",0)==10);
    auto replacement=z_entity_create(&world,"Replacement",0);auto *replacement_data=z_entity_get(&world,replacement);replacement_data->mask|=Z_COMP_SCRIPT;counter_init(&replacement_data->script);
    assert(z_sapi_actor_get(&ctx,tokens[a],"mark",0)==0); // Reused slot must not revive the old token.
    z_sapi_scene_unload(&ctx,(float)mount);z_runtime_update(&runtime,.01f);
    assert(ends[mount]==1&&!z_runtime_scene_instance(&runtime,request));
    z_runtime_scene_will_change(&runtime);assert(ends[0]==1&&ends[b]==1);
    z_runtime_scene_changed(&runtime);z_runtime_update(&runtime,.01f);assert(begins[0]==2&&begins[b]==2);
    z_runtime_free(&runtime);assert(ends[0]==2&&ends[b]==2);
    z_scene_free(&world);z_scene_free(&layer);
    // Interpreted scene state and reference-based Actor communication.
    ZGraph g;z_graph_init(&g,"Scene");z_graph_add_var(&g,"ticks",0);
    int start=z_graph_add_node(&g,ZN_ON_START,0,0),set=z_graph_add_node(&g,ZN_SET_VAR,0,0);
    z_graph_find_node(&g,set)->ivalue=0;z_graph_find_node(&g,set)->defaults[1]=7;
    assert(z_graph_connect(&g,start,0,set,0));
    int stop=z_graph_add_node(&g,ZN_ON_SCENE_END,0,0),print=z_graph_add_node(&g,ZN_PRINT,0,0);
    assert(z_graph_connect(&g,stop,0,print,0));
    assert(z_graph_save(&g,"scene_program.zgraph"));
    char *code=z_graph_to_c(&g,"scene_program");assert(code&&strstr(code,"on_scene_end"));z_free(code);z_graph_free(&g);
    z_scene_init(&world,"Interpreted");strcpy(world.scene_script,"scene_program.zgraph");
    z_runtime_init(&runtime,&world,&input);z_runtime_update(&runtime,.01f);assert(world.count==0);
    z_runtime_free(&runtime);z_scene_free(&world);z_script_cache_clear();
    remove("layer.zscene");remove("primary.zscene");remove("scene_program.zgraph");
    puts("Scene program ownership, Begin/Update/End, references, streaming, unload and reset passed");
}
