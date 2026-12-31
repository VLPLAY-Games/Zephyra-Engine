#pragma once
static std::string native_windows_kit_check(const fs::path &dir) {
    std::ifstream in(dir/"kit.manifest");
    std::string header; std::getline(in,header);
    if(header != "ZAOT 4 windows native 0.13.0 zig.exe") return "Install the Windows native AOT kit in Hub.";
    std::set<std::string> required{"package.abi","script.abi","zig.exe","player.o","player-debug.o","libzephyra.a","libzephyra-debug.a","libzephyra-debug-2d.a","libzephyra-debug-3d.a","include/zephyra/script.h","sysroot/_mingw.h","target/crt2.o","target/libmingw32.a","target/libgcc.a","target/libstdc++.a"};
    std::set<std::string> seen;
    std::string hash,name;
    while(in>>hash) {
        if(!(in>>name) || hash.size()!=64 || name.empty() || name.find("..")!=std::string::npos || name.find_first_of(":\\")!=std::string::npos || name.front()=='/' || !seen.insert(name).second) return "Invalid native AOT manifest";
        if(name=="zig.exe" && hash!="2e44af5bbf7a72ef8cbdae370284687c95d65a19affa469d2ad0364d905b8e84") return "Restore pinned Zig 0.13.0.";
        auto issue=sdk_check(dir/fs::u8path(name),hash.c_str(),nullptr,512ull*1024*1024);
        if(!issue.empty()) return issue;
        required.erase(name);
    }
    if(in.bad() || !required.empty()) return "Incomplete Windows AOT compiler kit";
    std::ifstream abi(dir/"script.abi");std::string value;
    if(!(abi>>value)||value!="3")return "Install a rebuilt AOT kit with script ABI 3.";
    return {};
}
static bool native_windows_aot(const fs::path &dir, const std::vector<std::string> &ids, bool debug, LogFn log, void *user, const fs::path &renderer = {},bool xr = false) {
    auto root=fs::absolute(dir).generic_u8string()+"/";
    std::vector<std::string> names{"registry"}; names.insert(names.end(),ids.begin(),ids.end());
    std::vector<std::string> link{root+"zig.exe","lld-link","/lldmingw",debug?"/subsystem:console":"/subsystem:windows","/entry:mainCRTStartup","/alternatename:__image_base__=__ImageBase","/machine:x64","/opt:ref","/threads:4","/out:Build/generated/game.exe",root+"target/crt2.o",root+"target/crtbegin.o",root+"windows.o"};
    for(auto &name:names) {
        std::string base="Build/generated/"+name;
        std::vector<std::string> cc{root+"zig.exe","-cc1","-triple","x86_64-w64-windows-gnu","-emit-obj","-std=c11","-fms-extensions","-fgnuc-version=4.2.1",debug?"-O0":"-O2","-D_WIN32","-DWIN32","-DZEPHYRA_EDITOR_DIAGNOSTICS","-I",root+"include","-isystem",root+"lib/include","-isystem",root+"sysroot","-o",base+".o",base+".c"};
        if(!debug) cc.push_back("-DNDEBUG");
        if(!run_command(cc,log,user)) return false;
        link.push_back(base+".o");
    }
    if(renderer.empty()) {
        link.insert(link.end(),{root+(xr?(debug?"player-xr-debug.o":"player-xr.o"):(debug?"player-debug.o":"player.o")),root+(debug?"libzephyra-debug.a":"libzephyra.a")});
        if(debug) link.insert(link.end(),{root+"libzephyra-debug-2d.a",root+"libzephyra-debug-3d.a"});
    }
    else {
        auto profile=debug ? root+"debug-profiles/"+renderer.filename().string()+"/" : fs::absolute(renderer).generic_u8string()+"/";
        link.insert(link.end(),{profile+"player.o",profile+"lib/libzephyra.a",profile+"lib/"+(renderer.filename()=="2D"?"libzephyra_2d.a":"libzephyra_3d.a")});
    }
    if(xr)link.push_back(root+"libzephyra_xr.a");
    for(auto name:{"mingw32","stdc++","gcc","gcc_eh","mingwex","moldname","msvcrt","winpthread","opengl32","gdi32","user32","winmm","imm32","shell32","ole32","oleaut32","uuid","comdlg32","advapi32","kernel32","winspool"}) link.push_back(root+"target/lib"+name+".a");
    link.push_back(root+"target/crtend.o");
    if(debug) link.push_back("/debug:dwarf");
    return run_command(link,log,user);
}
