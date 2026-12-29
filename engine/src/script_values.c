#include "zephyra/script.h"
#include <stdio.h>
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
    return t == Z_VALUE_STRING || t == Z_VALUE_ARRAY || t == Z_VALUE_VEC3 || t == Z_VALUE_DOUBLE || t == Z_VALUE_INT64
               ? -(float)(1024 + i)
               : c->script->vars[i];
}
void z_sapi_var_set(ZGraphCtx *c, int i, float n) {
    if (!c || i < 0 || i >= Z_SCRIPT_MAX_VARS || !isfinite(n))
        return;
    int type = c->script->values[i].type;
    if (type == Z_VALUE_STRING || type == Z_VALUE_ARRAY || type == Z_VALUE_VEC3 || type == Z_VALUE_DOUBLE ||
        type == Z_VALUE_INT64) {
        if (n > -1024 || n < -(1024 + Z_SCRIPT_MAX_VARS - 1) || floorf(n) != n)
            return;
        int source = (int)(-n - 1024);
        if (c->script->values[source].type != type ||
            (type == Z_VALUE_ARRAY && c->script->values[source].element_type != c->script->values[i].element_type))
            return;
        c->script->values[i] = c->script->values[source];
    } else
        z_value_number(&c->script->values[i], n, 0);
    c->script->vars[i] = type==Z_VALUE_INT64?(float)c->script->values[i].integer[0]:(float)c->script->values[i].number[0];
}
/* Exact float token is slot+1, generation checked via cached actual handle. */

static ZEntity actor(ZGraphCtx *c, float token) {
    if (token == 0)
        return c->self;
    if (!isfinite(token) || token < 1 || token > 4096 || floorf(token) != token)
        return 0;
    ZEntity e = c->rt->actor_handles[(int)token - 1];
    return z_entity_valid(c->scene, e) ? e : 0;
}
float z_script_actor_token(ZGraphCtx *c, ZEntity e) {
    for (int i = 0; i < 4096; i++)
        if (c->rt->actor_handles[i] == e)
            return (float)(i + 1);
    for (int i = 0; i < 4096; i++)
        if (!c->rt->actor_handles[i]) {
            c->rt->actor_handles[i] = e;
            return (float)(i + 1);
        }
    return -1;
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
    if (s)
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
        s->values[i].element_type != c->script->values[j].element_type)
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
    if (v->type != Z_VALUE_ARRAY)
        return;
    for (int j = (int)length; j < Z_VALUE_ELEMENTS; j++) {
        v->number[j] = 0;
        v->integer[j] = 0;
        v->text[j][0] = 0;
    }
    v->count = (int)length;
    s->vars[i] = (float)v->number[0];
}
