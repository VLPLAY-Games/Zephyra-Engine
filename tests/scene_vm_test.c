/* Same scene graph executed as interpreted source and generated C11. */
#include "zephyra/script.h"
#include "zephyra/runtime_settings.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(v) do {if(!(v)){fprintf(stderr,"Scene VM failure line %d: %s\n",__LINE__,#v);exit(1);}} while(0)
#ifdef SCENE_COMPILED
extern const ZScriptVTable zg_scene_vm_vtable;
#endif
static void target_init(ZScript *s) {
    ZValue value={.type=Z_VALUE_FLOAT,.count=1};char text[5000];
    CHECK(z_value_encode(&value,text,sizeof text));z_script_value_init(s,0,"counter",text);
}
static const ZScriptVTable target={.path="target:actor",.init=target_init};
int main(int argc,char **argv) {
#ifndef SCENE_COMPILED
    ZGraph graph;z_graph_init(&graph,"Scene VM");z_graph_add_var(&graph,"begin_value",0);
    int object=z_graph_add_node(&graph,ZN_SCENE_OBJECT,0,0);strcpy(z_graph_find_node(&graph,object)->text,"42");
    const ZNodeType types[]={ZN_ON_START,ZN_ON_UPDATE,ZN_ON_SCENE_END};
    for(int i=0;i<3;i++) {
        int event=z_graph_add_node(&graph,types[i],0,0),set=z_graph_add_node(&graph,ZN_ACTOR_SET,0,0);
        strcpy(z_graph_find_node(&graph,set)->text,"counter");z_graph_find_node(&graph,set)->defaults[3]=(float)(7+2*i);
        CHECK(z_graph_connect(&graph,object,0,set,1));
        if(!i) {
            int assign=z_graph_add_node(&graph,ZN_SET_VAR,0,0);z_graph_find_node(&graph,assign)->defaults[1]=7;
            int quality=z_graph_add_node(&graph,ZN_RENDER_SET,0,0);
            strcpy(z_graph_find_node(&graph,quality)->text,"shadow_resolution");z_graph_find_node(&graph,quality)->defaults[1]=512;
            CHECK(z_graph_connect(&graph,event,0,quality,0));CHECK(z_graph_connect(&graph,quality,0,assign,0));CHECK(z_graph_connect(&graph,assign,0,set,0));
        } else CHECK(z_graph_connect(&graph,event,0,set,0));
        if(i==1) {
            int get=z_graph_add_node(&graph,ZN_GET_VAR,0,0),add=z_graph_add_node(&graph,ZN_ADD,0,0);
            z_graph_find_node(&graph,add)->defaults[1]=2;
            CHECK(z_graph_connect(&graph,get,0,add,0));CHECK(z_graph_connect(&graph,add,0,set,3));
        }
    }
    int click=z_graph_add_node(&graph,ZN_ON_UI_CLICK,0,0),quality=z_graph_add_node(&graph,ZN_RENDER_SET,0,0);
    strcpy(z_graph_find_node(&graph,quality)->text,"shadow_resolution");z_graph_find_node(&graph,quality)->defaults[1]=1024;
    CHECK(z_graph_connect(&graph,click,0,quality,0));
    CHECK(z_graph_save(&graph,"scene_vm.zgraph"));
    CHECK(argc==2);char *code=z_graph_to_c(&graph,"scene_vm");CHECK(code);CHECK(z_write_file(argv[1],code,strlen(code)));z_free(code);z_graph_free(&graph);
#else
    (void)argc;(void)argv;z_script_register(&zg_scene_vm_vtable);
#endif
    z_script_register(&target);
    ZScene world;z_scene_init(&world,"Scene VM");strcpy(world.scene_script,"scene_vm.zgraph");
    ZEntity e=z_entity_create(&world,"Target",0);ZEntityData *d=z_entity_get(&world,e);d->persistent_id=42;d->mask|=Z_COMP_SCRIPT;strcpy(d->script.graph,"target:actor");
    ZEntity button=z_entity_create(&world,"Graphics quality menu",0);d=z_entity_get(&world,button);z_entity_add_ui(d,Z_UI_BUTTON);
    d->ui.anchor=Z_ANCHOR_TOP_LEFT;d->ui.pivot=z_v2(0,0);d->ui.offset=z_v2(10,10);d->ui.size=z_v2(150,40);
    d->mask|=Z_COMP_SCRIPT;strcpy(d->script.graph,"scene_vm.zgraph");
    ZRuntime runtime;ZInput input={0};z_runtime_init(&runtime,&world,&input);
    z_runtime_update(&runtime,0);CHECK(z_entity_get(&world,e)->script.vars[0]==9);
    CHECK(z_runtime_render_get(&world,"shadow_resolution",0)==512);
    runtime.view_w=640;runtime.view_h=480;runtime.mouse=z_v2(20,20);runtime.mouse_down=true;z_runtime_update(&runtime,0);
    runtime.mouse_down=false;z_runtime_update(&runtime,0);CHECK(z_runtime_render_get(&world,"shadow_resolution",0)==1024);
    z_runtime_scene_will_change(&runtime);CHECK(z_entity_get(&world,e)->script.vars[0]==11);
    CHECK(world.count==2);z_runtime_free(&runtime);z_scene_free(&world);
    puts("Scene VM Begin/Update/End and Actor references passed");return 0;
}
