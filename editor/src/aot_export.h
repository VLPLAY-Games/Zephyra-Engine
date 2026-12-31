#pragma once
#include <set>
#include <sstream>
#ifdef _WIN32
#include "windows_aot.h"
#include "native_windows_aot.h"
#endif

// The optional AOT kit belongs to a particular host, target and player ABI.
static std::string verify_aot(const fs::path &dir, const std::string &target) try {
    std::ifstream package_abi(dir/"package.abi");std::string package_version;
    if(!(package_abi>>package_version)||package_version!="3")return "Install a freshly rebuilt package ABI 3 SDK.";
#ifdef _WIN32
    if(target=="native" || target=="windows") return native_windows_kit_check(dir);
    return windows_kit_check(dir,target);
#else
    std::ifstream abi(dir/"script.abi");std::string script_abi;
    if(!(abi>>script_abi)||script_abi!="3")return "Install a rebuilt AOT kit with script ABI 3.";
    const bool nx = target == "switch";
    if (!nx && target != "windows")
        return "Select a cross target or use the native development build.";
    if (fs::is_symlink(dir) || !fs::is_regular_file(dir / "kit.manifest"))
        return "Missing AOT compiler kit for " + target + ". Install through Hub.";
    std::ifstream manifest(dir / "kit.manifest");
    std::string magic, host, platform, version, driver;
    int schema;
    if (!(manifest >> magic >> schema >> host >> platform >> version >> driver) || magic != "ZAOT" ||
        schema != 1 || host != "linux" || platform != target || version != (nx ? "15.2.0" : "13-posix") ||
        driver != (nx ? "bin/aarch64-none-elf-gcc" : "bin/x86_64-w64-mingw32-gcc-posix"))
        return "Incompatible compiler or ABI";
    std::set<std::string> needed = {driver, "include/zephyra/script.h", "libzephyra.a", "player.o"};
    std::string triple = nx ? "aarch64-none-elf" : "x86_64-w64-mingw32";
    std::string exec = (nx ? "libexec/gcc/" : "lib/gcc/") + triple + "/" + version + "/";
    std::set<std::string> programs = {driver, triple + "/bin/ld", triple + "/bin/as", exec + "cc1",
                                      exec + "collect2"};
    needed.insert(programs.begin(), programs.end());
    if (nx)
        needed.insert({"switch.specs", "switch.ld", "lib/libnx.a", "lib/libEGL.a"});
    else
        needed.insert("windows.o");
    std::string hash, name;
    while (manifest >> hash) {
        if (!(manifest >> name) || hash.size() != 64 || name.find("..") != std::string::npos ||
            fs::path(name).is_absolute())
            return "Invalid toolchain manifest";
        auto path = dir / name;
        auto issue = sdk_check(path, hash.c_str());
        if (!issue.empty())
            return issue;
        if (programs.count(name) && access(path.c_str(), X_OK))
            return "Missing executable permission: " + name;
        needed.erase(name);
    }
    if (!needed.empty())
        return "Missing compiler component: " + *needed.begin();
    if (fs::space(".").available < 128ull * 1024 * 1024)
        return "Free 128 MiB before linking.";
    return {};
#endif
} catch (const std::exception &e) {
    return e.what();
}

static bool compile_aot(const fs::path &dir, bool nx, const std::vector<std::string> &ids, LogFn log, void *user, const fs::path &renderer = {}, const std::string &target = {}, bool debug = false,bool xr = false) {
#ifdef _WIN32
    if(target=="native" || target=="windows") return native_windows_aot(dir,ids,debug,log,user,xr?fs::path{}:renderer,xr);
    return windows_aot(dir,nx,ids,log,user,xr?fs::path{}:renderer,xr);
#else
    const auto root = dir.generic_u8string();
    std::vector<std::string> command = {
        root + (nx ? "/bin/aarch64-none-elf-gcc" : "/bin/x86_64-w64-mingw32-gcc-posix"), "-std=c11", "-O2",
        "-DNDEBUG", "-I" + root + "/include"};
    if (nx)
        command.insert(command.end(),
                       {"-march=armv8-a+crc+crypto", "-mtune=cortex-a57", "-mtp=soft", "-ftls-model=local-exec",
                        "-D__SWITCH__", "-fPIE", "-specs=" + root + "/switch.specs", "-T", root + "/switch.ld",
                        "-L" + root + "/lib"});
    else
        command.insert(command.end(),
                       {"-static", "-mwindows", "-s", "-DZEPHYRA_EDITOR_DIAGNOSTICS", root + "/windows.o"});
    command.push_back("Build/generated/registry.c");
    for (auto &id : ids)
        command.push_back("Build/generated/" + id + ".c");
    if(xr){command.insert(command.end(),{root+(debug?"/player-xr-debug.o":"/player-xr.o"),"-Wl,--start-group",root+"/libzephyra_xr.a",root+"/libzephyra.a","-Wl,--end-group"});}
    else if (renderer.empty()) command.insert(command.end(), {root + "/player.o", root + "/libzephyra.a"});
    else {
        command.push_back((renderer/"player.o").generic_u8string());
        command.push_back("-Wl,--start-group");
        command.push_back((renderer/"lib/libzephyra.a").generic_u8string());
        command.push_back((renderer/"lib"/(renderer.filename() == "2D" ? "libzephyra_2d.a" : "libzephyra_3d.a")).generic_u8string());
        command.push_back("-Wl,--end-group");
    }
    if (nx)
        command.insert(command.end(), {"-lEGL", "-lglapi", "-ldrm_nouveau", "-lnx", "-lnx", "-lstdc++", "-lm",
                                       "-o", "Build/generated/game.elf"});
    else
        command.insert(command.end(), {"-lstdc++", "-lopengl32", "-lgdi32", "-luser32", "-lwinmm", "-limm32",
                                       "-lshell32", "-lole32", "-loleaut32", "-luuid", "-lcomdlg32", "-ladvapi32",
                                       "-o", "Build/generated/game.exe"});
    return run_command(command, log, user);
#endif
}
