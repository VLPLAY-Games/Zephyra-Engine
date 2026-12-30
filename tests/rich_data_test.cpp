#include "zephyra/zephyra.h"
#include "zephyra/composite.h"
#include <cassert>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <regex>
#include <vector>
int main() {
    namespace fs=std::filesystem;fs::path root=fs::current_path()/"rich-data-fixture";fs::remove_all(root);fs::create_directories(root);
    auto type=std::make_unique<ZDataType>();assert(z_data_type_create(type.get(),"Stats",false));type->members[0].value.number[0]=12;
    auto path=(root/"Stats.zstruct").generic_string();assert(z_data_type_save(type.get(),path.c_str()));
    ZValue v{};assert(z_data_value_init(&v,type.get(),path.c_str()));v.number[0]=42;char encoded[5000];assert(z_value_encode(&v,encoded,sizeof encoded));ZValue copy{};assert(z_value_decode(&copy,encoded));assert(copy.number[0]==42&&!strcmp(copy.identity,v.identity));
    strcpy(type->members[0].name,"Health");assert(z_data_value_migrate(&copy,type.get())&&copy.number[0]==42);
    type->members[0].value.type=Z_VALUE_STRING;assert(!z_data_value_migrate(&copy,type.get())&&copy.number[0]==42);
    assert(z_data_type_create(type.get(),"Mode",true));assert(z_data_value_init(&v,type.get(),(root/"Mode.zenum").generic_string().c_str()));type->members[0].enum_value=64;assert(z_data_value_migrate(&v,type.get())&&v.integer[0]==64);type->members[0].id=2;type->next_id=3;assert(!z_data_value_migrate(&v,type.get()));
    ZGraph declared;z_graph_init(&declared,"Self reference");auto declared_path=(root/"Self.zgraph").generic_string();snprintf(declared.path,sizeof declared.path,"%s",declared_path.c_str());int mode=z_graph_add_var(&declared,"mode",0);declared.vars[mode].value=v;
    int self_get=z_graph_add_node(&declared,ZN_REFERENCE_GET,0,0),self_set=z_graph_add_node(&declared,ZN_SET_VAR,0,0);strcpy(z_graph_find_node(&declared,self_get)->text,"mode");snprintf(z_graph_find_node(&declared,self_get)->text2,128,"%s",declared_path.c_str());z_graph_find_node(&declared,self_set)->ivalue=mode;assert(z_graph_connect(&declared,self_get,0,self_set,1));assert(z_graph_save(&declared,declared_path.c_str()));
    ZGraph external;z_graph_init(&external,"External reference");int external_get=z_graph_add_node(&external,ZN_REFERENCE_GET,0,0);strcpy(z_graph_find_node(&external,external_get)->text,"mode");snprintf(z_graph_find_node(&external,external_get)->text2,128,"%s",declared_path.c_str());assert(z_graph_pin_type(&external,z_graph_find_node(&external,external_get),true,0)==Z_PIN_ENUM);z_graph_free(&external);z_graph_free(&declared);
    ZScene scene;z_scene_init(&scene,"References");auto e=z_entity_create(&scene,"Object",0);ZRuntime rt;z_runtime_init(&rt,&scene,nullptr);ZScript state{};ZGraphCtx c{&rt,&scene,e,0,&state,0,0,0};
    ZGraphVar numeric_parameter{};strcpy(numeric_parameter.name,"argument");strcpy(numeric_parameter.owner,"Numeric");numeric_parameter.role=Z_VAR_INPUT;
    float numeric_arguments[4]={Z_FUNCTION_DEFAULT_WIRE,0,0,0};auto numeric_frame=z_function_enter(&c,&numeric_parameter,1,"Numeric",numeric_arguments);assert(numeric_frame&&state.vars[0]==Z_FUNCTION_DEFAULT_WIRE);z_function_leave(&c,numeric_frame);
    auto enum_path=(root/"Mode.zenum").generic_string();assert(z_data_type_save(type.get(),enum_path.c_str()));ZValue seed{};assert(z_data_value_init(&seed,type.get(),enum_path.c_str()));
    ZValue enum_array{};enum_array.type=Z_VALUE_ARRAY;enum_array.element_type=Z_VALUE_ENUM;enum_array.count=2;snprintf(enum_array.schema,sizeof enum_array.schema,"%s",seed.schema);snprintf(enum_array.identity,sizeof enum_array.identity,"%s",seed.identity);for(int i=0;i<2;i++){enum_array.member_ids[i]=seed.member_ids[0];enum_array.integer[i]=seed.integer[0];}
    state.values[0]=enum_array;state.value_count=1;strcpy(state.value_names[0],"enum_array");float array_wire=z_sapi_var_get(&c,0);float entry=z_sapi_typed_array_get(&c,array_wire,1);assert(z_sapi_enum_equal(&c,entry,z_script_temporary(&c,&seed))==1);ZValue roundtrip{};float replaced=z_sapi_typed_array_with(&c,array_wire,0,entry);assert(z_script_wire_value(&c,replaced,Z_VALUE_ARRAY,&roundtrip)&&roundtrip.count==2);type->members[0].enum_value=99;assert(z_data_value_migrate(&roundtrip,type.get())&&roundtrip.integer[1]==99);
    auto compound=std::make_unique<ZDataType>();assert(z_data_type_create(compound.get(),"Compound",false));compound->count=2;compound->next_id=3;strcpy(compound->members[0].name,"Vector");compound->members[0].value.type=Z_VALUE_VEC3;compound->members[0].value.number[0]=1;compound->members[0].value.number[1]=2;compound->members[0].value.number[2]=3;compound->members[1].id=2;strcpy(compound->members[1].name,"Mode");compound->members[1].value=seed;
    auto compound_path=(root/"Compound.zstruct").generic_string();assert(z_data_type_save(compound.get(),compound_path.c_str()));ZValue instance{};assert(z_data_value_init(&instance,compound.get(),compound_path.c_str()));float instance_wire=z_script_temporary(&c,&instance);float vector_wire=z_sapi_struct_get(&c,instance_wire,"#1");ZValue vector{};assert(z_script_wire_value(&c,vector_wire,Z_VALUE_VEC3,&vector)&&vector.number[2]==3);assert(z_sapi_enum_equal(&c,z_sapi_struct_get(&c,instance_wire,"#2"),z_script_temporary(&c,&seed)));
    vector.number[0]=9;float edited=z_sapi_struct_with(&c,instance_wire,"#1",z_script_temporary(&c,&vector));assert(z_script_wire_value(&c,z_sapi_struct_get(&c,edited,"#1"),Z_VALUE_VEC3,&vector)&&vector.number[0]==9);
    // Nested by-value types retain values and dependencies without owning pointers.
    ZValue items{};assert(z_composite_array_init(&items,&instance,2));
    auto nested=std::make_unique<ZDataType>();assert(z_data_type_create(nested.get(),"Nested",false));nested->count=2;nested->next_id=3;
    strcpy(nested->members[0].name,"Record");nested->members[0].value=instance;nested->members[1].id=2;strcpy(nested->members[1].name,"Records");nested->members[1].value=items;
    auto nested_path=(root/"Nested.zstruct").generic_string();assert(z_data_type_save(nested.get(),nested_path.c_str()));
    ZValue nested_value{};assert(z_data_value_init(&nested_value,nested.get(),nested_path.c_str())&&z_value_composite(&nested_value));
    assert(z_value_encode(&nested_value,encoded,sizeof encoded));ZValue nested_copy{};assert(z_value_decode(&nested_copy,encoded)&&z_value_valid(&nested_copy));
    ZValue nested_array{},nested_item{};assert(z_composite_get(&nested_copy,2,0,&nested_array)&&z_composite_get(&nested_array,0,1,&nested_item));
    assert(!strcmp(nested_item.identity,instance.identity));
    ZValue changed_vector=vector;changed_vector.number[2]=17;ZValue changed_item{},changed_array{},changed_nested{};
    assert(z_composite_with(&nested_item,1,0,&changed_vector,&changed_item));assert(z_composite_with(&nested_array,0,1,&changed_item,&changed_array));assert(z_composite_with(&nested_copy,2,0,&changed_array,&changed_nested));
    assert(z_composite_get(&changed_nested,2,0,&nested_array)&&z_composite_get(&nested_array,0,1,&nested_item)&&z_composite_get(&nested_item,1,0,&vector)&&vector.number[2]==17);
    std::set<std::string> dependencies;z_value_dependencies(&nested_value,[](void *user,const char *asset){static_cast<std::set<std::string>*>(user)->insert(asset);},&dependencies);assert(dependencies.count(compound_path)&&dependencies.count(enum_path));
    strcpy(nested->members[0].name,"Renamed");assert(z_data_value_migrate(&changed_nested,nested.get()));assert(z_composite_get(&changed_nested,2,0,&nested_array)&&z_composite_get(&nested_array,0,1,&nested_item)&&z_composite_get(&nested_item,1,0,&vector)&&vector.number[2]==17);
    ZValue saved_default=nested->members[0].value;nested->members[0].value=nested_value;assert(!z_data_type_save(nested.get(),nested_path.c_str()));nested->members[0].value=saved_default;
    ZValue unchanged=changed_nested;assert(!z_value_decode(&changed_nested,"TREE ffff")&&!memcmp(&unchanged,&changed_nested,sizeof unchanged));
    ZValue wrong{};wrong.type=Z_VALUE_STRING;strcpy(wrong.text[0],"wrong");assert(!z_composite_with(&changed_nested,1,0,&wrong,&changed_nested)&&!memcmp(&unchanged,&changed_nested,sizeof unchanged));
    assert(!z_composite_array_init(&changed_nested,&nested_value,16)&&!memcmp(&unchanged,&changed_nested,sizeof unchanged));
    // A changed function signature must never silently rewire numeric ports.
    ZGraph signature;z_graph_init(&signature,"Signature");int input=z_graph_add_var(&signature,"amount",0),output=z_graph_add_var(&signature,"result",0);signature.vars[input].role=Z_VAR_INPUT;strcpy(signature.vars[input].owner,"Compute");signature.vars[output].role=Z_VAR_OUTPUT;strcpy(signature.vars[output].owner,"Compute");
    int define=z_graph_add_node(&signature,ZN_FUNCTION,0,0),call=z_graph_add_node(&signature,ZN_CALL_FUNCTION,0,0),literal=z_graph_add_node(&signature,ZN_ADD,0,0);strcpy(z_graph_find_node(&signature,define)->text,"Compute");strcpy(z_graph_find_node(&signature,call)->text,"Compute");
    assert(z_graph_pin_count(&signature,z_graph_find_node(&signature,call),false)==2);assert(!strcmp(z_graph_pin_name(&signature,z_graph_find_node(&signature,call),false,1),"amount"));assert(z_graph_connect(&signature,literal,0,call,1));
    auto signature_path=(root/"Signature.zgraph").generic_string();assert(z_graph_save(&signature,signature_path.c_str()));ZGraph loaded;z_graph_init(&loaded,"");assert(z_graph_load(&loaded,signature_path.c_str())&&!strcmp(loaded.links[0].to_parameter,"amount"));
    auto before=std::make_unique<ZGraph>(loaded);strcpy(loaded.vars[input].name,"renamed");z_graph_rebind_parameters(&loaded,before.get());assert(loaded.link_count==1&&!strcmp(loaded.links[0].to_parameter,"renamed"));loaded.vars[input].role=Z_VAR_LOCAL;z_graph_rebind_parameters(&loaded,before.get());assert(loaded.link_count==0);z_graph_free(&loaded);z_graph_free(&signature);
    float old=z_script_actor_token(&c,e);assert(old>0&&z_script_actor_resolve(&c,old)==e);z_entity_destroy(&scene,e);
    for(int i=0;i<4096;i++){auto fresh=z_entity_create(&scene,"Reused",0);assert(!z_script_actor_resolve(&c,old));z_entity_destroy(&scene,fresh);}
    auto fresh=z_entity_create(&scene,"New",0);c.self=fresh;float current=z_script_actor_token(&c,fresh);assert(current>old&&!z_script_actor_resolve(&c,old));
    z_runtime_scene_will_change(&rt);z_runtime_scene_changed(&rt);float next=z_script_actor_token(&c,fresh);assert(next>current&&!z_script_actor_resolve(&c,current));
    ZValue ref{};ref.type=Z_VALUE_ENTITY;ref.number[0]=next;assert(!z_value_encode(&ref,encoded,sizeof encoded));ref.number[0]=-1;assert(z_value_encode(&ref,encoded,sizeof encoded));
    auto placeholders=[](const char *text) {std::string s=text;std::regex pattern("%[-+ #0]*([0-9]+|\\*)?(\\.([0-9]+|\\*))?(hh|ll|[hljztL])?[diouxXfFeEgGaAcspn]");std::vector<std::string> result;for(std::sregex_iterator i(s.begin(),s.end(),pattern),end;i!=end;++i)result.push_back(i->str());return result;};
    ZScene widget_source;z_scene_init(&widget_source,"Widget");auto widget_root=z_entity_create(&widget_source,"Panel",0);z_entity_add_ui(z_entity_get(&widget_source,widget_root),Z_UI_PANEL);
    auto widget_path=(root/"Panel.zprefab").generic_string();assert(z_prefab_save(&widget_source,widget_root,widget_path.c_str()));z_scene_free(&widget_source);
    float widget=z_sapi_widget_create(&c,widget_path.c_str(),-1);assert(widget>0&&z_sapi_object_valid(&c,widget,true));
    float child=z_sapi_widget_create(&c,widget_path.c_str(),widget);assert(child>0&&z_sapi_object_valid(&c,child,true));
    z_sapi_widget_attach(&c,widget,child);assert(z_entity_get(&scene,z_script_actor_resolve(&c,widget))->parent==0);
    z_sapi_widget_remove(&c,widget);assert(!z_sapi_object_valid(&c,widget,true)&&!z_sapi_object_valid(&c,child,true));
    ZGraph bad;z_graph_init(&bad,"Purity");int fn=z_graph_add_node(&bad,ZN_FUNCTION,0,0),print=z_graph_add_node(&bad,ZN_PRINT,0,0);strcpy(z_graph_find_node(&bad,fn)->text,"Pure");z_graph_find_node(&bad,fn)->ivalue2=1;assert(z_graph_connect(&bad,fn,0,print,0));char diagnostic[512];int problem=-1;assert(!z_graph_compile(&bad,"bad",&problem,diagnostic,sizeof diagnostic)&&problem==print);z_graph_free(&bad);
    std::set<std::string> keys,english;
    for(int i=0;i<z_interface_entry_count();i++){auto key=z_interface_entry(i,0);assert(keys.insert(key).second);assert(english.insert(z_interface_entry(i,1)).second);for(int lang=0;lang<3;lang++){auto text=z_interface_entry(i,lang+1);assert(text&&*text);assert(placeholders(text)==placeholders(z_interface_entry(i,1)));assert(!strcmp(z_interface_text(lang,key,"fallback"),text));}}
    assert(!strcmp(z_interface_text(1,nullptr,"Invalid pin connection from node 12 to node 34"),"Недопустимое соединение портов узлов 12 и 34"));
    const char *user_text="Type asset missing/changed for variable 日本%s. Load/migrate its declared type before Compile.";assert(strstr(z_interface_text(2,nullptr,user_text),"日本%s"));
    assert(!strcmp(z_interface_text(2,nullptr,"Invalid pin connection from node %n to node 2"),"Invalid pin connection from node %n to node 2"));
    assert(!strcmp(z_interface_text(2,nullptr,""),""));
    assert(!strcmp(z_interface_text(1,"unknown","fallback"),"fallback"));assert(strcmp(z_interface_text(1,nullptr,"Save"),"Save"));assert(strcmp(z_interface_text(2,nullptr,"Save"),"Save"));
    ZGraph cycle;z_graph_init(&cycle,"Cycle");int a=z_graph_add_node(&cycle,ZN_ADD,0,0),b=z_graph_add_node(&cycle,ZN_ADD,0,0);assert(z_graph_connect(&cycle,a,0,b,0)&&z_graph_connect(&cycle,b,0,a,0));assert(!z_graph_compile(&cycle,"cycle",&problem,diagnostic,sizeof diagnostic));z_graph_free(&cycle);
    assert(z_sapi_repeat_count(1e30f)==100000&&z_sapi_repeat_count(-4)==0);
    z_runtime_free(&rt);z_scene_free(&scene);fs::remove_all(root);return 0;
}
