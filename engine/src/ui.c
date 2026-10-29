#include "zephyra/ui.h"
#include "zephyra/localization.h"

#include <stdio.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

/* -------------------------------------------------------------------- fonts */

#define ATLAS 1024
#define ASCII_FIRST 32
#define ASCII_COUNT 95
#define CYR_FIRST 0x400
#define CYR_COUNT 256

struct ZFont {
    char path[256];
    float size;
    stbtt_packedchar ascii[ASCII_COUNT], cyr[CYR_COUNT];
    unsigned char *bitmap;   /* kept until the GL texture is created */
    ZTexture atlas;
    float ascent, descent, line_height;
    bool ok;
};

static ZFont *g_fonts[32];
static int g_font_count;

static const stbtt_packedchar *glyph(const ZFont *f, uint32_t cp) {
    if (cp >= ASCII_FIRST && cp < ASCII_FIRST + ASCII_COUNT) return &f->ascii[cp - ASCII_FIRST];
    if (cp >= CYR_FIRST && cp < CYR_FIRST + CYR_COUNT) return &f->cyr[cp - CYR_FIRST];
    return &f->ascii['?' - ASCII_FIRST];
}

static uint32_t next_codepoint(const char **p) {
    const unsigned char *s = (const unsigned char *)*p;
    uint32_t cp; int len;
    if (s[0] < 0x80) { cp = s[0]; len = 1; }
    else if ((s[0] >> 5) == 6) { cp = s[0] & 0x1F; len = 2; }
    else if ((s[0] >> 4) == 14) { cp = s[0] & 0x0F; len = 3; }
    else if ((s[0] >> 3) == 30) { cp = s[0] & 0x07; len = 4; }
    else { *p += 1; return '?'; }
    for (int i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80) { *p += i; return '?'; }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    *p += len;
    return cp;
}

ZFont *z_font_get(const char *path, float size) {
    if (!path || !path[0]) return NULL;
    if (size < 6) size = 6;
    if (size > 64) size = 64;
    size = floorf(size + 0.5f);
    for (int i = 0; i < g_font_count; i++)
        if (g_fonts[i]->size == size && !strcmp(g_fonts[i]->path, path)) return g_fonts[i]->ok ? g_fonts[i] : NULL;
    if (g_font_count >= (int)Z_ARRAY_LEN(g_fonts)) return NULL;
    ZFont *f = z_alloc(sizeof *f);
    snprintf(f->path, sizeof f->path, "%s", path);
    f->size = size;
    g_fonts[g_font_count++] = f;

    size_t n;
    unsigned char *ttf = (unsigned char *)z_read_file(path, &n);
    if (!ttf) { Z_ERROR("Font '%s' not found", path); return NULL; }
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) { Z_ERROR("Font '%s' is not a valid TTF", path); z_free(ttf); return NULL; }
    f->bitmap = z_alloc((size_t)ATLAS * ATLAS);
    stbtt_pack_context pc;
    stbtt_PackBegin(&pc, f->bitmap, ATLAS, ATLAS, 0, 1, NULL);
    stbtt_PackFontRange(&pc, ttf, 0, size, ASCII_FIRST, ASCII_COUNT, f->ascii);
    stbtt_PackFontRange(&pc, ttf, 0, size, CYR_FIRST, CYR_COUNT, f->cyr);
    stbtt_PackEnd(&pc);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    float scale = stbtt_ScaleForPixelHeight(&info, size);
    f->ascent = (float)asc * scale;
    f->descent = (float)desc * scale;
    f->line_height = (float)(asc - desc + gap) * scale;
    z_free(ttf);
    f->ok = true;
    return f;
}

void z_font_cache_clear(void) {
    for (int i = 0; i < g_font_count; i++) {
        z_texture_destroy(&g_fonts[i]->atlas);
        z_free(g_fonts[i]->bitmap);
        z_free(g_fonts[i]);
    }
    g_font_count = 0;
}

static void ensure_atlas(ZFont *f) {
    if (f->atlas.id || !f->bitmap) return;
    unsigned char *rgba = z_alloc((size_t)ATLAS * ATLAS * 4);
    for (int i = 0; i < ATLAS * ATLAS; i++) { rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255; rgba[i * 4 + 3] = f->bitmap[i]; }
    f->atlas = z_texture_create(rgba, ATLAS, ATLAS, true);
    z_free(rgba);
    z_free(f->bitmap);
    f->bitmap = NULL;
}

float z_font_text_width(ZFont *f, const char *text) {
    float w = 0;
    for (const char *p = text; *p;) w += glyph(f, next_codepoint(&p))->xadvance;
    return w;
}

float z_font_line_height(ZFont *f) { return f->line_height; }

void z_font_draw(ZFont *f, float x, float y, const char *text, ZColor color) {
    ensure_atlas(f);
    float bx = x, by = y + f->ascent;   /* baseline */
    for (const char *p = text; *p;) {
        uint32_t cp = next_codepoint(&p);
        if (cp == '\n') { bx = x; by += f->line_height; continue; }
        const stbtt_packedchar *g = glyph(f, cp);
        stbtt_aligned_quad q;
        float cx = bx, cy = by;
        float tmpx = cx, tmpy = cy;
        stbtt_GetPackedQuad(g, ATLAS, ATLAS, 0, &tmpx, &tmpy, &q, 0);
        (void)cy;
        float w = q.x1 - q.x0, h = q.y1 - q.y0;
        if (w > 0 && h > 0) {
            ZMat4 m = z_mat4_trs(z_v2((q.x0 + q.x1) * 0.5f, (q.y0 + q.y1) * 0.5f), 0, z_v2(1, 1));
            z_draw_sprite(&f->atlas, m, z_v2(w, h), color, (ZRect){q.s0, q.t0, q.s1 - q.s0, q.t1 - q.t0}, false, true);
        }
        bx += g->xadvance;
    }
}

/* ------------------------------------------------------------------- layout */

static const ZEntityData *ui_data(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    return d && (d->mask & Z_COMP_UI) ? d : NULL;
}

static ZEntity ui_parent(const ZScene *s, const ZEntityData *d) {
    for (ZEntity p = d->parent; p; p = z_entity_get_const(s, p)->parent)
        if (ui_data(s, p)) return p;
    return Z_NULL_ENTITY;
}

static ZRect parent_rect(const ZScene *s, const ZEntityData *d, int w, int h) {
    ZEntity p = ui_parent(s, d);
    return p ? z_ui_rect(s, p, w, h) : (ZRect){0, 0, (float)w, (float)h};
}

static int grid_columns(const ZUI *pu, float inner_w) {
    if (pu->columns > 0) return pu->columns;
    int c = (int)floorf((inner_w + pu->spacing) / (pu->cell.x + pu->spacing));
    return c < 1 ? 1 : c;
}

/* Rectangle of `child` when its direct parent arranges children (after scrolling). */
static ZRect layout_rect(const ZScene *s, ZEntity parent, ZEntity child, int w, int h) {
    const ZEntityData *pd = ui_data(s, parent);
    const ZUI *pu = &pd->ui;
    ZRect pr = z_ui_rect(s, parent, w, h);
    float ix = pr.x + pu->padding.x - pu->scroll_x, iy = pr.y + pu->padding.y - pu->scroll_y;
    float iw = pr.w - 2 * pu->padding.x, ih = pr.h - 2 * pu->padding.y;
    int cols = pu->layout == Z_LAYOUT_GRID ? grid_columns(pu, iw) : 1;
    float cx = ix, cy = iy;
    int idx = 0;
    for (ZEntity c = pd->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        const ZEntityData *cd = ui_data(s, c);
        if (!cd || !cd->active) continue;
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
            r = (ZRect){ix + (float)(idx % cols) * (pu->cell.x + pu->spacing), iy + (float)(idx / cols) * (pu->cell.y + pu->spacing), pu->cell.x, pu->cell.y};
            break;
        }
        if (c == child) return r;
        idx++;
    }
    return (ZRect){ix, iy, 0, 0};
}

ZVec2 z_ui_content_size(const ZScene *s, ZEntity e, int w, int h) {
    const ZEntityData *d = ui_data(s, e);
    if (!d || d->ui.layout == Z_LAYOUT_NONE) return (ZVec2){0, 0};
    const ZUI *u = &d->ui;
    ZRect r = z_ui_rect(s, e, w, h);
    float iw = r.w - 2 * u->padding.x;
    int n = 0;
    float sum_w = 0, sum_h = 0;
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        const ZEntityData *cd = ui_data(s, c);
        if (!cd || !cd->active) continue;
        sum_w += cd->ui.size.x;
        sum_h += cd->ui.size.y;
        n++;
    }
    if (!n) return (ZVec2){0, 0};
    float gap = u->spacing * (float)(n - 1);
    switch (u->layout) {
    case Z_LAYOUT_VERTICAL: return (ZVec2){0, sum_h + gap + 2 * u->padding.y};
    case Z_LAYOUT_HORIZONTAL: return (ZVec2){sum_w + gap + 2 * u->padding.x, 0};
    default: {
        int cols = grid_columns(u, iw), rows = (n + cols - 1) / cols;
        return (ZVec2){(float)cols * u->cell.x + (float)(cols - 1) * u->spacing + 2 * u->padding.x,
                       (float)rows * u->cell.y + (float)(rows - 1) * u->spacing + 2 * u->padding.y};
    }
    }
}

ZRect z_ui_rect(const ZScene *s, ZEntity e, int w, int h) {
    const ZEntityData *d = ui_data(s, e);
    if (!d) return (ZRect){0, 0, 0, 0};
    ZEntity pe = ui_parent(s, d);
    if (pe && d->parent == pe && ui_data(s, pe)->ui.layout != Z_LAYOUT_NONE) return layout_rect(s, pe, e, w, h);
    ZRect pr = parent_rect(s, d, w, h);
    const ZUI *u = &d->ui;
    if (u->anchor == Z_ANCHOR_STRETCH)
        return (ZRect){pr.x + u->offset.x, pr.y + u->offset.y, pr.w - 2 * u->offset.x, pr.h - 2 * u->offset.y};
    float ax = pr.x + pr.w * 0.5f * (float)(u->anchor % 3), ay = pr.y + pr.h * 0.5f * (float)(u->anchor / 3);
    return (ZRect){ax + u->offset.x - u->pivot.x * u->size.x, ay + u->offset.y - u->pivot.y * u->size.y, u->size.x, u->size.y};
}

static bool contains(ZRect r, ZVec2 p) { return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h; }

static ZRect intersect(ZRect a, ZRect b) {
    float x0 = fmaxf(a.x, b.x), y0 = fmaxf(a.y, b.y), x1 = fminf(a.x + a.w, b.x + b.w), y1 = fminf(a.y + a.h, b.y + b.h);
    return (ZRect){x0, y0, fmaxf(0, x1 - x0), fmaxf(0, y1 - y0)};
}

/* ---------------------------------------------------------------- rendering */

#define LABEL_MAX_LINES 48

/* Splits the text into display lines (explicit newlines, plus greedy word wrap when the element asks for it). */
static int layout_lines(ZFont *f, const ZUI *u, float width, char lines[][128]) {
    int count = 0;
    const char *p = z_loc_text(u->text);
    for (;;) {
        const char *end = p;
        while (*end && *end != '\n') end++;
        size_t len = (size_t)(end - p);
        char para[128];
        if (len >= sizeof para) len = sizeof para - 1;
        memcpy(para, p, len);
        para[len] = 0;
        if (!u->wrap || z_font_text_width(f, para) <= width) {
            if (count < LABEL_MAX_LINES) memcpy(lines[count++], para, len + 1);
        } else {
            char cur[128] = "";
            char *save = NULL;
            for (char *w = strtok_r(para, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
                char trial[256];
                snprintf(trial, sizeof trial, "%s%s%s", cur, cur[0] ? " " : "", w);
                if (cur[0] && z_font_text_width(f, trial) > width) {
                    if (count < LABEL_MAX_LINES) snprintf(lines[count++], 128, "%s", cur);
                    snprintf(cur, sizeof cur, "%s", w);
                } else {
                    snprintf(cur, sizeof cur, "%.127s", trial);
                }
            }
            if (count < LABEL_MAX_LINES) snprintf(lines[count++], 128, "%s", cur);
        }
        if (*end != '\n') break;
        p = end + 1;
    }
    return count;
}

static void draw_label(const ZScene *s, const ZEntityData *d, ZRect r) {
    const ZUI *u = &d->ui;
    (void)s;
    if (!u->text[0]) return;
    ZFont *f = z_font_get(u->font[0] ? u->font : Z_DEFAULT_FONT, u->font_size > 0 ? u->font_size : 24);
    if (!f) return;
    char (*lines)[128] = z_alloc(sizeof(char[128]) * LABEL_MAX_LINES);
    int n = layout_lines(f, u, r.w, lines);
    float y = r.y + (r.h - (float)n * f->line_height) * 0.5f;
    ZColor col = u->color.a > 0 && (u->type == Z_UI_BUTTON) ? (ZColor){1, 1, 1, 1} : u->color;
    if (u->type == Z_UI_TOGGLE || u->type == Z_UI_SLIDER || u->type == Z_UI_PROGRESS) col = (ZColor){1, 1, 1, 1};
    for (int i = 0; i < n; i++) {
        float tw = z_font_text_width(f, lines[i]);
        float x = u->align == 1 ? r.x + (r.w - tw) * 0.5f : u->align == 2 ? r.x + r.w - tw : r.x;
        z_font_draw(f, floorf(x), floorf(y), lines[i], col);
        y += f->line_height;
    }
    z_free(lines);
}

/* Filled box: flat colour, textured, or 9-sliced when the element has an image and a border. */
static void draw_box(const ZUI *u, ZRect r, ZColor c) {
    const ZTexture *t = u->image[0] ? z_texture_cache_get(u->image) : NULL;
    ZMat4 m = z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1));
    if (!t || u->border <= 0) { z_draw_sprite(t, m, z_v2(r.w, r.h), c, (ZRect){0, 0, 1, 1}, false, true); return; }
    float b = fminf(u->border, fminf((float)t->width, (float)t->height) * 0.5f);
    float bx = fminf(b, r.w * 0.5f), by = fminf(b, r.h * 0.5f);
    float xs[4] = {r.x, r.x + bx, r.x + r.w - bx, r.x + r.w}, ys[4] = {r.y, r.y + by, r.y + r.h - by, r.y + r.h};
    float us[4] = {0, b / (float)t->width, 1 - b / (float)t->width, 1}, vs[4] = {0, b / (float)t->height, 1 - b / (float)t->height, 1};
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            float w = xs[i + 1] - xs[i], h = ys[j + 1] - ys[j];
            if (w <= 0 || h <= 0) continue;
            z_draw_sprite(t, z_mat4_trs(z_v2(xs[i] + w * 0.5f, ys[j] + h * 0.5f), 0, z_v2(1, 1)), z_v2(w, h), c,
                          (ZRect){us[i], vs[j], us[i + 1] - us[i], vs[j + 1] - vs[j]}, false, true);
        }
}

static float widget_fraction(const ZUI *u) {
    float span = u->max_value - u->min_value;
    return span > 0 ? z_clamp((u->value - u->min_value) / span, 0, 1) : 0;
}

static void draw_rect(ZRect r, ZColor c) {
    z_draw_sprite(NULL, z_mat4_trs(z_v2(r.x + r.w * 0.5f, r.y + r.h * 0.5f), 0, z_v2(1, 1)), z_v2(r.w, r.h), c, (ZRect){0, 0, 1, 1}, false, true);
}

static void apply_clip(bool on, ZRect c, int h) {
    z_draw_set_scissor(on, (int)floorf(c.x), (int)floorf((float)h - (c.y + c.h)), (int)ceilf(c.w), (int)ceilf(c.h));
}

static void render_rec(const ZScene *s, ZEntity e, int w, int h, bool has_clip, ZRect clip) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !d->active) return;
    bool child_clip = has_clip;
    ZRect cclip = clip;
    if (d->mask & Z_COMP_UI) {
        const ZUI *u = &d->ui;
        ZRect r = z_ui_rect(s, e, w, h);
        switch (u->type) {
        case Z_UI_PANEL: draw_box(u, r, u->color); break;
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
            ZColor c = (u->pressed && u->hovered) ? u->pressed_color : u->hovered ? u->hover_color : u->color;
            if (!u->interactable) c = (ZColor){c.r * 0.5f, c.g * 0.5f, c.b * 0.5f, c.a};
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
            if (!u->interactable) hc = (ZColor){hc.r * 0.5f, hc.g * 0.5f, hc.b * 0.5f, hc.a};
            draw_rect((ZRect){r.x, r.y + (r.h - th) * 0.5f, r.w, th}, u->color);
            draw_rect((ZRect){r.x, r.y + (r.h - th) * 0.5f, cx - r.x, th}, u->fill_color);
            draw_rect((ZRect){cx - hw * 0.5f, r.y, hw, r.h}, hc);
            break;
        }
        case Z_UI_INPUT: {
            ZColor bg = u->focused ? (ZColor){u->hover_color.r * 1.2f, u->hover_color.g * 1.2f, u->hover_color.b * 1.2f, 1} : u->hovered ? u->hover_color : u->color;
            draw_rect(r, bg);
            draw_rect((ZRect){r.x, r.y + r.h - 2, r.w, 2}, u->focused ? u->fill_color : (ZColor){1, 1, 1, 0.15f});
            ZFont *f = z_font_get(u->font[0] ? u->font : Z_DEFAULT_FONT, u->font_size > 0 ? u->font_size : 20);
            if (f) {
                const char *shown = u->text[0] ? u->text : u->hint;
                ZColor col = u->text[0] ? (ZColor){1, 1, 1, 1} : (ZColor){1, 1, 1, 0.35f};
                float tw = u->text[0] ? z_font_text_width(f, u->text) : 0, y = r.y + (r.h - f->line_height) * 0.5f;
                float x = r.x + 10 - (tw > r.w - 24 ? tw - (r.w - 24) : 0);   /* scroll so the end stays visible */
                z_draw_set_scissor(true, (int)(r.x + 4), (int)((float)h - (r.y + r.h)), (int)(r.w - 8), (int)r.h);
                z_font_draw(f, floorf(x), floorf(y), shown, col);
                if (u->focused && fmodf((float)z_time_now(), 1.0f) < 0.6f) draw_rect((ZRect){floorf(x + tw) + 1, y + 2, 2, f->line_height - 4}, (ZColor){1, 1, 1, 0.9f});
                if (has_clip) apply_clip(true, clip, h); else z_draw_set_scissor(false, 0, 0, 0, 0);
            }
            break;
        }
        case Z_UI_TOGGLE: {
            float bs = fminf(r.h - 6, 24.0f);
            ZRect box = {r.x + 4, r.y + (r.h - bs) * 0.5f, bs, bs};
            ZColor bg = (u->pressed && u->hovered) ? u->pressed_color : u->hovered ? u->hover_color : u->color;
            if (!u->interactable) bg = (ZColor){bg.r * 0.5f, bg.g * 0.5f, bg.b * 0.5f, bg.a};
            draw_rect(box, bg);
            if (u->checked) draw_rect((ZRect){box.x + 4, box.y + 4, bs - 8, bs - 8}, u->fill_color);
            draw_label(s, d, (ZRect){box.x + bs + 8, r.y, r.w - bs - 12, r.h});
            break;
        }
        case Z_UI_TEXT: draw_label(s, d, r); break;
        }
        if (child_clip != has_clip || u->type == Z_UI_SCROLL) apply_clip(true, cclip, h);
    }
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) render_rec(s, c, w, h, child_clip, cclip);
    if ((d->mask & Z_COMP_UI) && d->ui.type == Z_UI_SCROLL) {
        if (has_clip) apply_clip(true, clip, h); else z_draw_set_scissor(false, 0, 0, 0, 0);
        ZRect r = z_ui_rect(s, e, w, h);   /* scroll bar */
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
    bool any = false;
    for (int i = 0; i < s->count && !any; i++) any = s->slots[i].alive && (s->slots[i].mask & Z_COMP_UI);
    if (!any) return;
    z_renderer_begin(z_mat4_ortho(0, (float)w, (float)h, 0, -1, 1));
    for (ZEntity e = s->root_first; e; e = z_entity_get_const(s, e)->next_sibling) render_rec(s, e, w, h, false, (ZRect){0, 0, 0, 0});
    z_renderer_end();
}

/* -------------------------------------------------------------- interaction */

static int utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) { out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (char)(0x80 | (cp & 0x3F)); return 3; }
    out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static int utf8_length(const char *s) { int n = 0; for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++; return n; }

ZEntity z_ui_text_input(ZScene *s, int w, int h, ZVec2 mouse, bool pressed, const ZInput *in) {
    ZEntity submitted = Z_NULL_ENTITY;
    if (pressed) {   /* focus follows clicks */
        ZEntity over = z_ui_pick(s, w, h, mouse);
        for (int i = 0; i < s->count; i++) {
            ZEntityData *d = &s->slots[i];
            if (d->alive && (d->mask & Z_COMP_UI) && d->ui.type == Z_UI_INPUT)
                d->ui.focused = d->ui.interactable && over == z_entity_handle(d, i) && z_entity_active_in_hierarchy(s, over);
        }
    }
    if (!in) return submitted;
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI) || d->ui.type != Z_UI_INPUT || !d->ui.focused) continue;
        ZUI *u = &d->ui;
        size_t cap = sizeof u->text - 1;
        int limit = u->max_chars > 0 ? u->max_chars : (int)cap;
        for (int k = 0; k < in->char_count; k++) {
            char enc[4];
            int n = utf8_encode(in->chars[k], enc);
            size_t len = strlen(u->text);
            if (utf8_length(u->text) >= limit || len + (size_t)n > cap) continue;
            memcpy(u->text + len, enc, (size_t)n);
            u->text[len + (size_t)n] = 0;
        }
        if (in->key_typed[Z_KEY_BACKSPACE]) {
            size_t len = strlen(u->text);
            while (len > 0 && ((unsigned char)u->text[len - 1] & 0xC0) == 0x80) len--;   /* drop the continuation bytes ... */
            if (len > 0) len--;                                                         /* ... and the lead byte */
            u->text[len] = 0;
        }
        if (in->key_pressed[Z_KEY_ENTER]) { u->focused = false; submitted = z_entity_handle(d, i); }
        if (in->key_pressed[Z_KEY_ESCAPE]) u->focused = false;
    }
    return submitted;
}


static ZEntity pick_rec(const ZScene *s, ZEntity e, int w, int h, ZVec2 p, bool has_clip, ZRect clip) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !d->active) return Z_NULL_ENTITY;
    ZEntity hit = Z_NULL_ENTITY;
    bool child_clip = has_clip;
    ZRect cclip = clip;
    if (d->mask & Z_COMP_UI) {
        ZRect r = z_ui_rect(s, e, w, h);
        if (contains(r, p) && (!has_clip || contains(clip, p))) hit = e;
        if (d->ui.type == Z_UI_SCROLL) { child_clip = true; cclip = has_clip ? intersect(clip, r) : r; }
    }
    for (ZEntity c = d->first_child; c; c = z_entity_get_const(s, c)->next_sibling) {
        ZEntity ch = pick_rec(s, c, w, h, p, child_clip, cclip);
        if (ch) hit = ch;   /* later siblings and children draw on top */
    }
    return hit;
}

ZEntity z_ui_pick(const ZScene *s, int w, int h, ZVec2 p) {
    ZEntity hit = Z_NULL_ENTITY;
    for (ZEntity e = s->root_first; e; e = z_entity_get_const(s, e)->next_sibling) {
        ZEntity r = pick_rec(s, e, w, h, p, false, (ZRect){0, 0, 0, 0});
        if (r) hit = r;
    }
    return hit;
}

static void clamp_scroll(ZScene *s, ZEntity e, int w, int h) {
    ZEntityData *d = z_entity_get(s, e);
    ZRect r = z_ui_rect(s, e, w, h);
    ZVec2 c = z_ui_content_size(s, e, w, h);
    d->ui.scroll_x = z_clamp(d->ui.scroll_x, 0, fmaxf(0, c.x - r.w));
    d->ui.scroll_y = z_clamp(d->ui.scroll_y, 0, fmaxf(0, c.y - r.h));
}

bool z_ui_scroll(ZScene *s, int w, int h, ZVec2 mouse, float wheel) {
    ZEntity best = Z_NULL_ENTITY;
    float best_area = 1e30f;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_UI) || d->ui.type != Z_UI_SCROLL) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        ZRect r = z_ui_rect(s, e, w, h);
        if (contains(r, mouse) && r.w * r.h < best_area) { best = e; best_area = r.w * r.h; }   /* innermost wins */
    }
    ZEntityData *d = z_entity_get(s, best);
    if (!d || wheel == 0) return false;
    if (d->ui.layout == Z_LAYOUT_HORIZONTAL) d->ui.scroll_x -= wheel * 48.0f; else d->ui.scroll_y -= wheel * 48.0f;
    clamp_scroll(s, best, w, h);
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
        if (!d->alive || !(d->mask & Z_COMP_UI)) continue;
        ZEntity e = z_entity_handle(d, i);
        if (d->ui.type == Z_UI_SCROLL) { clamp_scroll(s, e, w, h); continue; }
        if (d->ui.type == Z_UI_INPUT) { d->ui.hovered = d->ui.interactable && over == e; continue; }
        if (d->ui.type != Z_UI_BUTTON && d->ui.type != Z_UI_SLIDER && d->ui.type != Z_UI_TOGGLE) continue;
        bool hover = d->ui.interactable && over == e && z_entity_active_in_hierarchy(s, e);
        if (edge && hover) d->ui.pressed = true;          /* armed on press ... */
        if (d->ui.type == Z_UI_SLIDER && d->ui.pressed && down) {   /* dragging follows the mouse even outside the track */
            ZRect r = z_ui_rect(s, e, w, h);
            float t = z_clamp((mouse.x - r.x - 7.0f) / fmaxf(1.0f, r.w - 14.0f), 0, 1);
            d->ui.value = d->ui.min_value + t * (d->ui.max_value - d->ui.min_value);
        }
        if (!down) {                                      /* ... fires on release over the same button */
            bool fire = d->ui.pressed && (hover || d->ui.type == Z_UI_SLIDER);
            if (fire && d->ui.type == Z_UI_TOGGLE) d->ui.checked = !d->ui.checked;
            if (fire && n < max) clicked[n++] = e;
            d->ui.pressed = false;
        }
        d->ui.hovered = hover;
    }
    return n;
}
