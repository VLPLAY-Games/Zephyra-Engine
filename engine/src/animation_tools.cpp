#include "zephyra/animation_tools.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <filesystem>
#include <cstring>

bool z_weights_normalize(float w[4]) {
    float sum = 0;
    for (int i = 0; i < 4; i++) {
        if (!std::isfinite(w[i]) || w[i] < 0)
            return false;
        sum += w[i];
    }
    if (!std::isfinite(sum) || sum < 1e-8f)
        return false;
    for (int i = 0; i < 4; i++)
        w[i] /= sum;
    return true;
}
bool z_weights_paint(float w[4], float j[4], int joint, float amount) {
    if (joint < 0 || !std::isfinite(amount) || amount < -1 || amount > 1)
        return false;
    float a[4];
    std::copy(w, w + 4, a);
    if (!z_weights_normalize(a))
        return false;
    int slot = -1;
    for (int i = 0; i < 4; i++)
        if (j[i] == joint)
            slot = i;
    if (slot < 0) {
        if (amount <= 0)
            return true;
        slot = int(std::min_element(a, a + 4) - a);
    }
    a[slot] = std::max(0.f, std::min(1.f, a[slot] + amount));
    if (!z_weights_normalize(a))
        return false;
    j[slot] = (float)joint;
    std::copy(a, a + 4, w);
    return true;
}
ZModel *z_model_authoring_new(void) {
    auto *m = (ZModel *)z_alloc(sizeof(ZModel));
    m->node_count = 3;
    m->nodes = (ZModelNode *)z_alloc(sizeof(ZModelNode) * 3);
    for (int i = 0; i < 3; i++) {
        snprintf(m->nodes[i].name, 48, "Bone%d", i);
        m->nodes[i].parent = i - 1;
        m->nodes[i].s = z_v3(1, 1, 1);
        m->nodes[i].r[3] = 1;
        if (i)
            m->nodes[i].t.y = .5f;
    }
    m->skin_count = 1;
    m->skins = (ZModelSkin *)z_alloc(sizeof(ZModelSkin));
    m->skins[0].joint_count = 3;
    for (int i = 0; i < 3; i++)
        m->skins[0].joints[i] = i;
    const ZMesh *base = z_mesh_get("primitive:cube");
    if (!base) {
        z_model_free(m);
        return nullptr;
    }
    std::vector<float> pos, uv;
    for (int i = 0; i < base->vertex_count; i++) {
        pos.insert(pos.end(), base->verts[i].pos, base->verts[i].pos + 3);
        pos[pos.size() - 2] += .5f;
        uv.insert(uv.end(), base->verts[i].uv, base->verts[i].uv + 2);
    }
    m->part_count = 1;
    m->parts = (ZModelPart *)z_alloc(sizeof(ZModelPart));
    auto &p = m->parts[0];
    p.node = 0;
    p.skin = 0;
    p.mat.color = {1, 1, 1, 1};
    p.mat.roughness = .7f;
    p.mesh = z_mesh_create(pos.data(), nullptr, uv.data(), base->vertex_count, base->indices, base->index_count);
    p.mesh->skin_joints = (float *)z_alloc(p.mesh->vertex_count * 4 * sizeof(float));
    p.mesh->skin_weights = (float *)z_alloc(p.mesh->vertex_count * 4 * sizeof(float));
    for (int i = 0; i < p.mesh->vertex_count; i++) {
        p.mesh->skin_joints[i * 4] = p.mesh->verts[i].pos[1] > .5f ? 1.f : 0.f;
        p.mesh->skin_weights[i * 4] = 1;
    }
    m->bounds_min = p.mesh->bounds_min;
    m->bounds_max = p.mesh->bounds_max;
    z_model_rebind(m);
    return m;
}
bool z_model_rebind(ZModel *m) {
    if (!m || m->node_count < 1 || m->node_count > Z_ANIM3D_BONES)
        return false;
    std::vector<ZPose3> p(m->node_count);
    std::vector<ZMat4> world(m->node_count);
    std::vector<unsigned char> scratch(m->node_count);
    z_pose3_bind(m, p.data());
    if (!z_pose3_world(m, p.data(), world.data(), scratch.data()))
        return false;
    for (int i = 0; i < m->skin_count; i++)
        for (int j = 0; j < m->skins[i].joint_count; j++) {
            int n = m->skins[i].joints[j];
            if (n < 0 || n >= m->node_count)
                return false;
            const auto &w = world[n];
            float det = w.m[0] * (w.m[5] * w.m[10] - w.m[9] * w.m[6]) - w.m[4] * (w.m[1] * w.m[10] - w.m[9] * w.m[2]) +
                        w.m[8] * (w.m[1] * w.m[6] - w.m[5] * w.m[2]);
            if (!std::isfinite(det) || fabsf(det) < 1e-10f)
                return false;
            ZMat4 inv = z_mat4_inverse_affine(world[n]);
            for (float f : inv.m)
                if (!std::isfinite(f))
                    return false;
        }
    for (int i = 0; i < m->skin_count; i++)
        for (int j = 0; j < m->skins[i].joint_count; j++)
            m->skins[i].inverse_bind[j] = z_mat4_inverse_affine(world[m->skins[i].joints[j]]);
    return true;
}
static std::string quote(const char *s) {
    std::string o = "\"";
    for (; *s; s++) {
        unsigned char c = *s;
        if (c == '"' || c == '\\')
            o += '\\';
        if (c >= 32)
            o += char(c);
    }
    return o + '"';
}
static std::string b64(const std::vector<unsigned char> &b) {
    static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    for (size_t i = 0; i < b.size(); i += 3) {
        unsigned v = unsigned(b[i]) << 16;
        if (i + 1 < b.size())
            v |= unsigned(b[i + 1]) << 8;
        if (i + 2 < b.size())
            v |= b[i + 2];
        s += t[v >> 18];
        s += t[(v >> 12) & 63];
        s += i + 1 < b.size() ? t[(v >> 6) & 63] : '=';
        s += i + 2 < b.size() ? t[v & 63] : '=';
    }
    return s;
}
bool z_model_animation_key(ZModel *m, int clip, int node, float time, const ZPose3 *p) {
    if (!m || !p || clip < 0 || clip >= m->anim_count || node < 0 || node >= m->node_count || !std::isfinite(time) ||
        time < 0)
        return false;
    for (float f : {p->t.x, p->t.y, p->t.z, p->s.x, p->s.y, p->s.z, p->r[0], p->r[1], p->r[2], p->r[3]})
        if (!std::isfinite(f))
            return false;
    auto &a = m->anims[clip];
    for (int path = 0; path < 3; path++) {
        int ci = -1;
        for (int i = 0; i < a.channel_count; i++)
            if (a.channels[i].node == node && a.channels[i].path == path)
                ci = i;
        if (ci < 0) {
            ci = a.channel_count++;
            a.channels = (ZModelChannel *)z_realloc(a.channels, a.channel_count * sizeof(ZModelChannel));
            memset(&a.channels[ci], 0, sizeof(ZModelChannel));
            a.channels[ci].node = node;
            a.channels[ci].path = path;
            a.channels[ci].linear = 1;
        }
        auto &c = a.channels[ci];
        int size = path == 1 ? 4 : 3, mul = c.linear == 2 ? 3 : 1;
        const float *values = path == 0 ? &p->t.x : path == 1 ? p->r : &p->s.x;
        int at = 0;
        while (at < c.count && c.times[at] < time)
            at++;
        if (at < c.count && c.times[at] == time) {
            memcpy(c.values + (at * mul + (mul == 3 ? 1 : 0)) * size, values, size * sizeof(float));
            continue;
        }
        c.times = (float *)z_realloc(c.times, (c.count + 1) * sizeof(float));
        c.values = (float *)z_realloc(c.values, (c.count + 1) * mul * size * sizeof(float));
        memmove(c.times + at + 1, c.times + at, (c.count - at) * sizeof(float));
        memmove(c.values + (at + 1) * mul * size, c.values + at * mul * size,
                (c.count - at) * mul * size * sizeof(float));
        c.times[at] = time;
        memset(c.values + at * mul * size, 0, mul * size * sizeof(float));
        memcpy(c.values + (at * mul + (mul == 3 ? 1 : 0)) * size, values, size * sizeof(float));
        c.count++;
    }
    a.duration = fmaxf(a.duration, time);
    return true;
}
bool z_model_export_gltf(const ZModel *m, const char *path) {
    if (!m || !path || m->node_count < 1 || m->node_count > Z_ANIM3D_BONES)
        return false;
    for (int i = 0; i < m->node_count; i++) {
        const auto &n = m->nodes[i];
        if (n.parent >= m->node_count || n.parent == i || n.parent < -1)
            return false;
        for (float f : {n.t.x, n.t.y, n.t.z, n.s.x, n.s.y, n.s.z, n.r[0], n.r[1], n.r[2], n.r[3]})
            if (!std::isfinite(f))
                return false;
        int at = i;
        for (int depth = 0; at >= 0; depth++) {
            if (depth >= m->node_count)
                return false;
            at = m->nodes[at].parent;
            if (at >= m->node_count)
                return false;
        }
    }
    std::vector<unsigned char> bin;
    std::vector<std::string> views, accessors, meshes, skins, animations, materials, images, textures;
    auto acc = [&](const void *data, size_t bytes, int component, int count, const char *type,
                   const std::string &extra = "") {
        while (bin.size() % 4)
            bin.push_back(0);
        size_t offset = bin.size();
        const auto *p = (const unsigned char *)data;
        bin.insert(bin.end(), p, p + bytes);
        int v = (int)views.size();
        views.push_back("{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) +
                        ",\"byteLength\":" + std::to_string(bytes) + "}");
        int a = (int)accessors.size();
        accessors.push_back("{\"bufferView\":" + std::to_string(v) + ",\"componentType\":" + std::to_string(component) +
                            ",\"count\":" + std::to_string(count) + ",\"type\":" + quote(type) + extra + "}");
        return a;
    };
    std::vector<int> part_mesh(m->part_count, -1);
    for (int pi = 0; pi < m->part_count; pi++) {
        const ZMesh *p = m->parts[pi].mesh;
        if (!p || p->vertex_count < 1 || p->index_count < 3)
            continue;
        std::vector<float> pos, normal, uv;
        ZVec3 lo = p->bounds_min, hi = p->bounds_max;
        for (int i = 0; i < p->vertex_count; i++) {
            auto &v = p->verts[i];
            for (float f : v.pos)
                if (!std::isfinite(f))
                    return false;
            pos.insert(pos.end(), v.pos, v.pos + 3);
            normal.insert(normal.end(), v.normal, v.normal + 3);
            uv.insert(uv.end(), v.uv, v.uv + 2);
        }
        std::ostringstream bounds;
        bounds << ",\"min\":[" << lo.x << ',' << lo.y << ',' << lo.z << "],\"max\":[" << hi.x << ',' << hi.y << ','
               << hi.z << ']';
        int a = acc(pos.data(), pos.size() * 4, 5126, p->vertex_count, "VEC3", bounds.str());
        int n = acc(normal.data(), normal.size() * 4, 5126, p->vertex_count, "VEC3");
        int u = acc(uv.data(), uv.size() * 4, 5126, p->vertex_count, "VEC2");
        int ix = acc(p->indices, p->index_count * 4, 5125, p->index_count, "SCALAR");
        std::string attrs = "\"POSITION\":" + std::to_string(a) + ",\"NORMAL\":" + std::to_string(n) +
                            ",\"TEXCOORD_0\":" + std::to_string(u);
        if (p->skin_joints && p->skin_weights) {
            std::vector<uint16_t> joints(p->vertex_count * 4);
            std::vector<float> weights(p->skin_weights, p->skin_weights + p->vertex_count * 4);
            for (int i = 0; i < p->vertex_count; i++) {
                if (!z_weights_normalize(&weights[i * 4]))
                    return false;
                for (int k = 0; k < 4; k++) {
                    float j = p->skin_joints[i * 4 + k];
                    if (!std::isfinite(j) || j < 0 || j >= Z_MODEL_MAX_JOINTS || floorf(j) != j)
                        return false;
                    joints[i * 4 + k] = (uint16_t)j;
                }
            }
            int j = acc(joints.data(), joints.size() * 2, 5123, p->vertex_count, "VEC4");
            int w = acc(weights.data(), weights.size() * 4, 5126, p->vertex_count, "VEC4");
            attrs += ",\"JOINTS_0\":" + std::to_string(j) + ",\"WEIGHTS_0\":" + std::to_string(w);
        }

        auto image = [&](const unsigned char *data, size_t size) {
            if (!data || !size)
                return -1;
            std::vector<unsigned char> bytes(data, data + size);
            int index = (int)images.size();
            const char *mime = size > 4 && data[0] == 137 && data[1] == 'P' ? "image/png" : "image/jpeg";
            images.push_back("{\"uri\":\"data:" + std::string(mime) + ";base64," + b64(bytes) + "\"}");
            textures.push_back("{\"source\":" + std::to_string(index) + "}");
            return index;
        };
        const auto &part = m->parts[pi];
        int color = image(part.color_image, part.color_image_size),
            normal_image = image(part.normal_image, part.normal_image_size);
        std::ostringstream mat;
        auto c = part.mat.color;
        mat << "{\"pbrMetallicRoughness\":{\"baseColorFactor\":[" << c.r << ',' << c.g << ',' << c.b << ',' << c.a
            << "],\"metallicFactor\":" << part.mat.metallic << ",\"roughnessFactor\":" << part.mat.roughness;
        if (color >= 0)
            mat << ",\"baseColorTexture\":{\"index\":" << color << '}';
        mat << '}';
        if (normal_image >= 0)
            mat << ",\"normalTexture\":{\"index\":" << normal_image << '}';
        mat << ",\"doubleSided\":" << (part.mat.double_sided ? "true" : "false") << ",\"emissiveFactor\":["
            << part.mat.emissive.r << ',' << part.mat.emissive.g << ',' << part.mat.emissive.b << "]}";
        materials.push_back(mat.str());
        part_mesh[pi] = (int)meshes.size();
        meshes.push_back("{\"primitives\":[{\"attributes\":{" + attrs + "},\"indices\":" + std::to_string(ix) +
                         ",\"material\":" + std::to_string(materials.size() - 1) + "}]}");
    }
    for (int si = 0; si < m->skin_count; si++) {
        auto &s = m->skins[si];
        if (s.joint_count < 1 || s.joint_count > Z_MODEL_MAX_JOINTS)
            return false;
        int a = acc(s.inverse_bind, s.joint_count * sizeof(ZMat4), 5126, s.joint_count, "MAT4");
        std::string v = "{\"inverseBindMatrices\":" + std::to_string(a) + ",\"joints\":[";
        for (int j = 0; j < s.joint_count; j++) {
            if (s.joints[j] < 0 || s.joints[j] >= m->node_count)
                return false;
            if (j)
                v += ',';
            v += std::to_string(s.joints[j]);
        }
        skins.push_back(v + "]}");
    }
    for (int ai = 0; ai < m->anim_count; ai++) {
        auto &a = m->anims[ai];
        std::string sam, chan;
        for (int ci = 0; ci < a.channel_count; ci++) {
            auto &c = a.channels[ci];
            if (c.count < 1 || c.path < 0 || c.path > 2 || c.node < 0 || c.node >= m->node_count)
                return false;
            int t = acc(c.times, c.count * 4, 5126, c.count, "SCALAR");
            int size = c.path == 1 ? 4 : 3, multiplier = c.linear == 2 ? 3 : 1;
            int v = acc(c.values, c.count * size * multiplier * 4, 5126, c.count * multiplier,
                        c.path == 1 ? "VEC4" : "VEC3");
            if (ci) {
                sam += ',';
                chan += ',';
            }
            sam += "{\"input\":" + std::to_string(t) + ",\"output\":" + std::to_string(v) + ",\"interpolation\":" +
                   quote(c.linear == 2 ? "CUBICSPLINE"
                         : c.linear    ? "LINEAR"
                                       : "STEP") +
                   "}";
            chan += "{\"sampler\":" + std::to_string(ci) + ",\"target\":{\"node\":" + std::to_string(c.node) +
                    ",\"path\":" +
                    quote(c.path == 0   ? "translation"
                          : c.path == 1 ? "rotation"
                                        : "scale") +
                    "}}";
        }
        animations.push_back("{\"name\":" + quote(a.name) + ",\"samplers\":[" + sam + "],\"channels\":[" + chan + "]}");
    }
    std::vector<int> node_part(m->node_count, -1), extras;
    for (int p = 0; p < m->part_count; p++)
        if (part_mesh[p] >= 0) {
            int node = m->parts[p].node;
            if (node < 0 || node >= m->node_count)
                return false;
            if (node_part[node] < 0)
                node_part[node] = p;
            else
                extras.push_back(p);
        }
    std::ostringstream o;
    o << std::setprecision(9)
      << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Zephyra animation "
         "tools\"},\"scene\":0,\"scenes\":[{\"nodes\":[";
    bool comma = false;
    for (int i = 0; i < m->node_count; i++)
        if (m->nodes[i].parent < 0) {
            if (comma)
                o << ',';
            o << i;
            comma = true;
        }
    o << "]}],\"nodes\":[";
    for (int i = 0; i < m->node_count; i++) {
        auto &n = m->nodes[i];
        if (i)
            o << ',';
        o << "{\"name\":" << quote(n.name) << ",\"translation\":[" << n.t.x << ',' << n.t.y << ',' << n.t.z
          << "],\"rotation\":[" << n.r[0] << ',' << n.r[1] << ',' << n.r[2] << ',' << n.r[3] << "],\"scale\":[" << n.s.x
          << ',' << n.s.y << ',' << n.s.z << "],\"children\":[";
        comma = false;
        for (int j = 0; j < m->node_count; j++)
            if (m->nodes[j].parent == i) {
                if (comma)
                    o << ',';
                o << j;
                comma = true;
            }
        for (size_t extra = 0; extra < extras.size(); extra++)
            if (m->parts[extras[extra]].node == i) {
                if (comma)
                    o << ',';
                o << m->node_count + extra;
                comma = true;
            }
        o << "]";
        int p = node_part[i];
        if (p >= 0) {
            o << ",\"mesh\":" << part_mesh[p];
            if (m->parts[p].skin >= 0)
                o << ",\"skin\":" << m->parts[p].skin;
        }
        o << '}';
    }
    for (int p : extras) {
        o << ",{\"mesh\":" << part_mesh[p];
        if (m->parts[p].skin >= 0)
            o << ",\"skin\":" << m->parts[p].skin;
        o << '}';
    }
    o << ']';
    auto array = [&](const char *name, const std::vector<std::string> &v) {
        if (v.empty())
            return;
        o << ",\"" << name << "\":[";
        for (size_t i = 0; i < v.size(); i++) {
            if (i)
                o << ',';
            o << v[i];
        }
        o << ']';
    };
    array("materials", materials);
    array("images", images);
    array("textures", textures);
    array("meshes", meshes);
    array("skins", skins);
    array("animations", animations);
    array("bufferViews", views);
    array("accessors", accessors);
    if (!bin.empty())
        o << ",\"buffers\":[{\"byteLength\":" << bin.size() << ",\"uri\":\"data:application/octet-stream;base64,"
          << b64(bin) << "\"}]";
    o << '}';
    auto tmp = std::string(path) + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        f << o.str();
        if (!f)
            return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}
bool z_skeleton2d_save(const ZSkeleton2D *s, const char *path) {
    if (!s || s->bone_count < 1 || s->bone_count > Z_SKEL2D_BONES || s->mesh_count < 1 ||
        s->mesh_count > Z_SKEL2D_MESHES || s->vertex_count > Z_SKEL2D_VERTICES || s->index_count > Z_SKEL2D_INDICES ||
        s->clip_count > Z_SKEL2D_CLIPS || s->key_count > Z_SKEL2D_KEYS)
        return false;
    std::string tmp = std::string(path) + ".tmp";
    std::ofstream o(tmp);
    o << std::setprecision(9) << "zskel2d 1\ntexture " << quote(s->texture) << '\n';
    if (s->normal_map[0])
        o << "normal " << quote(s->normal_map) << '\n';
    for (int i = 0; i < s->bone_count; i++) {
        auto &b = s->bones[i];
        o << "bone " << quote(b.name) << ' ' << b.parent << ' ' << b.position.x << ' ' << b.position.y << ' '
          << b.rotation / Z_DEG2RAD << ' ' << b.scale.x << ' ' << b.scale.y << '\n';
    }
    for (int i = 0; i < s->mesh_count; i++) {
        auto &m = s->meshes[i];
        if (m.first_vertex < 0 || m.vertex_count < 1 || m.first_vertex + m.vertex_count > s->vertex_count ||
            m.first_index < 0 || m.index_count < 3 || m.index_count % 3 ||
            m.first_index + m.index_count > s->index_count)
            return false;
        o << "mesh " << quote(m.name) << ' ' << quote(m.skin[0] ? m.skin : "-") << ' ' << m.slot << ' ' << m.color.r
          << ' ' << m.color.g << ' ' << m.color.b << ' ' << m.color.a << '\n';
        for (int j = 0; j < m.vertex_count; j++) {
            auto &v = s->vertices[m.first_vertex + j];
            o << "v " << v.position.x << ' ' << v.position.y << ' ' << v.uv.x << ' ' << v.uv.y;
            for (int k = 0; k < 4; k++)
                o << ' ' << v.bones[k] << ' ' << v.weights[k];
            o << '\n';
        }
        for (int j = 0; j < m.index_count; j += 3)
            o << "tri " << s->indices[m.first_index + j] << ' ' << s->indices[m.first_index + j + 1] << ' '
              << s->indices[m.first_index + j + 2] << '\n';
    }
    for (int i = 0; i < s->clip_count; i++)
        o << "clip " << quote(s->clips[i].name) << ' ' << s->clips[i].duration << ' ' << s->clips[i].loop << '\n';
    for (int i = 0; i < s->key_count; i++) {
        auto &k = s->keys[i];
        o << "key " << k.clip << ' ' << k.bone << ' ' << k.time << ' ' << k.position.x << ' ' << k.position.y << ' '
          << k.rotation / Z_DEG2RAD << ' ' << k.scale.x << ' ' << k.scale.y << '\n';
    }
    o.close();
    if (!o)
        return false;
    auto check = new ZSkeleton2D;
    bool ok = z_skeleton2d_load(check, tmp.c_str());
    delete check;
    if (!ok) {
        std::filesystem::remove(tmp);
        return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}
bool z_retarget3d_save(const ZRetarget3D *map, const char *path, const ZModel *s, const ZModel *t) {
    if (!map || !s || !t || map->count < 1 || map->count > Z_ANIM3D_BONES || !std::isfinite(map->root_scale) ||
        map->root_scale <= 0)
        return false;
    std::ofstream o(std::string(path) + ".tmp");
    o << "ZRETARGET3D 1\nscale " << map->root_scale << '\n';
    for (int i = 0; i < map->count; i++) {
        if (map->source[i] < 0 || map->source[i] >= s->node_count || map->target[i] < 0 ||
            map->target[i] >= t->node_count)
            return false;
        o << "bone " << quote(s->nodes[map->source[i]].name) << ' ' << quote(t->nodes[map->target[i]].name) << '\n';
    }
    o.close();
    ZRetarget3D check;
    if (!z_retarget3d_load(&check, (std::string(path) + ".tmp").c_str(), s, t))
        return false;
    std::error_code ec;
    std::filesystem::rename(std::string(path) + ".tmp", path, ec);
    return !ec;
}
