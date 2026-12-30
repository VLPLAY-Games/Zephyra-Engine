#include "zephyra/script.h"
#include "zephyra/function.h"
#include "zephyra/data_type.h"
#include "zephyra/composite.h"
#include <stdio.h>
#include <stdatomic.h>
#include "zephyra/actor.h"
void z_script_value_init(ZScript *s, int i, const char *name, const char *data) {
    if (!s || i < 0 || i >= Z_SCRIPT_MAX_VARS)
        return;
    ZValue v;
    if (!z_value_decode(&v, data))
        return;
    s->values[i] = v;
    snprintf(s->value_names[i], 32, "%s", name);
    s->vars[i] = v.type==Z_VALUE_INT64?(float)v.integer[0]:(float)v.number[0];
    if (s->value_count <= i)
        s->value_count = i + 1;
}
float z_sapi_var_get(ZGraphCtx *c, int i) {
    if (!c || i < 0 || i >= Z_SCRIPT_MAX_VARS)
        return 0;
    int t = c->script->values[i].type;
    return t == Z_VALUE_STRUCT || t == Z_VALUE_ENUM || t == Z_VALUE_ACTOR_CLASS || t == Z_VALUE_STRING || t == Z_VALUE_ARRAY || t == Z_VALUE_VEC3 || t == Z_VALUE_DOUBLE || t == Z_VALUE_INT64
               ? -(float)(1024 + i)
               : c->script->vars[i];
}
void z_sapi_var_set(ZGraphCtx *c, int i, float n) {
    if (!c || i < 0 || i >= Z_SCRIPT_MAX_VARS || !isfinite(n))
        return;
    int type = c->script->values[i].type;
    if (type == Z_VALUE_STRUCT || type == Z_VALUE_ENUM || type == Z_VALUE_ACTOR_CLASS || type == Z_VALUE_STRING || type == Z_VALUE_ARRAY || type == Z_VALUE_VEC3 || type == Z_VALUE_DOUBLE ||
        type == Z_VALUE_INT64) {
        ZValue source;
        if(!z_script_wire_value(c,n,type,&source))return;
        if(type==Z_VALUE_ARRAY && source.element_type!=c->script->values[i].element_type)return;
        if((type==Z_VALUE_STRUCT||type==Z_VALUE_ENUM)&&strcmp(source.identity,c->script->values[i].identity))return;
        c->script->values[i]=source;
    } else
        z_value_number(&c->script->values[i], n, 0);
    c->script->vars[i] = type==Z_VALUE_INT64?(float)c->script->values[i].integer[0]:(float)c->script->values[i].number[0];
}
/* Exact float token is slot+1, generation checked via cached actual handle. */

static atomic_uint next_object_token = 1;
ZEntity z_script_actor_resolve(ZGraphCtx *c, float token) {
    if (!c || !c->rt || !c->scene) return 0;
    if (token == 0) return z_entity_valid(c->scene,c->self) ? c->self : 0;
    if (!isfinite(token) || token < 1 || token > 16777215 || floorf(token) != token) return 0;
    for (int i=0;i<4096;i++) if (c->rt->actor_tokens[i] == (uint32_t)token) {
        ZEntity e=c->rt->actor_handles[i];
        const ZEntityData *d=z_entity_get_const(c->scene,e);
        if (!d || d->persistent_id!=c->rt->actor_identities[i]) return 0;
        for(int j=0;j<c->rt->destroy_count;j++) {
            ZEntity p=e;
            while(p) { if(p==c->rt->destroy_list[j])return 0;
                const ZEntityData *parent=z_entity_get_const(c->scene,p);p=parent?parent->parent:0; }
        }
        return e;
    }
    return 0;
}
static ZEntity actor(ZGraphCtx *c,float token) { return z_script_actor_resolve(c,token); }
float z_script_actor_token(ZGraphCtx *c, ZEntity e) {
    if (!c || !c->rt || !c->scene) return -1;
    const ZEntityData *d=z_entity_get_const(c->scene,e);
    if(!d)return -1;
    for(int i=0;i<4096;i++)if(c->rt->actor_handles[i]==e && c->rt->actor_identities[i]==d->persistent_id &&
        z_script_actor_resolve(c,(float)c->rt->actor_tokens[i]))return (float)c->rt->actor_tokens[i];
    for(int i=0;i<4096;i++)if(!c->rt->actor_handles[i] || !z_script_actor_resolve(c,(float)c->rt->actor_tokens[i])) {
        unsigned token=atomic_fetch_add(&next_object_token,1);
        if(token>16777215) { atomic_store(&next_object_token,16777216); return -1; }
        c->rt->actor_handles[i]=e;c->rt->actor_identities[i]=d->persistent_id;c->rt->actor_tokens[i]=token;
        return (float)token;
    }
    return -1;
}
float z_sapi_object_valid(ZGraphCtx *c,float token,bool widget) {
    if(!c||!c->scene)return 0;
    const ZEntityData *d=z_entity_get_const(c->scene,actor(c,token));
    return d && (!widget || (d->mask&Z_COMP_UI));
}
float z_sapi_actor_is_a(ZGraphCtx *c,float token,const char *base) {
    if(!c||!c->scene)return 0;
    const ZEntityData *d=z_entity_get_const(c->scene,actor(c,token));
    return d && d->prefab[0] && base && z_actor_is_a(d->prefab,base);
}
static void widget_owner(ZScene *s,ZEntity e,uint64_t owner) {
    ZEntityData *d=z_entity_get(s,e);if(!d)return;d->scene_instance=owner;
    for(ZEntity child=d->first_child;child;) {ZEntityData *cd=z_entity_get(s,child);ZEntity next=cd?cd->next_sibling:0;widget_owner(s,child,owner);child=next;}
}
float z_sapi_widget_create(ZGraphCtx *c,const char *path,float parent) {
    if(!c || !c->rt || !c->scene || !path || !path[0])return -1;
    ZEntity attach=parent<0?0:actor(c,parent);
    if(parent>=0 && !attach)return -1;
    ZEntity e=z_prefab_instantiate(c->scene,path,attach);
    if(c->self){ZEntityData *self=z_entity_get(c->scene,c->self);if(self)c->script=&self->script;}
    ZEntityData *d=z_entity_get(c->scene,e);
    if(!d)return -1;
    if(!(d->mask&Z_COMP_UI)) {z_entity_destroy(c->scene,e);return -1;}
    const ZEntityData *parent_data=z_entity_get_const(c->scene,attach);
    widget_owner(c->scene,e,parent_data?parent_data->scene_instance:z_sapi_scene_instance(c));
    float token=z_script_actor_token(c,e);
    if(token<0)z_entity_destroy(c->scene,e);
    return token;
}
void z_sapi_widget_attach(ZGraphCtx *c,float widget,float parent) {
    if(!c||!c->scene||!c->rt)return;
    ZEntity e=actor(c,widget),p=parent<0?0:actor(c,parent);
    if(!z_sapi_object_valid(c,widget,true)||(parent>=0&&!p))return;
    const ZEntityData *ed=z_entity_get_const(c->scene,e),*pd=z_entity_get_const(c->scene,p);
    if(pd&&ed->scene_instance!=pd->scene_instance)return;
    z_entity_set_parent(c->scene,e,p,0,false);
}
void z_sapi_widget_remove(ZGraphCtx *c,float widget) {
    if(!c||!c->scene||!c->rt)return;
    ZEntity e=actor(c,widget);if(!z_sapi_object_valid(c,widget,true))return;
    if(c->rt->destroy_count==c->rt->destroy_cap) {
        c->rt->destroy_cap=c->rt->destroy_cap?c->rt->destroy_cap*2:16;
        c->rt->destroy_list=z_realloc(c->rt->destroy_list,sizeof(ZEntity)*(size_t)c->rt->destroy_cap);
    }
    c->rt->destroy_list[c->rt->destroy_count++]=e;
}
static bool match(ZEntityData *d, const char *s, bool by_class) {
    return d->alive && (by_class ? (d->prefab[0] && z_actor_is_a(d->prefab, s)) : !strcmp(d->name, s));
}
float z_sapi_actor_find(ZGraphCtx *c, const char *s, float index, float cls) {
    if (!c || !isfinite(index) || index < 0 || floorf(index) != index)
        return -1;
    for (int i = 0; i < c->scene->count; i++) {
        ZEntityData *d = &c->scene->slots[i];
        if (match(d, s, cls != 0)) {
            if (index-- == 0)
                return z_script_actor_token(c, ((d->gen << 20) | (i + 1)));
        }
    }
    return -1;
}
float z_sapi_actor_count(ZGraphCtx *c, const char *s, float cls) {
    int n = 0;
    if (c)
        for (int i = 0; i < c->scene->count; i++)
            n += match(&c->scene->slots[i], s, cls != 0);
    return (float)n;
}
static ZScript *script(ZGraphCtx *c, float t) {
    if(t==0 && !c->self)return c->script;
    ZEntityData *d = z_entity_get(c->scene, actor(c, t));
    return d && (d->mask & Z_COMP_SCRIPT) ? &d->script : NULL;
}
static int slot(ZScript *s, const char *n) {
    if (s && n && *n)
        for (int i = 0; i < s->value_count; i++)
            if (!strcmp(s->value_names[i], n))
                return i;
    return -1;
}
float z_sapi_actor_get(ZGraphCtx *c, float t, const char *n, float ix) {
    ZScript *s = script(c, t);
    int i = slot(s, n);
    if (i < 0 || !isfinite(ix) || ix < 0 || ix >= 16 || floorf(ix) != ix)
        return 0;
    ZValue *v = &s->values[i];
    if (v->type == Z_VALUE_ARRAY && ix >= v->count)
        return 0;
    return ix == 0 ? s->vars[i] : (float)v->number[(int)ix];
}
void z_sapi_actor_set(ZGraphCtx *c, float t, const char *n, float ix, float value) {
    ZScript *s = script(c, t);
    int i = slot(s, n);
    if (i < 0 || !isfinite(ix) || ix < 0 || ix >= 16 || floorf(ix) != ix)
        return;
    ZValue *v = &s->values[i];
    if(v->type==Z_VALUE_STRUCT||v->type==Z_VALUE_ENUM||v->type==Z_VALUE_ACTOR_CLASS)return;
    if (v->type != Z_VALUE_ARRAY && v->type != Z_VALUE_VEC3 && ix != 0)
        return;
    if (v->type == Z_VALUE_ARRAY && ix >= v->count)
        return;
    z_value_number(v, value, (int)ix);
    if (ix == 0)
        s->vars[i] = (float)v->number[0];
}
void z_sapi_value_text(ZGraphCtx *c, float t, const char *n, const char *text, float index, bool write) {
    ZScript *s = script(c, t);
    int i = slot(s, n);
    if (i < 0 || !isfinite(index) || index < 0 || index >= 16 || floorf(index) != index)
        return;
    ZValue *v = &s->values[i];
    if (v->type != Z_VALUE_STRING &&
        !(v->type == Z_VALUE_ARRAY && v->element_type == Z_VALUE_STRING && index < v->count))
        return;
    if (v->type == Z_VALUE_STRING && index != 0)
        return;

    int j;
    for (j = 0; j < Z_SCRIPT_MAX_TEXTS; j++)
        if (!strcmp(c->script->texts[j].name, text))
            break;
    if (j == Z_SCRIPT_MAX_TEXTS)
        for (j = 0; j < Z_SCRIPT_MAX_TEXTS; j++)
            if (!c->script->texts[j].name[0]) {
                snprintf(c->script->texts[j].name, 24, "%s", text);
                break;
            }
    if (j == Z_SCRIPT_MAX_TEXTS)
        return;
    if (write)
        snprintf(s->values[i].text[(int)index], 64, "%s", c->script->texts[j].value);
    else
        snprintf(c->script->texts[j].value, 64, "%s", s->values[i].text[(int)index]);
}
void z_sapi_value_copy(ZGraphCtx *c, float t, const char *target, const char *source) {
    ZScript *s = script(c, t);
    int i = slot(s, target), j = slot(c->script, source);
    if (i < 0 || j < 0 || s->values[i].type != c->script->values[j].type ||
        s->values[i].element_type != c->script->values[j].element_type || strcmp(s->values[i].identity,c->script->values[j].identity))
        return;
    s->values[i] = c->script->values[j];
    s->vars[i] = c->script->vars[j];
}

float z_sapi_value_length(ZGraphCtx *c, float t, const char *n) {
    ZScript *s = script(c, t);
    int i = slot(s, n);
    if (i < 0)
        return 0;
    ZValue *v = &s->values[i];
    return v->type == Z_VALUE_ARRAY ? v->count : v->type == Z_VALUE_STRING ? (float)strlen(v->text[0]) : 0;
}
void z_sapi_value_resize(ZGraphCtx *c, float t, const char *n, float length) {
    ZScript *s = script(c, t);
    int i = slot(s, n);
    if (i < 0 || !isfinite(length) || length < 0 || length > Z_VALUE_ELEMENTS || floorf(length) != length)
        return;
    ZValue *v = &s->values[i];
    if(v->type==Z_VALUE_STRUCT||v->type==Z_VALUE_ENUM||v->type==Z_VALUE_ACTOR_CLASS)return;
    if (v->type != Z_VALUE_ARRAY)
        return;
    if(z_value_composite(v)){ZValue result;if(z_composite_resize(v,(int)length,&result))*v=result;return;}
    if(v->element_type==Z_VALUE_ENUM&&length>v->count) {
        ZDataType *type=z_alloc(sizeof *type);
        if(!z_data_type_load(type,v->schema)||!type->enumeration||strcmp(type->identity,v->identity)){z_free(type);return;}
        for(int j=v->count;j<(int)length;j++){v->member_ids[j]=type->members[0].id;v->integer[j]=type->members[0].enum_value;}
        z_free(type);
    }
    for (int j = (int)length; j < Z_VALUE_ELEMENTS; j++) {
        v->number[j] = 0;
        v->integer[j] = 0;
        v->text[j][0] = 0;v->member_ids[j]=0;v->member_types[j]=0;
    }
    v->count = (int)length;
    s->vars[i] = (float)v->number[0];
}

float z_sapi_reference_get(ZGraphCtx *c,float reference,const char *name) {
    ZScript *s=script(c,reference);int i=slot(s,name);if(i<0)return 0;
    int t=s->values[i].type;
    if(t==Z_VALUE_FLOAT||t==Z_VALUE_INT||t==Z_VALUE_BOOL||t==Z_VALUE_CHAR||t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)return s->vars[i];
    return z_script_temporary(c,&s->values[i]);
}
void z_sapi_reference_set(ZGraphCtx *c,float reference,const char *name,float wire) {
    ZScript *s=script(c,reference);int i=slot(s,name);if(i<0)return;
    ZValue value;if(!z_script_wire_value(c,wire,s->values[i].type,&value))return;
    if(value.element_type!=s->values[i].element_type||strcmp(value.identity,s->values[i].identity))return;
    s->values[i]=value;s->vars[i]=value.type==Z_VALUE_INT64?(float)value.integer[0]:(float)value.number[0];
}
