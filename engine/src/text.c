#include "zephyra/assets.h"
#include "zephyra/text.h"
#include "zephyra/gl.h"
#include "hb.h"
#include "hb-ot.h"
#include "SheenBidi.h"
#include "graphemebreak.h"
#include "linebreak.h"
#include <stdio.h>
#include <limits.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#define PAGE 1024
#define MAX_GLYPHS 8192
struct Raster {
    float scale;
    unsigned glyph;
    int page, x, y, w, h, ox, oy;
};
struct Page {
    ZTexture texture;
    unsigned char *rgba;
    int x, y, row;
    bool dirty;
};
struct ZFont {
    char path[256];
    float size, scale, ascent, line_height;
    unsigned char *data;
    size_t bytes;
    stbtt_fontinfo stb;
    hb_font_t *hb;
    struct ZFont *fallback[8];
    int fallbacks;
    struct Raster *rasters;
    int count;
    struct Page pages[8];
    int page_count;
};
typedef struct TextEnd {
    int byte;
    float x, y;
} TextEnd;
struct ZTextLayout {
    TextEnd *ends;
    int end_count;
    int refs;
    ZFont *font;
    ZTextGlyph *glyphs;
    int count, capacity, bytes;
    float width, height;
    char *boundaries;
};
static struct {
    ZFont *font;
    char *text;
    float width;
    ZTextLayout *layout;
    uint64_t age;
} layouts[64];
static uint64_t layout_age;
static void layout_cache_clear(void) {
    for (int i = 0; i < 64; i++) {
        z_text_free(layouts[i].layout);
        z_free(layouts[i].text);
    }
    memset(layouts, 0, sizeof layouts);
}
static ZFont *fonts[64];
static int font_count;
static uint32_t decode(const char *s, int n, int *offset) {
    int i = *offset;
    unsigned c = (unsigned char)s[i++], cp = c;
    int more = 0;
    if (c >= 0xc2 && c <= 0xdf) {
        cp = c & 31;
        more = 1;
    } else if (c >= 0xe0 && c <= 0xef) {
        cp = c & 15;
        more = 2;
    } else if (c >= 0xf0 && c <= 0xf4) {
        cp = c & 7;
        more = 3;
    } else if (c >= 128)
        cp = 0xfffd;
    int need = more;
    while (more && i < n && ((unsigned char)s[i] & 192) == 128) {
        cp = cp * 64 + ((unsigned char)s[i++] & 63);
        more--;
    }
    if (more || (need == 1 && cp < 128) || (need == 2 && cp < 2048) || (need == 3 && cp < 65536) || cp > 0x10ffff ||
        (cp >= 0xd800 && cp <= 0xdfff)) {
        cp = 0xfffd;
        i = *offset + 1;
    }
    *offset = i;
    return cp;
}
ZFont *z_font_get(const char *path, float size) {
    path=z_asset_resolve(path,NULL);
    if (!path || !*path || !isfinite(size))
        return NULL;
    size = floorf(fmaxf(6, fminf(128, size)) + .5f);
    for (int i = 0; i < font_count; i++)
        if (fonts[i]->size == size && !strcmp(fonts[i]->path, path))
            return fonts[i];
    if (font_count == 64 || strlen(path) >= 256)
        return NULL;
    char paths[9][256] = {{0}};
    int path_count = 0;
    const char *source = path;
    size_t plen = strlen(path);
    if (plen >= 6 && !strcmp(path + plen - 6, ".zfont")) {
        char *asset = z_read_file(path, NULL);
        if (!asset)
            return NULL;
        if (strncmp(asset, "ZFONT 1\n", 8)) {
            z_free(asset);
            return NULL;
        }
        const char *at = asset + 8;
        while (*at && path_count < 9) {
            while (*at == '\n' || *at == '\r')
                at++;
            if (!*at)
                break;
            const char *q = strchr(at, '"'), *end = q ? strchr(q + 1, '"') : NULL;
            if (!q || !end || end - q - 1 >= 256) {
                z_free(asset);
                return NULL;
            }
            memcpy(paths[path_count++], q + 1, (size_t)(end - q - 1));
            at = strchr(end, '\n');
            if (!at)
                break;
        }
        z_free(asset);
        if (!path_count)
            return NULL;
        source = paths[0];
    }
    size_t n;
    unsigned char *data = (unsigned char *)z_read_file(source, &n);
    if (!data || n < 12) {
        z_free(data);
        return NULL;
    }
    ZFont *f = z_alloc(sizeof(*f));
    f->data = data;
    f->bytes = n;
    f->size = size;
    snprintf(f->path, 256, "%s", path);
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if (offset < 0 || !stbtt_InitFont(&f->stb, data, offset)) {
        z_free(data);
        z_free(f);
        return NULL;
    }
    hb_blob_t *blob = hb_blob_create((const char *)data, (unsigned)n, HB_MEMORY_MODE_READONLY, NULL, NULL);
    hb_face_t *face = hb_face_create(blob, 0);
    f->hb = hb_font_create(face);
    hb_ot_font_set_funcs(f->hb);
    f->scale = stbtt_ScaleForPixelHeight(&f->stb, size);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&f->stb, &asc, &desc, &gap);
    f->ascent = asc * f->scale;
    f->line_height = (asc - desc + gap) * f->scale;
    int scale = (int)lroundf(hb_face_get_upem(face) * f->scale * 64);
    hb_font_set_scale(f->hb, scale, scale);
    hb_face_destroy(face);
    hb_blob_destroy(blob);
    fonts[font_count++] = f;
    for (int i = 1; i < path_count; i++) {
        ZFont *fallback = z_font_get(paths[i], size);
        if (fallback && fallback != f)
            f->fallback[f->fallbacks++] = fallback;
    }
    return f;
}
bool z_font_fallbacks(ZFont *f, const char *const *paths, int count) {
    if (!f || count < 0 || count > 8 || (count && !paths))
        return false;
    ZFont *next[8];
    for (int i = 0; i < count; i++)
        if (!(next[i] = z_font_get(paths[i], f->size)))
            return false;
    layout_cache_clear();
    memcpy(f->fallback, next, (size_t)count * sizeof(*next));
    f->fallbacks = count;
    return true;
}
static ZFont *face_at(ZFont *f, int index) { return index ? f->fallback[index - 1] : f; }
static int choose(ZFont *f, uint32_t cp) {
    for (int i = 0; i <= f->fallbacks; i++)
        if (stbtt_FindGlyphIndex(&face_at(f, i)->stb, (int)cp))
            return i;
    return 0;
}
static float em_pixels(ZFont *f) { return f->scale * hb_face_get_upem(hb_font_get_face(f->hb)); }
static float face_ratio(ZFont *primary, ZFont *face) {
    float em = em_pixels(face);
    return em > 0 ? em_pixels(primary) / em : 1;
}
static void append(ZTextLayout *l, ZTextGlyph g) {
    if (l->count == l->capacity) {
        l->capacity = l->capacity ? l->capacity * 2 : 64;
        l->glyphs = z_realloc(l->glyphs, (size_t)l->capacity * sizeof(g));
    }
    l->glyphs[l->count++] = g;
}
static float shape_line(ZTextLayout *l, SBParagraphRef para, const uint32_t *cp, const int *byte, const int *fi,
                        const hb_script_t *sc, int total, int start, int end, float y, bool store) {
    SBLineRef line = SBParagraphCreateLine(para, (SBUInteger)start, (SBUInteger)(end - start));
    if (!line)
        return 0;
    const SBRun *runs = SBLineGetRunsPtr(line);
    float x = 0;
    for (unsigned r = 0; r < SBLineGetRunCount(line); r++) {
        int a = (int)runs[r].offset, b = a + (int)runs[r].length;
        bool rtl = runs[r].level & 1;
        int cursor = rtl ? b : a;
        while (rtl ? cursor > a : cursor < b) {
            int lo = rtl ? cursor - 1 : cursor, hi = lo + 1, index = fi[lo];
            hb_script_t script = sc[lo];
            if (rtl) {
                while (lo > a && fi[lo - 1] == index && sc[lo - 1] == script)
                    lo--;
                cursor = lo;
            } else {
                while (hi < b && fi[hi] == index && sc[hi] == script)
                    hi++;
                cursor = hi;
            }
            hb_buffer_t *buf = hb_buffer_create();
            hb_buffer_set_cluster_level(buf, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
            hb_buffer_add_utf32(buf, cp, total, (unsigned)lo, hi - lo);
            hb_buffer_set_direction(buf, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
            hb_buffer_set_script(buf, script);
            hb_buffer_set_language(buf, hb_language_from_string("und", -1));
            float ratio = face_ratio(l->font, face_at(l->font, index));
            hb_shape(face_at(l->font, index)->hb, buf, NULL, 0);
            unsigned n;
            hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buf, &n);
            hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buf, NULL);
            for (unsigned k = 0; k < n; k++) {
                float advance = pos[k].x_advance / 64.f * ratio;
                if (store)
                    append(l, (ZTextGlyph){info[k].codepoint, (unsigned)byte[info[k].cluster],
                                           x + pos[k].x_offset / 64.f * ratio, y - pos[k].y_offset / 64.f * ratio,
                                           advance, index, rtl});
                x += advance;
            }
            hb_buffer_destroy(buf);
        }
    }
    SBLineRelease(line);
    return x;
}
int z_text_grapheme(const char *text, int byte, int direction) {
    if (!text)
        return 0;
    size_t len = strlen(text);
    if (!len)
        return 0;
    if (len > 16384)
        return 0;
    char *breaks = z_alloc(len + 1), *unicode_breaks = z_alloc(len + 1);
    uint32_t *unicode = z_alloc((len + 1) * sizeof(*unicode));
    int *offsets = z_alloc((len + 1) * sizeof(*offsets));
    int count = 0;
    for (int i = 0; i < (int)len;) {
        offsets[count] = i;
        unicode[count++] = decode(text, (int)len, &i);
    }
    offsets[count] = (int)len;
    set_graphemebreaks_utf32(unicode, (size_t)count, "und", unicode_breaks);
    memset(breaks, GRAPHEMEBREAK_NOBREAK, len);
    for (int i = 0; i < count; i++)
        breaks[offsets[i + 1] - 1] = unicode_breaks[i];
    z_free(unicode_breaks);
    z_free(unicode);
    z_free(offsets);
    if (byte < 0)
        byte = 0;
    if (byte > (int)len)
        byte = (int)len;
    if (direction < 0) {
        if (byte)
            byte--;
        while (byte && breaks[byte - 1] != GRAPHEMEBREAK_BREAK)
            byte--;
    } else if (direction > 0) {
        if (byte < (int)len)
            byte++;
        while (byte < (int)len && breaks[byte - 1] != GRAPHEMEBREAK_BREAK)
            byte++;
    } else
        while (byte && byte < (int)len && breaks[byte - 1] != GRAPHEMEBREAK_BREAK)
            byte--;
    z_free(breaks);
    return byte;
}
ZTextLayout *z_text_layout(ZFont *f, const char *text, float width) {
    if (!f || !text || strlen(text) > 16384 || !isfinite(width))
        return NULL;
    int slot = 0;
    for (int i = 0; i < 64; i++) {
        if (layouts[i].font == f && layouts[i].width == width && !strcmp(layouts[i].text, text)) {
            layouts[i].age = ++layout_age;
            layouts[i].layout->refs++;
            return layouts[i].layout;
        }
        if (layouts[i].age < layouts[slot].age)
            slot = i;
    }
    int bytes = (int)strlen(text), n = 0;
    uint32_t *cp = z_alloc((size_t)(bytes + 1) * sizeof(*cp));
    int *byte = z_alloc((size_t)(bytes + 1) * sizeof(*byte));
    int *fi = z_alloc((size_t)(bytes + 1) * sizeof(*fi));
    hb_script_t *sc = z_alloc((size_t)(bytes + 1) * sizeof(*sc));
    for (int i = 0; i < bytes;) {
        byte[n] = i;
        cp[n] = decode(text, bytes, &i);
        fi[n] = choose(f, cp[n]);
        sc[n] = hb_unicode_script(hb_unicode_funcs_get_default(), cp[n]);
        n++;
    }
    byte[n] = bytes;
    char *gr = z_alloc((size_t)(bytes + 1)), *br = z_alloc((size_t)(n + 1));
    if (n)
        set_graphemebreaks_utf32(cp, (size_t)n, "und", gr);
    if (n)
        set_linebreaks_utf32(cp, (size_t)n, "und", br);
    ZTextLayout *l = z_alloc(sizeof(*l));
    l->refs = 1;
    l->font = f;
    l->bytes = bytes;
    l->boundaries = z_alloc((size_t)bytes + 1);
    l->boundaries[0] = l->boundaries[bytes] = 1;
    for (int i = 1; i <= n; i++)
        l->boundaries[byte[i]] = gr[i - 1] == GRAPHEMEBREAK_BREAK;
    for (int i = 0; i < n; i++)
        if (sc[i] == HB_SCRIPT_COMMON || sc[i] == HB_SCRIPT_INHERITED || sc[i] == HB_SCRIPT_UNKNOWN)
            sc[i] = i ? sc[i - 1] : HB_SCRIPT_COMMON;
    for (int i = n - 2; i >= 0; i--)
        if (sc[i] == HB_SCRIPT_COMMON)
            sc[i] = sc[i + 1];
    /* Keep combining marks on their base font, preserving grapheme clusters. */
    for (int i = 1; i < n; i++)
        if (!l->boundaries[byte[i]])
            fi[i] = fi[i - 1];
    SBCodepointSequence seq = {SBStringEncodingUTF32, cp, (SBUInteger)n};
    SBAlgorithmRef alg = n ? SBAlgorithmCreate(&seq) : NULL;
    float y = 0;
    for (int first = 0; first < n;) {
        SBParagraphRef para =
            SBAlgorithmCreateParagraph(alg, (SBUInteger)first, (SBUInteger)(n - first), SBLevelDefaultLTR);
        if (!para)
            break;
        int end = first + (int)SBParagraphGetLength(para), visible = end;
        while (visible > first && (cp[visible - 1] == '\n' || cp[visible - 1] == '\r'))
            visible--;
        int start = first;
        do {
            int finish = visible;
            if (width > 0) {
                int last = start, previous = start;
                for (int k = start + 1; k <= visible; k++) {
                    if (k < visible && !l->boundaries[byte[k]])
                        continue;
                    float w = shape_line(l, para, cp, byte, fi, sc, n, start, k, y, false);
                    if (w > width) {
                        finish = last > start ? last : previous > start ? previous : k;
                        break;
                    }
                    previous = k;
                    if (k == visible || br[k - 1] == LINEBREAK_ALLOWBREAK || br[k - 1] == LINEBREAK_MUSTBREAK)
                        last = k;
                }
            }
            float line_width = finish > start ? shape_line(l, para, cp, byte, fi, sc, n, start, finish, y, true) : 0;
            l->width = fmaxf(l->width, line_width);
            l->ends = z_realloc(l->ends, (size_t)(l->end_count + 1) * sizeof(*l->ends));
            l->ends[l->end_count++] = (TextEnd){byte[finish], (SBParagraphGetBaseLevel(para) & 1) ? 0 : line_width, y};
            y += f->line_height;
            start = finish;
        } while (start < visible);
        first = end;
        SBParagraphRelease(para);
    }
    if (n > 0 && (cp[n - 1] == '\n' || cp[n - 1] == '\r')) {
        l->ends = z_realloc(l->ends, (size_t)(l->end_count + 1) * sizeof(*l->ends));
        l->ends[l->end_count++] = (TextEnd){bytes, 0, y};
        y += f->line_height;
    }
    if (alg)
        SBAlgorithmRelease(alg);
    /* Do not place a caret inside a shaping ligature, even when it contains
       several Unicode graphemes. Internal caret positions require font GDEF data. */
    char *clusters = z_alloc((size_t)bytes + 1);
    clusters[0] = clusters[bytes] = 1;
    for (int i = 0; i < l->count; i++)
        clusters[l->glyphs[i].cluster] = 1;
    for (int i = 0; i < l->end_count; i++)
        clusters[l->ends[i].byte] = 1;
    for (int i = 0; i <= bytes; i++)
        l->boundaries[i] = l->boundaries[i] && clusters[i];
    z_free(clusters);
    l->height = fmaxf(f->line_height, y);
    z_free(gr);
    z_free(br);
    z_free(cp);
    z_free(byte);
    z_free(fi);
    z_free(sc);
    z_text_free(layouts[slot].layout);
    z_free(layouts[slot].text);
    layouts[slot].text = z_alloc((size_t)bytes + 1);
    memcpy(layouts[slot].text, text, (size_t)bytes + 1);
    layouts[slot].font = f;
    layouts[slot].width = width;
    layouts[slot].layout = l;
    layouts[slot].age = ++layout_age;
    l->refs++;
    return l;
}
void z_text_free(ZTextLayout *l) {
    if (l && !--l->refs) {
        z_free(l->ends);
        z_free(l->boundaries);
        z_free(l->glyphs);
        z_free(l);
    }
}
int z_text_glyph_count(const ZTextLayout *l) { return l ? l->count : 0; }
const ZTextGlyph *z_text_glyphs(const ZTextLayout *l) { return l ? l->glyphs : NULL; }
ZVec2 z_text_size(const ZTextLayout *l) { return l ? (ZVec2){l->width, l->height} : (ZVec2){0}; }
int z_text_cluster(const ZTextLayout *l, int byte, int direction) {
    if (!l)
        return 0;
    byte = byte < 0 ? 0 : byte > l->bytes ? l->bytes : byte;
    if (direction < 0) {
        if (byte)
            byte--;
        while (byte && !l->boundaries[byte])
            byte--;
    } else if (direction > 0) {
        if (byte < l->bytes)
            byte++;
        while (byte < l->bytes && !l->boundaries[byte])
            byte++;
    } else
        while (byte && !l->boundaries[byte])
            byte--;
    return byte;
}
ZVec2 z_text_caret(const ZTextLayout *l, int byte) {
    ZVec2 p = {0};
    if (!l)
        return p;
    byte = z_text_cluster(l, byte, 0);
    bool found = false;
    float minx = 1e30f, maxx = -1e30f;
    bool rtl = false;
    for (int i = 0; i < l->count; i++) {
        const ZTextGlyph *g = &l->glyphs[i];
        if ((int)g->cluster != byte)
            continue;
        minx = fminf(minx, g->x);
        maxx = fmaxf(maxx, g->x + g->advance);
        p.y = g->y;
        rtl = g->rtl;
        found = true;
    }
    if (found) {
        p.x = rtl ? maxx : minx;
        return p;
    }
    for (int i = 0; i < l->end_count; i++)
        if (l->ends[i].byte == byte)
            return (ZVec2){l->ends[i].x, l->ends[i].y};
    return p;
}
int z_text_hit(const ZTextLayout *l, ZVec2 p) {
    if (!l)
        return 0;
    float best = 1e30f;
    int result = 0;
    for (int i = 0; i <= l->bytes; i++)
        if (l->boundaries[i]) {
            ZVec2 c = z_text_caret(l, i);
            float dx = c.x - p.x, dy = c.y - p.y;
            float d = dx * dx + dy * dy * 16;
            if (d < best) {
                best = d;
                result = i;
            }
        }
    return result;
}
static struct Raster *raster(ZFont *f, unsigned glyph, float scale) {
    for (int i = 0; i < f->count; i++)
        if (f->rasters[i].glyph == glyph && f->rasters[i].scale == scale)
            return &f->rasters[i];
    if (f->count == MAX_GLYPHS)
        return NULL;
    int w, h, ox, oy;
    unsigned char *alpha = stbtt_GetGlyphBitmap(&f->stb, scale, scale, (int)glyph, &w, &h, &ox, &oy);
    if (w > PAGE - 2 || h > PAGE - 2) {
        stbtt_FreeBitmap(alpha, NULL);
        return NULL;
    }
    int p = f->page_count ? f->page_count - 1 : 0;
    struct Page *page = &f->pages[p];
    if (page->x + w + 2 > PAGE) {
        page->x = 0;
        page->y += page->row;
        page->row = 0;
    }
    if (page->y + h + 2 > PAGE) {
        if (++p >= 8) {
            stbtt_FreeBitmap(alpha, NULL);
            return NULL;
        }
        page = &f->pages[p];
    }
    if (!page->rgba) {
        page->rgba = z_alloc((size_t)PAGE * PAGE * 4);
        f->page_count = p + 1;
    }
    f->rasters = z_realloc(f->rasters, (size_t)(f->count + 1) * sizeof(*f->rasters));
    struct Raster *g = &f->rasters[f->count++];
    *g = (struct Raster){scale, glyph, p, page->x + 1, page->y + 1, w, h, ox, oy};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            unsigned char *d = &page->rgba[((g->y + y) * PAGE + g->x + x) * 4];
            d[0] = d[1] = d[2] = 255;
            d[3] = alpha[y * w + x];
        }
    page->x += w + 2;
    page->row = (int)fmaxf((float)page->row, (float)h + 2);
    page->dirty = true;
    stbtt_FreeBitmap(alpha, NULL);
    return g;
}
void z_text_draw(const ZTextLayout *l, float x, float y, ZColor color) {
    if (!l)
        return;
    for (int i = 0; i < l->count; i++) {
        ZFont *f = face_at(l->font, l->glyphs[i].font);
        raster(f, l->glyphs[i].glyph, f->scale * face_ratio(l->font, f));
    }
    for (int i = 0; i <= l->font->fallbacks; i++) {
        ZFont *f = face_at(l->font, i);
        for (int p = 0; p < f->page_count; p++) {
            struct Page *page = &f->pages[p];
            if (!page->texture.id)
                page->texture = z_texture_create(page->rgba, PAGE, PAGE, true);
            else if (page->dirty) {
                glBindTexture(GL_TEXTURE_2D, page->texture.id);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, PAGE, PAGE, GL_RGBA, GL_UNSIGNED_BYTE, page->rgba);
            }
            page->dirty = false;
        }
    }
    for (int i = 0; i < l->count; i++) {
        const ZTextGlyph *g = &l->glyphs[i];
        ZFont *f = face_at(l->font, g->font);
        struct Raster *r = raster(f, g->glyph, f->scale * face_ratio(l->font, f));
        if (!r || !r->w || !r->h)
            continue;
        ZMat4 m = z_mat4_trs(z_v2(x + g->x + r->ox + r->w * .5f, y + g->y + l->font->ascent + r->oy + r->h * .5f), 0,
                             z_v2(1, 1));
        z_draw_sprite(&f->pages[r->page].texture, m, z_v2((float)r->w, (float)r->h), color,
                      (ZRect){r->x / (float)PAGE, r->y / (float)PAGE, r->w / (float)PAGE, r->h / (float)PAGE}, false,
                      true);
    }
}
float z_font_text_width(ZFont *f, const char *text) {
    ZTextLayout *l = z_text_layout(f, text, 0);
    float w = z_text_size(l).x;
    z_text_free(l);
    return w;
}
float z_font_line_height(ZFont *f) { return f ? f->line_height : 0; }
void z_font_draw(ZFont *f, float x, float y, const char *text, ZColor color) {
    ZTextLayout *l = z_text_layout(f, text, 0);
    z_text_draw(l, x, y, color);
    z_text_free(l);
}
size_t z_font_cache_bytes(void) {
    size_t n = 0;
    for (int i = 0; i < font_count; i++)
        n += fonts[i]->bytes + (size_t)fonts[i]->page_count * PAGE * PAGE * 4 +
             (size_t)fonts[i]->count * sizeof(struct Raster);
    return n;
}
void z_font_cache_clear(void) {
    layout_cache_clear();
    for (int i = 0; i < font_count; i++) {
        ZFont *f = fonts[i];
        hb_font_destroy(f->hb);
        for (int p = 0; p < f->page_count; p++) {
            z_texture_destroy(&f->pages[p].texture);
            z_free(f->pages[p].rgba);
        }
        z_free(f->rasters);
        z_free(f->data);
        z_free(f);
    }
    font_count = 0;
}

int z_font_glyph_total(const ZFont *font) { return font ? font->stb.numGlyphs : 0; }
const char *z_font_face_path(const ZFont *font, int fallback) {
    if (!font || fallback < 0 || fallback > font->fallbacks)
        return NULL;
    return fallback ? font->fallback[fallback - 1]->path : font->path;
}
bool z_font_has_codepoint(const ZFont *font, unsigned cp) {
    return font && cp <= 0x10ffff && stbtt_FindGlyphIndex(&font->stb, (int)cp) != 0;
}

bool z_font_face_name(const ZFont *font, bool style, char *out, size_t capacity) {
    if (!font || !out || capacity < 2 || capacity > UINT_MAX)
        return false;
    unsigned n = (unsigned)capacity - 1;
    hb_ot_name_get_utf8(hb_font_get_face(font->hb), style ? HB_OT_NAME_ID_FONT_SUBFAMILY : HB_OT_NAME_ID_FONT_FAMILY,
                        HB_LANGUAGE_INVALID, &n, out);
    out[n] = 0;
    return n > 0;
}
