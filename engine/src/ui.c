#include "zephyra/ui.h"
#include "zephyra/localization.h"
#include "zephyra/text.h"
#include "zephyra/ui_runtime.h"

#include <stdio.h>

/* ------------------------------------------------------------------- layout */

static ZRect logical_rect(const ZScene *s, ZEntity e, int w, int h);
static float display_scale = 1;
static struct {
    const ZScene *scene;
    int w, h, count;
    uint64_t hash;
    ZRect *rects;
    ZEntity *ids;
    size_t evaluations;
} cache;
void z_ui_layout_cache_clear(void) {
    z_free(cache.rects);
    z_free(cache.ids);
    memset(&cache, 0, sizeof cache);
}
void z_ui_layout_invalidate(void) {
    cache.hash = 0;
    if (cache.ids)
        memset(cache.ids, 0, (size_t)cache.count * sizeof(*cache.ids));
}
void z_ui_set_scale(float scale) {
    if (isfinite(scale) && scale >= .25f && scale <= 8 && scale != display_scale) {
        display_scale = scale;
        z_ui_layout_invalidate();
    }
}
float z_ui_scale(void) { return display_scale; }
size_t z_ui_layout_evaluations(void) { return cache.evaluations; }
void z_ui_layout_prepare(const ZScene *s, int w, int h) {
    if (!s)
        return;
    uint64_t hash = 1469598103934665603ULL;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        /* Hash only geometry dependencies: hover/colors/text do not dirty layout. */
        float values[] = {d->alive ? 1.f : 0.f,
                          d->active ? 1.f : 0.f,

                          (float)(d->mask & Z_COMP_UI),
                          (float)d->ui.anchor,
                          d->ui.offset.x,
                          d->ui.offset.y,
                          d->ui.size.x,
                          d->ui.size.y,
                          d->ui.pivot.x,
                          d->ui.pivot.y,
                          (float)d->ui.layout,
                          d->ui.spacing,
                          d->ui.padding.x,
                          d->ui.padding.y,
                          d->ui.cell.x,
                          d->ui.cell.y,
                          (float)d->ui.columns,
                          d->ui.fit_children ? 1.f : 0.f,
                          d->ui.scroll_x,
                          d->ui.scroll_y,
                          d->ui.flex_grow,
                          d->ui.flex_shrink,
                          d->ui.flex_basis,
                          d->ui.min_size.x,
                          d->ui.min_size.y,
                          d->ui.max_size.x,
                          d->ui.max_size.y,
                          d->ui.margin.x,
                          d->ui.margin.y,
                          d->ui.flex_wrap ? 1.f : 0.f,
                          (float)d->ui.justify,
                          (float)d->ui.cross_align,
                          (float)d->ui.align_self};
        uint32_t identity[] = {z_entity_handle(d, i), d->parent, d->first_child, d->next_sibling};
        const unsigned char *links = (const unsigned char *)identity;
        for (size_t k = 0; k < sizeof identity; k++) {
            hash ^= links[k];
            hash *= 1099511628211ULL;
        }
        const unsigned char *p = (const unsigned char *)values;
        for (size_t k = 0; k < sizeof values; k++) {
            hash ^= p[k];
            hash *= 1099511628211ULL;
        }
    }
    if (cache.scene != s || cache.count != s->count) {
        z_ui_layout_cache_clear();
        cache.scene = s;
        cache.count = s->count;
        cache.rects = z_alloc((size_t)(s->count ? s->count : 1) * sizeof(*cache.rects));
        cache.ids = z_alloc((size_t)(s->count ? s->count : 1) * sizeof(*cache.ids));
    }
    if (cache.hash != hash || cache.w != w || cache.h != h) {
        memset(cache.ids, 0, (size_t)cache.count * sizeof(*cache.ids));
        cache.hash = hash;
        cache.w = w;
        cache.h = h;
    }
}
ZRect z_ui_rect(const ZScene *s, ZEntity e, int w, int h) {
    ZRect r = logical_rect(s, e, (int)(w / display_scale), (int)(h / display_scale));
    r.x *= display_scale;
    r.y *= display_scale;
    r.w *= display_scale;
    r.h *= display_scale;
    return r;
}

static const ZEntityData *ui_data(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    return d && (d->mask & Z_COMP_UI) ? d : NULL;
}

static ZEntity ui_parent(const ZScene *s, const ZEntityData *d) {
    for (ZEntity p = d->parent; p; p = z_entity_get_const(s, p)->parent)
        if (ui_data(s, p))
            return p;
    return Z_NULL_ENTITY;
}

static ZRect parent_rect(const ZScene *s, const ZEntityData *d, int w, int h) {
    ZEntity p = ui_parent(s, d);
    return p ? logical_rect(s, p, w, h) : (ZRect){0, 0, (float)w, (float)h};
}

static int grid_columns(const ZUI *pu, float inner_w) {
    if (pu->columns > 0)
        return pu->columns;
    int c = (int)floorf((inner_w + pu->spacing) / (pu->cell.x + pu->spacing));
    return c < 1 ? 1 : c;
}

/* Rectangle of `child` when its direct parent arranges children (after scrolling). */
static ZRect legacy_layout_rect(const ZScene *s, ZEntity parent, ZEntity child, int w, int h) {
    const ZEntityData *pd = ui_data(s, parent);
    const ZUI *pu = &pd->ui;
    ZRect pr = logical_rect(s, parent, w, h);
    float ix = pr.x + pu->padding.x - pu->scroll_x, iy = pr.y + pu->padding.y - pu->scroll_y;
    float iw = pr.w - 2 * pu->padding.x, ih = pr.h - 2 * pu->padding.y;
    int cols = pu->layout == Z_LAYOUT_GRID ? grid_columns(pu, iw) : 1;
    float cx = ix, cy = iy;
    int idx = 0;
    for (ZEntity c = pd->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        const ZEntityData *cd = ui_data(s, c);
        if (!cd || !cd->active)
            continue;
        ZRect r = {0, 0, 0, 0};
        switch (pu->layout) {
        case Z_LAYOUT_VERTICAL:
            r = (ZRect){ix, cy, pu->fit_children ? iw : cd->ui.size.x, cd->ui.size.y};
            cy += r.h + pu->spacing;
            break;
        case Z_LAYOUT_HORIZONTAL:
            r = (ZRect){cx, iy, cd->ui.size.x, pu->fit_children ? ih : cd->ui.size.y};
            cx += r.w + pu->spacing;
            break;
        default:
            r = (ZRect){ix + (float)(idx % cols) * (pu->cell.x + pu->spacing),
                        iy + (float)(idx / cols) * (pu->cell.y + pu->spacing), pu->cell.x, pu->cell.y};
            break;
        }
        if (c == child)
            return r;
        idx++;
    }
    return (ZRect){ix, iy, 0, 0};
}

/* Flex lines use iterative freezing at min/max constraints. */
typedef struct FlexItem {
    ZEntity id;
    float main, cross, lo, hi, grow, shrink, margin, cm;
    int align;
    bool frozen;
} FlexItem;
static float flex_clamp(float v, float lo, float hi) { return fmaxf(lo, fminf(hi > 0 ? hi : 1e9f, v)); }
static ZRect flex_layout(const ZScene *s, ZEntity parent, ZEntity child, int w, int h, ZVec2 *content) {
    const ZEntityData *pd = ui_data(s, parent);
    const ZUI *u = &pd->ui;
    ZRect r = logical_rect(s, parent, w, h), result = {0};
    bool col = u->layout == Z_LAYOUT_FLEX_COLUMN;
    float avail = fmaxf(0, (col ? r.h - 2 * u->padding.y : r.w - 2 * u->padding.x));
    float cross_avail = fmaxf(0, (col ? r.w - 2 * u->padding.x : r.h - 2 * u->padding.y));
    FlexItem *a = z_alloc(sizeof(*a) * (size_t)(s->count ? s->count : 1));
    int n = 0;
    for (ZEntity c = pd->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        const ZEntityData *d = ui_data(s, c);
        if (!d || !d->active)
            continue;
        const ZUI *v = &d->ui;
        FlexItem *q = &a[n++];
        q->id = c;
        q->lo = fmaxf(0, col ? v->min_size.y : v->min_size.x);
        q->hi = col ? v->max_size.y : v->max_size.x;
        q->main = flex_clamp(v->flex_basis > 0 ? v->flex_basis : (col ? v->size.y : v->size.x), q->lo, q->hi);
        q->cross = flex_clamp(col ? v->size.x : v->size.y, col ? v->min_size.x : v->min_size.y,
                              col ? v->max_size.x : v->max_size.y);
        q->margin = fmaxf(0, col ? v->margin.y : v->margin.x);
        q->cm = fmaxf(0, col ? v->margin.x : v->margin.y);
        q->grow = fmaxf(0, v->flex_grow);
        q->shrink = fmaxf(0, v->flex_shrink) * q->main;
        q->align = v->align_self ? v->align_self - 1 : u->cross_align;
        q->frozen = false;
    }
    float cy = 0, maxmain = 0;
    for (int first = 0; first < n;) {
        int end = first;
        float used = 0, linecross = 0;
        while (end < n) {
            float next = a[end].main + 2 * a[end].margin + (end > first ? u->spacing : 0);
            if (u->flex_wrap && end > first && used + next > avail)
                break;
            used += next;
            linecross = fmaxf(linecross, a[end].cross + 2 * a[end].cm);
            end++;
        }
        if (!u->flex_wrap)
            linecross = fmaxf(linecross, cross_avail);
        float free = avail - used;
        bool grow = free > 0;
        for (int pass = 0; pass <= end - first && fabsf(free) > .001f; pass++) {
            float weight = 0;
            for (int i = first; i < end; i++)
                if (!a[i].frozen)
                    weight += grow ? a[i].grow : a[i].shrink;
            if (weight <= 0)
                break;
            float consumed = 0;
            for (int i = first; i < end; i++)
                if (!a[i].frozen) {
                    FlexItem *q = &a[i];
                    float want = q->main + free * (grow ? q->grow : q->shrink) / weight;
                    float got = flex_clamp(want, q->lo, q->hi);
                    consumed += got - q->main;
                    q->main = got;
                    if (fabsf(got - want) > .001f)
                        q->frozen = true;
                }
            free -= consumed;
        }
        float occupied = u->spacing * (end - first - 1);
        for (int i = first; i < end; i++)
            occupied += a[i].main + 2 * a[i].margin;
        float extra = fmaxf(0, avail - occupied), gap = u->spacing, x = 0;
        if (u->justify == 1)
            x = extra * .5f;
        else if (u->justify == 2)
            x = extra;
        else if (u->justify == 3 && end - first > 1)
            gap += extra / (end - first - 1);
        else if (u->justify == 4) {
            gap += extra / (end - first);
            x = extra / (2 * (end - first));
        }
        for (int i = first; i < end; i++) {
            FlexItem *q = &a[i];
            float cs = q->cross, off = q->cm;
            const ZUI *v = &ui_data(s, q->id)->ui;
            if (q->align == 3)
                cs = flex_clamp(fmaxf(0, linecross - 2 * q->cm), col ? v->min_size.x : v->min_size.y,
                                col ? v->max_size.x : v->max_size.y);
            else if (q->align == 1)
                off = (linecross - cs) * .5f;
            else if (q->align == 2)
                off = linecross - cs - q->cm;
            float mx = x + q->margin, cx = cy + off;
            ZRect item_rect =
                col ? (ZRect){r.x + u->padding.x + cx - u->scroll_x, r.y + u->padding.y + mx - u->scroll_y, cs, q->main}
                    : (ZRect){r.x + u->padding.x + mx - u->scroll_x, r.y + u->padding.y + cx - u->scroll_y, q->main,
                              cs};
            if (q->id == child)
                result = item_rect;
            if (cache.scene == s) {
                const ZEntityData *d = ui_data(s, q->id);
                int index = (int)(d - s->slots);
                if (index >= 0 && index < cache.count) {
                    cache.rects[index] = item_rect;
                    cache.ids[index] = q->id;
                }
            }
            x += q->main + 2 * q->margin + gap;
        }
        maxmain = fmaxf(maxmain, occupied);
        cy += linecross + (end < n ? u->spacing : 0);
        first = end;
    }
    if (content)
        *content = col ? (ZVec2){cy + 2 * u->padding.x, maxmain + 2 * u->padding.y}
                       : (ZVec2){maxmain + 2 * u->padding.x, cy + 2 * u->padding.y};
    z_free(a);
    return result;
}
static ZRect layout_rect(const ZScene *s, ZEntity p, ZEntity c, int w, int h) {
    return ui_data(s, p)->ui.layout >= Z_LAYOUT_FLEX_ROW ? flex_layout(s, p, c, w, h, NULL)
                                                         : legacy_layout_rect(s, p, c, w, h);
}

static ZVec2 logical_content(const ZScene *s, ZEntity e, int w, int h) {
    const ZEntityData *d = ui_data(s, e);
    if (!d || d->ui.layout == Z_LAYOUT_NONE)
        return (ZVec2){0, 0};
    const ZUI *u = &d->ui;
    if (u->layout >= Z_LAYOUT_FLEX_ROW) {
        ZVec2 extent;
        flex_layout(s, e, 0, w, h, &extent);
        return extent;
    }
    ZRect r = logical_rect(s, e, w, h);
    float iw = r.w - 2 * u->padding.x;
    int n = 0;
    float sum_w = 0, sum_h = 0;
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        const ZEntityData *cd = ui_data(s, c);
        if (!cd || !cd->active)
            continue;
        sum_w += cd->ui.size.x;
        sum_h += cd->ui.size.y;
        n++;
    }
    if (!n)
        return (ZVec2){0, 0};
    float gap = u->spacing * (float)(n - 1);
    switch (u->layout) {
    case Z_LAYOUT_VERTICAL:
        return (ZVec2){0, sum_h + gap + 2 * u->padding.y};
    case Z_LAYOUT_HORIZONTAL:
        return (ZVec2){sum_w + gap + 2 * u->padding.x, 0};
    default: {
        int cols = grid_columns(u, iw), rows = (n + cols - 1) / cols;
        return (ZVec2){(float)cols * u->cell.x + (float)(cols - 1) * u->spacing + 2 * u->padding.x,
                       (float)rows * u->cell.y + (float)(rows - 1) * u->spacing + 2 * u->padding.y};
    }
    }
}

ZVec2 z_ui_content_size(const ZScene *s, ZEntity e, int w, int h) {
    ZVec2 c = logical_content(s, e, (int)(w / display_scale), (int)(h / display_scale));
    c.x *= display_scale;
    c.y *= display_scale;
    return c;
}

static ZRect compute_rect(const ZScene *s, ZEntity e, int w, int h) {
    const ZEntityData *d = ui_data(s, e);
    if (!d)
        return (ZRect){0, 0, 0, 0};
    ZEntity pe = ui_parent(s, d);
    if (pe && d->parent == pe && ui_data(s, pe)->ui.layout != Z_LAYOUT_NONE)
        return layout_rect(s, pe, e, w, h);
    ZRect pr = parent_rect(s, d, w, h);
    const ZUI *u = &d->ui;
    if (u->anchor == Z_ANCHOR_STRETCH)
        return (ZRect){pr.x + u->offset.x, pr.y + u->offset.y, pr.w - 2 * u->offset.x, pr.h - 2 * u->offset.y};
    float ax = pr.x + pr.w * 0.5f * (float)(u->anchor % 3), ay = pr.y + pr.h * 0.5f * (float)(u->anchor / 3);
    return (ZRect){ax + u->offset.x - u->pivot.x * u->size.x, ay + u->offset.y - u->pivot.y * u->size.y, u->size.x,
                   u->size.y};
}

static ZRect logical_rect(const ZScene *s, ZEntity e, int w, int h) {
    if (cache.scene == s && (int)(cache.w / display_scale) == w && (int)(cache.h / display_scale) == h) {
        /* Entity handles are opaque; use the scene slot identity, never truncated generations. */
        const ZEntityData *d = z_entity_get_const(s, e);
        if (d) {
            int i = (int)(d - s->slots);
            if (i >= 0 && i < cache.count) {
                if (cache.ids[i] == e)
                    return cache.rects[i];
                ZRect r = compute_rect(s, e, w, h);
                cache.rects[i] = r;
                cache.ids[i] = e;
                cache.evaluations++;
                return r;
            }
        }
    }
    return compute_rect(s, e, w, h);
}

static bool contains(ZRect r, ZVec2 p) { return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h; }

static ZRect intersect(ZRect a, ZRect b) {
    float x0 = fmaxf(a.x, b.x), y0 = fmaxf(a.y, b.y), x1 = fminf(a.x + a.w, b.x + b.w),
          y1 = fminf(a.y + a.h, b.y + b.h);
    return (ZRect){x0, y0, fmaxf(0, x1 - x0), fmaxf(0, y1 - y0)};
}

/* ---------------------------------------------------------------- rendering */

static void draw_label(const ZScene *scene, const ZEntityData *d, ZRect r) {
    (void)scene;
    const ZUI *u = &d->ui;
    ZColor col =
        (u->type == Z_UI_BUTTON || u->type == Z_UI_TOGGLE || u->type == Z_UI_SLIDER || u->type == Z_UI_PROGRESS)
            ? (ZColor){1, 1, 1, 1}
            : u->color;
    ZFont *f = z_font_get(u->font[0] ? u->font : Z_DEFAULT_FONT, u->font_size * display_scale);
    if (!f)
        return;
    ZTextLayout *l = z_text_layout(f, z_loc_text(u->text), u->wrap ? r.w : 0);
    ZVec2 size = z_text_size(l);
    float x = u->align == 1 ? r.x + (r.w - size.x) * .5f : u->align == 2 ? r.x + r.w - size.x : r.x;
    z_text_draw(l, floorf(x), floorf(r.y + (r.h - size.y) * .5f), col);
    z_text_free(l);
}

/* Filled box: flat colour, textured, or 9-sliced when the element has an image and a border. */
static void draw_box(const ZUI *u, ZRect r, ZColor c) {
    const ZTexture *t = u->image[0] ? z_texture_cache_get(u->image) : NULL;
    ZMat4 m = z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1));
    if (!t || u->border <= 0) {
        z_draw_sprite(t, m, z_v2(r.w, r.h), c, (ZRect){0, 0, 1, 1}, false, true);
        return;
    }
    float b = fminf(u->border, fminf((float)t->width, (float)t->height) * 0.5f);
    float bx = fminf(b, r.w * 0.5f), by = fminf(b, r.h * 0.5f);
    float xs[4] = {r.x, r.x + bx, r.x + r.w - bx, r.x + r.w}, ys[4] = {r.y, r.y + by, r.y + r.h - by, r.y + r.h};
    float us[4] = {0, b / (float)t->width, 1 - b / (float)t->width, 1},
          vs[4] = {0, b / (float)t->height, 1 - b / (float)t->height, 1};
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            float w = xs[i + 1] - xs[i], h = ys[j + 1] - ys[j];
            if (w <= 0 || h <= 0)
                continue;
            z_draw_sprite(t, z_mat4_trs(z_v2(xs[i] + w * 0.5f, ys[j] + h * 0.5f), 0, z_v2(1, 1)), z_v2(w, h), c,
                          (ZRect){us[i], vs[j], us[i + 1] - us[i], vs[j + 1] - vs[j]}, false, true);
        }
}

static float widget_fraction(const ZUI *u) {
    float span = u->max_value - u->min_value;
    return span > 0 ? z_clamp((u->value - u->min_value) / span, 0, 1) : 0;
}

static void draw_rect(ZRect r, ZColor c) {
    z_draw_sprite(NULL, z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1)), z_v2(r.w, r.h), c,
                  (ZRect){0, 0, 1, 1}, false, true);
}

static void apply_clip(bool on, ZRect c, int h) {
    z_draw_set_scissor(on, (int)floorf(c.x), (int)floorf((float)h - (c.y + c.h)), (int)ceilf(c.w), (int)ceilf(c.h));
}

static void render_rec(const ZScene *s, ZEntity e, int w, int h, bool has_clip, ZRect clip) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !d->active)
        return;
    bool child_clip = has_clip;
    ZRect cclip = clip;
    if (d->mask & Z_COMP_UI) {
        const ZUI *u = &d->ui;
        ZRect r = z_ui_rect(s, e, w, h);
        switch (u->type) {
        case Z_UI_PANEL:
            draw_box(u, r, u->color);
            break;
        case Z_UI_SCROLL:
            draw_box(u, r, u->color);
            child_clip = true;
            cclip = has_clip ? intersect(clip, r) : r;
            break;
        case Z_UI_IMAGE: {
            draw_box(u, r, u->color);
            break;
        }
        case Z_UI_BUTTON: {
            ZColor c = (u->pressed && u->hovered)   ? u->pressed_color
                       : (u->hovered || u->focused) ? u->hover_color
                                                    : u->color;
            if (!u->interactable)
                c = (ZColor){c.r * 0.5f, c.g * 0.5f, c.b * 0.5f, c.a};
            draw_box(u, r, c);
            draw_label(s, d, r);
            break;
        }
        case Z_UI_PROGRESS: {
            draw_rect(r, u->color);
            draw_rect((ZRect){r.x, r.y, r.w * widget_fraction(u), r.h}, u->fill_color);
            draw_label(s, d, r);
            break;
        }
        case Z_UI_SLIDER: {
            float th = fminf(6.0f, r.h), hw = 14.0f, cx = r.x + hw * 0.5f + (r.w - hw) * widget_fraction(u);
            ZColor hc = u->pressed ? u->pressed_color : u->hovered ? u->hover_color : (ZColor){0.9f, 0.92f, 0.96f, 1};
            if (!u->interactable)
                hc = (ZColor){hc.r * 0.5f, hc.g * 0.5f, hc.b * 0.5f, hc.a};
            draw_rect((ZRect){r.x, r.y + (r.h - th) * 0.5f, r.w, th}, u->color);
            draw_rect((ZRect){r.x, r.y + (r.h - th) * 0.5f, cx - r.x, th}, u->fill_color);
            draw_rect((ZRect){cx - hw * 0.5f, r.y, hw, r.h}, hc);
            break;
        }
        case Z_UI_INPUT: {
            ZColor bg = u->focused
                            ? (ZColor){u->hover_color.r * 1.2f, u->hover_color.g * 1.2f, u->hover_color.b * 1.2f, 1}
                        : u->hovered ? u->hover_color
                                     : u->color;
            draw_rect(r, bg);
            draw_rect((ZRect){r.x, r.y + r.h - 2, r.w, 2}, u->focused ? u->fill_color : (ZColor){1, 1, 1, 0.15f});
            ZFont *f = z_font_get(u->font[0] ? u->font : Z_DEFAULT_FONT,
                                  (u->font_size > 0 ? u->font_size : 20) * display_scale);
            if (f) {
                const char *shown = u->text[0] ? u->text : u->hint;
                ZColor col = u->text[0] ? (ZColor){1, 1, 1, 1} : (ZColor){1, 1, 1, 0.35f};
                float y = r.y + (r.h - z_font_line_height(f)) * .5f;
                float x = r.x + 10 - u->text_scroll;
                ZRect input_clip = {r.x + 4, r.y, fmaxf(0, r.w - 8), r.h};
                apply_clip(true, has_clip ? intersect(input_clip, clip) : input_clip, h);
                z_font_draw(f, floorf(x), floorf(y), shown, col);
                if (u->focused && u->preedit[0]) {
                    ZTextLayout *base = z_text_layout(f, u->text, 0);
                    ZVec2 caret = z_text_caret(base, u->caret);
                    float pw = z_font_text_width(f, u->preedit);
                    draw_rect((ZRect){x + caret.x, y, pw, z_font_line_height(f)}, u->color);
                    z_font_draw(f, x + caret.x, y, u->preedit, (ZColor){1, 1, .6f, 1});
                    draw_rect((ZRect){x + caret.x, y + z_font_line_height(f) - 1, pw, 1}, (ZColor){1, 1, .6f, 1});
                    z_text_free(base);
                }
                if (u->focused && fmodf((float)z_time_now(), 1) < .6f) {
                    ZTextLayout *l = z_text_layout(f, u->text, 0);
                    ZVec2 caret = z_text_caret(l, u->caret);
                    draw_rect((ZRect){floorf(x + caret.x) + 1, y + 2, 2, z_font_line_height(f) - 4},
                              (ZColor){1, 1, 1, .9f});
                    z_text_free(l);
                }
                if (has_clip)
                    apply_clip(true, clip, h);
                else
                    z_draw_set_scissor(false, 0, 0, 0, 0);
            }
            break;
        }
        case Z_UI_TOGGLE: {
            float bs = fminf(r.h - 6, 24.0f);
            ZRect box = {r.x + 4, r.y + (r.h - bs) * 0.5f, bs, bs};
            ZColor bg = (u->pressed && u->hovered)   ? u->pressed_color
                        : (u->hovered || u->focused) ? u->hover_color
                                                     : u->color;
            if (!u->interactable)
                bg = (ZColor){bg.r * 0.5f, bg.g * 0.5f, bg.b * 0.5f, bg.a};
            draw_rect(box, bg);
            if (u->checked)
                draw_rect((ZRect){box.x + 4, box.y + 4, bs - 8, bs - 8}, u->fill_color);
            draw_label(s, d, (ZRect){box.x + bs + 8, r.y, r.w - bs - 12, r.h});
            break;
        }
        case Z_UI_TEXT:
            draw_label(s, d, r);
            break;
        }
        if (child_clip != has_clip || u->type == Z_UI_SCROLL)
            apply_clip(true, cclip, h);
    }
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling)
        render_rec(s, c, w, h, child_clip, cclip);
    if ((d->mask & Z_COMP_UI) && d->ui.type == Z_UI_SCROLL) {
        if (has_clip)
            apply_clip(true, clip, h);
        else
            z_draw_set_scissor(false, 0, 0, 0, 0);
        ZRect r = z_ui_rect(s, e, w, h); /* scroll bar */
        ZVec2 content = z_ui_content_size(s, e, w, h);
        if (d->ui.layout != Z_LAYOUT_HORIZONTAL && content.y > r.h) {
            float track = r.h - 8, thumb = fmaxf(20.0f, track * r.h / content.y);
            float t = d->ui.scroll_y / (content.y - r.h);
            ZMat4 m = z_mat4_trs(z_v2(r.x + r.w - 6, r.y + 4 + thumb * 0.5f + (track - thumb) * t), 0, z_v2(1, 1));
            z_draw_sprite(NULL, m, z_v2(4, thumb), (ZColor){1, 1, 1, 0.35f}, (ZRect){0, 0, 1, 1}, false, true);
        } else if (d->ui.layout == Z_LAYOUT_HORIZONTAL && content.x > r.w) {
            float track = r.w - 8, thumb = fmaxf(20.0f, track * r.w / content.x);
            float t = d->ui.scroll_x / (content.x - r.w);
            ZMat4 m = z_mat4_trs(z_v2(r.x + 4 + thumb * 0.5f + (track - thumb) * t, r.y + r.h - 6), 0, z_v2(1, 1));
            z_draw_sprite(NULL, m, z_v2(thumb, 4), (ZColor){1, 1, 1, 0.35f}, (ZRect){0, 0, 1, 1}, false, true);
        }
    }
}

void z_ui_render(const ZScene *s, int w, int h) {
    z_ui_layout_prepare(s, w, h);
    bool any = false;
    for (int i = 0; i < s->count && !any; i++)
        any = s->slots[i].alive && (s->slots[i].mask & Z_COMP_UI);
    if (!any)
        return;
    z_renderer_begin(z_mat4_ortho(0, (float)w, (float)h, 0, -1, 1));
    for (ZEntity e = s->root_first; e; e = z_entity_get_const(s, e)->next_sibling)
        render_rec(s, e, w, h, false, (ZRect){0, 0, 0, 0});
    z_renderer_end();
}

/* -------------------------------------------------------------- interaction */

static int utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static int utf8_length(const char *s) {
    int n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80)
            n++;
    return n;
}

ZEntity z_ui_text_input(ZScene *s, int w, int h, ZVec2 mouse, bool pressed, const ZInput *in) {
    ZEntity submitted = Z_NULL_ENTITY;
    if (pressed) { /* focus follows clicks */
        ZEntity over = z_ui_pick(s, w, h, mouse);
        for (int i = 0; i < s->count; i++) {
            ZEntityData *d = &s->slots[i];
            if (d->alive && (d->mask & Z_COMP_UI) && d->ui.type == Z_UI_INPUT)
                d->ui.focused =
                    d->ui.interactable && over == z_entity_handle(d, i) && z_entity_active_in_hierarchy(s, over);
        }
    }
    if (!in)
        return submitted;
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI) || d->ui.type != Z_UI_INPUT || !d->ui.focused)
            continue;
        ZUI *u = &d->ui;
        snprintf(u->preedit, sizeof u->preedit, "%s", in->composing ? in->composition : "");
        u->preedit_cursor = in->composition_cursor;
        size_t cap = sizeof u->text - 1;
        int limit = u->max_chars > 0 ? u->max_chars : (int)cap;
        ZFont *f =
            z_font_get(u->font[0] ? u->font : Z_DEFAULT_FONT, (u->font_size > 0 ? u->font_size : 20) * display_scale);
        ZTextLayout *layout = z_text_layout(f, u->text, 0);
        u->caret = layout ? z_text_cluster(layout, u->caret, 0) : (int)strlen(u->text);
        if (pressed) {
            ZRect r = z_ui_rect(s, z_entity_handle(d, i), w, h);
            float x = r.x + 10 - u->text_scroll;
            u->caret = layout ? z_text_hit(layout, z_v2(mouse.x - x, 0)) : (int)strlen(u->text);
        }
        if (!in->composing && !in->composition_changed) {
            if (in->key_typed[Z_KEY_LEFT])
                u->caret = z_text_cluster(layout, u->caret, -1);
            if (in->key_typed[Z_KEY_RIGHT])
                u->caret = z_text_cluster(layout, u->caret, 1);
            if (in->key_typed[Z_KEY_HOME])
                u->caret = 0;
            if (in->key_typed[Z_KEY_END])
                u->caret = (int)strlen(u->text);
            int start = u->caret, end = start;
            if (in->key_typed[Z_KEY_BACKSPACE])
                start = layout ? z_text_cluster(layout, start, -1) : z_text_grapheme(u->text, start, -1);
            if (in->key_typed[Z_KEY_DELETE])
                end = layout ? z_text_cluster(layout, end, 1) : z_text_grapheme(u->text, end, 1);
            if (start != end) {
                memmove(u->text + start, u->text + end, strlen(u->text + end) + 1);
                u->caret = start;
            }
        }
        z_text_free(layout);
        for (int k = 0; k < in->char_count; k++) {
            uint32_t cp = in->chars[k];
            if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) || cp < 32)
                continue;
            char enc[4];
            int n = utf8_encode(cp, enc);
            size_t len = strlen(u->text);
            if (utf8_length(u->text) >= limit || len + (size_t)n > cap)
                continue;
            memmove(u->text + u->caret + n, u->text + u->caret, len - (size_t)u->caret + 1);
            memcpy(u->text + u->caret, enc, (size_t)n);
            u->caret += n;
        }
        if (f) {
            ZTextLayout *current = z_text_layout(f, u->text, 0);
            float cx = z_text_caret(current, u->caret).x;
            ZRect r = z_ui_rect(s, z_entity_handle(d, i), w, h);
            float visible = fmaxf(1, r.w - 24), preedit_width = z_font_text_width(f, u->preedit);
            float end = cx + preedit_width;
            if (cx < u->text_scroll)
                u->text_scroll = cx;
            if (end > u->text_scroll + visible)
                u->text_scroll = end - visible;
            u->text_scroll = z_clamp(u->text_scroll, 0, fmaxf(0, z_text_size(current).x + preedit_width - visible));
            z_text_free(current);
        }
        if (!in->composing && !in->composition_changed && in->key_pressed[Z_KEY_ENTER]) {
            u->focused = false;
            submitted = z_entity_handle(d, i);
        }
        if (in->key_pressed[Z_KEY_ESCAPE])
            u->focused = false;
    }
    return submitted;
}

static ZEntity pick_rec(const ZScene *s, ZEntity e, int w, int h, ZVec2 p, bool has_clip, ZRect clip) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !d->active)
        return Z_NULL_ENTITY;
    ZEntity hit = Z_NULL_ENTITY;
    bool child_clip = has_clip;
    ZRect cclip = clip;
    if (d->mask & Z_COMP_UI) {
        ZRect r = z_ui_rect(s, e, w, h);
        if (contains(r, p) && (!has_clip || contains(clip, p)))
            hit = e;
        if (d->ui.type == Z_UI_SCROLL) {
            child_clip = true;
            cclip = has_clip ? intersect(clip, r) : r;
        }
    }
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        ZEntity ch = pick_rec(s, c, w, h, p, child_clip, cclip);
        if (ch)
            hit = ch; /* later siblings and children draw on top */
    }
    return hit;
}

ZEntity z_ui_pick(const ZScene *s, int w, int h, ZVec2 p) {
    z_ui_layout_prepare(s, w, h);
    ZEntity hit = Z_NULL_ENTITY;
    for (ZEntity e = s->root_first; e; e = z_entity_get_const(s, e)->next_sibling) {
        ZEntity r = pick_rec(s, e, w, h, p, false, (ZRect){0, 0, 0, 0});
        if (r)
            hit = r;
    }
    return hit;
}

static void clamp_scroll(ZScene *s, ZEntity e, int w, int h) {
    ZEntityData *d = z_entity_get(s, e);
    ZRect r = z_ui_rect(s, e, w, h);
    ZVec2 c = z_ui_content_size(s, e, w, h);
    d->ui.scroll_x = z_clamp(d->ui.scroll_x, 0, fmaxf(0, (c.x - r.w) / display_scale));
    d->ui.scroll_y = z_clamp(d->ui.scroll_y, 0, fmaxf(0, (c.y - r.h) / display_scale));
}

bool z_ui_scroll(ZScene *s, int w, int h, ZVec2 mouse, float wheel) {
    ZEntity best = Z_NULL_ENTITY;
    float best_area = 1e30f;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI) || d->ui.type != Z_UI_SCROLL)
            continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e))
            continue;
        ZRect r = z_ui_rect(s, e, w, h);
        if (contains(r, mouse) && r.w * r.h < best_area) {
            best = e;
            best_area = r.w * r.h;
        } /* innermost wins */
    }
    ZEntityData *d = z_entity_get(s, best);
    if (!d || wheel == 0)
        return false;
    if ((d->ui.layout == Z_LAYOUT_HORIZONTAL || (d->ui.layout == Z_LAYOUT_FLEX_ROW && !d->ui.flex_wrap)))
        d->ui.scroll_x -= wheel * 48.0f;
    else
        d->ui.scroll_y -= wheel * 48.0f;
    clamp_scroll(s, best, w, h);
    z_ui_layout_invalidate();
    return true;
}

int z_ui_update(ZScene *s, int w, int h, ZVec2 mouse, bool down, ZEntity *clicked, int max) {
    static bool prev_down;
    bool edge = down && !prev_down;
    prev_down = down;
    int n = 0;
    ZEntity over = z_ui_pick(s, w, h, mouse);
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI))
            continue;
        ZEntity e = z_entity_handle(d, i);
        if (d->ui.type == Z_UI_SCROLL) {
            clamp_scroll(s, e, w, h);
            continue;
        }
        if (d->ui.type == Z_UI_INPUT) {
            d->ui.hovered = d->ui.interactable && over == e;
            continue;
        }
        if (d->ui.type != Z_UI_BUTTON && d->ui.type != Z_UI_SLIDER && d->ui.type != Z_UI_TOGGLE)
            continue;
        bool hover = d->ui.interactable && over == e && z_entity_active_in_hierarchy(s, e);
        if (edge && hover)
            d->ui.pressed = true; /* armed on press ... */
        if (d->ui.type == Z_UI_SLIDER && d->ui.pressed &&
            down) { /* dragging follows the mouse even outside the track */
            ZRect r = z_ui_rect(s, e, w, h);
            float t = z_clamp((mouse.x - r.x - 7.0f) / fmaxf(1.0f, r.w - 14.0f), 0, 1);
            d->ui.value = d->ui.min_value + t * (d->ui.max_value - d->ui.min_value);
        }
        if (!down) { /* ... fires on release over the same button */
            bool fire = d->ui.pressed && (hover || d->ui.type == Z_UI_SLIDER);
            if (fire && d->ui.type == Z_UI_TOGGLE)
                d->ui.checked = !d->ui.checked;
            if (fire && n < max)
                clicked[n++] = e;
            d->ui.pressed = false;
        }
        d->ui.hovered = hover;
    }
    return n;
}
