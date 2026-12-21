#include "zephyra/level_tools.h"
#include "zephyra/terrain.h"
#include <vector>
#include <string>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <array>
#include <iomanip>
#include <map>

namespace {
constexpr size_t limit = 65536;
bool finite(ZVec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && fabsf(p.x) <= 1e8f && fabsf(p.y) <= 1e8f &&
           fabsf(p.z) <= 1e8f;
}
ZVec3 mix(ZVec3 a, ZVec3 b, float t) { return z_v3_add(a, z_v3_mul(z_v3_sub(b, a), t)); }
bool text(const char *path, std::string &out) {
    size_t n = 0;
    auto *p = (char *)z_read_file(path, &n);
    if (!p)
        return false;
    bool ok = n <= 16 * 1024 * 1024;
    if (ok)
        out.assign(p, n);
    z_free(p);
    return ok;
}
bool write(const char *path, const std::string &s) { return z_write_file(path, s.data(), s.size()); }
std::ostringstream stream() {
    std::ostringstream s;
    s.precision(9);
    s.imbue(std::locale::classic());
    return s;
}
ZVec3 knot(const ZSpline *s, int i) {
    if (s->closed)
        i = (i % s->count + s->count) % s->count;
    else
        i = std::clamp(i, 0, s->count - 1);
    return s->points[i];
}
} // namespace
struct ZBrushMesh {
    std::vector<ZVec3> vertices;
    std::vector<std::vector<uint32_t>> faces;
    float uv_scale = 1;
};
namespace {
ZVec3 face_normal(const ZBrushMesh *b, const std::vector<uint32_t> &f) {
    ZVec3 n = {};
    for (size_t i = 0; i < f.size(); ++i) {
        auto a = b->vertices[f[i]], c = b->vertices[f[(i + 1) % f.size()]];
        n.x += (a.y - c.y) * (a.z + c.z);
        n.y += (a.z - c.z) * (a.x + c.x);
        n.z += (a.x - c.x) * (a.y + c.y);
    }
    return z_v3_norm(n);
}
bool valid(const ZBrushMesh *b) {
    if (!b || b->vertices.empty() || b->vertices.size() > limit || b->faces.empty() || b->faces.size() > limit)
        return false;
    for (auto p : b->vertices)
        if (!finite(p))
            return false;
    for (auto &f : b->faces) {
        if (f.size() < 3 || f.size() > 64)
            return false;
        for (size_t i = 0; i < f.size(); ++i) {
            if (f[i] >= b->vertices.size())
                return false;
            for (size_t j = 0; j < i; ++j)
                if (f[i] == f[j])
                    return false;
        }
        if (!finite(face_normal(b, f)) || z_v3_len(face_normal(b, f)) < .5f)
            return false;
        // Convex planar polygons only: fan triangulation must keep its winding.
        auto n = face_normal(b, f), o = b->vertices[f[0]];
        for (size_t i = 0; i < f.size(); ++i) {
            auto a = b->vertices[f[i]], c = b->vertices[f[(i + 1) % f.size()]], d = b->vertices[f[(i + 2) % f.size()]];
            if (fabsf(z_v3_dot(z_v3_sub(a, o), n)) > 1e-3f)
                return false;
            if (z_v3_dot(z_v3_cross(z_v3_sub(c, a), z_v3_sub(d, c)), n) < -1e-6f)
                return false;
        }
    }
    return true;
}
bool replace(ZBrushMesh *b, ZBrushMesh &&next) {
    if (!valid(&next))
        return false;
    *b = std::move(next);
    return true;
}
} // namespace
extern "C" {
bool z_spline_sample(const ZSpline *s, float t, ZVec3 *p, ZVec3 *tangent) {
    if (!s || s->count < 2 || s->count > Z_SPLINE_MAX_POINTS || !std::isfinite(t))
        return false;
    for (int i = 0; i < s->count; ++i)
        if (!finite(s->points[i]))
            return false;
    t = std::clamp(t, 0.f, 1.f) * (s->closed ? s->count : s->count - 1);
    int seg = std::min((int)t, (s->closed ? s->count : s->count - 1) - 1);
    float u = t - seg;
    auto a = knot(s, seg - 1), b = knot(s, seg), c = knot(s, seg + 1), d = knot(s, seg + 2);
    auto A = z_v3_add(z_v3_sub(z_v3_mul(b, 3), a), z_v3_sub(d, z_v3_mul(c, 3)));
    auto B = z_v3_sub(z_v3_add(z_v3_mul(a, 2), z_v3_mul(c, 4)), z_v3_add(z_v3_mul(b, 5), d));
    auto C = z_v3_sub(c, a);
    if (p)
        *p =
            z_v3_mul(z_v3_add(z_v3_mul(b, 2), z_v3_mul(z_v3_add(C, z_v3_mul(z_v3_add(B, z_v3_mul(A, u)), u)), u)), .5f);
    if (tangent)
        *tangent = z_v3_norm(z_v3_add(C, z_v3_add(z_v3_mul(B, 2 * u), z_v3_mul(A, 3 * u * u))));
    return true;
}
bool z_spline_save(const ZSpline *s, const char *path) {
    if (!z_spline_sample(s, 0, nullptr, nullptr) || !std::isfinite(s->ribbon_width) || s->ribbon_width < 0 ||
        !std::isfinite(s->uv_per_unit) || s->uv_per_unit < 0 || s->subdivisions < 0 || s->subdivisions > 8192)
        return false;
    auto o = stream();
    o << "ZSPLINE 1\n"
      << s->count << ' ' << s->closed << ' ' << s->ribbon_width << ' ' << s->uv_per_unit << ' ' << s->subdivisions
      << '\n';
    for (int i = 0; i < s->count; ++i)
        o << s->points[i].x << ' ' << s->points[i].y << ' ' << s->points[i].z << '\n';
    return write(path, o.str());
}
bool z_spline_load(ZSpline *s, const char *path) {
    std::string data;
    if (!s || !text(path, data))
        return false;
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string magic;
    int version, closed;
    ZSpline tmp = {};
    if (!(in >> magic >> version >> tmp.count >> closed) || magic != "ZSPLINE" || version != 1 || tmp.count < 2 ||
        tmp.count > Z_SPLINE_MAX_POINTS || (closed != 0 && closed != 1))
        return false;
    if (!(in >> tmp.ribbon_width >> tmp.uv_per_unit >> tmp.subdivisions) || !std::isfinite(tmp.ribbon_width) ||
        tmp.ribbon_width < 0 || !std::isfinite(tmp.uv_per_unit) || tmp.uv_per_unit < 0 || tmp.subdivisions < 0 ||
        tmp.subdivisions > 8192)
        return false;
    tmp.closed = closed;
    for (int i = 0; i < tmp.count; ++i)
        if (!(in >> tmp.points[i].x >> tmp.points[i].y >> tmp.points[i].z) || !finite(tmp.points[i]))
            return false;
    in >> std::ws;
    if (!in.eof())
        return false;
    *s = tmp;
    return true;
}
int z_spline_resample(const ZSpline *s, float spacing, ZVec3 *out, int cap) {
    if (!out || cap <= 0 || !std::isfinite(spacing) || spacing <= 0 || !z_spline_sample(s, 0, nullptr, nullptr))
        return 0;
    int steps = std::min(32768, s->count * 128), n = 0;
    float remaining = spacing;
    ZVec3 prev;
    z_spline_sample(s, 0, &prev, nullptr);
    out[n++] = prev;
    for (int i = 1; i <= steps && n < cap; ++i) {
        ZVec3 p;
        z_spline_sample(s, (float)i / steps, &p, nullptr);
        float len = z_v3_len(z_v3_sub(p, prev));
        while (len >= remaining && n < cap) {
            prev = mix(prev, p, remaining / len);
            out[n++] = prev;
            len = z_v3_len(z_v3_sub(p, prev));
            remaining = spacing;
        }
        remaining -= len;
        prev = p;
    }
    return n;
}
ZMesh *z_spline_ribbon(const ZSpline *s, float width, int subdivisions, float uv_scale) {
    if (!std::isfinite(width) || width <= 0 || !std::isfinite(uv_scale) || !z_spline_sample(s, 0, nullptr, nullptr))
        return nullptr;
    subdivisions = std::clamp(subdivisions, 2, 8192);
    std::vector<float> p, uv;
    std::vector<uint32_t> idx;
    float length = 0;
    ZVec3 previous = {};
    for (int i = 0; i <= subdivisions; ++i) {
        ZVec3 pos, tan;
        z_spline_sample(s, (float)i / subdivisions, &pos, &tan);
        if (i)
            length += z_v3_len(z_v3_sub(pos, previous));
        previous = pos;
        auto side = z_v3_norm(z_v3_cross(tan, z_v3(0, 1, 0)));
        if (z_v3_len(side) < .5f)
            side = z_v3(1, 0, 0);
        for (int k = 0; k < 2; ++k) {
            auto v = z_v3_add(pos, z_v3_mul(side, (k ? 1 : -1) * width * .5f));
            p.insert(p.end(), {v.x, v.y, v.z});
            uv.insert(uv.end(), {(float)k, length * uv_scale});
        }
        if (i) {
            uint32_t a = (i - 1) * 2;
            idx.insert(idx.end(), {a, a + 1, a + 2, a + 1, a + 3, a + 2});
        }
    }
    return z_mesh_create(p.data(), nullptr, uv.data(), (int)p.size() / 3, idx.data(), (int)idx.size());
}
ZBrushMesh *z_brush_cube(void) {
    auto *b = new ZBrushMesh;
    b->vertices = {{-.5f, -.5f, -.5f}, {.5f, -.5f, -.5f}, {.5f, .5f, -.5f}, {-.5f, .5f, -.5f},
                   {-.5f, -.5f, .5f},  {.5f, -.5f, .5f},  {.5f, .5f, .5f},  {-.5f, .5f, .5f}};
    b->faces = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}};
    return b;
}
ZBrushMesh *z_brush_from_mesh(const ZMesh *m) {
    if (!m || m->vertex_count < 3 || m->vertex_count > (int)limit || m->index_count < 3 ||
        m->index_count > (int)limit * 3)
        return nullptr;
    auto *b = new ZBrushMesh;
    std::vector<uint32_t> remap;
    std::map<std::array<float, 3>, uint32_t> seen;
    for (int i = 0; i < m->vertex_count; ++i) {
        auto *p = m->verts[i].pos;
        ZVec3 v = {p[0], p[1], p[2]};
        if (!finite(v)) {
            delete b;
            return nullptr;
        }
        std::array<float, 3> key = {p[0], p[1], p[2]};
        auto it = seen.find(key);
        if (it == seen.end()) {
            auto id = (uint32_t)b->vertices.size();
            seen[key] = id;
            remap.push_back(id);
            b->vertices.push_back(v);
        } else
            remap.push_back(it->second);
    }
    for (int i = 0; i + 2 < m->index_count; i += 3) {
        std::vector<uint32_t> f;
        for (int k = 0; k < 3; ++k) {
            if (m->indices[i + k] >= (uint32_t)m->vertex_count) {
                delete b;
                return nullptr;
            }
            f.push_back(remap[m->indices[i + k]]);
        }
        b->faces.push_back(f);
    }
    if (!valid(b)) {
        delete b;
        return nullptr;
    }
    return b;
}
void z_brush_free(ZBrushMesh *b) { delete b; }
int z_brush_vertex_count(const ZBrushMesh *b) { return b ? (int)b->vertices.size() : 0; }
int z_brush_face_count(const ZBrushMesh *b) { return b ? (int)b->faces.size() : 0; }
bool z_brush_vertex(const ZBrushMesh *b, int i, ZVec3 *p) {
    if (!b || !p || i < 0 || i >= (int)b->vertices.size())
        return false;
    *p = b->vertices[i];
    return true;
}
int z_brush_face(const ZBrushMesh *b, int i, uint32_t *out, int cap) {
    if (!b || i < 0 || i >= (int)b->faces.size())
        return 0;
    auto &f = b->faces[i];
    if (out)
        std::copy_n(f.begin(), std::min(std::max(cap, 0), (int)f.size()), out);
    return (int)f.size();
}
bool z_brush_move_vertex(ZBrushMesh *b, int i, ZVec3 p) {
    if (!b || i < 0 || i >= (int)b->vertices.size() || !finite(p))
        return false;
    auto next = *b;
    next.vertices[i] = p;
    if (valid(&next))
        return replace(b, std::move(next));
    next.faces.clear();
    for (auto &f : b->faces) {
        if (std::find(f.begin(), f.end(), (uint32_t)i) != f.end())
            for (size_t k = 1; k + 1 < f.size(); ++k)
                next.faces.push_back({f[0], f[k], f[k + 1]});
        else
            next.faces.push_back(f);
    }
    return replace(b, std::move(next));
}
bool z_brush_extrude(ZBrushMesh *b, int face, float distance) {
    if (!b || face < 0 || face >= (int)b->faces.size() || !std::isfinite(distance) || fabsf(distance) < 1e-5f)
        return false;
    auto next = *b;
    auto f = b->faces[face];
    auto n = z_v3_mul(face_normal(b, f), distance);
    std::vector<uint32_t> top;
    for (auto i : f) {
        top.push_back((uint32_t)next.vertices.size());
        next.vertices.push_back(z_v3_add(b->vertices[i], n));
    }
    next.faces[face] = top;
    for (size_t i = 0; i < f.size(); ++i) {
        size_t j = (i + 1) % f.size();
        next.faces.push_back({f[i], f[j], top[j], top[i]});
    }
    return replace(b, std::move(next));
}
bool z_brush_inset(ZBrushMesh *b, int face, float fraction) {
    if (!b || face < 0 || face >= (int)b->faces.size() || !std::isfinite(fraction) || fraction <= 0 || fraction >= 1)
        return false;
    auto next = *b;
    auto f = b->faces[face];
    ZVec3 center = {};
    for (auto i : f)
        center = z_v3_add(center, b->vertices[i]);
    center = z_v3_mul(center, 1.f / f.size());
    std::vector<uint32_t> top;
    for (auto i : f) {
        top.push_back((uint32_t)next.vertices.size());
        next.vertices.push_back(mix(b->vertices[i], center, fraction));
    }
    next.faces[face] = top;
    for (size_t i = 0; i < f.size(); ++i) {
        size_t j = (i + 1) % f.size();
        next.faces.push_back({f[i], f[j], top[j], top[i]});
    }
    return replace(b, std::move(next));
}
bool z_brush_merge(ZBrushMesh *b, int keep, int remove) {
    if (!b || keep < 0 || remove < 0 || keep == remove || keep >= (int)b->vertices.size() ||
        remove >= (int)b->vertices.size())
        return false;
    auto next = *b;
    next.faces.clear();
    for (auto f : b->faces) {
        for (auto &i : f)
            if (i == (uint32_t)remove)
                i = keep;
        f.erase(std::unique(f.begin(), f.end()), f.end());
        if (f.size() > 1 && f.front() == f.back())
            f.pop_back();
        if (f.size() >= 3)
            next.faces.push_back(f);
    }
    next.vertices.erase(next.vertices.begin() + remove);
    for (auto &f : next.faces)
        for (auto &index : f)
            if (index > (uint32_t)remove)
                --index;
    return replace(b, std::move(next));
}
bool z_brush_split_edge(ZBrushMesh *b, int a, int c) {
    if (!b || a < 0 || c < 0 || a == c || a >= (int)b->vertices.size() || c >= (int)b->vertices.size())
        return false;
    auto next = *b;
    uint32_t id = (uint32_t)next.vertices.size();
    bool found = false;
    for (auto &f : next.faces)
        for (size_t i = 0; i < f.size(); ++i)
            if ((f[i] == (uint32_t)a && f[(i + 1) % f.size()] == (uint32_t)c) ||
                (f[i] == (uint32_t)c && f[(i + 1) % f.size()] == (uint32_t)a)) {
                f.insert(f.begin() + i + 1, id);
                found = true;
                break;
            }
    if (!found)
        return false;
    next.vertices.push_back(mix(b->vertices[a], b->vertices[c], .5f));
    return replace(b, std::move(next));
}
ZMesh *z_brush_build(const ZBrushMesh *b, float scale) {
    if (!valid(b) || !std::isfinite(scale))
        return nullptr;
    std::vector<float> p, n, uv;
    std::vector<uint32_t> idx;
    for (auto &f : b->faces) {
        auto normal = face_normal(b, f);
        auto u = z_v3_norm(z_v3_sub(b->vertices[f[1]], b->vertices[f[0]]));
        auto v = z_v3_cross(normal, u);
        uint32_t base = (uint32_t)p.size() / 3;
        for (auto id : f) {
            auto a = b->vertices[id];
            p.insert(p.end(), {a.x, a.y, a.z});
            n.insert(n.end(), {normal.x, normal.y, normal.z});
            uv.insert(uv.end(), {z_v3_dot(a, u) * scale, z_v3_dot(a, v) * scale});
        }
        for (uint32_t i = 1; i + 1 < f.size(); ++i)
            if (z_v3_len(z_v3_cross(z_v3_sub(b->vertices[f[i]], b->vertices[f[0]]),
                                    z_v3_sub(b->vertices[f[i + 1]], b->vertices[f[0]]))) > 1e-7f)
                idx.insert(idx.end(), {base, base + i, base + i + 1});
    }
    return z_mesh_create(p.data(), n.data(), uv.data(), (int)p.size() / 3, idx.data(), (int)idx.size());
}
float z_brush_uv_scale(const ZBrushMesh *b) { return b ? b->uv_scale : 1; }
bool z_brush_set_uv_scale(ZBrushMesh *b, float scale) {
    if (!b || !std::isfinite(scale) || scale <= 0)
        return false;
    b->uv_scale = scale;
    return true;
}
bool z_brush_save(const ZBrushMesh *b, const char *path) {
    if (!valid(b))
        return false;
    auto o = stream();
    o << "ZBRUSH 1\n" << b->vertices.size() << ' ' << b->faces.size() << ' ' << b->uv_scale << '\n';
    for (auto p : b->vertices)
        o << p.x << ' ' << p.y << ' ' << p.z << '\n';
    for (auto &f : b->faces) {
        o << f.size();
        for (auto i : f)
            o << ' ' << i;
        o << '\n';
    }
    return write(path, o.str());
}
ZBrushMesh *z_brush_load(const char *path) {
    std::string data;
    if (!text(path, data))
        return nullptr;
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string magic;
    int version;
    size_t vc, fc;
    if (!(in >> magic >> version >> vc >> fc) || magic != "ZBRUSH" || version != 1 || vc > limit || fc > limit)
        return nullptr;
    auto *b = new ZBrushMesh;
    if (!(in >> b->uv_scale) || !std::isfinite(b->uv_scale) || b->uv_scale <= 0) {
        delete b;
        return nullptr;
    }
    b->vertices.resize(vc);
    b->faces.resize(fc);
    for (auto &p : b->vertices)
        if (!(in >> p.x >> p.y >> p.z)) {
            delete b;
            return nullptr;
        }
    for (auto &f : b->faces) {
        size_t n;
        if (!(in >> n) || n < 3 || n > 64) {
            delete b;
            return nullptr;
        }
        f.resize(n);
        for (auto &i : f)
            if (!(in >> i)) {
                delete b;
                return nullptr;
            }
    }
    in >> std::ws;
    if (!in.eof() || !valid(b)) {
        delete b;
        return nullptr;
    }
    return b;
}
bool z_level_save_obj(const ZMesh *m, const char *path) {
    if (!m || m->vertex_count < 1 || m->index_count < 3 || m->index_count % 3)
        return false;
    auto o = stream();
    o << "# Zephyra level tools\n";
    for (int i = 0; i < m->vertex_count; ++i) {
        auto &v = m->verts[i];
        for (float p : v.pos)
            if (!std::isfinite(p))
                return false;
        o << "v " << v.pos[0] << ' ' << v.pos[1] << ' ' << v.pos[2] << '\n';
    }
    for (int i = 0; i < m->vertex_count; ++i) {
        auto &v = m->verts[i];
        o << "vt " << v.uv[0] << ' ' << v.uv[1] << '\n';
    }
    for (int i = 0; i < m->vertex_count; ++i) {
        auto &v = m->verts[i];
        o << "vn " << v.normal[0] << ' ' << v.normal[1] << ' ' << v.normal[2] << '\n';
    }
    for (int i = 0; i < m->index_count; i += 3) {
        o << 'f';
        for (int k = 0; k < 3; ++k) {
            auto id = m->indices[i + k] + 1;
            if (id > (uint32_t)m->vertex_count)
                return false;
            o << ' ' << id << '/' << id << '/' << id;
        }
        o << '\n';
    }
    return write(path, o.str());
}
bool z_level_surface(const ZScene *s, ZVec3 o, ZVec3 d, float distance, ZEntity exclude, ZVec3 *position,
                     ZVec3 *normal) {
    if (!s || !finite(o) || !finite(d) || !std::isfinite(distance) || distance <= 0 || z_v3_len(d) < 1e-6f)
        return false;
    d = z_v3_norm(d);
    bool found = false;
    float best = distance;
    ZVec3 bestn = {};
    for (int i = 0; i < s->count; ++i) {
        auto *e = &s->slots[i];
        if (!e->alive)
            continue;
        ZEntity entity = z_entity_handle(e, i);
        if (!z_entity_active_in_hierarchy(s, entity))
            continue;
        bool skip = false;
        for (ZEntity p = entity; p; p = z_entity_get_const(s, p)->parent)
            if (p == exclude) {
                skip = true;
                break;
            }
        if (skip)
            continue;
        auto w = z_entity_world_matrix(s, entity), inv = z_mat4_inverse(w);
        float hit = -1;
        ZVec3 n = {};
        if (e->mask & Z_COMP_TERRAIN) {
            if (!z_terrain_raycast(&e->terrain, w, inv, o, d, best, &hit, &n))
                hit = -1;
        } else if (e->mask & Z_COMP_MESH) {
            auto *m = z_mesh_get(e->mesh.mesh);
            if (!m)
                continue;
            auto lo = z_mat4_point3(inv, o), ld = z_mat4_dir3(inv, d);
            float nearest = best;
            for (int j = 0; j + 2 < m->index_count; j += 3) {
                auto *aa = m->verts[m->indices[j]].pos, *bb = m->verts[m->indices[j + 1]].pos,
                     *cc = m->verts[m->indices[j + 2]].pos;
                ZVec3 a = {aa[0], aa[1], aa[2]}, b = {bb[0], bb[1], bb[2]}, c = {cc[0], cc[1], cc[2]};
                auto ab = z_v3_sub(b, a), ac = z_v3_sub(c, a), p = z_v3_cross(ld, ac);
                float det = z_v3_dot(ab, p);
                if (fabsf(det) < 1e-10f)
                    continue;
                float inverse = 1 / det;
                auto tv = z_v3_sub(lo, a);
                float u = z_v3_dot(tv, p) * inverse;
                if (u < 0 || u > 1)
                    continue;
                auto q = z_v3_cross(tv, ab);
                float v = z_v3_dot(ld, q) * inverse;
                if (v < 0 || u + v > 1)
                    continue;
                float t = z_v3_dot(ac, q) * inverse;
                if (t > 1e-5f && t < nearest) {
                    nearest = t;
                    hit = t;
                    n = z_v3_norm(z_v3_cross(ab, ac));
                }
            }
            if (hit >= 0)
                n = z_v3_norm(z_v3(inv.m[0] * n.x + inv.m[1] * n.y + inv.m[2] * n.z,
                                   inv.m[4] * n.x + inv.m[5] * n.y + inv.m[6] * n.z,
                                   inv.m[8] * n.x + inv.m[9] * n.y + inv.m[10] * n.z));
        }
        if (hit >= 0 && hit < best) {
            best = hit;
            bestn = n;
            found = true;
        }
    }
    if (found) {
        if (position)
            *position = z_v3_add(o, z_v3_mul(d, best));
        if (normal)
            *normal = bestn;
    }
    return found;
}
static bool parse_scatter(ZScatterAsset *a, const std::string &data);
bool z_scatter_asset_save(const ZScatterAsset *a, const char *path) {
    if (!a || a->mode < 0 || a->mode > 1 || !std::isfinite(a->spline_spacing) || a->spline_spacing <= 0 ||
        !std::isfinite(a->corridor_width) || a->corridor_width < 0)
        return false;
    auto &s = a->settings;
    auto o = stream();
    o << "ZSCATTER 1\n";
    o << s.seed << ' ' << s.attempts << ' ' << s.center.x << ' ' << s.center.y << ' ' << s.center.z << ' ' << s.area.x
      << ' ' << s.area.y << ' ' << s.ray_height << ' ' << s.ray_distance << ' ' << s.max_slope << ' ' << s.min_height
      << ' ' << s.max_height << ' ' << s.min_scale << ' ' << s.max_scale << ' ' << s.min_spacing << ' ' << s.density
      << ' ' << a->mode << ' ' << a->spline_spacing << ' ' << a->corridor_width << '\n';
    o << std::quoted(std::string(a->mesh)) << '\n' << std::quoted(std::string(a->mask_path)) << '\n';
    ZScatterAsset check = {};
    return parse_scatter(&check, o.str()) && write(path, o.str());
}
static bool parse_scatter(ZScatterAsset *a, const std::string &data) {
    if (!a)
        return false;
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    ZScatterAsset tmp = {};
    auto &s = tmp.settings;
    std::string magic, mesh, mask;
    int version;
    if (!(in >> magic >> version) || magic != "ZSCATTER" || version != 1)
        return false;
    if (!(in >> s.seed >> s.attempts >> s.center.x >> s.center.y >> s.center.z >> s.area.x >> s.area.y >>
          s.ray_height >> s.ray_distance >> s.max_slope >> s.min_height >> s.max_height >> s.min_scale >> s.max_scale >>
          s.min_spacing >> s.density >> tmp.mode >> tmp.spline_spacing >> tmp.corridor_width >> std::quoted(mesh) >>
          std::quoted(mask)))
        return false;
    if (mesh.empty() || mesh.size() >= 256 || mask.size() >= 256 || mesh.find_first_of("\r\n\"") != std::string::npos ||
        mask.find_first_of("\r\n\"") != std::string::npos || !finite(s.center) || !std::isfinite(s.area.x) ||
        !std::isfinite(s.area.y) || s.area.x <= 0 || s.area.y <= 0 || s.attempts < 1 || s.attempts > 1000000 ||
        !std::isfinite(s.ray_height) || !std::isfinite(s.ray_distance) || s.ray_distance <= 0 ||
        !std::isfinite(s.max_slope) || s.max_slope < 0 || s.max_slope > 90 || !std::isfinite(s.min_height) ||
        !std::isfinite(s.max_height) || s.max_height < s.min_height || !std::isfinite(s.min_scale) ||
        !std::isfinite(s.max_scale) || s.min_scale <= 0 || s.max_scale < s.min_scale || !std::isfinite(s.min_spacing) ||
        s.min_spacing < 0 || !std::isfinite(s.density) || s.density < 0 || s.density > 1 || tmp.mode < 0 ||
        tmp.mode > 1 || !std::isfinite(tmp.spline_spacing) || tmp.spline_spacing <= 0 ||
        !std::isfinite(tmp.corridor_width) || tmp.corridor_width < 0)
        return false;
    in >> std::ws;
    if (!in.eof())
        return false;
    snprintf(tmp.mesh, 256, "%s", mesh.c_str());
    snprintf(tmp.mask_path, 256, "%s", mask.c_str());
    *a = tmp;
    return true;
}
bool z_scatter_asset_load(ZScatterAsset *a, const char *path) {
    std::string data;
    return text(path, data) && parse_scatter(a, data);
}
int z_level_scatter(const ZScene *s, const ZScatterSettings *o, ZEntity exclude, ZScatterPoint *out, int cap) {
    if (!s || !o || !out || cap <= 0 || o->attempts < 1 || o->attempts > 1000000 || !finite(o->center) ||
        !std::isfinite(o->area.x) || !std::isfinite(o->area.y) || o->area.x <= 0 || o->area.y <= 0 ||
        !std::isfinite(o->min_scale) || !std::isfinite(o->max_scale) || o->min_scale <= 0 ||
        o->max_scale < o->min_scale || !std::isfinite(o->min_spacing) || o->min_spacing < 0 ||
        !std::isfinite(o->density) || o->density < 0 || o->density > 1 || !std::isfinite(o->max_slope) ||
        o->max_slope < 0 || o->max_slope > 90 || !std::isfinite(o->min_height) || !std::isfinite(o->max_height) ||
        o->max_height < o->min_height || !std::isfinite(o->ray_height) || !std::isfinite(o->ray_distance) ||
        o->ray_distance <= 0 ||
        (o->mask && (o->mask_width <= 0 || o->mask_height <= 0 || o->mask_width > 16384 || o->mask_height > 16384)))
        return 0;
    uint32_t state = o->seed;
    auto random = [&]() {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) * (1.f / 16777216.f);
    };
    int count = 0;
    for (int i = 0; i < o->attempts && count < cap; ++i) {
        float u = random(), v = random(), density = o->density;
        if (o->mask) {
            int x = std::min((int)(u * o->mask_width), o->mask_width - 1),
                y = std::min((int)(v * o->mask_height), o->mask_height - 1);
            density *= o->mask[(size_t)y * o->mask_width + x] / 255.f;
        }
        float accept = random(), yaw = random() * 360, scale = z_lerp(o->min_scale, o->max_scale, random());
        if (accept >= density)
            continue;
        auto origin =
            z_v3(o->center.x + (u - .5f) * o->area.x, o->center.y + o->ray_height, o->center.z + (v - .5f) * o->area.y);
        ZVec3 p, n;
        if (!z_level_surface(s, origin, z_v3(0, -1, 0), o->ray_distance, exclude, &p, &n) || p.y < o->min_height ||
            p.y > o->max_height || n.y < cosf(o->max_slope * Z_PI / 180))
            continue;
        bool overlap = false;
        for (int j = 0; j < count; ++j)
            if (z_v3_len(z_v3_sub(out[j].position, p)) < o->min_spacing) {
                overlap = true;
                break;
            }
        if (!overlap)
            out[count++] = {p, n, yaw, scale};
    }
    return count;
}
}
