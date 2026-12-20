#include "platform_internal.h"

void z_queue_push(ZEventQueue *q, const ZEvent *e) {
    if (q->count == Z_EVENT_QUEUE_SIZE) return; /* drop on overflow */
    q->ev[(q->head + q->count) % Z_EVENT_QUEUE_SIZE] = *e;
    q->count++;
}

bool z_queue_pop(ZEventQueue *q, ZEvent *out) {
    if (!q->count) return false;
    *out = q->ev[q->head];
    q->head = (q->head + 1) % Z_EVENT_QUEUE_SIZE;
    q->count--;
    return true;
}

void z_input_new_frame(ZInput *in) {
    memset(in->key_pressed, 0, sizeof in->key_pressed);
    memset(in->key_released, 0, sizeof in->key_released);
    memset(in->key_typed, 0, sizeof in->key_typed);
    in->char_count = 0;
    in->composition_changed=false;
    memset(in->mouse_pressed, 0, sizeof in->mouse_pressed);
    memset(in->mouse_released, 0, sizeof in->mouse_released);
    in->scroll_x = in->scroll_y = 0;
}

void z_input_apply(ZInput *in, const ZEvent *e) {
    switch (e->type) {
    case Z_EVENT_KEY:
        if (e->key > 0 && e->key < Z_KEY_COUNT) {
            if (e->down && !e->repeat) in->key_pressed[e->key] = true;
            if (e->down) in->key_typed[e->key] = true;
            if (!e->down) in->key_released[e->key] = true;
            in->key_down[e->key] = e->down;
        }
        in->mods = e->mods;
        break;
    case Z_EVENT_COMPOSITION:
        memcpy(in->composition,e->text,sizeof in->composition);in->composition[255]=0;
        in->composition_changed=true;in->composition_cursor=e->cursor;in->composing=e->down;break;
    case Z_EVENT_CHAR:
        if (in->char_count < (int)Z_ARRAY_LEN(in->chars) && e->codepoint >= 32 && e->codepoint != 127) in->chars[in->char_count++] = e->codepoint;
        break;
    case Z_EVENT_MOUSE_MOVE: in->mouse_x = e->x; in->mouse_y = e->y; break;
    case Z_EVENT_MOUSE_BUTTON:
        if (e->button >= 0 && e->button < Z_MOUSE_COUNT) {
            if (e->down) in->mouse_pressed[e->button] = true; else in->mouse_released[e->button] = true;
            in->mouse_down[e->button] = e->down;
        }
        break;
    case Z_EVENT_SCROLL: in->scroll_x += e->x; in->scroll_y += e->y; break;
    case Z_EVENT_FOCUS:
        if (!e->down) { /* lost focus: release everything so nothing sticks */
            memset(in->key_down, 0, sizeof in->key_down);
            memset(in->mouse_down, 0, sizeof in->mouse_down);
            in->mods = 0;
            in->composing=false;in->composition[0]=0;
        }
        break;
    default: break;
    }
}
