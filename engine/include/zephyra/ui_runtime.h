/* Retained runtime services layered on the existing scene Canvas. Single host thread. */
#ifndef ZEPHYRA_UI_RUNTIME_H
#define ZEPHYRA_UI_RUNTIME_H
#include "zephyra/ui.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ZUIRuntime ZUIRuntime;
typedef uint32_t ZUIProperty;
typedef enum ZUIValueType { Z_UI_NUMBER, Z_UI_BOOLEAN, Z_UI_STRING } ZUIValueType;
typedef struct ZUIValue {
    ZUIValueType type;
    double number;
    bool boolean;
    const char *string;
} ZUIValue;
typedef enum ZUIField { Z_UI_BIND_TEXT, Z_UI_BIND_VALUE, Z_UI_BIND_CHECKED, Z_UI_BIND_ENABLED } ZUIField;
enum { Z_UI_STYLE_COLOR = 1, Z_UI_STYLE_FONT = 2, Z_UI_STYLE_SIZE = 4, Z_UI_STYLE_FILL = 8 };
typedef struct ZUIStyle {
    char name[48], parent[48];
    unsigned mask;
    ZColor normal, hover, pressed, disabled, fill;
    char font[256];
    float font_size;
    ZVec2 size;
    float transition; /* seconds; colors only, no layout invalidation */
} ZUIStyle;
typedef struct ZUINavigation {
    bool next, previous, left, right, up, down, submit, cancel;
} ZUINavigation;
ZUIRuntime *z_ui_runtime_create(ZScene *scene);
void z_ui_runtime_free(ZUIRuntime *ui);
ZUIProperty z_ui_property_create(ZUIRuntime *ui, ZUIValue value);
bool z_ui_property_set(ZUIRuntime *ui, ZUIProperty property, ZUIValue value);
bool z_ui_property_get(ZUIRuntime *ui, ZUIProperty property, ZUIValue *out);
/* Destruction invalidates handles and removes bindings; strings are owned copies. */
void z_ui_property_destroy(ZUIRuntime *ui, ZUIProperty property);
bool z_ui_bind(ZUIRuntime *ui, ZEntity entity, ZUIField field, ZUIProperty property, bool two_way);
void z_ui_unbind(ZUIRuntime *ui, ZEntity entity, ZUIField field);
bool z_ui_style_set(ZUIRuntime *ui, const ZUIStyle *style);
/* Assign style_name on ZUI; style_overrides protects explicit local fields. */
void z_ui_runtime_update(ZUIRuntime *ui, float dt, int width, int height);
/* Call after pointer/text widgets update. Two-way bindings publish changed values. */
void z_ui_runtime_feedback(ZUIRuntime *ui);
ZEntity z_ui_navigate(ZUIRuntime *ui, ZUINavigation navigation, int width, int height);
ZEntity z_ui_focus(const ZUIRuntime *ui);
bool z_ui_focus_set(ZUIRuntime *ui, ZEntity entity);
enum { Z_UI_ANIM_WIDTH = 4, Z_UI_ANIM_HEIGHT, Z_UI_ANIM_X, Z_UI_ANIM_Y, Z_UI_ANIM_ALPHA };
/* Explicit property transitions. A replacement cancels the previous transition. */
bool z_ui_animate(ZUIRuntime *ui, ZEntity entity, int field, float target, float seconds, int easing);
void z_ui_animation_cancel(ZUIRuntime *ui, ZEntity entity, int field);
/* Global host display scale; affects drawing, picking, wrapping, layout and fonts. */
void z_ui_set_scale(float scale);
float z_ui_scale(void);
/* Invalidates retained geometry after explicit mutations; prepare also detects component edits. */
void z_ui_layout_invalidate(void);
void z_ui_layout_prepare(const ZScene *scene, int width, int height);
size_t z_ui_layout_evaluations(void);
void z_ui_layout_cache_clear(void);
#ifdef __cplusplus
}
#endif
#endif
