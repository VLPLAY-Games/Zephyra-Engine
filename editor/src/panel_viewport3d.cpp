// Scene view in 3D: fly / orbit camera, grid, picking, move / rotate / scale gizmos and light / camera helpers.
#include "editor.h"
#include "level_tools.h"

#include <algorithm>
#include <cfloat>
#include <filesystem>

namespace {

struct Cam {
    ZMat4 view, proj, vp, inv_vp;
    ZVec3 eye;
    ImVec2 origin, size;

    // Projects a world point; false when it is behind the camera.
    bool project(ZVec3 p, ImVec2 *out) const {
        float x = vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12];
        float y = vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13];
        float w = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
        if (w <= 1e-4f) return false;
        *out = ImVec2(origin.x + (x / w * 0.5f + 0.5f) * size.x, origin.y + (1.0f - (y / w * 0.5f + 0.5f)) * size.y);
        return true;
    }
    void ray(ImVec2 m, ZVec3 *o, ZVec3 *d) const {
        float nx = (m.x - origin.x) / size.x * 2 - 1, ny = 1 - (m.y - origin.y) / size.y * 2;
        ZVec3 a = unproject(nx, ny, -1), b = unproject(nx, ny, 1);
        *o = a;
        *d = z_v3_norm(z_v3_sub(b, a));
    }
    ZVec3 unproject(float x, float y, float z) const {
        const float *m = inv_vp.m;
        float px = m[0] * x + m[4] * y + m[8] * z + m[12], py = m[1] * x + m[5] * y + m[9] * z + m[13];
        float pz = m[2] * x + m[6] * y + m[10] * z + m[14], pw = m[3] * x + m[7] * y + m[11] * z + m[15];
        return z_v3(px / pw, py / pw, pz / pw);
    }
};

Cam make_cam(ImVec2 origin, ImVec2 size) {
    Cam c;
    c.origin = origin; c.size = size;
    ZVec3 f = ed_cam3_forward();
    c.eye = ed.cam3.pos;
    c.view = z_mat4_look_at(c.eye, z_v3_add(c.eye, f), z_v3(0, 1, 0));
    float far_clip=2000;
    for(int i=0;i<ed.scene.count;++i)if(ed.scene.slots[i].alive&&(ed.scene.slots[i].mask&Z_COMP_CAMERA)) {
        far_clip=ed.scene.slots[i].camera.far_clip;break;
    }
    c.proj = z_mat4_perspective(60 * Z_DEG2RAD, size.y > 0 ? size.x / size.y : 1.0f, 0.05f, fmaxf(.1f,far_clip));
    c.vp = z_mat4_mul(c.proj, c.view);
    c.inv_vp = z_mat4_inverse(c.vp);
    return c;
}

// Line with near-plane clipping, drawn on the ImGui overlay.
void line3(ImDrawList *dl, const Cam &c, ZVec3 a, ZVec3 b, ImU32 col, float th = 1.0f) {
    auto depth = [&](ZVec3 p) { return c.vp.m[3] * p.x + c.vp.m[7] * p.y + c.vp.m[11] * p.z + c.vp.m[15]; };
    float da = depth(a), db = depth(b);
    const float nearw = 0.05f;
    if (da < nearw && db < nearw) return;
    if (da < nearw) a = z_v3_add(a, z_v3_mul(z_v3_sub(b, a), (nearw - da) / (db - da)));
    else if (db < nearw) b = z_v3_add(b, z_v3_mul(z_v3_sub(a, b), (nearw - db) / (da - db)));
    ImVec2 pa, pb;
    if (c.project(a, &pa) && c.project(b, &pb)) dl->AddLine(pa, pb, col, th);
}

float dist_to_segment(ImVec2 p, ImVec2 a, ImVec2 b) {
    float dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    float t = l2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
    t = z_clamp(t, 0, 1);
    return hypotf(p.x - (a.x + dx * t), p.y - (a.y + dy * t));
}

const ImU32 kRed = IM_COL32(235, 80, 80, 255), kGreen = IM_COL32(110, 215, 90, 255), kBlue = IM_COL32(80, 160, 255, 255), kYellow = IM_COL32(255, 220, 70, 255);
ImU32 axis_color(int a) { return a == 0 ? kRed : a == 1 ? kGreen : kBlue; }
ZVec3 axis_dir(int a) { return a == 0 ? z_v3(1, 0, 0) : a == 1 ? z_v3(0, 1, 0) : z_v3(0, 0, 1); }

void draw_grid(ImDrawList *dl, const Cam &c) {
    float step = 1.0f, d = fabsf(c.eye.y) + 4.0f;
    while (step * 12 < d) step *= 10;
    float half = step * 20, cx = floorf(c.eye.x / step) * step, cz = floorf(c.eye.z / step) * step;
    for (int i = -20; i <= 20; i++) {
        float x = cx + (float)i * step, z = cz + (float)i * step;
        bool major_x = fabsf(fmodf(x, step * 10)) < 1e-3f, major_z = fabsf(fmodf(z, step * 10)) < 1e-3f;
        line3(dl, c, z_v3(x, 0, cz - half), z_v3(x, 0, cz + half), fabsf(x) < 1e-3f ? IM_COL32(80, 120, 235, 150) : IM_COL32(255, 255, 255, major_x ? 38 : 16));
        line3(dl, c, z_v3(cx - half, 0, z), z_v3(cx + half, 0, z), fabsf(z) < 1e-3f ? IM_COL32(235, 80, 80, 150) : IM_COL32(255, 255, 255, major_z ? 38 : 16));
    }
}

void draw_box(ImDrawList *dl, const Cam &c, const ZMat4 &m, ZVec3 lo, ZVec3 hi, ImU32 col) {
    ZVec3 p[8];
    for (int i = 0; i < 8; i++) p[i] = z_mat4_point3(m, z_v3((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z));
    static const int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (auto &k : e) line3(dl, c, p[k[0]], p[k[1]], col, 1.5f);
}

void draw_circle3(ImDrawList *dl, const Cam &c, ZVec3 ctr, ZVec3 u, ZVec3 v, float r, ImU32 col, int seg = 40, float th = 1.0f) {
    ZVec3 prev = z_v3_add(ctr, z_v3_mul(u, r));
    for (int i = 1; i <= seg; i++) {
        float a = (float)i / (float)seg * 2 * Z_PI;
        ZVec3 p = z_v3_add(ctr, z_v3_add(z_v3_mul(u, cosf(a) * r), z_v3_mul(v, sinf(a) * r)));
        line3(dl, c, prev, p, col, th);
        prev = p;
    }
}

void draw_colliders3d(ImDrawList *dl, const Cam &c, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(&ed.scene, e);
    if (!d || !(d->mask & Z_COMP_COLLIDER3D)) return;
    ZMat4 w = z_entity_world_matrix(&ed.scene, e);
    const ZCollider3D &cc = d->collider3d;
    ImU32 col = cc.is_trigger ? IM_COL32(90, 220, 255, 255) : IM_COL32(100, 255, 120, 255);
    ZVec3 sc = z_v3(z_v3_len(z_v3(w.m[0], w.m[1], w.m[2])), z_v3_len(z_v3(w.m[4], w.m[5], w.m[6])), z_v3_len(z_v3(w.m[8], w.m[9], w.m[10])));
    ZVec3 axx = z_v3_norm(z_v3(w.m[0], w.m[1], w.m[2])), axy = z_v3_norm(z_v3(w.m[4], w.m[5], w.m[6])), axz = z_v3_norm(z_v3(w.m[8], w.m[9], w.m[10]));
    ZVec3 ctr = z_mat4_point3(w, cc.offset);
    if (cc.shape == Z_SHAPE3_BOX) {
        ZMat4 m = w;
        draw_box(dl, c, m, z_v3(cc.offset.x - cc.size.x * 0.5f, cc.offset.y - cc.size.y * 0.5f, cc.offset.z - cc.size.z * 0.5f), z_v3(cc.offset.x + cc.size.x * 0.5f, cc.offset.y + cc.size.y * 0.5f, cc.offset.z + cc.size.z * 0.5f), col);
        return;
    }
    float r = cc.radius * (cc.shape == Z_SHAPE3_CAPSULE ? fmaxf(sc.x, sc.z) : fmaxf(sc.x, fmaxf(sc.y, sc.z)));
    float hs = cc.shape == Z_SHAPE3_CAPSULE ? fmaxf(0.0f, cc.height * 0.5f * sc.y - r) : 0.0f;
    ZVec3 top = z_v3_add(ctr, z_v3_mul(axy, hs)), bot = z_v3_sub(ctr, z_v3_mul(axy, hs));
    for (ZVec3 pc : {top, bot}) {
        draw_circle3(dl, c, pc, axx, axz, r, col, 28);
        draw_circle3(dl, c, pc, axx, axy, r, col, 28);
        draw_circle3(dl, c, pc, axz, axy, r, col, 28);
    }
    if (hs > 0) for (ZVec3 side : {axx, axz, z_v3_mul(axx, -1), z_v3_mul(axz, -1)}) line3(dl, c, z_v3_add(top, z_v3_mul(side, r)), z_v3_add(bot, z_v3_mul(side, r)), col);
}

void draw_helpers(ImDrawList *dl, const Cam &c) {
    Z_SCENE_FOREACH(&ed.scene, e) {
        const ZEntityData *d = z_entity_get_const(&ed.scene, e);
        if (!z_entity_active_in_hierarchy(&ed.scene, e)) continue;
        bool sel = ed_is_selected(e);
        ZMat4 w = z_entity_world_matrix(&ed.scene, e);
        ZVec3 pos = z_v3(w.m[12], w.m[13], w.m[14]), fwd = z_v3_norm(z_mat4_dir3(w, z_v3(0, 0, -1))), right = z_v3_norm(z_mat4_dir3(w, z_v3(1, 0, 0))), up = z_v3_norm(z_mat4_dir3(w, z_v3(0, 1, 0)));
        if (sel && (d->mask & Z_COMP_MESH)) {
            if(d->mesh.optimization.vegetation_count>0&&!z_model_is_path(d->mesh.mesh)) {ZVec3 lo,hi;if(z_entity_mesh_bounds(&ed.scene,e,&lo,&hi))draw_box(dl,c,z_mat4_identity(),lo,hi,kYellow);}
            else if (z_model_is_path(d->mesh.mesh)) { const ZModel *md = z_model_get(d->mesh.mesh); if (md) draw_box(dl, c, w, md->bounds_min, md->bounds_max, kYellow); }
            else { const ZMesh *m = z_mesh_get(d->mesh.mesh); if (m) draw_box(dl, c, w, m->bounds_min, m->bounds_max, kYellow); }
        }
        if (sel && (d->mask & Z_COMP_COLLIDER3D)) draw_colliders3d(dl, c, e);
        if (sel && (d->mask & Z_COMP_TERRAIN)) {
            const ZTerrain3D &t = d->terrain;
            draw_box(dl, c, w, z_v3(-t.size.x * 0.5f, 0, -t.size.y * 0.5f), z_v3(t.size.x * 0.5f, t.height, t.size.y * 0.5f), IM_COL32(220, 190, 120, 255));
        }
        if (sel && (d->mask & Z_COMP_NAVMESH)) {
            ZNavParams np = z_navmesh_params_of(&ed.scene, e);
            draw_box(dl, c, z_mat4_identity(), np.origin, z_v3_add(np.origin, np.size), IM_COL32(120, 200, 255, 255));
            if (ed.show_nav) {
                const ZNavMesh *nm = z_navmesh_for(&ed.scene, e);
                for (int z = 0; nm && z < nm->h; z++)
                    for (int x = 0; x < nm->w; x++) {
                        if (!nm->walk[z * nm->w + x]) continue;
                        ImVec2 sp;
                        if (c.project(z_v3(nm->p.origin.x + ((float)x + 0.5f) * nm->p.cell, nm->height[z * nm->w + x] + 0.03f, nm->p.origin.z + ((float)z + 0.5f) * nm->p.cell), &sp))
                            dl->AddCircleFilled(sp, 2.2f, IM_COL32(60, 200, 255, 140));
                    }
            }
        }
        if (d->mask & Z_COMP_LIGHT) {
            ImU32 col = sel ? kYellow : IM_COL32(255, 235, 150, 220);
            ImVec2 sp;
            if (c.project(pos, &sp)) { dl->AddCircle(sp, 7, col, 16, 1.6f); dl->AddCircleFilled(sp, 2.5f, col); }
            if (d->light.type == Z_LIGHT_DIRECTIONAL || d->light.type == Z_LIGHT_SPOT) {
                float len = d->light.type == Z_LIGHT_DIRECTIONAL ? 2.0f : fminf(d->light.radius, 6.0f);
                line3(dl, c, pos, z_v3_add(pos, z_v3_mul(fwd, len)), col, 1.6f);
                if (d->light.type == Z_LIGHT_SPOT) {
                    float r = tanf(d->light.cone * 0.5f * Z_DEG2RAD) * len;
                    draw_circle3(dl, c, z_v3_add(pos, z_v3_mul(fwd, len)), right, up, r, col, 24);
                }
            } else if (d->light.type == Z_LIGHT_POINT && sel) {
                float r = d->light.radius;
                draw_circle3(dl, c, pos, z_v3(1, 0, 0), z_v3(0, 1, 0), r, col, 48);
                draw_circle3(dl, c, pos, z_v3(1, 0, 0), z_v3(0, 0, 1), r, col, 48);
                draw_circle3(dl, c, pos, z_v3(0, 1, 0), z_v3(0, 0, 1), r, col, 48);
            }
        }
        if ((d->mask & Z_COMP_CAMERA) && d->camera.perspective) {
            ImU32 col = sel ? kYellow : IM_COL32(200, 210, 230, 220);
            float aspect = 16.0f / 9.0f, th = tanf(d->camera.fov * 0.5f * Z_DEG2RAD), dist = 1.6f;
            float hh = th * dist, hw = hh * aspect;
            ZVec3 ctr = z_v3_add(pos, z_v3_mul(fwd, dist));
            ZVec3 q[4] = {z_v3_add(ctr, z_v3_add(z_v3_mul(right, -hw), z_v3_mul(up, -hh))), z_v3_add(ctr, z_v3_add(z_v3_mul(right, hw), z_v3_mul(up, -hh))),
                          z_v3_add(ctr, z_v3_add(z_v3_mul(right, hw), z_v3_mul(up, hh))), z_v3_add(ctr, z_v3_add(z_v3_mul(right, -hw), z_v3_mul(up, hh)))};
            for (int i = 0; i < 4; i++) { line3(dl, c, q[i], q[(i + 1) % 4], col, 1.4f); line3(dl, c, pos, q[i], col, 1.0f); }
        }
    }
}

// ---- gizmo
enum class H { None, Axis0, Axis1, Axis2, Uniform };

struct Drag {
    H h = H::None;
    int axis = -1;
    ZVec3 start_pos{}, axis_w{};
    float t0 = 0, start_val = 0, start_angle = 0;
    ZVec3 start_scale{};
    ImVec2 press{};
    bool moved = false, pick_pending = false;
    ZVec3 ref_u{}, ref_v{};
    std::vector<std::pair<ZEntity, ZVec3>> others;
    ZMat4 primary_world{};
    std::vector<std::pair<ZEntity,ZMat4>> other_world;
} g;

// parameter along the line p0 + t*a that is closest to the ray
float line_ray_param(ZVec3 p0, ZVec3 a, ZVec3 ro, ZVec3 rd) {
    ZVec3 w0 = z_v3_sub(p0, ro);
    float b = z_v3_dot(a, rd), d = z_v3_dot(a, w0), e = z_v3_dot(rd, w0), den = 1 - b * b;
    if (fabsf(den) < 1e-5f) return 0;
    return (b * e - d) / den;
}

bool ray_plane(ZVec3 ro, ZVec3 rd, ZVec3 p0, ZVec3 n, ZVec3 *out) {
    float den = z_v3_dot(rd, n);
    if (fabsf(den) < 1e-6f) return false;
    float t = z_v3_dot(z_v3_sub(p0, ro), n) / den;
    if (t < 0) return false;
    *out = z_v3_add(ro, z_v3_mul(rd, t));
    return true;
}

struct Frame { ZVec3 pos, ax[3]; float size; };

Frame gizmo_frame(const Cam &c, ZEntity e) {
    Frame f;
    ZMat4 w = z_entity_world_matrix(&ed.scene, e);
    f.pos = z_v3(w.m[12], w.m[13], w.m[14]);
    bool local = ed.tool != Tool::Move;   // move uses world axes, rotate / scale the object's own
    for (int i = 0; i < 3; i++) f.ax[i] = local ? z_v3_norm(z_mat4_dir3(w, axis_dir(i))) : axis_dir(i);
    f.size = z_v3_len(z_v3_sub(f.pos, c.eye)) * 0.16f;
    return f;
}

H hit_test(const Cam &c, const Frame &f, ImVec2 m, int *axis) {
    ImVec2 o;
    if (!c.project(f.pos, &o)) return H::None;
    if (ed.tool == Tool::Rotate) {
        float best = 8;
        int ba = -1;
        for (int a = 0; a < 3; a++) {
            ZVec3 u = f.ax[(a + 1) % 3], v = f.ax[(a + 2) % 3];
            ImVec2 prev;
            bool have = c.project(z_v3_add(f.pos, z_v3_mul(u, f.size)), &prev);
            for (int i = 1; i <= 48; i++) {
                float t = (float)i / 48 * 2 * Z_PI;
                ImVec2 p;
                bool ok = c.project(z_v3_add(f.pos, z_v3_add(z_v3_mul(u, cosf(t) * f.size), z_v3_mul(v, sinf(t) * f.size))), &p);
                if (ok && have) { float d = dist_to_segment(m, prev, p); if (d < best) { best = d; ba = a; } }
                prev = p; have = ok;
            }
        }
        if (ba >= 0) { *axis = ba; return (H)(1 + ba); }
        return H::None;
    }
    if (hypotf(m.x - o.x, m.y - o.y) < 8 && ed.tool == Tool::Scale) return H::Uniform;
    float best = 8;
    int ba = -1;
    for (int a = 0; a < 3; a++) {
        ImVec2 e;
        if (!c.project(z_v3_add(f.pos, z_v3_mul(f.ax[a], f.size)), &e)) continue;
        float d = dist_to_segment(m, o, e);
        if (d < best && hypotf(m.x - o.x, m.y - o.y) > 6) { best = d; ba = a; }
    }
    if (ba >= 0) { *axis = ba; return (H)(1 + ba); }
    return H::None;
}

void draw_gizmo(ImDrawList *dl, const Cam &c, const Frame &f, H hover) {
    ImVec2 o;
    if (!c.project(f.pos, &o)) return;
    for (int a = 0; a < 3; a++) {
        bool on = (g.h != H::None ? (int)g.h == 1 + a : (int)hover == 1 + a);
        ImU32 col = on ? kYellow : axis_color(a);
        if (ed.tool == Tool::Rotate) {
            draw_circle3(dl, c, f.pos, f.ax[(a + 1) % 3], f.ax[(a + 2) % 3], f.size, col, 48, on ? 3.0f : 2.0f);
            continue;
        }
        ZVec3 end = z_v3_add(f.pos, z_v3_mul(f.ax[a], f.size));
        line3(dl, c, f.pos, end, col, 2.5f);
        ImVec2 e;
        if (!c.project(end, &e)) continue;
        if (ed.tool == Tool::Scale) dl->AddRectFilled(ImVec2(e.x - 5, e.y - 5), ImVec2(e.x + 5, e.y + 5), col);
        else {
            float dx = e.x - o.x, dy = e.y - o.y, l = hypotf(dx, dy);
            if (l > 1) {
                dx /= l; dy /= l;
                dl->AddTriangleFilled(e, ImVec2(e.x - dx * 14 - dy * 5, e.y - dy * 14 + dx * 5), ImVec2(e.x - dx * 14 + dy * 5, e.y - dy * 14 - dx * 5), col);
            }
        }
    }
    dl->AddCircleFilled(o, ed.tool == Tool::Scale ? 6.0f : 3.5f, IM_COL32(255, 255, 255, 255));
}

void begin_drag(const Cam &c, const Frame &f, H h, int axis, ImVec2 mouse, ZEntity e) {
    g = Drag();
    g.h = h; g.axis = axis; g.press = mouse;
    ZVec3 ro, rd;
    c.ray(mouse, &ro, &rd);
    const ZTransform &t = z_entity_get(&ed.scene, e)->transform;
    g.primary_world=z_entity_world_matrix(&ed.scene,e);
    g.start_pos = f.pos;
    g.start_scale = z_v3(t.scale.x, t.scale.y, t.scale_z);
    if (axis >= 0) {
        g.axis_w = f.ax[axis];
        g.t0 = line_ray_param(f.pos, g.axis_w, ro, rd);
        g.ref_u = f.ax[(axis + 1) % 3]; g.ref_v = f.ax[(axis + 2) % 3];
        ZVec3 hit;
        if (ed.tool == Tool::Rotate && ray_plane(ro, rd, f.pos, g.axis_w, &hit)) {
            ZVec3 d = z_v3_sub(hit, f.pos);
            g.start_angle = atan2f(z_v3_dot(d, g.ref_v), z_v3_dot(d, g.ref_u));
        }
        g.start_val = axis == 0 ? t.rot_x : axis == 1 ? t.rot_y : t.rotation;
    }
    for (ZEntity o : ed_selection_roots()) {
        if (o == e) continue;
        g.others.push_back({o, z_entity_world_position3(&ed.scene, o)});
        g.other_world.push_back({o,z_entity_world_matrix(&ed.scene,o)});
    }
}

void update_drag(const Cam &c, ImVec2 mouse, bool snap, ZEntity e) {
    ZEntityData *d = z_entity_get(&ed.scene, e);
    if (!d) { g.h = H::None; return; }
    ZVec3 ro, rd;
    c.ray(mouse, &ro, &rd);
    if (ed.tool == Tool::Move) {
        float t = line_ray_param(g.start_pos, g.axis_w, ro, rd) - g.t0;
        if (snap) t = roundf(t / fmaxf(ed.snap_move,0.0001f)) * fmaxf(ed.snap_move,0.0001f);
        ZVec3 delta = z_v3_mul(g.axis_w, t);
        if (ed.surface_snap) {
            // Exclude selected roots and their descendants from placement picking.
            std::vector<std::pair<ZEntity,bool>> hidden;
            for (auto root : ed_selection_roots()) {
                Z_SCENE_FOREACH(&ed.scene, other) if (other==root || z_entity_is_descendant(&ed.scene,other,root)) {
                    auto *od=z_entity_get(&ed.scene,other); hidden.push_back({other,od->active}); od->active=false;
                }
            }
            float distance=0;
            auto hit=z_scene_pick_mesh(&ed.scene,ro,rd,&distance);
            for(auto &entry:hidden)z_entity_get(&ed.scene,entry.first)->active=entry.second;
            if(hit)delta=z_v3_sub(z_v3_add(ro,z_v3_mul(rd,distance)),g.start_pos);
        }
        z_entity_set_world_position3(&ed.scene, e, z_v3_add(g.start_pos, delta));
        for (auto &o : g.others) z_entity_set_world_position3(&ed.scene, o.first, z_v3_add(o.second, delta));
    } else if (ed.tool == Tool::Rotate) {
        ZVec3 hit;
        if (!ray_plane(ro, rd, g.start_pos, g.axis_w, &hit)) return;
        ZVec3 dv = z_v3_sub(hit, g.start_pos);
        float ang = atan2f(z_v3_dot(dv, g.ref_v), z_v3_dot(dv, g.ref_u)), delta = (ang - g.start_angle) * Z_RAD2DEG;
        float val = g.start_val + delta;
        if (snap) val = roundf(val / fmaxf(ed.snap_rot,0.0001f)) * fmaxf(ed.snap_rot,0.0001f);
        ZTransform &t = d->transform;
        if (g.axis == 0) t.rot_x = val; else if (g.axis == 1) t.rot_y = val; else t.rotation = val;
    } else if (ed.tool == Tool::Scale) {
        ZTransform &t = d->transform;
        float dist = z_v3_len(z_v3_sub(g.start_pos, c.eye)) * 0.16f;
        if (g.h == H::Uniform) {
            float f = 1.0f - (mouse.y - g.press.y) * 0.01f;
            t.scale = {g.start_scale.x * f, g.start_scale.y * f}; t.scale_z = g.start_scale.z * f;
        } else {
            float k = 1.0f + (line_ray_param(g.start_pos, g.axis_w, ro, rd) - g.t0) / fmaxf(dist, 1e-3f);
            if (snap) k = roundf(k / fmaxf(ed.snap_scale,0.0001f)) * fmaxf(ed.snap_scale,0.0001f);
            if (g.axis == 0) t.scale.x = g.start_scale.x * k; else if (g.axis == 1) t.scale.y = g.start_scale.y * k; else t.scale_z = g.start_scale.z * k;
        }
    }
    if(ed.tool!=Tool::Move) {
        ZMat4 delta=z_mat4_mul(z_entity_world_matrix(&ed.scene,e),z_mat4_inverse_affine(g.primary_world));
        for(auto &entry:g.other_world) {
            auto *other=z_entity_get(&ed.scene,entry.first); if(!other)continue;
            ZMat4 world=z_mat4_mul(delta,entry.second);
            ZMat4 parent=other->parent?z_entity_world_matrix(&ed.scene,other->parent):z_mat4_identity();
            ZVec3 pos,rot,scale;z_mat4_decompose(z_mat4_mul(z_mat4_inverse_affine(parent),world),&pos,&rot,&scale);
            other->transform.position={pos.x,pos.y};other->transform.z=pos.z;
            other->transform.rot_x=rot.x;other->transform.rot_y=rot.y;other->transform.rotation=rot.z;
            other->transform.scale={scale.x,scale.y};other->transform.scale_z=scale.z;
        }
    }
    ed_mark_edited();
}

ZEntity pick(const Cam &c, ImVec2 m) {
    ZVec3 ro, rd;
    c.ray(m, &ro, &rd);
    float md;
    ZEntity best = z_scene_pick_mesh(&ed.scene, ro, rd, &md);
    float best_screen = best ? md : 1e30f;
    // lights and cameras are picked by their icon
    Z_SCENE_FOREACH(&ed.scene, e) {
        const ZEntityData *d = z_entity_get_const(&ed.scene, e);
        if (!(d->mask & (Z_COMP_LIGHT | Z_COMP_CAMERA)) || !z_entity_active_in_hierarchy(&ed.scene, e)) continue;
        ZVec3 p = z_entity_world_position3(&ed.scene, e);
        ImVec2 sp;
        if (c.project(p, &sp) && hypotf(sp.x - m.x, sp.y - m.y) < 12) {
            float dd = z_v3_len(z_v3_sub(p, c.eye));
            if (dd < best_screen) { best_screen = dd; best = e; }
        }
    }
    return best;
}

}  // namespace

void panel_scene_view_3d() {
    if (ed.focus_scene_tab) { ImGui::SetNextWindowFocus(); ed.focus_scene_tab = false; }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool open = ImGui::Begin(ed_label("Scene"), &ed.show_scene, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!open) { ImGui::End(); return; }
    ImGui::SetNextItemWidth(110); ed_combo("##viewmode",&ed.viewport_mode,"Lit\0Wireframe\0Unlit\0Normals\0Triangles\0");
    auto next_control=[&](float width){if(ImGui::GetItemRectMax().x+width+ImGui::GetStyle().ItemSpacing.x<ImGui::GetWindowPos().x+ImGui::GetWindowSize().x-12)ImGui::SameLine();};
    next_control(ImGui::CalcTextSize("Graphics / Quality").x+20);
    if(ImGui::Button(ed_label("Graphics / Quality"))){ed.show_settings=true;ed.focus_settings=true;}
    next_control(110); ImGui::SetNextItemWidth(110); ed_combo("##quality",&ed.viewport_quality,"Low\0Medium\0Full\0");
    next_control(110); ImGui::Checkbox(ed_label("Surface snap"),&ed.surface_snap);
    if(ed.viewport_mode==4)ImGui::TextWrapped(ed_text("%s"),ed_text("Triangles per visible mesh after LOD: green <1k, amber 1k-10k, red >=10k. Geometry cost per instance, not overdraw or GPU time."));
    else if(ed.viewport_mode==3)ImGui::TextWrapped(ed_text("%s"),ed_text("Surface world normals: red = X, green = Y, blue = Z (mapped from -1..1 to 0..1)."));
    else if(ed.viewport_mode==2)ImGui::TextWrapped(ed_text("%s"),ed_text("Unlit: surface colour and emission; realtime lighting is bypassed."));
    ImVec2 avail = ImGui::GetContentRegionAvail();
    int w = (int)avail.x, h = (int)avail.y;
    if (w < 8 || h < 8) { ImGui::End(); return; }

    Cam c = make_cam(ImGui::GetCursorScreenPos(), avail);
    z_rt_set_depth(&ed.scene_rt, true);
    z_rt_resize(&ed.scene_rt, w, h);
    z_rt_bind(&ed.scene_rt, w, h);
    {
        ZRenderView3D v;
        memset(&v, 0, sizeof v);
        static double material_epoch=z_time_now(); v.time=(float)(z_time_now()-material_epoch);
        v.history_id=UINT64_MAX;
        v.view = c.view; v.proj = c.proj; v.eye = c.eye;
        v.clear = {0.5f, 0.62f, 0.78f, 1}; v.sky = true; v.default_light = true;
        v.wireframe = ed.viewport_mode == 1;
        v.debug_view = ed.viewport_mode >= 2 ? ed.viewport_mode - 1 : 0;
        if (v.debug_view) v.history_id = 0;
        ZRenderPipeline pipeline; z_render_pipeline_init(&pipeline);
        pipeline.settings = ed.scene.render_settings;
        if(ed.scene.render_pipeline[0])z_render_pipeline_load(&pipeline.settings,ed.scene.render_pipeline);
        if (ed.viewport_quality < 2) { pipeline.settings.ssao=false; pipeline.settings.bloom=false; }
        if (ed.viewport_quality == 0) { pipeline.settings.shadows=false; z_post3d_defaults(&pipeline.settings.post); pipeline.settings.post.aa=Z_AA_NONE; }
        if (v.debug_view) {
            pipeline.settings.ssao = pipeline.settings.bloom = pipeline.settings.shadows = false;
            z_post3d_defaults(&pipeline.settings.post);
            pipeline.settings.post.aa = Z_AA_NONE;
        }
        v.pipeline=&pipeline;
        Z_PROF("render scene 3d") z_render3d_scene(editor_scenes_view(), &v, w, h);
    }
    int ww, wh;
    z_window_size(ed.window, &ww, &wh);
    z_rt_bind(nullptr, ww, wh);

    ImGui::Image(tex_id(ed.scene_rt.color), avail, ImVec2(0, 1), ImVec2(1, 0));
    ImGui::SetCursorScreenPos(c.origin);
    ImGui::InvisibleButton("##viewport3d", avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    ImGuiIO &io = ImGui::GetIO();
    ImVec2 mouse = io.MousePos;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(c.origin, ImVec2(c.origin.x + avail.x, c.origin.y + avail.y), true);

    // Drop a model or prefab / texture asset.
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            std::string path = (const char *)pl->Data;
            if(path.size()>7 && (path.substr(path.size()-7)==".zactor" || (path.size()>8&&path.substr(path.size()-8)==".zprefab"))) {
                ZEntity e=ed_instantiate_prefab(path,0,nullptr);
                if(e){ZVec3 origin,dir;c.ray(mouse,&origin,&dir);float t=fabsf(dir.y)>.0001f?-origin.y/dir.y:-1;ZVec3 p=z_v3_add(origin,z_v3_mul(dir,t>0?t:ed.cam3.focus));z_entity_set_world_position3(&ed.scene,e,p);ed_select(e);ed_mark_edited();}
            } else if (z_model_is_path(path.c_str()) || (path.size() > 4 && path.compare(path.size() - 4, 4, ".obj") == 0)) { ed_select(ed_create_mesh(path.c_str())); ed_mark_edited(); }
        }
        ImGui::EndDragDropTarget();
    }

    // ---- camera: RMB look + WASDQE fly, MMB pan, Alt+LMB orbit, wheel dolly, F focus
    auto &cam = ed.cam3;
    ZVec3 fwd = ed_cam3_forward(), right = z_v3_norm(z_v3_cross(fwd, z_v3(0, 1, 0))), upv = z_v3_cross(right, fwd);
    if (active && io.MouseDown[1]) {
        cam.yaw += io.MouseDelta.x * 0.005f;
        cam.pitch = z_clamp(cam.pitch - io.MouseDelta.y * 0.005f, -1.55f, 1.55f);
        float speed = (io.KeyShift ? editor_preferences.fly_speed*3 : editor_preferences.fly_speed) * io.DeltaTime;
        fwd = ed_cam3_forward(); right = z_v3_norm(z_v3_cross(fwd, z_v3(0, 1, 0)));
        ZVec3 mv = z_v3(0, 0, 0);
        if (ImGui::IsKeyDown(ImGuiKey_W)) mv = z_v3_add(mv, fwd);
        if (ImGui::IsKeyDown(ImGuiKey_S)) mv = z_v3_sub(mv, fwd);
        if (ImGui::IsKeyDown(ImGuiKey_D)) mv = z_v3_add(mv, right);
        if (ImGui::IsKeyDown(ImGuiKey_A)) mv = z_v3_sub(mv, right);
        if (ImGui::IsKeyDown(ImGuiKey_E)) mv.y += 1;
        if (ImGui::IsKeyDown(ImGuiKey_Q)) mv.y -= 1;
        cam.pos = z_v3_add(cam.pos, z_v3_mul(mv, speed));
    } else if (active && io.MouseDown[0] && io.KeyAlt) {   // orbit around the point in front of the camera
        ZVec3 focus = z_v3_add(cam.pos, z_v3_mul(fwd, cam.focus));
        cam.yaw += io.MouseDelta.x * 0.006f;
        cam.pitch = z_clamp(cam.pitch - io.MouseDelta.y * 0.006f, -1.55f, 1.55f);
        cam.pos = z_v3_sub(focus, z_v3_mul(ed_cam3_forward(), cam.focus));
    } else if (active && io.MouseDown[2]) {
        float k = cam.focus * 0.0016f;
        cam.pos = z_v3_add(cam.pos, z_v3_add(z_v3_mul(right, -io.MouseDelta.x * k), z_v3_mul(upv, io.MouseDelta.y * k)));
    }
    if (hovered && io.MouseWheel != 0) {
        float step = cam.focus * 0.12f * io.MouseWheel;
        cam.pos = z_v3_add(cam.pos, z_v3_mul(fwd, step));
        cam.focus = z_clamp(cam.focus - step, 0.5f, 400.0f);
    }
    if (hovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false) && z_entity_valid(&ed.scene, ed.selected)) {
        ZVec3 lo, hi, p = z_entity_world_position3(&ed.scene, ed.selected);
        float r = 1.5f;
        if (z_entity_mesh_bounds(&ed.scene, ed.selected, &lo, &hi)) { p = z_v3_mul(z_v3_add(lo, hi), 0.5f); r = fmaxf(0.8f, z_v3_len(z_v3_sub(hi, lo)) * 0.5f); }
        cam.focus = r * 2.8f;
        cam.pos = z_v3_sub(p, z_v3_mul(ed_cam3_forward(), cam.focus));
    }

    // ---- terrain sculpting: Paint tool on a selected terrain
    bool sculpt = ed.tool == Tool::Paint && z_entity_valid(&ed.scene, ed.selected) && (z_entity_get(&ed.scene, ed.selected)->mask & Z_COMP_TERRAIN);
    static bool sculpting = false;
    if (sculpt && hovered && !io.MouseDown[1] && !io.MouseDown[2]) {
        ZEntityData *td = z_entity_get(&ed.scene, ed.selected);
        ZMat4 tw = z_entity_world_matrix(&ed.scene, ed.selected), ti = z_mat4_inverse(tw);
        ZVec3 ro, rd;
        c.ray(mouse, &ro, &rd);
        float dist;
        ZVec3 nrm;
        if (z_terrain_raycast(&td->terrain, tw, ti, ro, rd, 3000.0f, &dist, &nrm)) {
            ZVec3 hit = z_v3_add(ro, z_v3_mul(rd, dist));
            for (int i = 0; i < 48; i++) {   // brush ring following the ground
                float a0 = (float)i / 48 * 2 * Z_PI, a1 = (float)(i + 1) / 48 * 2 * Z_PI;
                ZVec3 p[2];
                for (int k = 0; k < 2; k++) {
                    float a = k ? a1 : a0, hh;
                    ZVec3 center=z_mat4_point3(ti,hit);
                    ZVec3 lq = z_v3(center.x+cosf(a)*ed.brush3_radius,center.y,center.z+sinf(a)*ed.brush3_radius);
                    ZVec3 q=z_mat4_point3(tw,lq);
                    p[k] = z_terrain_height_local(&td->terrain, lq.x, lq.z, &hh, nullptr) ? z_mat4_point3(tw, z_v3(lq.x, hh + 0.05f, lq.z)) : q;
                }
                line3(dl, c, p[0], p[1], io.KeyShift ? IM_COL32(255, 120, 80, 255) : IM_COL32(120, 255, 140, 255), 2.0f);
            }
            if (io.MouseDown[0] && !io.KeyAlt) {
                ZVec3 lh = z_mat4_point3(ti, hit);
                level_terrain_stroke(ed.selected,lh,io.DeltaTime,io.KeyShift);
                sculpting = true;
                ed_mark_edited();
            }
        }
    }
    if (sculpting && !io.MouseDown[0]) {   // stroke finished: write the heights
        sculpting = false;
        level_terrain_end();
    }

    // ---- selection + gizmo
    bool has_sel = z_entity_valid(&ed.scene, ed.selected) && !(z_entity_get(&ed.scene, ed.selected)->mask & Z_COMP_FOLDER);
    int axis = -1;
    H hover = H::None;
    Frame fr{};
    bool element_mode=level_element_mode();
    bool gizmo_on = !element_mode && has_sel && (ed.tool == Tool::Move || ed.tool == Tool::Rotate || ed.tool == Tool::Scale);
    if (gizmo_on) {
        fr = gizmo_frame(c, ed.selected);
        if (g.h == H::None && hovered && !io.MouseDown[1] && !io.MouseDown[2]) hover = hit_test(c, fr, mouse, &axis);
    }
    if (hovered && ImGui::IsMouseClicked(0) && !io.KeyAlt && !sculpt && !element_mode) {
        if (hover != H::None) { begin_drag(c, fr, hover, axis, mouse, ed.selected); }
        else { g = Drag(); g.pick_pending = true; g.press = mouse; }
    }
    if (g.h != H::None) {
        if (io.MouseDown[0]) {
            if (hypotf(mouse.x - g.press.x, mouse.y - g.press.y) > 1.0f || g.moved) { g.moved = true; update_drag(c, mouse, ed.snap != io.KeyCtrl, ed.selected); }
        } else g.h = H::None;
    }
    if (g.pick_pending && !io.MouseDown[0]) {
        g.pick_pending = false;
        if (hypotf(mouse.x - g.press.x, mouse.y - g.press.y) < 4.0f) {
            ZEntity hit = pick(c, g.press);
            if (io.KeyShift && hit) ed_toggle_select(hit); else ed_select(hit);
        }
    }

    std::vector<LevelHandle> handles;std::vector<LevelLine> edges;level_overlay(handles,edges);
    for(auto &edge:edges)line3(dl,c,edge.a,edge.b,edge.selected?IM_COL32(255,195,70,230):IM_COL32(70,220,220,200),1.5f);
    int pick_handle=-1;float pick_distance=12;
    for(auto &handle:handles){ImVec2 p;if(!c.project(handle.position,&p))continue;dl->AddCircleFilled(p,handle.selected?5:3,handle.selected?IM_COL32(255,190,50,255):IM_COL32(80,230,240,255));
        float dist=hypotf(p.x-mouse.x,p.y-mouse.y);if(dist<pick_distance){pick_distance=dist;pick_handle=handle.id;}}
    static int drag_handle=-1;static uint64_t drag_owner=0;static ZVec3 drag_origin={},drag_normal={};
    if(element_mode&&hovered&&ImGui::IsMouseClicked(0)&&!io.KeyAlt&&pick_handle>=0){
        level_select_handle(pick_handle);
        if(level_can_drag_handle()){drag_handle=pick_handle;drag_owner=z_entity_get(&ed.scene,ed.selected)->persistent_id;drag_normal=ed_cam3_forward();for(auto &h:handles)if(h.id==pick_handle)drag_origin=h.position;}
    }
    if(!io.MouseDown[0]||!element_mode||!z_entity_valid(&ed.scene,ed.selected)||z_entity_get(&ed.scene,ed.selected)->persistent_id!=drag_owner)drag_handle=-1;
    if(drag_handle>=0&&io.MouseDown[0]&&ImGui::IsMouseDragging(0,2)){
        ZVec3 ro,rd;c.ray(mouse,&ro,&rd);float denom=z_v3_dot(rd,drag_normal);
        if(fabsf(denom)>1e-5f){float distance=z_v3_dot(z_v3_sub(drag_origin,ro),drag_normal)/denom;if(distance>0)level_move_handle(drag_handle,z_v3_add(ro,z_v3_mul(rd,distance)));}
    }
    if (ed.show_grid) draw_grid(dl, c);
    if (ed.show_gizmos) draw_helpers(dl, c);
    if(ed.show_profiler&&ed.show_gizmos){for(int i=0;i<ed.scene.count;i++){auto*d=&ed.scene.slots[i];if(d->alive&&(d->mask&Z_COMP_COLLIDER3D))draw_colliders3d(dl,c,z_entity_handle(d,i));}for(int i=0;i<z_debug_query_count();i++){auto q=z_debug_query_at(i);if(q.kind==0)line3(dl,c,q.origin,q.end,q.hits?kGreen:kRed,2);}}

    if (gizmo_on && has_sel) { fr = gizmo_frame(c, ed.selected); draw_gizmo(dl, c, fr, hover); }
    dl->AddText(ImVec2(c.origin.x + 10, c.origin.y + 8), IM_COL32(230, 230, 235, 200), "3D  |  RMB + WASD fly   MMB pan   Alt+LMB orbit   F focus");
    if (ed.viewport_mode == 4) {
        const ImVec2 p(c.origin.x+8, c.origin.y+avail.y-26);
        dl->AddRectFilled(p, ImVec2(p.x+342,p.y+22), IM_COL32(8,14,24,220));
        dl->AddText(ImVec2(p.x+5,p.y+3), IM_COL32(96,240,157,255), "< 1k");
        dl->AddText(ImVec2(p.x+61,p.y+3), IM_COL32(255,194,80,255), "1k - 9999");
        dl->AddText(ImVec2(p.x+146,p.y+3), IM_COL32(255,108,106,255), "10k+ triangles per mesh");
    }
    scene_stats_overlay(c.origin, true);
    dl->PopClipRect();
    ImGui::End();
}
