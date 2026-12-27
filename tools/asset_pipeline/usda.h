// Native single-mesh USDA subset. Preserve authored animation samples and
// expand per-corner attributes. Binary USD and composed scenes need an adapter.
#include "zephyra/core.h"
#include <cmath>
static string usdField(const string &src, string name, bool required = true) {
    auto p = src.find(name + " = ");
    if (p == string::npos) {
        require(!required, "Missing USDA field: " + name);
        return {};
    }
    p += name.size() + 3;
    char c = src.at(p), end = c == '[' ? ']' : c == '{' ? '}' : '\n';
    auto q = src.find(end, p);
    require(q != string::npos, "Unterminated USDA field: " + name);
    return src.substr(p, q - p + 1);
}
static vector<float> usdNums(const string &text) {
    vector<float> values;
    const char *p = text.c_str();
    while (*p) {
        if (strchr("0123456789.-+", *p)) {
            char *end = nullptr;
            float f = strtof(p, &end);
            require(end > p && isfinite(f) && values.size() < 16000000, "Invalid USDA number");
            values.push_back(f);
            p = end;
        } else {
            require(isspace((unsigned char)*p) || strchr("()[]{}:,", *p), "Unexpected USDA numeric token");
            ++p;
        }
    }
    return values;
}
static size_t usdIndex(float f, size_t count) {
    require(f >= 0 && f < count && floorf(f) == f, "Invalid USDA index");
    return size_t(f);
}
static J usdModel(const string &s, string &bin) {
    const auto mesh = s.find("def Mesh ");
    require(s.rfind("#usda 1.", 0) == 0 && mesh != string::npos && s.find("def Mesh ", mesh + 1) == string::npos &&
                s.find("subLayers =") == string::npos && s.find("references =") == string::npos &&
                s.find("points.timeSamples") == string::npos,
            "Native USDA expects a single uncomposed mesh");
    auto points = usdNums(usdField(s, "points")), counts = usdNums(usdField(s, "faceVertexCounts")),
         indices = usdNums(usdField(s, "faceVertexIndices")), normals = usdNums(usdField(s, "normals", false)),
         uv = usdNums(usdField(s, "primvars:st", false));
    require(points.size() % 3 == 0 && !points.empty() && !counts.empty(), "Invalid USDA geometry");
    auto n = points.size() / 3;
    auto weights = usdNums(usdField(s, "primvars:skel:jointWeights", false)),
         joints = usdNums(usdField(s, "primvars:skel:jointIndices", false));
    const bool skinned = !weights.empty();
    auto count = weights.size() / n;
    require(!skinned || (count && count <= 4 && weights.size() == n * count && joints.size() == weights.size()),
            "Expected 1-4 joint influences");
    J doc = J::parse(
        R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"children":[1]},{"mesh":0}],"meshes":[{"primitives":[{"attributes":{},"material":0}]}]})");
    auto &nodes = doc["nodes"];
    if (s.find("upAxis = \"Z\"") != string::npos)
        nodes[0]["rotation"] = {-0.70710678, 0, 0, 0.70710678};
    auto meters = usdNums(usdField(s, "metersPerUnit", false));
    if (!meters.empty())
        nodes[0]["scale"] = {meters[0], meters[0], meters[0]};
    auto &prim = doc["meshes"][0]["primitives"][0];
    auto acc = [&](string bytes, string type, unsigned c, unsigned size) {
        require(size && bytes.size() % size == 0, "Invalid USDA accessor");
        int i = doc["accessors"].size();
        int view = viewFor(doc, bin, bytes);
        doc["accessors"].push_back(
            {{"bufferView", view}, {"type", type}, {"componentType", c}, {"count", bytes.size() / size}});
        return i;
    };
    auto floats = [&](const vector<float> &v, string type, unsigned width) {
        return acc(string((const char *)v.data(), v.size() * 4), type, 5126, width * 4);
    };
    auto &attr = prim["attributes"];
    vector<float> pos, norm, tex, weight;
    string jointData, triangles;
    size_t at = 0;
    for (float fc : counts) {
        auto corners = usdIndex(fc, 65536);
        require(corners >= 3 && at + corners <= indices.size(), "Invalid polygon");
        for (size_t i = 1; i + 1 < corners; i++)
            triangles += word(at) + word(at + i) + word(at + i + 1);
        for (size_t i = 0; i < corners; i++, at++) {
            size_t k = usdIndex(indices.at(at), n);
            for (size_t a = 0; a < 3; a++) {
                pos.push_back(points[3 * k + a]);
                if (!normals.empty())
                    norm.push_back(normals.at(3 * (normals.size() == 3 * indices.size() ? at : k) + a));
            }
            if (!uv.empty()) {
                size_t t = 2 * (uv.size() == indices.size() * 2 ? at : k);
                tex.push_back(uv.at(t));
                tex.push_back(1 - uv.at(t + 1));
            }
            if (skinned)
                for (size_t j = 0; j < 4; j++) {
                    size_t id = j < count ? usdIndex(joints[k * count + j], 65536) : 0;
                    jointData += char(id);
                    jointData += char(id >> 8);
                    weight.push_back(j < count ? weights[k * count + j] : 0);
                }
        }
    }
    require(at == indices.size(), "Incorrect corner count");
    attr["POSITION"] = floats(pos, "VEC3", 3);
    if (!norm.empty())
        attr["NORMAL"] = floats(norm, "VEC3", 3);
    if (!tex.empty())
        attr["TEXCOORD_0"] = floats(tex, "VEC2", 2);
    prim["indices"] = acc(triangles, "SCALAR", 5125, 4);
    auto color = usdNums(usdField(s, "inputs:diffuseColor", false));
    if (color.empty())
        color = {1, 1, 1};
    require(color.size() == 3, "Invalid diffuse color");
    auto scalar = [&](string field, float fallback) {
        auto v = usdNums(usdField(s, field, false));
        return v.empty() ? fallback : v.front();
    };
    color.push_back(scalar("inputs:opacity", 1));
    doc["materials"][0]["pbrMetallicRoughness"] = {{"baseColorFactor", color},
                                                   {"metallicFactor", scalar("inputs:metallic", 0)},
                                                   {"roughnessFactor", scalar("inputs:roughness", 1)}};
    if (skinned) {
        auto paths = J::parse(usdField(s, "joints")).get<vector<string>>();
        require(!paths.empty() && paths.size() <= 128, "Invalid skeleton");
        for (auto j : joints)
            usdIndex(j, paths.size());
        attr["JOINTS_0"] = acc(jointData, "VEC4", 5123, 8);
        attr["WEIGHTS_0"] = floats(weight, "VEC4", 4);
        auto bind = usdNums(usdField(s, "bindTransforms")),
             geom = usdNums(usdField(s, "primvars:skel:geomBindTransform"));
        require(bind.size() == 16 * paths.size() && geom.size() == 16, "Invalid bind transforms");
        ZMat4 g;
        memcpy(g.m, geom.data(), 64);
        vector<float> matrices;
        map<string, int> byPath;
        for (size_t i = 0; i < paths.size(); i++) {
            auto path = paths[i];
            auto sep = path.rfind('/');
            int parent = sep == string::npos ? 0 : byPath.at(path.substr(0, sep));
            int node = int(i + 2);
            byPath[path] = node;
            nodes[parent]["children"].push_back(node);
            nodes[node]["name"] = path.substr(sep + 1);
            doc["skins"][0]["joints"].push_back(node);
            ZMat4 b;
            memcpy(b.m, bind.data() + i * 16, 64);
            auto m = z_mat4_mul(z_mat4_inverse(b), g);
            matrices.insert(matrices.end(), m.m, m.m + 16);
        }
        doc["skins"][0]["inverseBindMatrices"] = floats(matrices, "MAT4", 16);
        nodes[1]["skin"] = 0;
        auto fps = scalar("timeCodesPerSecond", 24), start = scalar("startTimeCode", 0);
        require(fps > 0, "Invalid time code rate");
        auto &anim = doc["animations"][0];
        for (string kind : {"rotation", "translation", "scale"}) {
            auto samples = usdNums(usdField(s, kind + "s.timeSamples"));
            size_t width = kind == "rotation" ? 4 : 3, stride = 1 + paths.size() * width;
            require(!samples.empty() && samples.size() % stride == 0, "Invalid skeleton samples");
            vector<float> times;
            for (size_t i = 0; i < samples.size(); i += stride) {
                float t = (samples[i] - start) / fps;
                require(times.empty() || t > times.back(), "Non-increasing animation keys");
                times.push_back(t);
            }
            int time = floats(times, "SCALAR", 1);
            for (size_t j = 0; j < paths.size(); j++) {
                vector<float> keys;
                for (size_t i = 0; i < samples.size(); i += stride)
                    for (size_t k = 0; k < width; k++)
                        keys.push_back(samples[i + 1 + j * width + (width == 4 ? (k + 1) % 4 : k)]);
                int value = floats(keys, width == 4 ? "VEC4" : "VEC3", width);
                int sampler = anim["samplers"].size();
                anim["samplers"].push_back({{"input", time}, {"output", value}});
                anim["channels"].push_back({{"sampler", sampler}, {"target", {{"node", j + 2}, {"path", kind}}}});
                nodes[j + 2][kind] = vector<float>(keys.begin(), keys.begin() + width);
            }
        }
    }
    doc["buffers"] = J::array({J{{"byteLength", bin.size()}}});
    return doc;
}
