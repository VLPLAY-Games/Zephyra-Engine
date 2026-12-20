/* Zephyra Engine - in-game UI: fonts, anchored layout, rendering and button interaction. */
#ifndef ZEPHYRA_UI_H
#define ZEPHYRA_UI_H

#include "zephyra/scene.h"
#include "zephyra/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZFont ZFont;

/* TTF/OTF/TTC face 0 or .zfont fallback asset. Unicode shaping and lazy glyph atlases.
 * Cached per path/size (6..128px); NULL on loading failure. */
ZFont *z_font_get(const char *path, float size);
float  z_font_text_width(ZFont *f, const char *utf8);
float  z_font_line_height(ZFont *f);
/* Draws text with its top-left corner at (x, y) in the current renderer space (y down). */
void   z_font_draw(ZFont *f, float x, float y, const char *utf8, ZColor color);
void   z_font_cache_clear(void);

#define Z_DEFAULT_FONT "Assets/Fonts/default.ttf"

/* Pixel rectangle (top-left origin) of a UI entity for a view of w x h pixels. */
ZRect z_ui_rect(const ZScene *s, ZEntity e, int w, int h);
/* Size in pixels of the content of a layout parent (used for scroll ranges). */
ZVec2 z_ui_content_size(const ZScene *s, ZEntity e, int w, int h);
/* Scrolls the scroll view under `mouse` by wheel steps (positive = scroll up). Returns true if one handled it. */
bool  z_ui_scroll(ZScene *s, int w, int h, ZVec2 mouse, float wheel_steps);

/* Draws every active UI element in hierarchy order. Calls z_renderer_begin/end itself. */
void  z_ui_render(const ZScene *s, int w, int h);
/* Text inputs: clicking one focuses it (clicking elsewhere unfocuses), typed characters, Backspace and Enter edit it.
 * Returns the input that was submitted with Enter this call (or Z_NULL_ENTITY). Call after z_ui_update. */
ZEntity z_ui_text_input(ZScene *s, int w, int h, ZVec2 mouse, bool mouse_pressed, const ZInput *in);

/* Topmost UI element under p, or Z_NULL_ENTITY. */
ZEntity z_ui_pick(const ZScene *s, int w, int h, ZVec2 p);
/* Updates hover/pressed state of buttons. Entities of buttons clicked this call are written to `clicked`. */
int   z_ui_update(ZScene *s, int w, int h, ZVec2 mouse, bool mouse_down, ZEntity *clicked, int max_clicked);

#ifdef __cplusplus
}
#endif
#endif
