#pragma once
#include "stb_image_write.h"
#ifdef _WIN32
constexpr auto switch_host = "windows", nacp_binary = "nacptool.exe", nro_binary = "elf2nro.exe";
#else
constexpr auto switch_host = "linux", nacp_binary = "nacptool", nro_binary = "elf2nro";
#endif

static std::string switch_check(const fs::path &sdk) {
    std::ifstream package_abi(sdk/"package.abi");std::string package_version;
    if(!(package_abi>>package_version)||package_version!="3")return "Install a freshly rebuilt package ABI 3 SDK.";
    std::ifstream abi(sdk/"script.abi");std::string version_abi;
    if(!(abi>>version_abi)||version_abi!="3")return "Install a rebuilt Switch SDK with scene-script ABI 3.";
    std::ifstream input(sdk / "player.manifest");
    std::string schema, version, platform, profile;
    int format = 0;
    if (!(input >> schema >> format >> version >> platform >> profile) || schema != "ZSWITCH" || format != 1 ||
        version != ZEPHYRA_VERSION_STRING || platform != switch_host || profile != "Release")
        return "Missing or incompatible Switch 1 plugin. Install the matching host package in Hub.";
    for (const char *component : {"player.elf", nacp_binary, nro_binary}) {
        std::string name, digest;
        if (!(input >> name >> digest) || name != component || digest.size() != 64)
            return std::string("Invalid Switch manifest for ") + component;
        auto issue = sdk_check(sdk / name, digest.c_str());
        if (!issue.empty())
            return issue;
#ifndef _WIN32
        if (name != "player.elf" && access((sdk / name).c_str(), X_OK))
            return "Enable execute permission for " + name;
#endif
    }
    return {};
}

static bool switch_export(const fs::path &sdk, const std::string &exe, const ZProjectSettings &st, bool aot, LogFn log,
                          void *user) {
    std::error_code ec;
    const fs::path gen = "Build/generated", romfs = gen / "romfs";
    fs::create_directories(romfs, ec);
    auto data = st.pack_assets ? "data.zpak" : "Assets";
    if (!ec)
        fs::copy_file("Build/game.zproject", romfs / "game.zproject", ec);
    if (!ec)
        fs::copy(fs::path("Build") / data, romfs / data, fs::copy_options::recursive, ec);
    if(!ec && st.encrypt_package && st.ship_package_key)
        fs::copy_file("Build/data.zpak.key",romfs/"data.zpak.key",ec);
    if (!ec)
        copy_output(sdk / "third_party/switch-tools/COPYING", "Build/licenses/switch-tools.txt",
                    ec);
    if (ec) {
        log(("Cannot stage Switch RomFS: " + ec.message()).c_str(), user);
        return false;
    }
    const auto icon = st.icon[0] ? fs::u8path(st.icon) : fs::u8path(ed.exe_dir) / "assets/icons/zephyra-256.png";
    int w = 0, h = 0;
    auto pixels = z_image_load_rgba(icon.u8string().c_str(), &w, &h);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels)
            z_image_free(pixels);
        log("Choose a readable PNG or JPEG for the Switch game icon.", user);
        return false;
    }
    std::vector<unsigned char> rgb(256 * 256 * 3);
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            auto src = pixels + 4 * ((size_t(y) * h / 256) * w + size_t(x) * w / 256);
            for (int c = 0; c < 3; c++)
                rgb[(y * 256 + x) * 3 + c] = (src[c] * src[3] + 28 * (255 - src[3])) / 255;
        }
    z_image_free(pixels);
    if (!stbi_write_jpg("Build/generated/icon.jpg", 256, 256, 3, rgb.data(), 90)) {
        log("Failed to encode Switch icon.", user);
        return false;
    }
    if (!run_command({(sdk / nacp_binary).u8string(), "--create", st.product[0] ? st.product : exe,
                      st.company[0] ? st.company : "Independent", st.version, "Build/generated/game.nacp"},
                     log, user)) {
        log("nacptool failed to generate game metadata.", user);
        return false;
    }
    if (!run_command({(sdk / nro_binary).u8string(), (aot ? gen/"game.elf" : sdk/"player.elf").u8string(), "Build/generated/game.nro",
                      "--icon=Build/generated/icon.jpg", "--nacp=Build/generated/game.nacp",
                      "--romfsdir=Build/generated/romfs"},
                     log, user)) {
        log("elf2nro failed to package the game.", user);
        return false;
    }
    fs::rename(gen / "game.nro", fs::path("Build") / (exe + ".nro"), ec);
    if (ec) {
        log(("Cannot publish NRO: " + ec.message()).c_str(), user);
        return false;
    }
    return true;
}
