#include "zephyra/diagnostics.h"
#include "zephyra/render3d.h"
#include "zephyra/runtime_settings.h"
#include "zephyra/profiler.h"
#include <sstream>
#include <string>
#include <iomanip>
#include <cmath>
namespace {
struct Command {
    const char *name, *help;
};
const Command commands[] = {{"help", "List commands"},
                            {"vsync", "vsync on|off|1|0 (host swap chain)"},
                            {"clear", "Clear console output, keep command history"},
                            {"stat", "stat fps|render|memory|cpu|gpu|all|off"},
                            {"stat fps", "Toggle FPS and frame time"},
                            {"stat render", "Toggle submitted draws and triangles"},
                            {"stat memory", "Toggle tracked CPU memory"},
                            {"stat cpu", "Toggle CPU profiler work-frame wall time"},
                            {"stat gpu", "Toggle asynchronous GPU pass timestamps (when supported)"},
                            {"stat all", "Show all counters"},
                            {"stat off", "Hide counters"},
                            {"stats", "FPS is shown by host; entities, draw calls, CPU memory"},
                            {"entities", "List live entities"},
                            {"render.get", "render.get <key>"},
                            {"render.keys", "List graphics keys (also available to Get/Set Render Setting nodes)"},
                            {"render.set", "render.set <key> <number>"},
                            {"pause", "Pause runtime simulation (host)"},
                            {"resume", "Resume runtime simulation (host)"},
                            {"get", "get <entity name> <variable>"},
                            {"set", "set <entity name> <variable> <number>"}};
}
int z_command_count() { return (int)(sizeof commands / sizeof commands[0]); }
const char *z_command_name(int i) { return i >= 0 && i < z_command_count() ? commands[i].name : ""; }
const char *z_command_help(int i) { return i >= 0 && i < z_command_count() ? commands[i].help : ""; }
int z_command_suggest(const char *input,int *indices,int capacity,bool *arguments) {
    if (arguments) *arguments=false;
    if (!indices || capacity<=0) return 0;
    std::string text=input?input:"";
    auto first=text.find_first_not_of(" \t");
    if(first==std::string::npos)return 0;
    text.erase(0,first);
    for(char &c:text)if(c>='A'&&c<='Z')c+='a'-'A';
    int count=0,selected=-1; size_t longest=0;
    for(int i=0;i<z_command_count();++i) {
        std::string name=z_command_name(i);
        if(name.rfind(text,0)==0 && count<capacity)indices[count++]=i;
        if(text.size()>name.size() && name.size()>longest && text.compare(0,name.size(),name)==0 &&
           (text[name.size()]==' '||text[name.size()]=='\t')) {selected=i;longest=name.size();}
    }
    if(!count && selected>=0){indices[count++]=selected;if(arguments)*arguments=true;}
    return count;
}
bool z_command_execute(ZCommandContext *c, const char *line, char *out, size_t cap) {
    if (!c || !line || !out || !cap)
        return false;
    std::istringstream in(line);
    std::string cmd, key;
    in >> cmd;
    auto fold = [](std::string &s) { for (char &v : s) if (v >= 'A' && v <= 'Z') v += 'a' - 'A'; };
    fold(cmd);
    std::ostringstream result;
    bool ok = true;
    auto finished = [&]() { in >> std::ws; return in.eof(); };
    c->clear_log = false;
    c->vsync_change = false;
    if (cmd == "vsync") {
        in >> key; fold(key);
        ok = finished() && (key == "on" || key == "off" || key == "1" || key == "0");
        if (ok) { c->vsync_change = true; c->vsync = key == "on" || key == "1"; result << "VSync " << (c->vsync ? "on" : "off"); }
    } else if (cmd == "clear") {
        ok = !(in >> key);
        c->clear_log = ok;
    } else if (cmd == "stat") {
        unsigned previous=c->stats;
        std::string extra;
        in >> key; fold(key);
        if (in >> extra) ok = false;
        else if (key == "fps") c->stats ^= Z_STAT_FPS;
        else if (key == "render") c->stats ^= Z_STAT_RENDER;
        else if (key == "memory") c->stats ^= Z_STAT_MEMORY;
        else if (key == "cpu") c->stats ^= Z_STAT_CPU;
        else if (key == "gpu") c->stats ^= Z_STAT_GPU;
        else if (key == "off") c->stats = 0;
        else if (key == "all") c->stats = Z_STAT_ALL;
        else if (key.empty()) c->stats = c->stats ? 0 : Z_STAT_ALL;
        else ok = false;
        if(ok) {
            if((previous^c->stats)&Z_STAT_CPU)z_prof_set_enabled((c->stats&Z_STAT_CPU)!=0);
            if((previous^c->stats)&Z_STAT_GPU)z_debug_capture((c->stats&Z_STAT_GPU)!=0,false);
            result << (c->stats ? "Statistics enabled" : "Statistics hidden");
        }
    } else if(cmd=="render.keys") {
        ok=finished();
        if(ok)for(int i=0;i<z_runtime_render_key_count();++i)result<<z_runtime_render_key(i)<<'\n';
    } else if (cmd == "help") {
        if(!finished()){snprintf(out,cap,"Usage: help");return false;}
        for (auto &v : commands)
            result << v.name << " : " << v.help << '\n';
    } else if (cmd == "stats") {
        if (!finished()) { snprintf(out, cap, "Usage: stats"); return false; }
        auto m = z_memory_snapshot();

#ifndef ZEPHYRA_NO_3D_RENDERER
    auto r = z_render3d_stats();
#else
    ZRender3DStats r{};
#endif
        result << "Entities " << (c->scene ? c->scene->count : 0) << "; mesh draws " << r.mesh_draw_calls
               << "; live CPU bytes " << m.live_bytes;
    } else if (cmd == "entities") {
        if (!finished()) { snprintf(out, cap, "Usage: entities"); return false; }
        if (c->scene)
            for (int i = 0; i < c->scene->count; i++)
                if (c->scene->slots[i].alive)
                    result << c->scene->slots[i].name << '\n';
    } else if (cmd == "render.get" || cmd == "render.set") {
        in >> key;
        fold(key);
        float v = 0;
        if (!c->scene || key.empty())
            ok = false;
        else if (cmd == "render.get" && !finished()) ok = false;
        else if (cmd == "render.get") {
            float value=z_runtime_render_get(c->scene,key.c_str(),NAN);
            if(!std::isfinite(value))ok=false;else result<<value;
        }
        else if (!(in >> v) || !isfinite(v) || !finished() || !z_runtime_render_set(c->scene, key.c_str(), v))
            ok = false;
    } else if (cmd == "get" || cmd == "set") {
        std::string name;
        in >> std::quoted(name) >> std::quoted(key);
        auto e = c->scene ? z_scene_find_name(c->scene, name.c_str()) : 0;
        auto *d = c->scene ? z_entity_get(c->scene, e) : nullptr;
        int index = -1;
        if (d)
            for (int i = 0; i < d->script.value_count; i++)
                if (key == d->script.value_names[i])
                    index = i;
        if (index < 0)
            ok = false;
        else if (cmd == "get" && !finished()) ok = false;
        else if (cmd == "get") {
            auto &v = d->script.values[index];
            result << z_value_type_name(v.type) << " "
                   << (v.type == Z_VALUE_STRING ? v.text[0] : std::to_string(v.number[0]));
        } else {
            float value;
            if (!(in >> value) || !isfinite(value) || !finished())
                ok = false;
            else {
                ZGraphCtx ctx{};
                ctx.script = &d->script;
                z_sapi_var_set(&ctx, index, value);
            }
        }
    } else if (cmd == "pause" || cmd == "resume") {
        ok = finished();
        if (ok) result << "Host command: " << cmd;
    } else
        ok = false;
    if (!ok)
        result << "Unknown command or invalid arguments. Type help.";
    snprintf(out, cap, "%s", result.str().c_str());
    return ok;
}
