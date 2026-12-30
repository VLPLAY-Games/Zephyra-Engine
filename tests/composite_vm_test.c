#include "zephyra/function.h"
#include "zephyra/composite.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"Composite VM line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
#ifdef COMPOSITE_COMPILED
extern const ZScriptVTable zg_composite_vtable;
#endif
int main(int argc,char **argv) {
#ifndef COMPOSITE_COMPILED
    ZDataType *type=z_alloc(sizeof *type);CHECK(z_data_type_create(type,"Element",false));type->members[0].value.number[0]=7;CHECK(z_data_type_save(type,"element.zstruct"));
    ZValue prototype,source,empty;CHECK(z_data_value_init(&prototype,type,"element.zstruct"));CHECK(z_composite_array_init(&source,&prototype,2));CHECK(z_composite_array_init(&empty,&prototype,0));z_free(type);
    ZGraph g;z_graph_init(&g,"Composite parameters");int a=z_graph_add_var(&g,"source",0),r=z_graph_add_var(&g,"result",0),in=z_graph_add_var(&g,"argument",0),out=z_graph_add_var(&g,"return",0);
    g.vars[a].value=source;g.vars[in].value=empty;g.vars[out].value=empty;g.vars[in].role=Z_VAR_INPUT;g.vars[out].role=Z_VAR_OUTPUT;strcpy(g.vars[in].owner,"Pass");strcpy(g.vars[out].owner,"Pass");
    int fn=z_graph_add_node(&g,ZN_FUNCTION,0,0),arg=z_graph_add_node(&g,ZN_GET_VAR,0,0),ret=z_graph_add_node(&g,ZN_SET_VAR,0,0);strcpy(z_graph_find_node(&g,fn)->text,"Pass");z_graph_find_node(&g,fn)->ivalue2=1;z_graph_find_node(&g,arg)->ivalue=in;z_graph_find_node(&g,ret)->ivalue=out;CHECK(z_graph_connect(&g,fn,0,ret,0));CHECK(z_graph_connect(&g,arg,0,ret,1));
    int event=z_graph_add_node(&g,ZN_ON_START,0,0),read=z_graph_add_node(&g,ZN_GET_VAR,0,0),call=z_graph_add_node(&g,ZN_PURE_CALL,0,0),element=z_graph_add_node(&g,ZN_TYPED_ARRAY_GET,0,0),member=z_graph_add_node(&g,ZN_STRUCT_GET,0,0),store=z_graph_add_node(&g,ZN_SET_VAR,0,0);
    z_graph_find_node(&g,read)->ivalue=a;strcpy(z_graph_find_node(&g,call)->text,"Pass");z_graph_find_node(&g,member)->ivalue=1;strcpy(z_graph_find_node(&g,member)->text,"Field");z_graph_find_node(&g,store)->ivalue=r;
    CHECK(z_graph_connect(&g,event,0,store,0));CHECK(z_graph_connect(&g,read,0,call,0));CHECK(z_graph_connect(&g,call,0,element,0));CHECK(z_graph_connect(&g,element,0,member,0));CHECK(z_graph_connect(&g,member,0,store,1));
    CHECK(z_graph_save(&g,"composite_vm.zgraph"));char issue[512];int node=-1;char *code=z_graph_compile(&g,"composite",&node,issue,sizeof issue);if(!code)fprintf(stderr,"%s\n",issue);CHECK(code&&argc==2);CHECK(z_write_file(argv[1],code,strlen(code)));z_free(code);z_graph_free(&g);
#else
    (void)argc;(void)argv;z_script_register(&zg_composite_vtable);
#endif
    ZScene scene;z_scene_init(&scene,"Composite");ZEntity e=z_entity_create(&scene,"Caller",0);ZEntityData *d=z_entity_get(&scene,e);d->mask|=Z_COMP_SCRIPT;strcpy(d->script.graph,"composite_vm.zgraph");ZRuntime runtime;z_runtime_init(&runtime,&scene,NULL);z_runtime_update(&runtime,0);d=z_entity_get(&scene,e);CHECK(d->script.vars[1]==7);CHECK(d->script.values[0].count==2&&z_value_composite(&d->script.values[0]));z_runtime_free(&runtime);z_scene_free(&scene);puts("Composite array/function/member parity passed");return 0;
}
