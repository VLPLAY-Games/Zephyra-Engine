#include "editor.h"
#include "player_plugins.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <random>
Editor ed;
EditorPreferences editor_preferences;
namespace fs = std::filesystem;
static void write(const fs::path &p, const std::string &s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
static void seed(const fs::path &p) {
#ifdef _WIN32
    const char *target = "windows", *player = "zephyra_player.exe";
#else
    const char *target = "linux", *player = "zephyra_player";
#endif
    write(p/player, "abc");
    write(p/"script.abi","3\n");write(p/"package.abi","3\n");
    write(p/"player.manifest", std::string("ZPLAYER 1 ") + ZEPHYRA_VERSION_STRING + " " + target + " x64 Release ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n");
    for (auto file : {"LICENSE", "third_party/monocypher/LICENCE.md", "third_party/recast/License.txt", "third_party/harfbuzz/COPYING", "third_party/sheenbidi/LICENSE", "third_party/unibreak/LICENCE"}) write(p/file, "license");
}
int main() {
#ifdef _WIN32
    const char *target = "windows", *player = "zephyra_player.exe";
#else
    const char *target = "linux", *player = "zephyra_player";
#endif
    const auto root = fs::temp_directory_path()/("zephyra-profiles-" + std::to_string(std::random_device{}()));
    assert(fs::create_directory(root));
    struct Cleanup { fs::path p; ~Cleanup(){ std::error_code ec; fs::remove_all(p,ec); } } cleanup{root};
    const auto source = root/"source", sdk = root/"sdk";
    seed(source);
    for (auto dimension : {"2D", "3D"}) {
        auto p = source/"profiles"/dimension; seed(p);
        write(p/"renderer.profile", std::string("ZRENDERER 1 ") + dimension + "\n");
        write(p/"lib/libzephyra.a", "archive");
        write(p/"include/zephyra/scene.h", "header");
    }
    seed(source/"debug");
    write(source/"debug/player.manifest",std::string("ZPLAYER 1 ")+ZEPHYRA_VERSION_STRING+" "+target+" x64 Debug ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n");
    assert(verify_player_package(source/"debug",target,"Debug").empty());
    assert(!verify_player_package(source/"debug",target).empty());
    assert(verify_player_package(source, target).empty());
    assert(install_player_package(source, sdk, target).empty());
    assert(fs::exists(sdk/target/"debug"/player));
    assert(fs::exists(sdk/target/"profiles/2D/lib/libzephyra.a"));
    assert(fs::exists(sdk/target/"profiles/3D/include/zephyra/scene.h"));
    write(source/"profiles/2D"/player, "bad");
    assert(!verify_player_package(source, target).empty());
    assert(!install_player_package(source, sdk, target).empty());
    assert(verify_player_package(sdk/target, target).empty());
    write(source/"profiles/2D"/player, "abc");
    write(source/"profiles/2D/renderer.profile", "ZRENDERER 1 3D\n");
    assert(!verify_player_package(source, target).empty());
    write(source/"profiles/2D/renderer.profile", "ZRENDERER 1 2D\n");
    fs::remove(source/"profiles/2D/third_party/harfbuzz/COPYING");
    assert(!verify_player_package(source, target).empty());
    seed(source/"profiles/2D");
    std::error_code ec;
    fs::create_symlink(source/"LICENSE", source/"profiles/2D/link", ec);
    if (!ec) { assert(!verify_player_package(source,target).empty()); fs::remove(source/"profiles/2D/link"); }
    assert(verify_player_package(source,target).empty());
}
