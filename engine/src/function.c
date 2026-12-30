#include "zephyra/function.h"
#include "zephyra/data_type.h"
#include "zephyra/composite.h"
#include <stdio.h>
#include <stdlib.h>
struct ZFunctionFrame {
    unsigned mask;
    ZValue values[Z_SCRIPT_MAX_VARS];
    float vars[Z_SCRIPT_MAX_VARS];
    int outputs[2],output_count;
};
bool z_script_wire_value(ZGraphCtx *c,float wire,int type,ZValue *out) {
    if(!c||!c->script||!out||!isfinite(wire))return false;
    if(type==Z_VALUE_FLOAT||type==Z_VALUE_INT||type==Z_VALUE_BOOL||type==Z_VALUE_CHAR||type==Z_VALUE_ENTITY||type==Z_VALUE_WIDGET) {
        *out=(ZValue){0};out->type=type;z_value_number(out,wire,0);return true;
    }
    const ZValue *source=NULL;
    if(wire<=-1024&&wire>=-(1024+Z_SCRIPT_MAX_VARS-1)&&floorf(wire)==wire)source=&c->script->values[(int)(-wire-1024)];
    else if(wire<=-2048&&floorf(wire)==wire&&-wire-2048<c->rt->temporary_count)source=&c->rt->temporary_values[(int)(-wire-2048)];
    if(source && source->type==type){*out=*source;return true;}
    if(type==Z_VALUE_STRING||type==Z_VALUE_ACTOR_CLASS||type==Z_VALUE_ARRAY||type==Z_VALUE_STRUCT||type==Z_VALUE_ENUM||type==Z_VALUE_VEC3||type==Z_VALUE_DOUBLE||type==Z_VALUE_INT64)return false;
    *out=(ZValue){0};out->type=type;z_value_number(out,wire,0);return true;
}
float z_script_temporary(ZGraphCtx *c,const ZValue *v) {
    if(!c||!c->rt||!z_value_valid(v))return 0;
    ZRuntime *rt=c->rt;
    if(rt->temporary_count>=1024){if(rt->function_steps<=200000){rt->function_steps=200001;z_log_at(Z_LOG_ERROR,"game","function",NULL,"Typed result budget exceeded (1024); event stopped.");}return 0;}
    if(rt->temporary_count==rt->temporary_capacity){rt->temporary_capacity=rt->temporary_capacity?rt->temporary_capacity*2:16;rt->temporary_values=z_realloc(rt->temporary_values,sizeof(ZValue)*(size_t)rt->temporary_capacity);}
    int slot=rt->temporary_count++;rt->temporary_values[slot]=*v;return -(float)(2048+slot);
}
void z_script_temporaries_clear(ZRuntime *rt){if(rt)rt->temporary_count=0;}
ZFunctionFrame *z_function_enter(ZGraphCtx *c,const ZGraphVar *vars,int count,const char *name,const float inputs[4]) {
    if(!c||!c->rt||!c->script||!vars||!name||count<0||count>Z_SCRIPT_MAX_VARS)return NULL;
    if(name[0]=='@'&&strrchr(name,'/'))name=strrchr(name,'/')+1;
    if(c->rt->function_depth>=16){z_log_at(Z_LOG_ERROR,"game","function",name,"Call depth exceeded (16)");return NULL;}
    ZValue *arguments=z_alloc(sizeof(ZValue)*4);int argument_count=0;
    for(int i=0;i<count;i++)if(vars[i].role==Z_VAR_INPUT&&!strcmp(vars[i].owner,name)) {
        if(argument_count>=4){z_free(arguments);return NULL;}
        int kind=vars[i].value.type;
        if(inputs[argument_count]==Z_FUNCTION_DEFAULT_WIRE&&kind!=Z_VALUE_FLOAT&&kind!=Z_VALUE_INT&&kind!=Z_VALUE_BOOL&&kind!=Z_VALUE_CHAR)arguments[argument_count]=vars[i].value;
        else if(!z_script_wire_value(c,inputs[argument_count],vars[i].value.type,&arguments[argument_count])){z_free(arguments);return NULL;}
        if(arguments[argument_count].element_type!=vars[i].value.element_type||strcmp(arguments[argument_count].identity,vars[i].value.identity)){z_free(arguments);return NULL;}
        argument_count++;
    }
    ZFunctionFrame *f=z_alloc(sizeof *f);int input=0;
    for(int i=0;i<count;i++)if(vars[i].role&&!strcmp(vars[i].owner,name)) {
        f->mask|=1u<<i;f->values[i]=c->script->values[i];f->vars[i]=c->script->vars[i];
        c->script->values[i]=vars[i].value;
        if(vars[i].role==Z_VAR_INPUT) {
            if(input>=argument_count)goto fail;
            c->script->values[i]=arguments[input++];
        } else if(vars[i].role==Z_VAR_OUTPUT) {if(f->output_count>=2)goto fail;f->outputs[f->output_count++]=i;}
        ZValue *v=&c->script->values[i];c->script->vars[i]=v->type==Z_VALUE_INT64?(float)v->integer[0]:(float)v->number[0];
    }
    z_free(arguments);c->rt->function_depth++;return f;
fail:
    for(int i=0;i<count;i++)if(f->mask&(1u<<i)){c->script->values[i]=f->values[i];c->script->vars[i]=f->vars[i];}
    z_free(arguments);z_free(f);return NULL;
}
ZFunctionResult z_function_leave(ZGraphCtx *c,ZFunctionFrame *f) {
    ZFunctionResult result={{0,0},false};if(!c||!f)return result;
    for(int j=0;j<f->output_count;j++) {
        int i=f->outputs[j];ZValue *v=&c->script->values[i];
        int t=v->type;
        result.value[j]=(t==Z_VALUE_FLOAT||t==Z_VALUE_INT||t==Z_VALUE_BOOL||t==Z_VALUE_CHAR||t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)?c->script->vars[i]:z_script_temporary(c,v);
    }
    for(int i=0;i<Z_SCRIPT_MAX_VARS;i++)if(f->mask&(1u<<i)){c->script->values[i]=f->values[i];c->script->vars[i]=f->vars[i];}
    c->rt->function_depth--;z_free(f);result.ok=true;return result;
}

static int field_index(const ZValue *v,const char *name,ZValue *definition) {
    ZDataType *t=z_alloc(sizeof *t);int index=-1;
    if(z_data_type_load(t,v->schema)&&!strcmp(t->identity,v->identity))for(int i=0;i<t->count;i++)if((name[0]=='#'&&strtoul(name+1,NULL,10)==t->members[i].id)||!strcmp(t->members[i].name,name)){index=z_data_member_index(v,t->members[i].id);if(definition)*definition=t->members[i].value;}
    z_free(t);return index;
}
static uint32_t composite_member_id(const ZValue *v,const char *name) {
    if(name[0]=='#')return (uint32_t)strtoul(name+1,NULL,10);
    ZDataType *type=z_alloc(sizeof *type);uint32_t id=0;if(z_data_type_load(type,v->schema))for(int i=0;i<type->count;i++)if(!strcmp(type->members[i].name,name))id=type->members[i].id;z_free(type);return id;
}
float z_sapi_struct_get(ZGraphCtx *c,float wire,const char *name) {
    ZValue v;if(!z_script_wire_value(c,wire,Z_VALUE_STRUCT,&v))return 0;
    if(z_value_composite(&v)){ZValue member;if(!z_composite_get(&v,composite_member_id(&v,name),-1,&member))return 0;int t=member.type;return t==Z_VALUE_FLOAT||t==Z_VALUE_INT||t==Z_VALUE_BOOL||t==Z_VALUE_CHAR||t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET?(float)member.number[0]:z_script_temporary(c,&member);}
    ZValue definition={0};int i=field_index(&v,name,&definition);if(i<0)return 0;
    ZValue field={0};field.type=v.member_types[i];field.number[0]=v.number[i];field.integer[0]=v.integer[i];memcpy(field.text[0],v.text[i],64);
    int t=field.type;
    if(t==Z_VALUE_ENUM){if(!z_data_enum_field_unpack(&field,v.text[i],v.integer[i],&definition))return 0;return z_script_temporary(c,&field);}
    if(t==Z_VALUE_VEC3){float x,y,z;if(sscanf(v.text[i],"%f %f %f",&x,&y,&z)!=3)return 0;field.number[0]=x;field.number[1]=y;field.number[2]=z;return z_script_temporary(c,&field);}
    if(t==Z_VALUE_STRING||t==Z_VALUE_ACTOR_CLASS||t==Z_VALUE_DOUBLE||t==Z_VALUE_INT64)return z_script_temporary(c,&field);
    return (float)field.number[0];
}
float z_sapi_struct_with(ZGraphCtx *c,float wire,const char *name,float value) {
    ZValue v,field;if(!z_script_wire_value(c,wire,Z_VALUE_STRUCT,&v))return 0;
    if(z_value_composite(&v)){uint32_t id=composite_member_id(&v,name);ZValue old,next;if(!z_composite_get(&v,id,-1,&old)||!z_script_wire_value(c,value,old.type,&next)||!z_composite_with(&v,id,-1,&next,&field))return 0;return z_script_temporary(c,&field);}
    ZValue definition={0};int i=field_index(&v,name,&definition);
    if(i<0||!z_script_wire_value(c,value,v.member_types[i],&field))return 0;
    v.number[i]=field.number[0];v.integer[i]=field.integer[0];memcpy(v.text[i],field.text[0],64);
    if(field.type==Z_VALUE_ENUM){if(strcmp(field.identity,definition.identity)||!z_data_enum_field_pack(v.text[i],&field))return 0;}
    if(field.type==Z_VALUE_VEC3){for(int j=0;j<3;j++)if(fabs(field.number[j])>3.402823466e38)return 0;snprintf(v.text[i],64,"%.9g %.9g %.9g",(double)(float)field.number[0],(double)(float)field.number[1],(double)(float)field.number[2]);}
    return z_script_temporary(c,&v);
}
float z_sapi_enum_equal(ZGraphCtx *c,float a,float b) {
    ZValue x,y;return z_script_wire_value(c,a,Z_VALUE_ENUM,&x)&&z_script_wire_value(c,b,Z_VALUE_ENUM,&y)&&!strcmp(x.identity,y.identity)&&x.member_ids[0]==y.member_ids[0];
}

float z_sapi_class_literal(ZGraphCtx *c,const char *path) {
    if(!path||strlen(path)>=64)return 0;
    ZValue v={0};v.type=Z_VALUE_ACTOR_CLASS;snprintf(v.text[0],64,"%s",path);return z_script_temporary(c,&v);
}
float z_sapi_class_match(ZGraphCtx *c,float actor,float wire) {
    ZValue v;return z_script_wire_value(c,wire,Z_VALUE_ACTOR_CLASS,&v)&&z_sapi_actor_is_a(c,actor,v.text[0]);
}

static float field_wire(ZGraphCtx *c,const ZValue *v) {
    int t=v->type;if(t==Z_VALUE_FLOAT||t==Z_VALUE_INT||t==Z_VALUE_BOOL||t==Z_VALUE_CHAR||t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)return (float)v->number[0];
    return z_script_temporary(c,v);
}
float z_sapi_typed_array_get(ZGraphCtx *c,float wire,float index) {
    ZValue array;if(!z_script_wire_value(c,wire,Z_VALUE_ARRAY,&array)||!isfinite(index)||index<0||floorf(index)!=index||index>=array.count)return 0;
    if(z_value_composite(&array)){ZValue result;if(!z_composite_get(&array,0,(int)index,&result))return 0;return field_wire(c,&result);}
    int i=(int)index;ZValue v={0};v.type=array.element_type;v.number[0]=array.number[i];v.integer[0]=array.integer[i];memcpy(v.text[0],array.text[i],64);
    if(v.type==Z_VALUE_ENUM){v.count=1;v.member_ids[0]=array.member_ids[i];memcpy(v.schema,array.schema,sizeof v.schema);memcpy(v.identity,array.identity,sizeof v.identity);}
    return field_wire(c,&v);
}
float z_sapi_typed_array_with(ZGraphCtx *c,float wire,float index,float value) {
    ZValue array,v;if(!z_script_wire_value(c,wire,Z_VALUE_ARRAY,&array)||!isfinite(index)||index<0||floorf(index)!=index||index>=array.count||!z_script_wire_value(c,value,array.element_type,&v))return 0;
    if(z_value_composite(&array)){ZValue result;if(!z_composite_with(&array,0,(int)index,&v,&result))return 0;return z_script_temporary(c,&result);}
    if(v.type==Z_VALUE_ENUM&&strcmp(v.identity,array.identity))return 0;
    int i=(int)index;array.number[i]=v.number[0];array.integer[i]=v.integer[0];array.member_ids[i]=v.member_ids[0];memcpy(array.text[i],v.text[0],64);return z_script_temporary(c,&array);
}
float z_sapi_typed_array_length(ZGraphCtx *c,float wire){ZValue v;return z_script_wire_value(c,wire,Z_VALUE_ARRAY,&v)?(float)v.count:0;}

void z_function_budget_reset(ZGraphCtx *c) {
    if(c&&c->rt&&!c->rt->function_depth){c->rt->function_steps=0;z_script_temporaries_clear(c->rt);}
}
bool z_function_step(ZGraphCtx *c) {
    if(!c||!c->rt)return false;
    if(c->rt->function_steps>=200000){if(c->rt->function_steps==200000){c->rt->function_steps++;z_log_at(Z_LOG_ERROR,"game","script",NULL,"Execution budget exceeded (200000 nodes per event)");}return false;}
    c->rt->function_steps++;return true;
}

int z_sapi_repeat_count(float value){return !isfinite(value)||value<=0?0:value>=100000?100000:(int)value;}
