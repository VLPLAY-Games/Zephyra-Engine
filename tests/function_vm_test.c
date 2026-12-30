#include "zephyra/function.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"Function VM line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
#ifdef FUNCTIONS_COMPILED
extern const ZScriptVTable zg_functions_vtable;
#endif
#ifndef FUNCTIONS_COMPILED
static int node(ZGraph *g,ZNodeType type){int id=z_graph_add_node(g,type,0,0);CHECK(id>0);return id;}
#endif
int main(int argc,char **argv) {
#ifndef FUNCTIONS_COMPILED
    ZGraph g;z_graph_init(&g,"Typed functions");
    int result=z_graph_add_var(&g,"result",0),input=z_graph_add_var(&g,"input",1),output=z_graph_add_var(&g,"output",2),local=z_graph_add_var(&g,"local",17);
    g.vars[input].role=Z_VAR_INPUT;g.vars[output].role=Z_VAR_OUTPUT;g.vars[local].role=Z_VAR_LOCAL;
    for(int i=1;i<4;i++)strcpy(g.vars[i].owner,"Compute");
    int fn=node(&g,ZN_FUNCTION);strcpy(z_graph_find_node(&g,fn)->text,"Compute");z_graph_find_node(&g,fn)->ivalue2=1;
    int get=node(&g,ZN_GET_VAR);z_graph_find_node(&g,get)->ivalue=input;
    int add=node(&g,ZN_ADD);z_graph_find_node(&g,add)->defaults[1]=3;
    int assign=node(&g,ZN_SET_VAR);z_graph_find_node(&g,assign)->ivalue=output;
    CHECK(z_graph_connect(&g,fn,0,assign,0));CHECK(z_graph_connect(&g,get,0,add,0));CHECK(z_graph_connect(&g,add,0,assign,1));
    int start_result=z_graph_add_var(&g,"start_result",0);
    int begin=node(&g,ZN_ON_START),call=node(&g,ZN_CALL_FUNCTION),store=node(&g,ZN_SET_VAR);
    strcpy(z_graph_find_node(&g,call)->text,"Compute");z_graph_find_node(&g,call)->defaults[1]=-1024;
    z_graph_find_node(&g,store)->ivalue=start_result;
    CHECK(z_graph_connect(&g,begin,0,call,0));CHECK(z_graph_connect(&g,call,0,store,0));CHECK(z_graph_connect(&g,call,1,store,1));
    int update=node(&g,ZN_ON_UPDATE),pure=node(&g,ZN_PURE_CALL),set=node(&g,ZN_SET_VAR);
    strcpy(z_graph_find_node(&g,pure)->text,"Compute");z_graph_find_node(&g,pure)->defaults[0]=20;
    z_graph_find_node(&g,set)->ivalue=result;CHECK(z_graph_connect(&g,update,0,set,0));CHECK(z_graph_connect(&g,pure,0,set,1));
    ZScene source;z_scene_init(&source,"Widget");ZEntity panel=z_entity_create(&source,"Panel",0);z_entity_add_ui(z_entity_get(&source,panel),Z_UI_PANEL);CHECK(z_prefab_save(&source,panel,"widget.zprefab"));z_scene_free(&source);
    int widget_var=z_graph_add_var(&g,"widget",-1),valid_var=z_graph_add_var(&g,"widget_valid",0);g.vars[widget_var].value.type=Z_VALUE_WIDGET;g.vars[widget_var].value.number[0]=-1;
    int create=node(&g,ZN_WIDGET_CREATE),save_widget=node(&g,ZN_SET_VAR),get_widget=node(&g,ZN_GET_VAR),valid=node(&g,ZN_WIDGET_VALID),save_valid=node(&g,ZN_SET_VAR);
    strcpy(z_graph_find_node(&g,create)->text,"widget.zprefab");z_graph_find_node(&g,save_widget)->ivalue=widget_var;z_graph_find_node(&g,get_widget)->ivalue=widget_var;z_graph_find_node(&g,save_valid)->ivalue=valid_var;
    CHECK(z_graph_connect(&g,store,0,create,0));CHECK(z_graph_connect(&g,create,0,save_widget,0));CHECK(z_graph_connect(&g,create,1,save_widget,1));CHECK(z_graph_connect(&g,save_widget,0,save_valid,0));CHECK(z_graph_connect(&g,get_widget,0,valid,0));CHECK(z_graph_connect(&g,valid,0,save_valid,1));
    int text_in=z_graph_add_var(&g,"text_in",0),text_out=z_graph_add_var(&g,"text_out",0),wide_out=z_graph_add_var(&g,"wide_out",0),text_local=z_graph_add_var(&g,"text_local",0),text_source=z_graph_add_var(&g,"text_source",0),text_target=z_graph_add_var(&g,"text_target",0),wide_target=z_graph_add_var(&g,"wide_target",0);
    g.vars[text_in].value.type=g.vars[text_out].value.type=g.vars[text_local].value.type=g.vars[text_source].value.type=g.vars[text_target].value.type=Z_VALUE_STRING;
    strcpy(g.vars[text_source].value.text[0],"hello");g.vars[wide_out].value.type=g.vars[wide_target].value.type=Z_VALUE_INT64;g.vars[wide_out].value.integer[0]=INT64_MIN+17;
    g.vars[text_in].role=Z_VAR_INPUT;g.vars[text_out].role=g.vars[wide_out].role=Z_VAR_OUTPUT;g.vars[text_local].role=Z_VAR_LOCAL;for(int i=text_in;i<=text_local;i++)strcpy(g.vars[i].owner,"Echo");
    int echo=node(&g,ZN_FUNCTION),echo_get=node(&g,ZN_GET_VAR),echo_set=node(&g,ZN_SET_VAR),echo_call=node(&g,ZN_CALL_FUNCTION),source_get=node(&g,ZN_GET_VAR),target_set=node(&g,ZN_SET_VAR),wide_set=node(&g,ZN_SET_VAR);
    strcpy(z_graph_find_node(&g,echo)->text,"Echo");z_graph_find_node(&g,echo)->ivalue2=1;strcpy(z_graph_find_node(&g,echo_call)->text,"Echo");z_graph_find_node(&g,echo_get)->ivalue=text_in;z_graph_find_node(&g,echo_set)->ivalue=text_out;z_graph_find_node(&g,source_get)->ivalue=text_source;z_graph_find_node(&g,target_set)->ivalue=text_target;z_graph_find_node(&g,wide_set)->ivalue=wide_target;
    CHECK(z_graph_connect(&g,echo,0,echo_set,0));CHECK(z_graph_connect(&g,echo_get,0,echo_set,1));CHECK(z_graph_connect(&g,save_valid,0,echo_call,0));CHECK(z_graph_connect(&g,source_get,0,echo_call,1));CHECK(z_graph_connect(&g,echo_call,0,target_set,0));CHECK(z_graph_connect(&g,echo_call,1,target_set,1));CHECK(z_graph_connect(&g,target_set,0,wide_set,0));CHECK(z_graph_connect(&g,echo_call,2,wide_set,1));
    g.vars[text_local].role=Z_VAR_GLOBAL;g.vars[text_local].owner[0]=0;g.vars[text_local].value=(ZValue){0};g.vars[text_local].value.type=Z_VALUE_ARRAY;g.vars[text_local].value.element_type=Z_VALUE_STRING;g.vars[text_local].value.count=2;strcpy(g.vars[text_local].value.text[0],"one");strcpy(g.vars[text_local].value.text[1],"two");
    int array_in=z_graph_add_var(&g,"array_in",0),array_out=z_graph_add_var(&g,"array_out",0);g.vars[array_in].role=Z_VAR_INPUT;g.vars[array_out].role=Z_VAR_OUTPUT;strcpy(g.vars[array_in].owner,"CopyArray");strcpy(g.vars[array_out].owner,"CopyArray");g.vars[array_in].value.type=g.vars[array_out].value.type=Z_VALUE_ARRAY;g.vars[array_in].value.element_type=g.vars[array_out].value.element_type=Z_VALUE_STRING;
    int array_fn=node(&g,ZN_FUNCTION),array_arg=node(&g,ZN_GET_VAR),array_return=node(&g,ZN_SET_VAR),array_source=node(&g,ZN_GET_VAR),array_call=node(&g,ZN_CALL_FUNCTION),array_store=node(&g,ZN_SET_VAR),array_element=node(&g,ZN_TYPED_ARRAY_GET),array_text=node(&g,ZN_SET_VAR);
    strcpy(z_graph_find_node(&g,array_fn)->text,"CopyArray");z_graph_find_node(&g,array_fn)->ivalue2=1;strcpy(z_graph_find_node(&g,array_call)->text,"CopyArray");z_graph_find_node(&g,array_arg)->ivalue=array_in;z_graph_find_node(&g,array_return)->ivalue=array_out;z_graph_find_node(&g,array_source)->ivalue=text_local;z_graph_find_node(&g,array_store)->ivalue=text_local;z_graph_find_node(&g,array_text)->ivalue=text_source;z_graph_find_node(&g,array_element)->defaults[1]=1;
    CHECK(z_graph_connect(&g,array_fn,0,array_return,0));CHECK(z_graph_connect(&g,array_arg,0,array_return,1));CHECK(z_graph_connect(&g,wide_set,0,array_call,0));CHECK(z_graph_connect(&g,array_source,0,array_call,1));CHECK(z_graph_connect(&g,array_call,0,array_store,0));CHECK(z_graph_connect(&g,array_call,1,array_store,1));CHECK(z_graph_connect(&g,array_call,1,array_element,0));CHECK(z_graph_connect(&g,array_store,0,array_text,0));CHECK(z_graph_connect(&g,array_element,0,array_text,1));
    int budget_event=node(&g,ZN_ON_UI_CLICK),outer=node(&g,ZN_REPEAT),inner=node(&g,ZN_REPEAT),increment=node(&g,ZN_SET_VAR),read_count=node(&g,ZN_GET_VAR),plus=node(&g,ZN_ADD);
    z_graph_find_node(&g,outer)->defaults[1]=3;z_graph_find_node(&g,inner)->defaults[1]=100000;z_graph_find_node(&g,plus)->defaults[1]=1;z_graph_find_node(&g,increment)->ivalue=result;z_graph_find_node(&g,read_count)->ivalue=result;
    CHECK(z_graph_connect(&g,budget_event,0,outer,0));CHECK(z_graph_connect(&g,outer,0,inner,0));CHECK(z_graph_connect(&g,inner,0,increment,0));CHECK(z_graph_connect(&g,read_count,0,plus,0));CHECK(z_graph_connect(&g,plus,0,increment,1));
    CHECK(z_graph_save(&g,"functions.zgraph"));CHECK(argc==2);char error[512];int problem=-1;char *code=z_graph_compile(&g,"functions",&problem,error,sizeof error);
    if(!code)fprintf(stderr,"Compile: %s\n",error);
    CHECK(code);CHECK(z_write_file(argv[1],code,strlen(code)));z_free(code);z_graph_free(&g);
#else
    (void)argc;(void)argv;z_script_register(&zg_functions_vtable);
#endif
    ZScene scene;z_scene_init(&scene,"Functions");ZEntity e=z_entity_create(&scene,"Caller",0);ZEntityData *d=z_entity_get(&scene,e);d->mask|=Z_COMP_SCRIPT;strcpy(d->script.graph,"functions.zgraph");
    z_entity_add_ui(d,Z_UI_BUTTON);d->ui.anchor=Z_ANCHOR_TOP_LEFT;d->ui.pivot=z_v2(0,0);d->ui.offset=z_v2(10,10);d->ui.size=z_v2(150,40);
    ZRuntime rt;ZInput runtime_input={0};z_runtime_init(&rt,&scene,&runtime_input);z_runtime_update(&rt,0);
    /* On Start stores -1021; the first Update then stores 23. */
    d=z_entity_get(&scene,e);CHECK(d->script.vars[0]==23);CHECK(d->script.vars[4]==-1021);CHECK(d->script.vars[1]==1);CHECK(d->script.vars[2]==2);CHECK(d->script.vars[3]==17);CHECK(rt.function_depth==0);CHECK(d->script.vars[5]>0&&d->script.vars[6]==1);CHECK(!strcmp(d->script.values[12].text[0],"hello"));CHECK(!strcmp(d->script.values[11].text[0],"two"));CHECK(d->script.values[13].integer[0]==INT64_MIN+17);
    z_runtime_update(&rt,.016f);CHECK(d->script.vars[0]==23);CHECK(d->script.vars[2]==2);
    rt.view_w=640;rt.view_h=480;rt.mouse=z_v2(20,20);rt.mouse_down=true;z_runtime_update(&rt,0);rt.mouse_down=false;z_runtime_update(&rt,0);CHECK(d->script.vars[0]==200020);CHECK(rt.function_steps==200001);CHECK(rt.function_depth==0);
    z_runtime_free(&rt);z_scene_free(&scene);puts("Typed Functions/Pure Functions, scoped defaults and numeric token collision passed");return 0;
}
