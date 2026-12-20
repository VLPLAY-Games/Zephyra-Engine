#include "zephyra/ui_runtime.h"
#include "zephyra/localization.h"
#include <stdio.h>
#define PROPS 128
#define BINDS 256
#define STYLES 64
#define ANIMS 64
typedef struct Property {
    unsigned generation;
    bool alive, dirty;
    ZUIValue value;
    char text[512];
} Property;
typedef struct Binding {
    ZEntity entity;
    ZUIField field;
    ZUIProperty property;
    bool two_way;
    ZUIValue last;
    char last_text[128];
} Binding;
typedef struct Styled {
    ZEntity entity;
    ZColor from, to;
    float time, duration;
    int state;
} Styled;
typedef struct Animation {
    ZEntity entity;
    int field;
    float from, to, time, duration;
    int easing;
} Animation;
struct ZUIRuntime {
    ZScene *scene;
    Property props[PROPS];
    Binding binds[BINDS];
    ZUIStyle styles[STYLES];
    int style_count;
    Styled *styled;
    int styled_count;
    Animation animations[ANIMS];
    ZEntity focus;
    uint64_t locale;
    bool styles_dirty;
};
static Property *property(ZUIRuntime *u, ZUIProperty id) {
    unsigned index = id & 255, generation = id >> 8;
    return index && index <= PROPS && u->props[index - 1].alive && u->props[index - 1].generation == generation
               ? &u->props[index - 1]
               : NULL;
}
static ZEntityData *element(ZUIRuntime *u, ZEntity e) {
    ZEntityData *d = z_entity_get(u->scene, e);
    return d && (d->mask & Z_COMP_UI) ? d : NULL;
}
static bool compatible(ZUIField f, ZUIValueType t) {
    return f == Z_UI_BIND_TEXT ? t == Z_UI_STRING : f == Z_UI_BIND_VALUE ? t == Z_UI_NUMBER : t == Z_UI_BOOLEAN;
}
static bool value_equal(ZUIValue a, ZUIValue b) {
    return a.type == b.type && (a.type == Z_UI_STRING   ? !strcmp(a.string ? a.string : "", b.string ? b.string : "")
                                : a.type == Z_UI_NUMBER ? a.number == b.number
                                                        : a.boolean == b.boolean);
}
ZUIRuntime *z_ui_runtime_create(ZScene *s) {
    if (!s)
        return NULL;
    ZUIRuntime *u = z_alloc(sizeof(*u));
    u->scene = s;
    u->locale = z_loc_revision();
    return u;
}
void z_ui_runtime_free(ZUIRuntime *u) {
    if (u) {
        z_free(u->styled);
        z_free(u);
    }
}
ZUIProperty z_ui_property_create(ZUIRuntime *u, ZUIValue v) {
    if (!u)
        return 0;
    for (int i = 0; i < PROPS; i++)
        if (!u->props[i].alive && u->props[i].generation < 0xffffff) {
            Property *p = &u->props[i];
            p->generation++;
            p->alive = true;
            p->value.type = v.type;
            ZUIProperty id = (p->generation << 8) | (unsigned)(i + 1);
            if (!z_ui_property_set(u, id, v)) {
                p->alive = false;
                return 0;
            }
            p->dirty = true;
            return id;
        }
    return 0;
}
bool z_ui_property_set(ZUIRuntime *u, ZUIProperty id, ZUIValue v) {
    Property *p = u ? property(u, id) : NULL;
    if (!p || p->value.type != v.type || v.type < 0 || v.type > Z_UI_STRING)
        return false;
    if (v.type == Z_UI_NUMBER && !isfinite(v.number))
        return false;
    if (v.type == Z_UI_STRING && (!v.string || strlen(v.string) >= sizeof p->text))
        return false;
    if ((v.type != Z_UI_STRING || p->value.string) && value_equal(p->value, v))
        return true;
    p->value = v;
    if (v.type == Z_UI_STRING) {
        memmove(p->text, v.string, strlen(v.string) + 1);
        p->value.string = p->text;
    }
    p->dirty = true;
    return true;
}
bool z_ui_property_get(ZUIRuntime *u, ZUIProperty id, ZUIValue *out) {
    Property *p = u ? property(u, id) : NULL;
    if (!p || !out)
        return false;
    *out = p->value;
    return true;
}
void z_ui_property_destroy(ZUIRuntime *u, ZUIProperty id) {
    Property *p = u ? property(u, id) : NULL;
    if (!p)
        return;
    p->alive = false;
    for (int i = 0; i < BINDS; i++)
        if (u->binds[i].property == id)
            memset(&u->binds[i], 0, sizeof(Binding));
}
void z_ui_unbind(ZUIRuntime *u, ZEntity e, ZUIField f) {
    if (u)
        for (int i = 0; i < BINDS; i++)
            if (u->binds[i].entity == e && u->binds[i].field == f)
                memset(&u->binds[i], 0, sizeof(Binding));
}
bool z_ui_bind(ZUIRuntime *u, ZEntity e, ZUIField f, ZUIProperty id, bool two) {
    Property *p = u ? property(u, id) : NULL;
    if (!p || !element(u, e) || f < 0 || f > Z_UI_BIND_ENABLED || !compatible(f, p->value.type))
        return false;
    z_ui_unbind(u, e, f);
    for (int i = 0; i < BINDS; i++)
        if (!u->binds[i].entity) {
            u->binds[i] = (Binding){.entity = e, .field = f, .property = id, .two_way = two};
            p->dirty = true;
            return true;
        }
    return false;
}
static void remember(Binding *b, ZUIValue v) {
    b->last = v;
    if (v.type == Z_UI_STRING) {
        snprintf(b->last_text, sizeof b->last_text, "%s", v.string);
        b->last.string = b->last_text;
    }
}
static ZUIValue read_field(const ZUI *v, ZUIField f) {
    return f == Z_UI_BIND_TEXT ? (ZUIValue){.type = Z_UI_STRING, .string = v->text}
           : f == Z_UI_BIND_VALUE
               ? (ZUIValue){.type = Z_UI_NUMBER, .number = v->value}
               : (ZUIValue){.type = Z_UI_BOOLEAN, .boolean = f == Z_UI_BIND_CHECKED ? v->checked : v->interactable};
}
static void utf8_copy(char *out, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)s[n] & 192) == 128)
            n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}
static void write_field(ZUI *v, ZUIField f, ZUIValue value) {
    if (f == Z_UI_BIND_TEXT)
        utf8_copy(v->text, sizeof v->text, z_loc_text(value.string));
    else if (f == Z_UI_BIND_VALUE)
        v->value = (float)value.number;
    else if (f == Z_UI_BIND_CHECKED)
        v->checked = value.boolean;
    else
        v->interactable = value.boolean;
}
void z_ui_runtime_feedback(ZUIRuntime *u) {
    if (!u)
        return;
    for (int i = 0; i < BINDS; i++) {
        Binding *b = &u->binds[i];
        if (!b->entity || !b->two_way)
            continue;
        ZEntityData *d = element(u, b->entity);
        if (!d) {
            memset(b, 0, sizeof(*b));
            continue;
        }
        ZUIValue v = read_field(&d->ui, b->field);
        if (!value_equal(v, b->last)) {
            z_ui_property_set(u, b->property, v);
            remember(b, v);
        }
    }
}
static int style_index(ZUIRuntime *u, const char *name) {
    for (int i = 0; i < u->style_count; i++)
        if (!strcmp(u->styles[i].name, name))
            return i;
    return -1;
}
bool z_ui_style_set(ZUIRuntime *u, const ZUIStyle *s) {
    if (!u || !s || !s->name[0] || !memchr(s->name, 0, sizeof s->name) || !memchr(s->parent, 0, sizeof s->parent) ||
        !memchr(s->font, 0, sizeof s->font) || !isfinite(s->transition) || s->transition < 0)
        return false;
    int index = style_index(u, s->name);
    if (index < 0) {
        if (u->style_count == STYLES)
            return false;
        index = u->style_count;
    }
    const char *parent = s->parent;
    for (int n = 0; *parent; n++) {
        if (n >= STYLES || !strcmp(parent, s->name))
            return false;
        int p = style_index(u, parent);
        if (p < 0)
            return false;
        parent = u->styles[p].parent;
    }
    u->styles[index] = *s;
    if (index == u->style_count)
        u->style_count++;
    u->styles_dirty = true;
    return true;
}
static void resolve(ZUIRuntime *u, int index, ZUIStyle *out) {
    if (index < 0)
        return;
    const ZUIStyle *s = &u->styles[index];
    resolve(u, style_index(u, s->parent), out);
    if (s->mask & Z_UI_STYLE_COLOR) {
        out->normal = s->normal;
        out->hover = s->hover;
        out->pressed = s->pressed;
        out->disabled = s->disabled;
        out->transition = s->transition;
    }
    if (s->mask & Z_UI_STYLE_FONT) {
        memcpy(out->font, s->font, sizeof out->font);
        out->font_size = s->font_size;
    }
    if (s->mask & Z_UI_STYLE_SIZE)
        out->size = s->size;
    if (s->mask & Z_UI_STYLE_FILL)
        out->fill = s->fill;
    out->mask |= s->mask;
}
static ZColor mix(ZColor a, ZColor b, float t) {
    return (ZColor){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
void z_ui_runtime_update(ZUIRuntime *u, float dt, int w, int h) {
    if (!u || !isfinite(dt) || dt < 0)
        return;
    bool locale = u->locale != z_loc_revision();
    u->locale = z_loc_revision();
    for (int i = 0; i < BINDS; i++) {
        Binding *b = &u->binds[i];
        if (!b->entity)
            continue;
        Property *p = property(u, b->property);
        ZEntityData *d = element(u, b->entity);
        if (!p || !d) {
            memset(b, 0, sizeof(*b));
            continue;
        }
        if (p->dirty || locale) {
            write_field(&d->ui, b->field, p->value);
            remember(b, read_field(&d->ui, b->field));
        }
    }
    for (int i = 0; i < PROPS; i++)
        u->props[i].dirty = false;
    /* Theme discovery is rebuilt only when topology/style assignment changes. */
    if (u->styled_count != u->scene->count) {
        z_free(u->styled);
        u->styled = z_alloc((size_t)(u->scene->count ? u->scene->count : 1) * sizeof(Styled));
        u->styled_count = u->scene->count;
        u->styles_dirty = true;
    }
    for (int i = 0; i < u->scene->count; i++) {
        ZEntityData *d = &u->scene->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI))
            continue;
        ZUI *v = &d->ui;
        const char *name = v->style_name;
        for (ZEntity p = d->parent; !*name && p;) {
            ZEntityData *pd = z_entity_get(u->scene, p);
            if (!pd)
                break;
            if (pd->mask & Z_COMP_UI)
                name = pd->ui.style_name;
            p = pd->parent;
        }
        int index = style_index(u, name);
        if (index < 0)
            continue;
        ZUIStyle s = {0};
        resolve(u, index, &s);
        unsigned mask = s.mask & ~v->style_overrides;
        if (mask & Z_UI_STYLE_FONT) {
            snprintf(v->font, sizeof v->font, "%s", s.font);
            v->font_size = s.font_size;
        }
        if (mask & Z_UI_STYLE_SIZE)
            v->size = s.size;
        if (mask & Z_UI_STYLE_FILL)
            v->fill_color = s.fill;
        if (mask & Z_UI_STYLE_COLOR) {
            Styled *state = &u->styled[i];
            int next = !v->interactable ? 3 : v->pressed ? 2 : v->hovered || u->focus == z_entity_handle(d, i) ? 1 : 0;
            ZColor target = next == 3 ? s.disabled : next == 2 ? s.pressed : next == 1 ? s.hover : s.normal;
            if (state->entity != z_entity_handle(d, i) || memcmp(&target, &state->to, sizeof target)) {
                state->entity = z_entity_handle(d, i);
                state->from = v->color;
                state->to = target;
                state->time = 0;
                state->duration = s.transition;
            }
            state->time += dt;
            float t = state->duration > 0 ? fminf(1, state->time / state->duration) : 1;
            t = t * t * (3 - 2 * t);
            v->color = mix(state->from, state->to, t);
            v->hover_color = v->pressed_color = v->color;
            state->state = next;
        }
    }
    for (int i = 0; i < ANIMS; i++) {
        Animation *a = &u->animations[i];
        if (!a->entity)
            continue;
        ZEntityData *d = element(u, a->entity);
        if (!d) {
            a->entity = 0;
            continue;
        }
        a->time += dt;
        float t = a->duration > 0 ? fminf(1, a->time / a->duration) : 1;
        if (a->easing == 1)
            t = t * t * (3 - 2 * t);
        else if (a->easing == 2)
            t = 1 - (1 - t) * (1 - t);
        float value = a->from + (a->to - a->from) * t;
        if (a->field == Z_UI_ANIM_WIDTH)
            d->ui.size.x = fmaxf(0, value);
        else if (a->field == Z_UI_ANIM_HEIGHT)
            d->ui.size.y = fmaxf(0, value);
        else if (a->field == Z_UI_ANIM_X)
            d->ui.offset.x = value;
        else if (a->field == Z_UI_ANIM_Y)
            d->ui.offset.y = value;
        else if (a->field == Z_UI_ANIM_ALPHA)
            d->ui.color.a = z_clamp(value, 0, 1);
        else
            d->ui.value = value;
        if (a->time >= a->duration)
            a->entity = 0;
    }
    u->styles_dirty = false;
    z_ui_layout_prepare(u->scene, w, h);
}
void z_ui_animation_cancel(ZUIRuntime *u, ZEntity e, int f) {
    if (u)
        for (int i = 0; i < ANIMS; i++)
            if (u->animations[i].entity == e && u->animations[i].field == f)
                u->animations[i].entity = 0;
}
bool z_ui_animate(ZUIRuntime *u, ZEntity e, int f, float target, float seconds, int easing) {
    if (!u || !isfinite(target) || !isfinite(seconds) || seconds < 0 ||
        (f != Z_UI_BIND_VALUE && (f < Z_UI_ANIM_WIDTH || f > Z_UI_ANIM_ALPHA)) || easing < 0 || easing > 2)
        return false;
    ZEntityData *d = element(u, e);
    if (!d)
        return false;
    z_ui_animation_cancel(u, e, f);
    for (int i = 0; i < ANIMS; i++)
        if (!u->animations[i].entity) {
            float from = f == Z_UI_ANIM_WIDTH    ? d->ui.size.x
                         : f == Z_UI_ANIM_HEIGHT ? d->ui.size.y
                         : f == Z_UI_ANIM_X      ? d->ui.offset.x
                         : f == Z_UI_ANIM_Y      ? d->ui.offset.y
                         : f == Z_UI_ANIM_ALPHA  ? d->ui.color.a
                                                 : d->ui.value;
            u->animations[i] = (Animation){e, f, from, target, 0, seconds, easing};
            return true;
        }
    return false;
}
static bool focusable(ZUIRuntime *u, ZEntity e) {
    ZEntityData *d = element(u, e);
    return d && d->ui.interactable && z_entity_active_in_hierarchy(u->scene, e) &&
           (d->ui.type == Z_UI_BUTTON || d->ui.type == Z_UI_SLIDER || d->ui.type == Z_UI_TOGGLE ||
            d->ui.type == Z_UI_INPUT);
}
ZEntity z_ui_focus(const ZUIRuntime *u) { return u ? u->focus : 0; }
bool z_ui_focus_set(ZUIRuntime *u, ZEntity e) {
    if (!u || (e && !focusable(u, e)))
        return false;
    if (e == u->focus)
        return true;
    ZEntityData *old = element(u, u->focus);
    if (old)
        old->ui.focused = false;
    u->focus = e;
    ZEntityData *d = element(u, e);
    if (d)
        d->ui.focused = true;
    return true;
}
ZEntity z_ui_navigate(ZUIRuntime *u, ZUINavigation nav, int w, int h) {
    if (!u)
        return 0;
    if (nav.cancel) {
        z_ui_focus_set(u, 0);
        return 0;
    }
    if (!focusable(u, u->focus))
        u->focus = 0;
    ZEntityData *editing = element(u, u->focus);
    if (editing && editing->ui.type == Z_UI_INPUT && editing->ui.focused) {
        nav.left = false;
        nav.right = false;
    }
    ZEntity selected = u->focus;
    int current = -1;
    for (int i = 0; i < u->scene->count; i++)
        if (u->scene->slots[i].alive && z_entity_handle(&u->scene->slots[i], i) == u->focus)
            current = i;
    if (nav.next || nav.previous || (!selected && (nav.up || nav.down || nav.left || nav.right || nav.submit))) {
        int dir = nav.previous ? -1 : 1, n = u->scene->count;
        for (int k = 1; k <= n; k++) {
            int i = (current + dir * k + n * 2) % n;
            ZEntityData *d = &u->scene->slots[i];
            ZEntity e = z_entity_handle(d, i);
            if (d->alive && focusable(u, e)) {
                selected = e;
                break;
            }
        }
    } else if ((nav.left || nav.right) && element(u, u->focus)->ui.type == Z_UI_SLIDER) {
        ZUI *v = &element(u, u->focus)->ui;
        float step = (v->max_value - v->min_value) * .05f;
        v->value = z_clamp(v->value + (nav.right ? step : -step), v->min_value, v->max_value);
        z_ui_runtime_feedback(u);
        return u->focus;
    } else if (nav.up || nav.down || nav.left || nav.right) {
        ZRect r = z_ui_rect(u->scene, u->focus, w, h);
        float best = 1e30f;
        for (int i = 0; i < u->scene->count; i++) {
            ZEntityData *d = &u->scene->slots[i];
            ZEntity e = z_entity_handle(d, i);
            if (!d->alive || e == u->focus || !focusable(u, e))
                continue;
            ZRect q = z_ui_rect(u->scene, e, w, h);
            float dx = q.x + q.w * .5f - r.x - r.w * .5f, dy = q.y + q.h * .5f - r.y - r.h * .5f;
            float forward = nav.right  ? dx
                            : nav.left ? -dx
                            : nav.down ? dy
                                       : -dy,
                  cross = (nav.left || nav.right) ? dy : dx;
            float score = forward + fabsf(cross) * 3;
            if (forward > 0 && score < best) {
                best = score;
                selected = e;
            }
        }
    }
    z_ui_focus_set(u, selected);
    ZEntityData *d = element(u, selected);
    if (d) {
        for (ZEntity p = d->parent; p;) {
            ZEntityData *pd = element(u, p);
            if (!pd)
                break;
            if (pd->ui.type == Z_UI_SCROLL) {
                ZRect r = z_ui_rect(u->scene, selected, w, h), pr = z_ui_rect(u->scene, p, w, h);
                if (r.y < pr.y)
                    pd->ui.scroll_y += (r.y - pr.y) / z_ui_scale();
                else if (r.y + r.h > pr.y + pr.h)
                    pd->ui.scroll_y += (r.y + r.h - pr.y - pr.h) / z_ui_scale();
            }
            p = pd->parent;
        }
        if (nav.submit) {
            if (d->ui.type == Z_UI_INPUT) {
                d->ui.focused = true;
                return 0;
            }
            if (d->ui.type == Z_UI_TOGGLE)
                d->ui.checked = !d->ui.checked;
            z_ui_runtime_feedback(u);
            return selected;
        }
    }
    return 0;
}
