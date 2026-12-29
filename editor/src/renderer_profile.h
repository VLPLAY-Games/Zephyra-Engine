#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <algorithm>
#include <cctype>
#include <sstream>

struct RendererNeeds {
    bool flat = false, perspective = false, dynamic = false;
    void scan(const std::filesystem::path &assets) {
        namespace fs = std::filesystem;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(assets, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) { if (ec) dynamic = true; continue; }
            auto ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            if (ext != ".zscene" && ext != ".zactor" && ext != ".zprefab" && ext != ".zgraph") continue;
            std::ifstream in(it->path());
            if (!in) { dynamic = true; continue; }
            bool camera = false, three = false;
            auto flush = [&] {
                if (camera && !three) flat = true;
                if (three) perspective = true;
                camera = three = false;
            };
            std::string line;
            while (std::getline(in, line)) {
                const auto start = line.find_first_not_of(" \t\r");
                if (start == std::string::npos) continue;
                line.erase(0, start);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.find(" spawn_prefab ") != std::string::npos || line.find(" load_scene ") != std::string::npos || line.find(" scene_additive ") != std::string::npos) dynamic = true;
                if (line.rfind("entity ", 0) == 0 || line == "end") flush();
                else if (line.rfind("camera ", 0) == 0) camera = true;
                else if (line.rfind("cam3d ", 0) == 0) three = true;
                else if (line.rfind("sprite ", 0) == 0 || line.rfind("tilemap ", 0) == 0 || line.rfind("spriteskeleton ", 0) == 0 || line.rfind("spriteatlas ", 0) == 0) flat = true;
                else if (line.rfind("particlesx ", 0) == 0) {
                    std::istringstream values(line.substr(11));
                    int floor, count, mode; float height, bounce;
                    if (!(values >> floor >> height >> bounce >> count >> mode)) dynamic = true;
                    else if (mode) perspective = true;
                    else flat = true;
                }
                else if (line.rfind("mesh ", 0) == 0 || line.rfind("terrain ", 0) == 0) perspective = true;
            }
            flush();
            if (!in.eof()) dynamic = true;
        }
        if (ec) dynamic = true;
    }
    std::string profile(int mode) const {
        if (mode == 1) return perspective ? "" : "2D";
        if (mode == 2) return flat ? "" : "3D";
        if (mode == 3 || dynamic || flat == perspective) return "Mixed";
        return flat ? "2D" : "3D";
    }
};
