#include "editor.h"
#include "player_plugins.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "sdk_check.h"
#include <fstream>
#include <random>
#include <vector>

namespace fs = std::filesystem;
namespace {
const char *player(const std::string &target) {
    return target == "windows" ? "zephyra_player.exe" : "zephyra_player";
}
std::vector<fs::path> files(const std::string &target) {
    return {player(target), "player.manifest", "script.abi", "package.abi", "LICENSE", "third_party/monocypher/LICENCE.md", "third_party/recast/License.txt",
            "third_party/harfbuzz/COPYING", "third_party/sheenbidi/LICENSE", "third_party/unibreak/LICENCE"};
}
bool local_file(const fs::path &root, const fs::path &relative) {
    auto current = root;
    for (auto &part : relative) {
        current /= part;
        if (fs::is_symlink(current)) return false;
    }
    return fs::is_regular_file(current) && fs::file_size(current) <= 128ull * 1024 * 1024;
}
}

std::string verify_player_package(const fs::path &folder, const std::string &target, const std::string &expected_profile) try {
    if (target != "windows" && target != "linux") return "Unsupported desktop target";
    if (!fs::is_directory(folder) || fs::is_symlink(folder)) return "Missing SDK folder: " + folder.u8string();
    for (auto &file : files(target))
        if (!local_file(folder, file)) return "Missing or invalid component: " + file.generic_u8string();
    if (fs::file_size(folder/"player.manifest") > 1024) return "Invalid player manifest size";
    std::ifstream manifest(folder/"player.manifest");
    std::string magic, schema, engine, platform, arch, profile, digest, extra;
    if (!(manifest >> magic >> schema >> engine >> platform >> arch >> profile >> digest) ||
        magic != "ZPLAYER" || schema != "1" || engine != ZEPHYRA_VERSION_STRING ||
        platform != target || arch != "x64" || profile != expected_profile ||
        digest.size() != 64 || manifest >> extra)
        return "Expected a " + target + " x64 " + expected_profile + " package for Zephyra " ZEPHYRA_VERSION_STRING;
    std::ifstream package_abi(folder/"package.abi");std::string package_version;
    if(!(package_abi>>package_version)||package_version!="3")return "Incompatible package ABI; install a freshly rebuilt runtime SDK.";
    std::ifstream script_abi(folder/"script.abi");
    std::string script_version,script_extra;
    if(!(script_abi>>script_version)||script_version!="3"||script_abi>>script_extra)return "Incompatible script ABI; install a freshly rebuilt runtime SDK.";
    auto issue = sdk_check(folder/player(target), digest.c_str());
    if (!issue.empty()) return issue;
    if (expected_profile == "Release" && fs::exists(folder/"debug")) {
        issue = verify_player_package(folder/"debug",target,"Debug");
        if (!issue.empty()) return "Debug: " + issue;
    }
    if (fs::exists(folder / "profiles")) {
        if (fs::is_symlink(folder / "profiles")) return "Linked renderer profiles are not supported";
        for (auto &entry : fs::directory_iterator(folder / "profiles")) {
            const auto dimension = entry.path().filename().string();
            if ((dimension != "2D" && dimension != "3D") || !entry.is_directory() || fs::is_symlink(entry.path()) || fs::exists(entry.path()/"profiles")) return "Invalid renderer profile folder";
            if (!local_file(entry.path(), "renderer.profile")) return "Missing renderer profile descriptor";
            std::ifstream descriptor(entry.path()/"renderer.profile");
            std::string tag, version, selected, extra;
            if (!(descriptor >> tag >> version >> selected) || tag != "ZRENDERER" || version != "1" || selected != dimension || descriptor >> extra) return "Invalid renderer profile descriptor";
            issue = verify_player_package(entry.path(), target);
            if (!issue.empty()) return dimension + ": " + issue;
            for (auto &file : fs::recursive_directory_iterator(entry.path())) {
                if (fs::is_symlink(file.path())) return "Linked renderer component";
                if (file.is_regular_file() && !local_file(folder, fs::relative(file.path(), folder))) return "Invalid renderer component";
            }
        }
    }
    return {};
} catch (const std::exception &e) { return e.what(); }

std::string install_player_package(const fs::path &source, const fs::path &sdk, const std::string &target) try {
    auto issue = verify_player_package(source, target);
    if (!issue.empty()) return issue;
    if (fs::is_symlink(sdk)) return "SDK location must be a local directory";
    fs::create_directories(sdk);
    auto dest = sdk/target;
    if (fs::is_symlink(dest)) return "Cannot replace linked SDK folder";
    if (fs::exists(dest) && !fs::is_regular_file(dest/"player.manifest"))
        return "Existing folder is not a player package. No changes made.";
    auto package_files = files(target);
    if (fs::exists(source/"debug"))
        for (auto &entry : fs::recursive_directory_iterator(source/"debug"))
            if (entry.is_regular_file()) package_files.push_back(fs::relative(entry.path(), source));
    if (fs::exists(source/"profiles"))
        for (auto &entry : fs::recursive_directory_iterator(source/"profiles"))
            if (entry.is_regular_file()) package_files.push_back(fs::relative(entry.path(), source));
    uintmax_t needed = 1024*1024;
    for (auto &name : package_files) needed += fs::file_size(source/name);
    if (fs::space(sdk).available < needed) return "Insufficient disk space for staging the player";
    const auto id = std::to_string(std::random_device{}());
    auto stage = sdk/(".install-"+id);
    auto backup = sdk/(target+".previous-"+id);
    if (!fs::create_directory(stage)) return "Cannot create staging folder";
    struct Temp {
        fs::path path;
        ~Temp() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{stage};
    for (auto &name : package_files) {
        fs::create_directories((stage/name).parent_path());
        fs::copy_file(source/name, stage/name);
    }
    issue = verify_player_package(stage, target);
    if (!issue.empty()) return issue;
    bool replace = fs::exists(dest);
    if (replace) fs::rename(dest, backup);
    std::error_code ec;
    fs::rename(stage, dest, ec);
    if (ec) {
        if (replace) fs::rename(backup, dest);
        return "Installation failed: " + ec.message();
    }
    return {};
} catch (const std::exception &e) { return e.what(); }

void player_plugins_panel() {
#ifdef _WIN32
    const std::string target = "linux";
#else
    const std::string target = "windows";
#endif
    auto sdk = fs::u8path(ed.exe_dir)/"sdk";
    static char path[1024]{};
    static std::string status;
    ImGui::Text(ed_text("Cross-%s x64"), target == "linux" ? "Linux" : "Windows");
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.95f,0.73f,0.32f,1), "Beta");
    ImGui::TextWrapped(ed_text("%s"),ed_text("Release player with interpreted graphs. Select an extracted package from a trusted source."));
    ImGui::TextDisabled(ed_text("%s%s / Release"),ed_text("Engine "),ZEPHYRA_VERSION_STRING);
    std::error_code ec;
    bool installed = fs::exists(sdk/target/"player.manifest", ec);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##plugin", ed_text("Folder containing player.manifest"), path, sizeof path);
    ImGui::BeginDisabled(!*path || ed.build_running);
    if (ImGui::Button(ed_label(installed ? "Reinstall" : "Install"))) {
        status = install_player_package(fs::u8path(path), sdk, target);
        if (status.empty()) status = "Installed and verified";
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Verify installed files"))) {
        status = verify_player_package(sdk/target, target);
        if (status.empty()) status = "Installed files verified";
    }
    if (installed) {
        ImGui::TextWrapped(ed_text("Installed in %s"), (sdk/target).u8string().c_str());
        if (ImGui::TreeNode(ed_label("Restore previous version"))) {
            for (fs::directory_iterator it(sdk,ec), end; !ec && it != end; it.increment(ec)) {
                auto name = it->path().filename().string();
                if (name.find(target+".previous-") != 0) continue;
                if (ImGui::Button(name.c_str())) {
                    status = install_player_package(it->path(), sdk, target);
                    if (status.empty()) status = "Previous version restored";
                    break;
                }
            }
            ImGui::TreePop();
        }
    }
    ImGui::TextWrapped(ed_text("%s"), ed_text(status.c_str()));
    ImGui::Separator();
    ImGui::TextUnformatted(ed_text("Switch 1 .nro"));
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.95f,0.73f,0.32f,1), "Beta");
    const bool switch_installed = fs::is_regular_file(sdk/"switch"/"player.elf") && fs::is_regular_file(sdk/"switch"/"player.manifest");
    ImGui::Text(ed_text("Status: %s"), ed_text(switch_installed ? "Installed" : "Not installed"));
    if (switch_installed) ImGui::TextWrapped(ed_text("Installed in %s"), (sdk/"switch").u8string().c_str());
    ImGui::TextWrapped(ed_text("%s"),ed_text("Install the Switch export plugin for this host in Zephyra Hub. The prebuilt player does not require an AOT compiler kit."));
}
