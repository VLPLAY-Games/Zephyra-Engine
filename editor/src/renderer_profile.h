#pragma once
#include <filesystem>
#include <fstream>
#include <string>

struct RendererNeeds {
    bool flat = false, perspective = false, dynamic = false;
    void scan(const std::filesystem::path &assets) {
        namespace fs = std::filesystem;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(assets, ec), end; !ec && it != end; it.increment(ec)) {
            auto ext = it->path().extension();
            if (ext != ".zscene" && ext != ".zactor" && ext != ".zprefab") continue;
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
                if (line.rfind("entity ", 0) == 0 || line == "end") flush();
                else if (line.rfind("camera ", 0) == 0) camera = true;
                else if (line.rfind("cam3d ", 0) == 0) three = true;
                else if (line.rfind("sprite ", 0) == 0 || line.rfind("tilemap ", 0) == 0) flat = true;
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
