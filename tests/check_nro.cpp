#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
namespace fs = std::filesystem;

static std::string read_file(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(stream), {}};
}

static uint64_t little(std::string_view data, size_t pos, size_t length) {
    uint64_t result = 0;
    while (length) result = result * 256 + static_cast<unsigned char>(data.at(pos + --length));
    return result;
}

int main(int argc, char **argv) try {
    if (argc != 2 && argc != 3) throw std::runtime_error("Usage: check_nro <demo.nro> [staged-romfs]");
    const fs::path expected = argc == 3 ? argv[2] : DEMO_FIXTURE;
    if (!fs::is_regular_file(expected / "game.zproject") ||
        (!fs::is_regular_file(expected / "Assets/Scenes/Main.zscene") && !fs::is_regular_file(expected / "data.zpak")))
        throw std::runtime_error("Missing demo project or assets");
    auto file = read_file(argv[1]);
    if (file.substr(16, 4) != "NRO0") throw std::runtime_error("Missing NRO0");
    auto assets = std::string_view(file).substr(little(file, 24, 4));
    if (assets.substr(0, 4) != "ASET") throw std::runtime_error("Missing ASET");
    uint64_t end = 56;
    std::string_view sections[3];
    for (int i = 0; i < 3; ++i) {
        auto offset = little(assets, 8 + i * 16, 8);
        auto size = little(assets, 16 + i * 16, 8);
        if (offset < end || !size || offset > assets.size() || size > assets.size() - offset)
            throw std::runtime_error("Invalid asset extent");
        sections[i] = assets.substr(offset, size);
        end = offset + size;
    }
    if (sections[0].substr(0, 2) != "\xff\xd8" || sections[1].size() != 0x4000 ||
        sections[1].substr(0, 12) != std::string_view("ZephyraDemo\0", 12))
        throw std::runtime_error("Invalid demo metadata");
    for (const auto &entry : fs::recursive_directory_iterator(expected)) {
        if (!entry.is_regular_file()) continue;
        if (sections[2].find(entry.path().filename().string()) == std::string_view::npos ||
            sections[2].find(read_file(entry.path())) == std::string_view::npos)
            throw std::runtime_error("Missing or stale " + entry.path().string());
    }
    std::cout << "Verified demo (" << file.size() << " bytes)\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
