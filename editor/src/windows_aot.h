#pragma once
// Windows cross builds use Clang's C frontend and LLD from one pinned Zig distribution.
// Explicit sysroots keep target C headers and libraries independent of the host.
static std::string windows_kit_check(const fs::path &dir, const std::string &target) {
    std::ifstream abi(dir/"script.abi");std::string script_abi;
    if(!(abi>>script_abi)||script_abi!="3")return "Install a rebuilt Windows AOT kit with script ABI 3.";
    bool nx = target == "switch";
    if (!nx && target != "linux")
        return "Select Linux or Switch for cross compilation.";
    if (fs::is_symlink(dir) || fs::is_symlink(dir / "kit.manifest") || !fs::is_regular_file(dir / "kit.manifest"))
        return "Install the Windows AOT compiler kit in Hub.";
    std::ifstream in(dir / "kit.manifest");
    std::string header;
    std::getline(in, header);
    if (header != "ZAOT 2 windows " + target + " 0.13.0 zig.exe")
        return "AOT kit version or platform mismatch.";
    std::set<std::string> needed{"zig.exe",
                                 "libzephyra.a",
                                 "player.o",
                                 "include/zephyra/script.h",
                                 "lib/include/stddef.h",
                                 "target/crti.o",
                                 "target/crtn.o",
                                 "target/libgcc.a"};
    if (nx)
        needed.insert({"target/switch.ld", "target/libnx.a", "target/libEGL.a", "target/libstdc++.a",
                       "target/libc.a", "target/libm.a", "target/libsysbase.a", "target/libglapi.a",
                       "target/libdrm_nouveau.a", "target/crtbegin.o", "target/crtend.o", "sysroot/math.h"});
    else
        needed.insert({"target/Scrt1.o", "target/crtbeginS.o", "target/crtendS.o", "target/libstdc++.so.6",
                       "target/libgcc_s.so.1", "target/libGL.so.1", "target/libX11.so.6", "target/libm.so.6",
                       "target/libc.so.6", "sysroot/generic-glibc/math.h"});
    std::set<std::string> seen;
    std::string row;
    while (std::getline(in, row)) {
        if (row.size() < 66 || row[64] != ' ')
            return "Invalid kit manifest";
        auto name = row.substr(65);
        if (name.find("..") != std::string::npos || name.find_first_of(":\\") != std::string::npos ||
            name.front() == '/' || !seen.insert(name).second)
            return "Invalid kit component";
        if (name == "zig.exe" && row.compare(0, 64,
                "2e44af5bbf7a72ef8cbdae370284687c95d65a19affa469d2ad0364d905b8e84") != 0)
            return "Restore the Windows x64 Zig 0.13.0 compiler.";
        auto issue =
            sdk_check(dir / fs::u8path(name), row.substr(0, 64).c_str(), nullptr, 512ull * 1024 * 1024);
        if (!issue.empty())
            return issue;
        needed.erase(name);
    }
    if (in.bad())
        return "Could not read AOT kit manifest.";
    if (!needed.empty())
        return "Missing compiler component: " + *needed.begin();
    if (fs::space(".").available < 256ull * 1024 * 1024)
        return "Free 256 MiB before linking.";
    return {};
}
static bool windows_aot(const fs::path &dir, bool nx, const std::vector<std::string> &ids, LogFn log,
                        void *user, const fs::path &renderer = {},bool xr = false) {
    auto root = fs::absolute(dir).generic_u8string() + "/";
    auto target = root + "target/";
    auto zig = root + "zig.exe";
    std::vector<std::string> sources = {"registry"};
    sources.insert(sources.end(), ids.begin(), ids.end());
    std::vector<std::string> link = {zig,
                                     "ld.lld",
                                     "-pie",
                                     "--gc-sections",
                                     "-s",
                                     "-o",
                                     nx ? "Build/generated/game.elf" : "Build/generated/game.exe"};
    if (nx)
        link.insert(link.end(), {"-m", "aarch64elf", "--no-dynamic-linker", "--build-id=sha1", "-z", "now",
                                 "-T", target + "switch.ld", target + "crti.o", target + "crtbegin.o"});
    else
        link.insert(link.end(), {"-m", "elf_x86_64", "--dynamic-linker=/lib64/ld-linux-x86-64.so.2",
                                 target + "Scrt1.o", target + "crti.o", target + "crtbeginS.o"});
    for (auto &name : sources) {
        auto base = "Build/generated/" + name;
        std::vector<std::string> cc = {zig,
                                       "-cc1",
                                       "-triple",
                                       nx ? "aarch64-none-elf" : "x86_64-unknown-linux-gnu",
                                       "-emit-obj",
                                       "-std=c11",
                                       "-O2",
                                       "-DNDEBUG",
                                       "-mrelocation-model",
                                       "pic",
                                       "-pic-level",
                                       "2",
                                       "-I",
                                       root + "include",
                                       "-isystem",
                                       root + "lib/include"};
        if (nx)
            cc.insert(cc.end(), {"-D__SWITCH__", "-isystem", root + "sysroot"});
        else {
            cc.push_back("-DZEPHYRA_EDITOR_DIAGNOSTICS");
            for (auto sub : {"x86_64-linux-gnu", "generic-glibc", "x86-linux-any", "any-linux-any"})
                cc.insert(cc.end(), {"-isystem", root + "sysroot/" + sub});
        }
        cc.insert(cc.end(), {"-o", base + ".o", base + ".c"});
        if (!run_command(cc, log, user))
            return false;
        link.push_back(base + ".o");
    }
    if (renderer.empty()) link.insert(link.end(), {root + (xr?"player-xr.o":"player.o"), "--start-group", root + "libzephyra.a"});
    else {
        link.insert(link.end(), {(renderer/"player.o").generic_u8string(), "--start-group", (renderer/"lib/libzephyra.a").generic_u8string()});
        link.push_back((renderer/"lib"/(renderer.filename() == "2D" ? "libzephyra_2d.a" : "libzephyra_3d.a")).generic_u8string());
    }
    if(xr)link.push_back(root+"libzephyra_xr.a");
    if (nx)
        for (auto lib : {"EGL", "glapi", "drm_nouveau", "nx", "stdc++", "m", "c", "sysbase", "gcc"})
            link.push_back(target + "lib" + lib + ".a");
    else
        for (auto lib : {"libstdc++.so.6", "libX11.so.6", "libGL.so.1", "libgcc_s.so.1", "libgcc.a",
                         "libm.so.6", "libc.so.6"})
            link.push_back(target + lib);
    link.insert(link.end(), {"--end-group", target + (nx ? "crtend.o" : "crtendS.o"), target + "crtn.o"});
    return run_command(link, log, user);
}
