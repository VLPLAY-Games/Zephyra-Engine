// The coordinator and the standalone test CLI share the same native codecs.
int run_codec(int argc, char **argv);
static string convert(vector<string> cmd) {
    check();
    cmd.insert(cmd.begin(), "zephyra_assets");
    vector<char *> argv;
    for (auto &s : cmd)
        argv.push_back(s.data());
    ostringstream report;
    auto previous = cout.rdbuf(report.rdbuf());
    int status = run_codec(int(argv.size()), argv.data());
    cout.rdbuf(previous);
    require(!status, "Conversion failed: " + cmd.at(2));
    return report.str();
}
static J optionsFor(const J &m) {
    J o = {{"max_resolution", profile == "desktop"  ? 2048
                              : profile == "switch" ? 1024
                                                    : 512},
           {"normal_map", false},
           {"mipmaps", true},
           {"color_space", "srgb"},
           {"compression", "auto"},
           {"reduction", 0},
           {"lock_border", true},
           {"error", 0.01},
           {"lods", J::array()}};
    auto apply = [&](const J &values) {
        require(values.is_object(), "Expected import settings");
        for (auto &[k, v] : values.items()) {
            require(o.contains(k), "Unknown import setting: " + k);
            o[k] = v;
        }
    };
    apply(m.value("settings", J::object()));
    auto profiles = m.value("profiles", J::object());
    if (profiles.contains(profile))
        apply(profiles.at(profile));
    require(o["max_resolution"].is_number_integer() && o["max_resolution"] >= 1 && o["max_resolution"] <= 8192,
            "Invalid resolution");
    for (auto k : {"normal_map", "lock_border", "mipmaps"})
        require(o[k].is_boolean(), "Expected boolean");
    require(o["color_space"] == "linear" || o["color_space"] == "srgb", "Unsupported color space");
    require(o["compression"] == "auto" || o["compression"] == "png" || o["compression"] == "rgbe",
            "Unsupported compression");
    require(o["error"].is_number() && o["error"] >= 0 && o["error"] <= 1, "Invalid mesh error");
    auto reduction = [](const J &r) { require(r.is_number() && r >= 0 && r < 100, "Invalid mesh reduction"); };
    reduction(o["reduction"]);
    require(o["lods"].is_array() && o["lods"].size() <= 3, "Expected up to three LODs");
    require(m.at("type") == "model" || (o["lods"].empty() && o["reduction"] == 0), "LOD settings require a model");
    double prev = 0;
    for (auto &lod : o["lods"]) {
        reduction(lod.at("reduction"));
        double distance = lod.at("distance");
        require(distance > prev, "LOD distances must increase");
        prev = distance;
    }
    return o;
}
static void editSettings(vector<string> args, string patch) {
    require(args.size() > 1, "Select assets");
    Changes changes;
    for (size_t i = 1; i < args.size(); i++) {
        auto n = resolve(args[i]);
        auto m = meta.at(n);
        if (args[0] == "settings") {
            m["profiles"][profile].update(J::parse(patch));
            optionsFor(m);
            changes[n + ".zmeta"] = m.dump(2);
        } else {
            auto o = optionsFor(m);
            ostringstream out;
            out << "ZIMPORTINFO 1\n"
                << o["max_resolution"] << ' ' << (o["color_space"] == "linear") << ' ' << (o["normal_map"] == true)
                << ' ' << (o["mipmaps"] == true) << ' ' << o["reduction"] << ' ' << (o["lock_border"] == true)
                << ' ' << o["error"] << ' ' << o["lods"].size() << '\n';
            for (auto &lod : o["lods"])
                out << lod["reduction"] << ' ' << lod["distance"] << '\n';
            writeFile(library + "import-inspect.txt", out.str());
        }
    }
    if (!changes.empty())
        publish(move(changes));
}
static void sourcePreview(string path, string limit, string mode, bool apply) {
    auto dir = [](string n) { return library + "source-previews/" + meta.at(n).at("id").get<string>() + "/"; };
    if (!apply) {
        auto n = resolve(path);
        auto folder = dir(n);
        require(ext(n) == ".png", "Source replacement requires a PNG");
        fs::create_directories(folder);
        auto image = folder + "preview.png";
        auto before = digest(n);
        convert({"texture", n, image, limit, mode, "0"});
        writeFile(folder + "preview.json", J{{"asset", n}, {"before", before}, {"after", digest(image)}}.dump());
    } else {
        require(regex_match(path, regex("Library/source-previews/[0-9a-f]{32}/preview[.]json")),
                "Invalid receipt path");
        auto receipt = J::parse(readFile(path));
        auto n = resolve(receipt.at("asset"));
        auto folder = dir(n);
        require(path == folder + "preview.json" && ext(n) == ".png" && digest(n) == receipt.at("before"),
                "Source changed since preview");
        auto image = readFile(folder + "preview.png");
        require(hashData(image) == receipt.at("after") && image.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0,
                "Preview changed");
        require(!fs::is_symlink("SourceBackups"), "Invalid backup folder");
        writeFile("SourceBackups/" + meta.at(n).at("id").get<string>() + "/" + hashData(readFile(n)) + ".png", readFile(n));
        publish({{n, image}});
    }
}
static set<string> closure(const vector<string> &roots) {
    set<string> selected;
    auto todo = roots;
    while (!todo.empty()) {
        string n = resolve(todo.back());
        todo.pop_back();
        if (selected.insert(n).second)
            todo.insert(todo.end(), deps[n].begin(), deps[n].end());
    }
    return selected;
}
static void cook(const string &n, const J &o, const string &dir, J &record, string adapter) {
    auto e = ext(n);
    auto type = meta[n]["type"];
    string limit = o.at("max_resolution").dump();
    auto setMain = [&](string file) {
        record["main"] = file;
        return dir + file;
    };
    if (type == "texture") {
        string mode = o["normal_map"] == true ? "normal" : o.at("color_space").get<string>();
        if (e == ".hdr") {
            require(o["normal_map"] == false && o["compression"] != "png", "HDR requires RGBE");
            convert({"hdr", n, setMain("asset.hdr"), limit});
            fs::rename(dir + "asset.hdr.thumbnail.png", dir + "thumbnail.png");
        } else {
            require(o["compression"] != "rgbe", "RGBE requires HDR input");
            string source = n;
            if (e == ".ase" || e == ".aseprite") {
                convert({"aseprite", n, dir, limit, mode});
                source = dir + "frame0.png";
                record["extra"][".sheet.png"] = "sheet.png";
                record["extra"][".zanim"] = "clip.zanim";
            }
            auto out = setMain("asset.png");
            auto mips = o["mipmaps"] == true ? "1" : "0";
            writeFile(dir + "texture.json", convert({"texture", source, out, limit, mode, mips}));
            convert({"texture", out, dir + "thumbnail.png", "128", mode, "0"});
            string line, side;
            ifstream legacy(n + ".zimport");
            while (getline(legacy, line))
                if (line.rfind("mipmaps ", 0))
                    side += line + "\n";
            writeFile(dir + "texture.zimport", side + "mipmaps " + mips + "\n");
            record["extra"][".zimport"] = "texture.zimport";
            for (auto &p : fs::directory_iterator(dir)) {
                auto name = p.path().filename().string();
                if (name.rfind("asset.png.mip", 0) == 0)
                    record["extra"][name.substr(9)] = name;
            }
        }
        record["extra"][".thumbnail.png"] = "thumbnail.png";
    } else if (e == ".flac")
        convert({"flac", n, setMain("asset.wav")});
    else if (e == ".obj") {
        auto mesh = [&](string file, J red) {
            auto report=convert({"mesh", n, file, red.dump(), o["lock_border"] == true ? "1" : "0", o["error"].dump()});
            writeFile(dir + (file == dir+"asset.obj" ? "mesh" : fs::path(file).stem().string()) + ".json", report);
        };
        mesh(setMain("asset.obj"), o["reduction"]);
        int i = 0;
        for (auto &lod : o.at("lods")) {
            string suffix = ".lod" + to_string(++i) + ".obj";
            mesh(dir + suffix.substr(1), lod.at("reduction"));
            record["lods"][suffix] = lod.at("distance");
        }
    } else if (type == "model") {
        cookModel(n, o, dir, record, adapter);
    }
}
static void nativeImport(const fs::path &destination, const vector<string> &roots, bool force, string adapter) {
    const bool exporting = !destination.empty();
    auto db = library + "native-" + profile + ".json";
    J index;
    if (exporting) {
        require(fs::weakly_canonical(fs::absolute(destination)) == fs::canonical(".") / "Build/generated/cooked",
                "Expected export to Build/generated/cooked");
        index = J::parse(readFile(db));
        require(index.at("snapshot") == J(snapshot), "Assets changed. Import again.");
    } else
        index = {{"snapshot", snapshot}, {"records", J::object()}};
    auto selected = closure(roots);
    J adapter_identity;
    if (!adapter.empty() && !exporting) {
        require(fs::is_regular_file(adapter), "Missing native model converter: " + adapter);
        auto resolved_adapter = fs::canonical(adapter).generic_string();
        adapter_identity = {{"path", resolved_adapter}, {"sha256", digest(resolved_adapter)}};
    }
    ostringstream rows;
    rows << "ZASSETS 1\n";
    int count = 0;
    for (auto &[n, m] : meta) {
        check();
        if (!roots.empty() && !selected.count(n))
            continue;
        J &record = index["records"][n];
        if (!exporting) {
            auto o = optionsFor(m);
            J key = {"native-v3", profile, n, o, adapter_identity};
            for (auto &dep : closure({n}))
                key.push_back({dep, snapshot.at(dep)});
            auto hash = hashData(key.dump());
            auto pointer = library + "native-cache/" + hash + ".json";
            if (!force && fs::exists(pointer)) {
                auto cached = J::parse(readFile(pointer));
                auto id = cached.at("artifact").get<string>();
                if (validId(id)) {
                    bool valid = true;
                    for (auto &[file, sum] : cached.at("hashes").items())
                        if (fs::path(file).filename() != file ||
                            digest(library + "artifacts/" + id + "/" + file) != sum)
                            valid = false;
                    if (valid)
                        record = cached;
                }
            }
            if (record.is_null()) {
                string id = uuid(), dir = library + "artifacts/" + id + "/";
                record = {{"artifact", id},
                          {"main", ""},
                          {"extra", J::object()},
                          {"lods", J::object()},
                          {"hashes", J::object()}};
                fs::create_directories(dir);
                try {
                    cook(n, o, dir, record, adapter);
                    for (auto &p : fs::directory_iterator(dir))
                        if (p.is_regular_file())
                            record["hashes"][p.path().filename().string()] = digest(p.path().string());
                    writeFile(pointer, record.dump());
                } catch (...) {
                    fs::remove_all(dir);
                    throw;
                }
            }
        }
        auto id = record.at("artifact").get<string>();
        require(validId(id), "Invalid artifact");
        string dir = library + "artifacts/" + id + "/";
        auto deliver = [&](string path, string file) {
            require(asset(path) == path, "Invalid output path");
            string from = n;
            if (!file.empty()) {
                require(fs::path(file).filename() == file && file != ".." && file != ".", "Invalid cache file");
                from = dir + file;
                if (exporting)
                    require(digest(from) == record.at("hashes").at(file), "Cache mismatch: " + n);
            }
            if (!exporting)
                return from;
            fs::create_directories((destination / path).parent_path());
            fs::copy_file(from, destination / path);
            return path;
        };
        auto main = record.at("main").get<string>();
        auto output = main == "asset.glb" && ext(n) != ".glb" && ext(n) != ".gltf" ? n + ".glb" : n;
        rows << m.at("type").get<string>() << ' ' << m.at("id").get<string>() << ' ' << quoted(n) << ' '
             << quoted(deliver(output, main)) << ' ' << record.at("lods").size();
        ++count;
        for (auto &[suffix, distance] : record.at("lods").items())
            rows << ' ' << distance << ' ' << quoted(deliver(n + suffix, suffix.substr(1)));
        rows << '\n';
        for (auto &[suffix, file] : record.at("extra").items()) {
            if (exporting && suffix == ".thumbnail.png")
                continue;
            auto kind = suffix == ".zimport" ? "data" : suffix == ".zanim" ? "animation" : "texture";
            rows << kind << ' ' << hashData(m.at("id").get<string>() + suffix).substr(0, 32) << ' '
                 << quoted(n + suffix) << ' ' << quoted(deliver(n + suffix, file)) << " 0\n";
            ++count;
        }
        if(exporting && fs::exists(n+".zaudio"))fs::copy_file(n+".zaudio",destination/(n+".zaudio"));
        if (exporting && fs::exists(n + ".zimport") && !record["extra"].contains(".zimport"))
            fs::copy_file(n + ".zimport", destination / (n + ".zimport"));
    }
    require(count <= 16384, "Runtime asset limit exceeded");
    check();
    if (!exporting)
        writeFile(db, index.dump());
    writeFile(destination / "Assets/.zassets", rows.str());
}
