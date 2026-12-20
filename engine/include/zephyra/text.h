/* Unicode text layout. Owned layouts remain valid until freed; fonts until cache clear. */
#ifndef ZEPHYRA_TEXT_H
#define ZEPHYRA_TEXT_H
#include "zephyra/ui.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZTextLayout ZTextLayout;
typedef struct ZTextGlyph {
    unsigned glyph, cluster;
    float x, y, advance;
    int font;
    bool rtl;
} ZTextGlyph;
/* Fallback chain is copied, up to 8 font files, at the primary font's pixel size. */
bool z_font_fallbacks(ZFont *font, const char *const *paths, int count);
ZTextLayout *z_text_layout(ZFont *font, const char *utf8, float wrap_width);
void z_text_free(ZTextLayout *layout);
int z_text_glyph_count(const ZTextLayout *layout);
const ZTextGlyph *z_text_glyphs(const ZTextLayout *layout);
ZVec2 z_text_size(const ZTextLayout *layout);
/* UTF-8 byte offsets, snapped to grapheme/shaping clusters. */
int z_text_hit(const ZTextLayout *layout, ZVec2 point);
ZVec2 z_text_caret(const ZTextLayout *layout, int byte);
int z_text_cluster(const ZTextLayout *layout, int byte, int direction);
void z_text_draw(const ZTextLayout *layout, float x, float y, ZColor color);
size_t z_font_cache_bytes(void);
/* Font inspector data; fallback index 0 is the primary face. */
bool z_font_face_name(const ZFont *font, bool style, char *out, size_t capacity);
int z_font_glyph_total(const ZFont *font);
const char *z_font_face_path(const ZFont *font, int fallback);
bool z_font_has_codepoint(const ZFont *font, unsigned codepoint);
int z_text_grapheme(const char *utf8, int byte, int direction);
#ifdef __cplusplus
}
#endif
#endif
