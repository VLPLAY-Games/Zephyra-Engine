#ifdef _WIN32
#include "../../editor/src/windows_args.h"
#endif
static string convert(vector<string>);
static string word(uint32_t n) { return string(reinterpret_cast<char *>(&n), 4); }
static uint32_t u32(const string &s, size_t at) {
    require(at <= s.size() && s.size() - at >= 4, "Truncated GLB");
    uint32_t n;
    memcpy(&n, s.data() + at, 4);
    return n;
}
static string modelBytes(string n, const string &uri) {
    if (uri.rfind("data:", 0)) {
        auto p = asset((fs::path(n).parent_path() / uri).generic_string());
        require(meta.count(p), "Missing model dependency " + p);
        return readFile(p);
    }
    auto pos = uri.find(";base64,");
    require(pos != string::npos, "Expected base64");
    static const string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    string data;
    unsigned acc = 0, bits = 0;
    for (auto i = pos + 8; i < uri.size() && uri[i] != '='; i++) {
        auto v = alphabet.find(uri[i]);
        require(v != string::npos, "Malformed base64");
        acc = (acc << 6) | unsigned(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            data += char(acc >> bits);
        }
    }
    return data;
}
static J modelDocument(const string &bytes, string &bin) {
    if (bytes.substr(0, 4) != "glTF")
        return J::parse(bytes);
    require(u32(bytes, 4) == 2 && u32(bytes, 8) == bytes.size() && u32(bytes, 16) == 0x4e4f534a, "Invalid GLB");
    size_t length = u32(bytes, 12), end = length + 20;
    require(end <= bytes.size(), "Truncated GLB JSON");
    if (end < bytes.size()) {
        require(u32(bytes, end + 4) == 0x004e4942 && u32(bytes, end) == bytes.size() - end - 8,
                "Invalid GLB data");
        bin = bytes.substr(end + 8);
    }
    return J::parse(bytes.substr(20, length));
}
static void modelDependencies(const string &n) {
    string bin;
    auto doc = modelDocument(readFile(n), bin);
    for (auto key : {"images", "buffers"})
        for (auto &v : doc[key]) {
            auto uri = v.value("uri", "");
            if (!uri.empty() && uri.rfind("data:", 0))
                deps[n].insert(resolve((fs::path(n).parent_path() / uri).generic_string()));
        }
}
static void pad(string &s, char c = 0) {
    while (s.size() % 4)
        s += c;
}
static int viewFor(J &doc, string &bin, const string &data) {
    pad(bin);
    int i = doc["bufferViews"].size();
    doc["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", data.size()}});
    bin += data;
    return i;
}
static void reduceModel(J &doc, string &bin, string dir, J reduction, const J &settings) {
    if (reduction == 0)
        return;
    require(doc.value("skins", J::array()).empty(), "Only static meshes support LOD reduction");
    auto &access = doc.at("accessors");
    auto read = [&](int id, unsigned width, string type, unsigned component) {
        auto &a = access.at(id);
        require(!a.contains("sparse") && a.at("componentType") == component && a.at("type") == type,
                "Unsupported mesh attribute");
        auto &v = doc.at("bufferViews").at(a.at("bufferView").get<size_t>());
        size_t step = v.value("byteStride", width), n = a.at("count").get<size_t>(),
               off = a.value("byteOffset", 0u);
        string result;
        require(n && n <= 12000000 && step >= width && step <= 256 &&
                    off + (n - 1) * step + width <= v.at("byteLength").get<size_t>(),
                "Invalid mesh view");
        for (size_t i = 0; i < n; i++)
            result.append(bin, v.value("byteOffset", 0u) + off + i * step, width);
        return result;
    };
    for (auto &mesh : doc.at("meshes"))
        for (auto &prim : mesh.at("primitives")) {
            require(prim.value("mode", 4) == 4 && !prim.contains("targets"), "Expected static triangles");
            auto attrs = prim.at("attributes");
            string xyz = read(attrs.at("POSITION"), 12, "VEC3", 5126);
            unsigned count = xyz.size() / 12;
            auto normals =
                attrs.contains("NORMAL") ? read(attrs["NORMAL"], 12, "VEC3", 5126) : string(count * 12, 0);
            auto uv =
                attrs.contains("TEXCOORD_0") ? read(attrs["TEXCOORD_0"], 8, "VEC2", 5126) : string(count * 8, 0);
            require(normals.size() == xyz.size() && uv.size() == count * 8, "Attribute count mismatch");
            string indices;
            if (prim.contains("indices")) {
                int id = prim["indices"], type = access.at(id).at("componentType");
                unsigned width = type == 5121 ? 1 : type == 5123 ? 2 : 4;
                require(type == 5121 || type == 5123 || type == 5125, "Invalid index type");
                auto raw = read(id, width, "SCALAR", type);
                for (size_t i = 0; i < raw.size(); i += width)
                    indices += raw.substr(i, width) + string(4 - width, 0);
            } else
                for (unsigned i = 0; i < count; i++)
                    indices += word(i);
            string input = word(count) + word(indices.size() / 4);
            for (unsigned i = 0; i < count; i++)
                input += xyz.substr(i * 12, 12) + normals.substr(i * 12, 12) + uv.substr(i * 8, 8);
            writeFile(dir + "input", input + indices);
            convert({"primitive", dir + "input", dir + "output", reduction.dump(),
                     settings["lock_border"] == true ? "1" : "0", settings["error"].dump()});
            auto out = readFile(dir + "output");
            fs::remove(dir + "input");
            fs::remove(dir + "output");
            prim["indices"] = access.size();
            int index = viewFor(doc, bin, out.substr(4));
            access.push_back(
                {{"bufferView", index}, {"componentType", 5125}, {"type", "SCALAR"}, {"count", u32(out, 0)}});
        }
}
#include "usda.h"
static void cookModel(string n, const J &o, string dir, J &record, string adapter) {
    auto source = n;
    bool ascii = ext(n) == ".usda" || (ext(n) == ".usd" && readFile(n).rfind("#usda", 0) == 0);
    auto adapt = [&]() {
        require(!adapter.empty() && fs::is_regular_file(adapter),
                "Select a native Assimp CLI with FBX/USD support in Editor Settings");
        source = dir + "converted.glb";
#ifdef _WIN32
        require(windows_command(
                    {adapter, "export", n, source, "-fglb2"}, [](const char *s, void *) { cerr << s << endl; },
                    nullptr),
                "Assimp failed");
#else
        auto pid = fork();
        if (pid == 0) {
            execl(adapter.c_str(), adapter.c_str(), "export", n.c_str(), source.c_str(), "-fglb2",
                  (char *)nullptr);
            _exit(127);
        }
        int status = 0;
        require(pid > 0 && waitpid(pid, &status, 0) == pid && status == 0, "Assimp conversion failed");
#endif
    };
    string embedded, bin;
    J doc;
    if (ascii) {
        try {
            doc = usdModel(readFile(source), embedded);
        } catch (const std::exception &) {
            if (adapter.empty()) throw;
            embedded.clear();
            adapt();
            doc = modelDocument(readFile(source), embedded);
        }
    } else {
        if (ext(n) != ".glb" && ext(n) != ".gltf") adapt();
        doc = modelDocument(readFile(source), embedded);
    }
    vector<size_t> offsets, sizes;
    for (auto &b : doc.at("buffers")) {
        auto data = b.contains("uri") ? modelBytes(n, b.at("uri")) : embedded;
        require(data.size() >= b.at("byteLength").get<size_t>(), "Short model buffer");
        pad(bin);
        offsets.push_back(bin.size());
        sizes.push_back(data.size());
        bin += data;
    }
    for (auto &v : doc.at("bufferViews")) {
        size_t id = v.at("buffer"), start = v.value("byteOffset", 0u);
        require(start <= sizes.at(id) && v.at("byteLength").get<size_t>() <= sizes.at(id) - start,
                "Invalid model view");
        v["byteOffset"] = offsets.at(id) + start;
        v["buffer"] = 0;
    }
    if (doc.contains("images"))
        for (auto &img : doc["images"]) {
            string bytes;
            if (img.contains("uri"))
                bytes = modelBytes(n, img.at("uri"));
            else {
                auto &v = doc.at("bufferViews").at(img.at("bufferView").get<size_t>());
                bytes = bin.substr(v.at("byteOffset"), v.at("byteLength"));
            }
            writeFile(dir + "image", bytes);
            convert({"texture", dir + "image", dir + "image.png", o["max_resolution"].dump(), "srgb", "0"});
            int view = viewFor(doc, bin, readFile(dir + "image.png"));
            img.erase("uri");
            img["bufferView"] = view;
            img["mimeType"] = "image/png";
            fs::remove(dir + "image");
            fs::remove(dir + "image.png");
        }
    auto emit = [&](string name, J reduction) {
        auto copy = doc;
        string data = bin;
        reduceModel(copy, data, dir, reduction, o);
        copy["buffers"] = J::array({J{{"byteLength", data.size()}}});
        auto json = copy.dump();
        pad(json, ' ');
        pad(data);
        require(data.size() + json.size() < 512ull * 1024 * 1024, "GLB too large");
        writeFile(dir + name + ".glb", "glTF" + word(2) + word(28 + json.size() + data.size()) +
                                           word(json.size()) + "JSON" + json + word(data.size()) +
                                           word(0x004e4942) + data);
        writeFile(dir + (name == "asset" ? "model" : name) + ".json",
                  convert({"model-info", dir + name + ".glb"}));
    };
    emit("asset", o.at("reduction"));
    record["main"] = "asset.glb";
    int i = 0;
    for (auto &lod : o.at("lods")) {
        auto name = "lod" + to_string(++i);
        emit(name, lod.at("reduction"));
        record["lods"]["." + name + ".glb"] = lod.at("distance");
    }
    if (source != n)
        fs::remove(source);
}
