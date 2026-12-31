#include "editor_xr.h"
// Scene view (editor camera, grid, picking, gizmos) and Game view.
#include "editor.h"

#include <algorithm>
#include <cfloat>
#include <filesystem>

static int g_hover_cell_x = -1, g_hover_cell_y = -1;   // tilemap cell under the cursor (previous frame), for the highlight

namespace {

enum class Handle { None, MoveX, MoveY, MoveXY, Rotate, ScaleX, ScaleY, ScaleXY };

struct Drag {
    Handle handle = Handle::None;
    ZVec2 start_mouse{};      // world
    ZVec2 start_pos{};        // world position of the entity
    float start_rot = 0;
    ZVec2 start_scale{};
    float start_angle = 0;
    ZVec2 axis_x{1, 0}, axis_y{0, 1};   // world-space axes of the entity (scale tool)
    ImVec2 press_screen{};
    bool moved = false;
    bool pick_pending = false;
    std::vector<std::pair<ZEntity, ZVec2>> others;   // other selected roots and their start world positions (move tool)
} g_drag;

struct View {
    ImVec2 origin, size;   // screen rect of the viewport image
    ImVec2 world_to_screen(ZVec2 w) const {
        return ImVec2(origin.x + size.x * 0.5f + (w.x - ed.cam_pos.x) * ed.cam_zoom,
                      origin.y + size.y * 0.5f - (w.y - ed.cam_pos.y) * ed.cam_zoom);
    }
    ZVec2 screen_to_world(ImVec2 s) const {
        return {ed.cam_pos.x + (s.x - origin.x - size.x * 0.5f) / ed.cam_zoom,
                ed.cam_pos.y - (s.y - origin.y - size.y * 0.5f) / ed.cam_zoom};
    }
};

const float kAxisLen = 78.0f, kRingR = 64.0f;
const ImU32 kRed = IM_COL32(235, 80, 80, 255), kGreen = IM_COL32(110, 215, 90, 255), kBlue = IM_COL32(80, 160, 255, 255),
            kYellow = IM_COL32(255, 220, 70, 255);

float dist_to_segment(ImVec2 p, ImVec2 a, ImVec2 b) {
    float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
    t = z_clamp(t, 0, 1);
    return hypotf(p.x - (a.x + dx * t), p.y - (a.y + dy * t));
}

bool in_box(ImVec2 p, ImVec2 c, float half) { return fabsf(p.x - c.x) <= half && fabsf(p.y - c.y) <= half; }

struct GizmoFrame {
    ImVec2 o;         // origin on screen
    ZVec2 world_pos;
    float rot_deg;    // world rotation of the entity
    ZVec2 ax, ay;     // entity axes in world space (unit)
};

GizmoFrame gizmo_frame(const View &v, ZEntity e) {
    ZMat4 m = z_entity_world_matrix(&ed.scene, e);
    GizmoFrame g;
    g.world_pos = {m.m[12], m.m[13]};
    g.o = v.world_to_screen(g.world_pos);
    float lx = hypotf(m.m[0], m.m[1]), ly = hypotf(m.m[4], m.m[5]);
    g.ax = lx > 1e-6f ? z_v2(m.m[0] / lx, m.m[1] / lx) : z_v2(1, 0);
    g.ay = ly > 1e-6f ? z_v2(m.m[4] / ly, m.m[5] / ly) : z_v2(0, 1);
    g.rot_deg = atan2f(m.m[1], m.m[0]) * Z_RAD2DEG;
    return g;
}

ImVec2 sdir(ZVec2 w) { return ImVec2(w.x, -w.y); }  // world direction -> screen direction

Handle hit_test(const View &v, const GizmoFrame &g, ImVec2 m) {
    ImVec2 o = g.o;
    switch (ed.tool) {
    case Tool::Move: {
        if (in_box(m, ImVec2(o.x + 22, o.y - 22), 9)) return Handle::MoveXY;
        if (dist_to_segment(m, o, ImVec2(o.x + kAxisLen, o.y)) < 7 && m.x - o.x > 8) return Handle::MoveX;
        if (dist_to_segment(m, o, ImVec2(o.x, o.y - kAxisLen)) < 7 && o.y - m.y > 8) return Handle::MoveY;
        return Handle::None;
    }
    case Tool::Rotate: {
        float d = hypotf(m.x - o.x, m.y - o.y);
        return fabsf(d - kRingR) < 8 ? Handle::Rotate : Handle::None;
    }
    case Tool::Scale: {
        ImVec2 dx = sdir(g.ax), dy = sdir(g.ay);
        ImVec2 ex(o.x + dx.x * kAxisLen, o.y + dx.y * kAxisLen), ey(o.x + dy.x * kAxisLen, o.y + dy.y * kAxisLen);
        if (in_box(m, o, 8)) return Handle::ScaleXY;
        if (in_box(m, ex, 7)) return Handle::ScaleX;
        if (in_box(m, ey, 7)) return Handle::ScaleY;
        if (dist_to_segment(m, o, ex) < 5 && hypotf(m.x - o.x, m.y - o.y) > 12) return Handle::ScaleX;
        if (dist_to_segment(m, o, ey) < 5 && hypotf(m.x - o.x, m.y - o.y) > 12) return Handle::ScaleY;
        return Handle::None;
    }
    default: return Handle::None;
    }
}

ImU32 hl(Handle h, Handle hover, Handle active, ImU32 base) {
    if (active != Handle::None) return active == h ? kYellow : base;
    return hover == h ? kYellow : base;
}

void draw_arrow(ImDrawList *dl, ImVec2 a, ImVec2 b, ImU32 col) {
    float dx = b.x - a.x, dy = b.y - a.y, l = hypotf(dx, dy);
    if (l < 1) return;
    dx /= l; dy /= l;
    dl->AddLine(a, ImVec2(b.x - dx * 10, b.y - dy * 10), col, 2.5f);
    ImVec2 n(-dy, dx);
    dl->AddTriangleFilled(b, ImVec2(b.x - dx * 14 + n.x * 5, b.y - dy * 14 + n.y * 5), ImVec2(b.x - dx * 14 - n.x * 5, b.y - dy * 14 - n.y * 5), col);
}

void draw_gizmo(ImDrawList *dl, const GizmoFrame &g, Handle hover) {
    ImVec2 o = g.o;
    Handle act = g_drag.handle;
    switch (ed.tool) {
    case Tool::Move: {
        draw_arrow(dl, o, ImVec2(o.x + kAxisLen, o.y), hl(Handle::MoveX, hover, act, kRed));
        draw_arrow(dl, o, ImVec2(o.x, o.y - kAxisLen), hl(Handle::MoveY, hover, act, kGreen));
        ImU32 c = hl(Handle::MoveXY, hover, act, kBlue);
        dl->AddRectFilled(ImVec2(o.x + 14, o.y - 30), ImVec2(o.x + 30, o.y - 14), (c & 0x00FFFFFF) | 0x66000000);
        dl->AddRect(ImVec2(o.x + 14, o.y - 30), ImVec2(o.x + 30, o.y - 14), c, 0.0f, 1.5f);
        dl->AddCircleFilled(o, 3.5f, IM_COL32(255, 255, 255, 255));
        break;
    }
    case Tool::Rotate: {
        dl->AddCircle(o, kRingR, hl(Handle::Rotate, hover, act, kBlue), 64, 2.5f);
        if (act == Handle::Rotate) {
            float a = g.rot_deg * Z_DEG2RAD;
            dl->AddLine(o, ImVec2(o.x + cosf(a) * kRingR, o.y - sinf(a) * kRingR), kYellow, 1.5f);
        }
        dl->AddCircleFilled(o, 3.5f, IM_COL32(255, 255, 255, 255));
        break;
    }
    case Tool::Scale: {
        ImVec2 dx = sdir(g.ax), dy = sdir(g.ay);
        ImVec2 ex(o.x + dx.x * kAxisLen, o.y + dx.y * kAxisLen), ey(o.x + dy.x * kAxisLen, o.y + dy.y * kAxisLen);
        ImU32 cx = hl(Handle::ScaleX, hover, act, kRed), cy = hl(Handle::ScaleY, hover, act, kGreen), cc = hl(Handle::ScaleXY, hover, act, IM_COL32(230, 230, 235, 255));
        dl->AddLine(o, ex, cx, 2.5f);
        dl->AddLine(o, ey, cy, 2.5f);
        dl->AddRectFilled(ImVec2(ex.x - 6, ex.y - 6), ImVec2(ex.x + 6, ex.y + 6), cx);
        dl->AddRectFilled(ImVec2(ey.x - 6, ey.y - 6), ImVec2(ey.x + 6, ey.y + 6), cy);
        dl->AddRectFilled(ImVec2(o.x - 7, o.y - 7), ImVec2(o.x + 7, o.y + 7), cc);
        break;
    }
    default: break;
    }
}

float snap_to(float v, float step) { return step > 0 ? roundf(v / step) * step : v; }

void begin_drag(const View &v, const GizmoFrame &g, Handle h, ImVec2 mouse) {
    g_drag = Drag();
    g_drag.handle = h;
    g_drag.start_mouse = v.screen_to_world(mouse);
    g_drag.start_pos = g.world_pos;
    ZEntityData *d = z_entity_get(&ed.scene, ed.selected);
    g_drag.start_rot = d->transform.rotation;
    g_drag.start_scale = d->transform.scale;
    g_drag.start_angle = atan2f(g_drag.start_mouse.y - g.world_pos.y, g_drag.start_mouse.x - g.world_pos.x) * Z_RAD2DEG;
    g_drag.axis_x = g.ax;
    g_drag.axis_y = g.ay;
    g_drag.press_screen = mouse;
    for (ZEntity o : ed_selection_roots()) {
        if (o == ed.selected) continue;
        ZMat4 om = z_entity_world_matrix(&ed.scene, o);
        g_drag.others.push_back({o, z_v2(om.m[12], om.m[13])});
    }
}

void update_drag(const View &v, ImVec2 mouse, bool ctrl) {
    ZEntityData *d = z_entity_get(&ed.scene, ed.selected);
    if (!d) { g_drag.handle = Handle::None; return; }
    ZVec2 m = v.screen_to_world(mouse), delta = z_v2_sub(m, g_drag.start_mouse);
    bool snap = ed.snap != ctrl;
    switch (g_drag.handle) {
    case Handle::MoveX: case Handle::MoveY: case Handle::MoveXY: {
        if (g_drag.handle == Handle::MoveX) delta.y = 0;
        if (g_drag.handle == Handle::MoveY) delta.x = 0;
        ZVec2 p = z_v2_add(g_drag.start_pos, delta);
        if (snap) {
            if (g_drag.handle != Handle::MoveY) p.x = snap_to(p.x, ed.snap_move);
            if (g_drag.handle != Handle::MoveX) p.y = snap_to(p.y, ed.snap_move);
        }
        z_entity_set_world_position(&ed.scene, ed.selected, p);
        for (auto &o : g_drag.others) z_entity_set_world_position(&ed.scene, o.first, z_v2_add(o.second, z_v2_sub(p, g_drag.start_pos)));
        break;
    }
    case Handle::Rotate: {
        float a = atan2f(m.y - g_drag.start_pos.y, m.x - g_drag.start_pos.x) * Z_RAD2DEG;
        float r = g_drag.start_rot + (a - g_drag.start_angle);
        d->transform.rotation = snap ? snap_to(r, ed.snap_rot) : r;
        break;
    }
    case Handle::ScaleX: case Handle::ScaleY: case Handle::ScaleXY: {
        float len = kAxisLen / ed.cam_zoom;
        ZVec2 s = g_drag.start_scale;
        if (g_drag.handle == Handle::ScaleX) s.x *= 1.0f + z_v2_dot(delta, g_drag.axis_x) / len;
        else if (g_drag.handle == Handle::ScaleY) s.y *= 1.0f + z_v2_dot(delta, g_drag.axis_y) / len;
        else {
            float f = 1.0f + (z_v2_dot(delta, g_drag.axis_x) + z_v2_dot(delta, g_drag.axis_y)) * 0.5f / len;
            s.x *= f; s.y *= f;
        }
        if (snap) { s.x = snap_to(s.x, ed.snap_scale); s.y = snap_to(s.y, ed.snap_scale); }
        d->transform.scale = s;
        break;
    }
    default: break;
    }
    ed_mark_edited();
}

void draw_grid(int w, int h) {
    float zoom = ed.cam_zoom;
    float step = 1.0f;
    while (step * zoom < 18.0f) step *= 5.0f;
    while (step * zoom > 160.0f) step /= 5.0f;
    float hw = w / (2 * zoom), hh = h / (2 * zoom);
    float x0 = ed.cam_pos.x - hw, x1 = ed.cam_pos.x + hw, y0 = ed.cam_pos.y - hh, y1 = ed.cam_pos.y + hh;
    float major = step * 5.0f;
    for (float x = floorf(x0 / step) * step; x <= x1; x += step) {
        bool is_major = fabsf(fmodf(x + major * 0.5f, major) - major * 0.5f) < step * 0.01f;
        z_draw_line(z_v2(x, y0), z_v2(x, y1), is_major ? (ZColor){1, 1, 1, 0.10f} : (ZColor){1, 1, 1, 0.045f});
    }
    for (float y = floorf(y0 / step) * step; y <= y1; y += step) {
        bool is_major = fabsf(fmodf(y + major * 0.5f, major) - major * 0.5f) < step * 0.01f;
        z_draw_line(z_v2(x0, y), z_v2(x1, y), is_major ? (ZColor){1, 1, 1, 0.10f} : (ZColor){1, 1, 1, 0.045f});
    }
    z_draw_line(z_v2(x0, 0), z_v2(x1, 0), (ZColor){0.9f, 0.3f, 0.3f, 0.55f});
    z_draw_line(z_v2(0, y0), z_v2(0, y1), (ZColor){0.4f, 0.85f, 0.35f, 0.55f});
}

void draw_world_overlays() {
    float aspect = ed.game_rt.color.height > 0 ? (float)ed.game_rt.color.width / (float)ed.game_rt.color.height : 16.0f / 9.0f;
    Z_SCENE_FOREACH(&ed.scene, e) {
        const ZEntityData *d = z_entity_get_const(&ed.scene, e);
        if (!z_entity_active_in_hierarchy(&ed.scene, e)) continue;
        bool sel = ed_is_selected(e);
        if (d->mask & Z_COMP_CAMERA) {
            ZVec2 size = z_v2(d->camera.ortho_size * 2 * aspect, d->camera.ortho_size * 2);
            z_draw_rect_outline(z_entity_world_matrix(&ed.scene, e), size, sel ? (ZColor){1, 0.85f, 0.3f, 1} : (ZColor){0.8f, 0.8f, 0.85f, 0.45f});
        } else if (sel && !(d->mask & Z_COMP_SPRITE)) {
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            float r = 8.0f / ed.cam_zoom;
            z_draw_line(z_mat4_point(w, z_v2(-r, 0)), z_mat4_point(w, z_v2(r, 0)), (ZColor){1, 0.85f, 0.3f, 1});
            z_draw_line(z_mat4_point(w, z_v2(0, -r)), z_mat4_point(w, z_v2(0, r)), (ZColor){1, 0.85f, 0.3f, 1});
        }
        if (d->mask & Z_COMP_COLLIDER) {
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            ZColor col = d->collider.is_trigger ? (ZColor){0.3f, 0.9f, 1.0f, sel ? 1.0f : 0.55f} : (ZColor){0.35f, 1.0f, 0.4f, sel ? 1.0f : 0.5f};
            if (d->collider.shape == Z_SHAPE_BOX) {
                ZMat4 cw = z_mat4_mul(w, z_mat4_trs(d->collider.offset, 0, z_v2(1, 1)));
                z_draw_rect_outline(cw, d->collider.size, col);
            } else {
                ZVec2 c = z_mat4_point(w, d->collider.offset);
                float sc = fmaxf(hypotf(w.m[0], w.m[1]), hypotf(w.m[4], w.m[5]));
                z_draw_circle_outline(c, d->collider.radius * sc, col, 32);
            }
        }
        if ((d->mask & Z_COMP_TILEMAP) && d->tilemap.tiles && sel) {
            const ZTilemap &tm = d->tilemap;
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            float cs = tm.cell_size > 0 ? tm.cell_size : 1.0f;
            ZColor grid = {1, 1, 1, 0.13f};
            if (tm.projection == Z_TILEMAP_ORTHO && cs * ed.cam_zoom >= 10.0f) {
                for (int x = 0; x <= tm.width; x++) z_draw_line(z_mat4_point(w, z_v2(x * cs, 0)), z_mat4_point(w, z_v2(x * cs, tm.height * cs)), grid);
                for (int y = 0; y <= tm.height; y++) z_draw_line(z_mat4_point(w, z_v2(0, y * cs)), z_mat4_point(w, z_v2(tm.width * cs, y * cs)), grid);
            }
            ZMat4 bounds = z_mat4_mul(w, z_mat4_trs(z_v2(tm.width * cs * 0.5f, tm.height * cs * 0.5f), 0, z_v2(1, 1)));
            if (tm.projection == Z_TILEMAP_ORTHO) z_draw_rect_outline(bounds, z_v2(tm.width * cs, tm.height * cs), (ZColor){1, 0.85f, 0.3f, 0.9f});
            if (tm.collide) {
                int cnt = z_tilemap_collision_rects(&tm, nullptr, 0);
                std::vector<ZRect> rects((size_t)cnt + 1);
                z_tilemap_collision_rects(&tm, rects.data(), cnt);
                for (int i = 0; i < cnt; i++) {
                    ZMat4 rm = z_mat4_mul(w, z_mat4_trs(z_v2((rects[i].x + rects[i].w * 0.5f) * cs, (rects[i].y + rects[i].h * 0.5f) * cs), 0, z_v2(1, 1)));
                    z_draw_rect_outline(rm, z_v2(rects[i].w * cs, rects[i].h * cs), (ZColor){0.35f, 1, 0.4f, 0.8f});
                }
            }
            if (ed.tool == Tool::Paint && g_hover_cell_x >= 0) {
                ZMat4 hm = z_mat4_mul(w, z_mat4_trs(z_tilemap_cell_center(&tm, g_hover_cell_x, g_hover_cell_y), 0, z_v2(1, 1)));
                z_draw_rect_outline(hm, z_v2(cs, tm.projection == Z_TILEMAP_ORTHO ? cs : tm.projection == Z_TILEMAP_ISO ? cs * 0.5f : cs * 0.75f), (ZColor){1, 1, 1, 1});
            }
        }
        if ((d->mask & Z_COMP_PARTICLES) && sel) {
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            ZVec2 o = z_v2(w.m[12], w.m[13]);
            float base = atan2f(w.m[1], w.m[0]) + d->particles.angle * Z_DEG2RAD, half = d->particles.spread * 0.5f * Z_DEG2RAD, len = 1.2f;
            ZColor c = {1, 0.7f, 0.2f, 0.9f};
            z_draw_line(o, z_v2_add(o, z_v2(cosf(base) * len, sinf(base) * len)), c);
            if (d->particles.spread < 359) {
                z_draw_line(o, z_v2_add(o, z_v2(cosf(base - half) * len, sinf(base - half) * len)), (ZColor){1, 0.7f, 0.2f, 0.45f});
                z_draw_line(o, z_v2_add(o, z_v2(cosf(base + half) * len, sinf(base + half) * len)), (ZColor){1, 0.7f, 0.2f, 0.45f});
            }
            if (d->particles.radius > 0) z_draw_circle_outline(o, d->particles.radius, (ZColor){1, 0.7f, 0.2f, 0.6f}, 24);
        }
        if ((d->mask & Z_COMP_JOINT) && sel) {
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            ZVec2 a = z_mat4_point(w, d->joint.anchor), t = d->joint.target_anchor;
            if (d->joint.target[0]) {
                ZEntity te = z_scene_find_name(&ed.scene, d->joint.target);
                if (te) t = z_mat4_point(z_entity_world_matrix(&ed.scene, te), d->joint.target_anchor);
            }
            ZColor jc = {0.95f, 0.6f, 0.2f, 1};
            z_draw_line(a, t, jc);
            z_draw_circle_outline(a, 6.0f / ed.cam_zoom, jc, 12);
            z_draw_circle_outline(t, 6.0f / ed.cam_zoom, jc, 12);
        }
        if ((d->mask & Z_COMP_LIGHT) && sel && d->light.type != Z_LIGHT_GLOBAL) {
            ZMat4 w = z_entity_world_matrix(&ed.scene, e);
            ZVec2 o = z_v2(w.m[12], w.m[13]);
            float sc = fmaxf(hypotf(w.m[0], w.m[1]), hypotf(w.m[4], w.m[5])), r = d->light.radius * sc;
            ZColor c = {d->light.color.r, d->light.color.g, d->light.color.b, 0.9f};
            z_draw_circle_outline(o, r, c, 48);
            if (d->light.type == Z_LIGHT_SPOT) {
                float base = atan2f(w.m[1], w.m[0]) + d->light.angle * Z_DEG2RAD, half = d->light.cone * 0.5f * Z_DEG2RAD;
                z_draw_line(o, z_v2_add(o, z_v2(cosf(base - half) * r, sinf(base - half) * r)), c);
                z_draw_line(o, z_v2_add(o, z_v2(cosf(base + half) * r, sinf(base + half) * r)), c);
                z_draw_line(o, z_v2_add(o, z_v2(cosf(base) * r * 0.6f, sinf(base) * r * 0.6f)), (ZColor){c.r, c.g, c.b, 0.5f});
            }
        }
        if ((d->mask & Z_COMP_CAMERA) && sel) {
            const ZCamera &cam = d->camera;
            if (cam.use_bounds) {
                ZMat4 bm = z_mat4_trs(z_v2(cam.bounds.x + cam.bounds.w * 0.5f, cam.bounds.y + cam.bounds.h * 0.5f), 0, z_v2(1, 1));
                z_draw_rect_outline(bm, z_v2(cam.bounds.w, cam.bounds.h), (ZColor){0.4f, 0.8f, 1, 0.9f});
            }
            if (cam.dead_zone.x > 0 || cam.dead_zone.y > 0) {
                ZMat4 dm = z_entity_world_matrix(&ed.scene, e);
                z_draw_rect_outline(dm, z_v2(cam.dead_zone.x * 2, cam.dead_zone.y * 2), (ZColor){1, 0.8f, 0.3f, 0.8f});
            }
        }
        if (sel && (d->mask & Z_COMP_SPRITE)) {
            ZRect bounds;
            if(z_entity_sprite_bounds(&ed.scene,e,&bounds)) {
                ZMat4 center=z_mat4_trs(z_v2(bounds.x+bounds.w*.5f,bounds.y+bounds.h*.5f),0,z_v2(1,1));
                z_draw_rect_outline(z_mat4_mul(z_entity_world_matrix(&ed.scene,e),center),z_v2(bounds.w,bounds.h),(ZColor){1,.78f,.2f,1});
            }
        }
    }
}

void render_scene_target(int w, int h) {
    z_rt_set_depth(&ed.scene_rt, true);
    z_rt_resize(&ed.scene_rt, w, h);
    z_rt_bind(&ed.scene_rt, w, h);
    z_renderer_clear({0.125f, 0.13f, 0.145f, 1});
    float hw = w / (2 * ed.cam_zoom), hh = h / (2 * ed.cam_zoom);
    ZMat4 vp = z_mat4_ortho(ed.cam_pos.x - hw, ed.cam_pos.x + hw, ed.cam_pos.y - hh, ed.cam_pos.y + hh, -1, 1);
    if (ed.show_grid) { z_renderer_begin(vp); draw_grid(w, h); z_renderer_end(); }
    Z_PROF("render scene") if (ed.show_lighting) z_scene_render_lit(&ed.scene, vp, w, h);
    else { z_renderer_begin(vp); z_scene_render(&ed.scene); z_renderer_end(); }
    z_renderer_begin(vp);
    ZRenderStats scene_pass = z_renderer_stats();
    (void)scene_pass;
    if (ed.show_gizmos) draw_world_overlays();
    z_renderer_end();
    ed.scene_stats = z_renderer_stats();
}

}  // namespace

void panel_scene_view() {
    if (!ed.show_scene) return;
    if (ed.view3d) { panel_scene_view_3d(); return; }
    if (ed.focus_scene_tab) { ImGui::SetNextWindowFocus(); ed.focus_scene_tab = false; }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin(ed_label("Scene"), &ed.show_scene, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { ImGui::End(); return; }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    int w = (int)avail.x, h = (int)avail.y;
    if(ed.play!=PlayState::Edit&&ed.rt.resolution_w>0){w=ed.rt.resolution_w;h=ed.rt.resolution_h;}
    if (w < 8 || h < 8) { ImGui::End(); return; }

    render_scene_target(w, h);
    int ww, wh;
    z_window_size(ed.window, &ww, &wh);
    z_rt_bind(nullptr, ww, wh);

    View v;
    v.origin = ImGui::GetCursorScreenPos();
    v.size = avail;
    ImGui::Image(tex_id(ed.scene_rt.color), avail, ImVec2(0, 1), ImVec2(1, 0));
    ImGui::SetCursorScreenPos(v.origin);
    ImGui::InvisibleButton("##viewport", avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    ImGuiIO &io = ImGui::GetIO();
    ImVec2 mouse = io.MousePos;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(v.origin, ImVec2(v.origin.x + avail.x, v.origin.y + avail.y), true);

    // Asset drop: create a sprite entity at the drop position.
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            std::string path = (const char *)pl->Data;
            if (icon_for_path(path, false) == Icon::Prefab || std::filesystem::path(path).extension()==".zactor") {
                ZVec2 wp = v.screen_to_world(mouse);
                ZEntity e = ed_instantiate_prefab(path, Z_NULL_ENTITY, &wp);
                if (e) ed_select(e);
            } else if (icon_for_path(path, false) == Icon::Image) {
                ZEntity e = ed_create_sprite(std::filesystem::path(path).stem().string().c_str(), path.c_str());
                z_entity_set_world_position(&ed.scene, e, v.screen_to_world(mouse));
                ed_select(e);
                ed_mark_edited();
            }
        }
        ImGui::EndDragDropTarget();
    }

    // Zoom towards the cursor.
    if (hovered && io.MouseWheel != 0) {
        ZVec2 before = v.screen_to_world(mouse);
        ed.cam_zoom = z_clamp(ed.cam_zoom * powf(1.12f, io.MouseWheel), 2.0f, 4000.0f);
        ZVec2 after = v.screen_to_world(mouse);
        ed.cam_pos = z_v2_add(ed.cam_pos, z_v2_sub(before, after));
    }

    // Pan with middle / right / alt+left / hand tool.
    bool pan = active && (io.MouseDown[2] || io.MouseDown[1] || (io.MouseDown[0] && (io.KeyAlt || ed.tool == Tool::Hand)));
    if (pan) {
        ed.cam_pos.x -= io.MouseDelta.x / ed.cam_zoom;
        ed.cam_pos.y += io.MouseDelta.y / ed.cam_zoom;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }

    // Gizmo interaction.
    bool has_sel = z_entity_valid(&ed.scene, ed.selected) && !(z_entity_get(&ed.scene, ed.selected)->mask & Z_COMP_FOLDER);
    GizmoFrame gf{};
    Handle hover = Handle::None;
    ZEntityData *sel_data = has_sel ? z_entity_get(&ed.scene, ed.selected) : nullptr;
    bool paint_mode = ed.tool == Tool::Paint && sel_data && (sel_data->mask & Z_COMP_TILEMAP) && ed.play == PlayState::Edit;
    bool gizmo_tool = ed.tool != Tool::Hand && ed.tool != Tool::Paint;
    if (has_sel && ed.show_gizmos && gizmo_tool) {
        gf = gizmo_frame(v, ed.selected);
        if (hovered && g_drag.handle == Handle::None && !io.KeyAlt) hover = hit_test(v, gf, mouse);
    }
    if (ImGui::IsItemActivated() && io.MouseDown[0] && !io.KeyAlt && ed.tool != Tool::Hand && !paint_mode) {
        if (hover != Handle::None) begin_drag(v, gf, hover, mouse);
        else { g_drag = Drag(); g_drag.pick_pending = true; g_drag.press_screen = mouse; }
    }
    if (g_drag.handle != Handle::None) {
        if (io.MouseDown[0]) {
            if (hypotf(mouse.x - g_drag.press_screen.x, mouse.y - g_drag.press_screen.y) > 1.0f || g_drag.moved) {
                g_drag.moved = true;
                update_drag(v, mouse, io.KeyCtrl);
            }
        } else {
            g_drag.handle = Handle::None;
        }
    }
    if (g_drag.pick_pending && !io.MouseDown[0]) {
        g_drag.pick_pending = false;
        if (hypotf(mouse.x - g_drag.press_screen.x, mouse.y - g_drag.press_screen.y) < 4.0f) {
            ZEntity hit = z_scene_pick(&ed.scene, v.screen_to_world(g_drag.press_screen));
            if (io.KeyShift && hit) ed_toggle_select(hit); else ed_select(hit);
        }
    }

    // Keyboard: focus selected.
    if ((hovered || focused) && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false) && has_sel) {
        ZMat4 m = z_entity_world_matrix(&ed.scene, ed.selected);
        ed.cam_pos = {m.m[12], m.m[13]};
    }

    // Tile painting
    g_hover_cell_x = g_hover_cell_y = -1;
    if (paint_mode && hovered && !io.KeyAlt) {
        int cx, cy;
        if (z_tilemap_cell_at(&ed.scene, ed.selected, v.screen_to_world(mouse), &cx, &cy)) {
            g_hover_cell_x = cx; g_hover_cell_y = cy;
            ZTilemap &tm = sel_data->tilemap;
            bool down = io.MouseDown[0] && active, click = ImGui::IsMouseClicked(0) && active;
            TileTool tool = ed.tile_tool;
            if (io.KeyShift && tool == TileTool::Paint) tool = TileTool::Erase;   // (terrain: shift is handled below)
            if (down && !io.MouseDown[1] && !io.MouseDown[2]) {
                bool changed = false;
                if (tool == TileTool::Terrain) {
                    if (io.KeyShift) z_tilemap_erase_terrain(&tm, cx, cy); else z_tilemap_paint_terrain(&tm, cx, cy, ed.terrain_selected);
                    changed = true;
                } else if (tool == TileTool::Paint) changed = z_tilemap_get(&tm, cx, cy) != ed.tile_selected && z_tilemap_set(&tm, cx, cy, ed.tile_selected);
                else if (tool == TileTool::Erase) changed = z_tilemap_get(&tm, cx, cy) != Z_TILE_EMPTY && z_tilemap_set(&tm, cx, cy, Z_TILE_EMPTY);
                else if (tool == TileTool::Fill && click) changed = z_tilemap_flood_fill(&tm, cx, cy, ed.tile_selected) > 0;
                else if (tool == TileTool::Pick && click) { int t = z_tilemap_get(&tm, cx, cy); if (t >= 0) ed.tile_selected = t; }
                if (changed) ed_mark_edited();
            }
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
    }
    if (paint_mode) {   // tile tool bar
        static const char *names[] = {"Paint", "Erase", "Fill", "Pick", "Terrain"};
        ImVec2 p0(v.origin.x + 10, v.origin.y + 10);
        dl->AddRectFilled(p0, ImVec2(p0.x + 420, p0.y + 34), IM_COL32(0, 0, 0, 150), 6);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 6, p0.y + 4));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 2));
        for (int i = 0; i < 5; i++) {
            bool on = (int)ed.tile_tool == i;
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.55f, 1.0f, 1));
            if (ImGui::Button(names[i])) ed.tile_tool = (TileTool)i;
            if (on) ImGui::PopStyleColor();
            ImGui::SameLine();
        }
        ImGui::PopStyleVar();
        if (ed.tile_tool == TileTool::Terrain) ImGui::Text(ed_text("terrain %d (shift = erase)"), ed.terrain_selected);
        else ImGui::Text(ed_text("tile %d (shift = erase)"), ed.tile_selected);
    }

    if (has_sel && ed.show_gizmos && gizmo_tool) {
        gf = gizmo_frame(v, ed.selected);
        draw_gizmo(dl, gf, hover);
    }
    if (hover != Handle::None || g_drag.handle != Handle::None) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // Overlay: tool name + cursor coordinates.
    {
        static const char *names[] = {"Hand", "Move", "Rotate", "Scale", "Tile Paint"};
        char info[96];
        ZVec2 mw = v.screen_to_world(mouse);
        snprintf(info, sizeof info, "%s   |   %.0f%%   |   %.2f, %.2f", names[(int)ed.tool], ed.cam_zoom / 64.0f * 100.0f, hovered ? mw.x : ed.cam_pos.x, hovered ? mw.y : ed.cam_pos.y);
        ImVec2 ts = ImGui::CalcTextSize(info);
        ImVec2 p(v.origin.x + 10, v.origin.y + avail.y - ts.y - 12);
        dl->AddRectFilled(ImVec2(p.x - 6, p.y - 3), ImVec2(p.x + ts.x + 6, p.y + ts.y + 3), IM_COL32(0, 0, 0, 120), 4);
        dl->AddText(p, IM_COL32(220, 222, 228, 255), info);
        if (ed.play != PlayState::Edit) {
            dl->AddRect(v.origin, ImVec2(v.origin.x + avail.x, v.origin.y + avail.y), IM_COL32(60, 190, 110, 160), 0.0f, 3.0f);
        }
    }
    scene_stats_overlay(v.origin, false);
    dl->PopClipRect();
    ImGui::End();
}

void panel_game_view() {
    if (!ed.show_game) return;
    if (ed.focus_game_tab) { ImGui::SetNextWindowFocus(); ed.focus_game_tab = false; }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin(ed_label("Game"), &ed.show_game, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ed.game_input_enabled = open && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    ImGui::PopStyleVar();
    if (!open) { ImGui::End(); return; }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    int w = (int)avail.x, h = (int)avail.y;
    if(ed.play!=PlayState::Edit&&ed.rt.resolution_w>0){w=ed.rt.resolution_w;h=ed.rt.resolution_h;}
    if (w < 8 || h < 8) { ImGui::End(); return; }

    z_rt_set_depth(&ed.game_rt, true);
    z_rt_resize(&ed.game_rt, w, h);
    z_rt_bind(&ed.game_rt, w, h);
    ZEntity cam = z_scene_primary_camera(&ed.scene);
    if(!ed_xr_render(w,h)){
        Z_PROF("render game") z_scene_render_cameras(&ed.scene, w, h);
        Z_PROF("ui") z_ui_render(&ed.scene, w, h);
    }
    ZRenderStats gs = z_renderer_stats();
    ed.game_view_w = w; ed.game_view_h = h;
    int ww, wh;
    z_window_size(ed.window, &ww, &wh);
    z_rt_bind(nullptr, ww, wh);

    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Image(tex_id(ed.game_rt.color), avail, ImVec2(0, 1), ImVec2(1, 0));
    bool game_hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    {   // mouse in game-view pixels, for UI buttons while playing
        ImVec2 m = ImGui::GetIO().MousePos;
        ed.game_mouse = {m.x - origin.x, m.y - origin.y};
        ed.game_mouse_down = game_hovered && ImGui::IsMouseDown(0);
        ed.game_wheel = game_hovered ? ImGui::GetIO().MouseWheel : 0;
        if (ed.play == PlayState::Edit && ed.game_wheel != 0) z_ui_scroll(&ed.scene, w, h, ed.game_mouse, ed.game_wheel);   // scroll preview
    }
    // Editing UI directly in the Game view (edit mode): click to select, drag to move.
    static ZEntity dragging_ui = Z_NULL_ENTITY;
    if (ed.play == PlayState::Edit && game_hovered) {
        if (ImGui::IsMouseClicked(0)) {
            ZEntity hit = z_ui_pick(&ed.scene, w, h, ed.game_mouse);
            if (hit) { ed_select(hit); dragging_ui = hit; }
        }
    }
    if (dragging_ui) {
        ZEntityData *ud = z_entity_get(&ed.scene, dragging_ui);
        if (ImGui::IsMouseDown(0) && ud && ud->ui.anchor != Z_ANCHOR_STRETCH) {
            ImVec2 dm = ImGui::GetIO().MouseDelta;
            if (dm.x != 0 || dm.y != 0) { ud->ui.offset.x += dm.x; ud->ui.offset.y += dm.y; ed_mark_edited(); }
        } else if (!ImGui::IsMouseDown(0)) dragging_ui = Z_NULL_ENTITY;
    }
    if (ed.play == PlayState::Edit && z_entity_valid(&ed.scene, ed.selected) && (z_entity_get(&ed.scene, ed.selected)->mask & Z_COMP_UI)) {
        ZRect r = z_ui_rect(&ed.scene, ed.selected, w, h);
        dl->AddRect(ImVec2(origin.x + r.x, origin.y + r.y), ImVec2(origin.x + r.x + r.w, origin.y + r.y + r.h), IM_COL32(255, 220, 70, 255), 0.0f, 2.0f);
    }
    if (!cam) {
        const char *msg = "No camera rendering";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(origin.x + (avail.x - ts.x) * 0.5f, origin.y + (avail.y - ts.y) * 0.5f), IM_COL32(200, 200, 205, 255), msg);
    }
    dl->PushClipRect(origin, ImVec2(origin.x+avail.x,origin.y+avail.y),true);
    scene_stats_overlay(origin, z_scene_is_3d(&ed.scene));
    dl->PopClipRect();
    if (ed.show_stats) {
        char s[128];
        snprintf(s, sizeof s, "%.0f FPS\nDraw calls: %d\nQuads: %d\nMesh triangles: %d\nLines: %d\nPlay time: %.1fs", ed.fps, gs.draw_calls, gs.quads, gs.triangles, gs.lines, ed.play_time);
        ImVec2 ts = ImGui::CalcTextSize(s);
        dl->AddRectFilled(ImVec2(origin.x + 8, origin.y + 8), ImVec2(origin.x + ts.x + 24, origin.y + ts.y + 20), IM_COL32(0, 0, 0, 150), 4);
        dl->AddText(ImVec2(origin.x + 16, origin.y + 14), IM_COL32(230, 230, 235, 255), s);
    }
    if (ed.play != PlayState::Edit)
        dl->AddRect(origin, ImVec2(origin.x + avail.x, origin.y + avail.y), IM_COL32(60, 190, 110, 200), 0.0f, 3.0f);
    ImGui::End();
}
