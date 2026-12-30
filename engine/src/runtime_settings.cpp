#include "zephyra/runtime_settings.h"
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <set>
namespace fs = std::filesystem;
namespace {
const char *render_keys[]={"exposure","aa","msaa_samples","taa_weight","shadows","shadow_resolution","shadow_distance",
 "environment_intensity","draw_distance","ssao","ssao_strength","ssao_radius","dof","focus_distance","focus_range","aperture",
 "fog","fog_density","fog_height","fog_falloff","fog_distance","fog_anisotropy","ssr","ssr_strength","ssr_distance","ssr_thickness",
 "motion_blur","shutter","max_blur_pixels","lut_strength","bloom","sky","transparent","depth_prepass","instancing","static_batching","tone_mapping","batch_limit","fog_color_r","fog_color_g","fog_color_b"};
bool effective_pipeline(const ZScene *scene,ZRenderPipelineSettings &policy) {
    policy=scene->render_settings;
    return !scene->render_pipeline[0]||z_render_pipeline_load(&policy,scene->render_pipeline);
}
fs::path roots[2];
bool bounded(bool user, const char *name, fs::path &out) {
    if (!name || !*name || roots[user].empty())
        return false;
    fs::path rel(name);
    if (rel.is_absolute() || rel.has_root_name())
        return false;
    for (auto &p : rel)
        if (p == "..")
            return false;
    std::error_code ec;
    out = fs::weakly_canonical(roots[user] / rel, ec);
    if (ec)
        return false;
    auto a = roots[user].begin(), b = out.begin();
    for (; a != roots[user].end(); ++a, ++b)
        if (b == out.end() || *a != *b)
            return false;
    return out != roots[user];
}
float *field(ZRenderPipelineSettings &s, const char *k) {
    if (!strcmp(k, "exposure"))
        return &s.exposure;
    if (!strcmp(k, "focus_distance"))
        return &s.post.focus_distance;
    if (!strcmp(k, "focus_range"))
        return &s.post.focus_range;
    if (!strcmp(k, "aperture"))
        return &s.post.aperture;
    if (!strcmp(k, "fog_density"))
        return &s.post.fog_density;
    if (!strcmp(k, "lut_strength"))
        return &s.post.lut_strength;
    if (!strcmp(k, "taa_weight"))
        return &s.post.taa_weight;
    if (!strcmp(k,"shutter")) return &s.post.shutter;
    if (!strcmp(k,"max_blur_pixels")) return &s.post.max_blur_pixels;
    if (!strcmp(k,"ssr_strength")) return &s.post.ssr_strength;
    if (!strcmp(k,"ssr_distance")) return &s.post.ssr_distance;
    if (!strcmp(k,"ssr_thickness")) return &s.post.ssr_thickness;
    if (!strcmp(k,"fog_height")) return &s.post.fog_height;
    if (!strcmp(k,"fog_falloff")) return &s.post.fog_falloff;
    if (!strcmp(k,"fog_distance")) return &s.post.fog_distance;
    if (!strcmp(k,"fog_anisotropy")) return &s.post.fog_anisotropy;
    if (!strcmp(k,"fog_color_r")) return &s.post.fog_color[0];
    if (!strcmp(k,"fog_color_g")) return &s.post.fog_color[1];
    if (!strcmp(k,"fog_color_b")) return &s.post.fog_color[2];
    return nullptr;
}
} // namespace
int z_runtime_render_key_count(){return (int)Z_ARRAY_LEN(render_keys);}
const char *z_runtime_render_key(int index){return index>=0&&index<z_runtime_render_key_count()?render_keys[index]:"";}
bool z_runtime_render_set(ZScene *s, const char *k, float v) {
    if (!s || !k || !std::isfinite(v))
        return false;
    auto light=s->lighting3d;
    if(!strcmp(k,"shadow_resolution")) {
        if(v!=256 && v!=512 && v!=1024 && v!=2048)return false;
        light.shadow_resolution=(int)v;
    } else if(!strcmp(k,"shadow_distance")) {
        if(v<1||v>100000)return false;
        light.shadow_distance=v;
    } else if(!strcmp(k,"environment_intensity")) {
        if(v<0||v>1000)return false;
        light.environment_intensity=v;
    } else if(!strcmp(k,"ssao_strength")) {
        if(v<0||v>10)return false;
        light.ssao_strength=v;
    } else if(!strcmp(k,"ssao_radius")) {
        if(v<=0||v>100)return false;
        light.ssao_radius=v;
    } else if(!strcmp(k,"draw_distance")) {
        bool found=false;
        for(int i=0;i<s->count;++i)if(s->slots[i].alive&&(s->slots[i].mask&Z_COMP_CAMERA)) {
            if(v<=s->slots[i].camera.near_clip||v>100000)return false;
            found=true;
        }
        if(!found)return false;
        for(int i=0;i<s->count;++i)if(s->slots[i].alive&&(s->slots[i].mask&Z_COMP_CAMERA))s->slots[i].camera.far_clip=v;
        return true;
    } else goto pipeline;
    s->lighting3d=light;return true;
pipeline:
    ZRenderPipelineSettings p;
    if(!effective_pipeline(s,p))return false;
    const char *booleans[]={"shadows","ssao","dof","fog","ssr","motion_blur","bloom","sky","transparent","depth_prepass","instancing","static_batching"};
    for(const char *name:booleans)if(!strcmp(k,name)&&v!=0&&v!=1)return false;
    float *f = field(p, k);
    if (f)
        *f = v;
    else if (!strcmp(k, "aa")) {
        if (v < 0 || v > 3 || floorf(v) != v)
            return false;
        p.post.aa = (ZAntiAliasing)(int)v;
    } else if (!strcmp(k, "msaa_samples")) {
        if (v != 2 && v != 4 && v != 8)
            return false;
        p.post.msaa_samples = (int)v;
    } else if(!strcmp(k,"tone_mapping")) {
        if(v<0||v>2||floorf(v)!=v)return false;
        p.tone_mapping=(ZToneMapping)(int)v;
    } else if(!strcmp(k,"batch_limit")) {
        if(v<2||v>4096||floorf(v)!=v)return false;
        p.batch_limit=(int)v;
    } else if(!strcmp(k,"sky"))p.sky=v!=0;
    else if(!strcmp(k,"transparent"))p.transparent=v!=0;
    else if(!strcmp(k,"depth_prepass"))p.depth_prepass=v!=0;
    else if(!strcmp(k,"instancing"))p.instancing=v!=0;
    else if(!strcmp(k,"static_batching"))p.static_batching=v!=0;
    else if (!strcmp(k, "shadows"))
        p.shadows = v != 0;
    else if (!strcmp(k, "ssao"))
        p.ssao = v != 0;
    else if (!strcmp(k, "dof"))
        p.post.dof = v != 0;
    else if (!strcmp(k, "fog"))
        p.post.fog = v != 0;
    else if (!strcmp(k, "ssr"))
        p.post.ssr = v != 0;
    else if (!strcmp(k, "motion_blur"))
        p.post.motion_blur = v != 0;
    else if (!strcmp(k, "bloom"))
        p.bloom = v != 0;
    else
        return false;
    if (!z_render_pipeline_validate(&p))
        return false;
    s->render_settings = p;
    if(!strcmp(k,"ssao"))s->lighting3d.ssao=v!=0;
    s->render_pipeline[0] = 0;
    return true;
}
float z_runtime_render_get(const ZScene *s, const char *k, float fallback) {
    if (!s || !k)
        return fallback;
    if(!strcmp(k,"shadow_resolution"))return (float)s->lighting3d.shadow_resolution;
    if(!strcmp(k,"shadow_distance"))return s->lighting3d.shadow_distance;
    if(!strcmp(k,"environment_intensity"))return s->lighting3d.environment_intensity;
    if(!strcmp(k,"ssao_strength"))return s->lighting3d.ssao_strength;
    if(!strcmp(k,"ssao_radius"))return s->lighting3d.ssao_radius;
    if(!strcmp(k,"draw_distance")) {
        for(int i=0;i<s->count;++i)if(s->slots[i].alive&&(s->slots[i].mask&Z_COMP_CAMERA))return s->slots[i].camera.far_clip;
        return fallback;
    }
    ZRenderPipelineSettings p;if(!effective_pipeline(s,p))return fallback;
    if (auto *f = field(p, k))
        return *f;
    if (!strcmp(k, "aa"))
        return (float)p.post.aa;
    if (!strcmp(k, "msaa_samples"))
        return (float)p.post.msaa_samples;
    if(!strcmp(k,"tone_mapping"))return (float)p.tone_mapping;
    if(!strcmp(k,"batch_limit"))return (float)p.batch_limit;
    if(!strcmp(k,"sky"))return p.sky;
    if(!strcmp(k,"transparent"))return p.transparent;
    if(!strcmp(k,"depth_prepass"))return p.depth_prepass;
    if(!strcmp(k,"instancing"))return p.instancing;
    if(!strcmp(k,"static_batching"))return p.static_batching;
    if (!strcmp(k, "shadows"))
        return p.shadows;
    if (!strcmp(k, "ssao"))
        return p.ssao&&s->lighting3d.ssao;
    if (!strcmp(k, "dof"))
        return p.post.dof;
    if (!strcmp(k, "fog"))
        return p.post.fog;
    if (!strcmp(k, "ssr"))
        return p.post.ssr;
    if (!strcmp(k, "motion_blur"))
        return p.post.motion_blur;
    if (!strcmp(k, "bloom"))
        return p.bloom;
    return fallback;
}
bool z_runtime_lut_set(ZScene *s, const char *path, float strength) {
    if (!s || !path || strlen(path) >= 256 || !std::isfinite(strength) || strength < 0 || strength > 1)
        return false;
    ZColorLUT lut{};
    if (*path && !z_color_lut_load(&lut, path))
        return false;
    z_color_lut_free(&lut);
    ZRenderPipelineSettings p;if(!effective_pipeline(s,p))return false;
    snprintf(p.post.lut, 256, "%s", path);
    p.post.lut_strength = strength;
    if (!z_render_pipeline_validate(&p))
        return false;
    s->render_settings = p;
    s->render_pipeline[0] = 0;
    return true;
}
bool z_runtime_render_save(const ZScene *s, const char *path) {
    if(!s||!path)return false;
    ZScene effective=*s;
    if(!effective_pipeline(s,effective.render_settings)||!z_render_pipeline_validate(&effective.render_settings))return false;
    effective.render_pipeline[0]=0;
    std::ostringstream text;text<<"ZQUALITY 1\n"<<std::setprecision(9);
    for(const char *key:render_keys){float value=z_runtime_render_get(&effective,key,NAN);if(std::isfinite(value))text<<key<<' '<<value<<'\n';}
    text<<"lut "<<std::quoted(effective.render_settings.post.lut)<<'\n';
    std::string output=text.str(),temp=std::string(path)+".new";
    std::error_code ec;if(fs::is_symlink(fs::u8path(temp),ec))return false;
    bool ok=z_write_file(temp.c_str(),output.data(),output.size())&&z_replace_file(temp.c_str(),path);
    if(!ok)remove(temp.c_str());
    return ok;
}
bool z_runtime_render_load(ZScene *s, const char *path) {
    if (!s)
        return false;
    size_t size=0;char *source=z_read_file(path,&size);
    if(!source)return false;
    bool quality=size>=8&&!memcmp(source,"ZQUALITY",8);
    if(quality) {
        if(size>16384||strlen(source)!=size){z_free(source);return false;}
        std::istringstream in(source);z_free(source);
        std::string magic,key;int version=0;in>>magic>>version;
        if(magic!="ZQUALITY"||version!=1)return false;
        ZScene candidate;z_scene_init(&candidate,"");z_scene_copy(&candidate,s);
        bool ok=true;std::set<std::string> seen;
        while(in>>key) {
            if(!seen.insert(key).second){ok=false;break;}
            if(key=="lut") {
                std::string value;if(!(in>>std::quoted(value))||!z_runtime_lut_set(&candidate,value.c_str(),candidate.render_settings.post.lut_strength)){ok=false;break;}
            }else{float value;if(!(in>>value)||!z_runtime_render_set(&candidate,key.c_str(),value)){ok=false;break;}}
        }
        ok=ok&&in.eof()&&!seen.empty();
        if(ok) {
            s->render_settings=candidate.render_settings;s->render_pipeline[0]=0;s->lighting3d=candidate.lighting3d;
            for(int i=0;i<s->count;++i)if(s->slots[i].alive&&(s->slots[i].mask&Z_COMP_CAMERA))s->slots[i].camera.far_clip=candidate.slots[i].camera.far_clip;
        }
        z_scene_free(&candidate);return ok;
    }
    z_free(source);
    ZRenderPipelineSettings p;
    if (!z_render_pipeline_load(&p, path))
        return false;
    s->render_settings = p;
    s->render_pipeline[0] = 0;
    return true;
}
bool z_script_storage_init(const char *p, const char *u) {
    std::error_code ec;
    auto project = fs::weakly_canonical(p ? p : ".", ec);
    if (ec)
        return false;
    auto user = fs::weakly_canonical(u ? u : "", ec);
    if (ec || !u || !*u)
        return false;
    fs::create_directories(user, ec);
    if (ec)
        return false;
    roots[0] = project;
    roots[1] = user;
    return true;
}
bool z_script_file_read(bool user, const char *name, char *out, size_t cap) {
    if (!out || cap < 1 || cap > 1024 * 1024)
        return false;
    fs::path p;
    if (!bounded(user, name, p))
        return false;
    std::error_code ec;
    auto n = fs::file_size(p, ec);
    if (ec || n >= cap)
        return false;
    std::ifstream f(p, std::ios::binary);
    if (!f.read(out, n))
        return false;
    out[n] = 0;
    return true;
}
bool z_script_file_write(const char *name, const char *text) {
    if (!text || strlen(text) > 1024 * 1024)
        return false;
    fs::path p;
    if (!bounded(true, name, p))
        return false;
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    if (ec)
        return false;
    auto tmp = p;
    tmp += ".tmp";
    if (fs::is_symlink(tmp, ec))
        return false;
    {
        std::ofstream f(tmp, std::ios::binary);
        f << text;
        if (!f)
            return false;
    }
    fs::rename(tmp, p, ec);
    return !ec;
}

bool z_script_quality_save(const ZScene *s, const char *name) {
    fs::path p;
    if (!bounded(true, name, p))
        return false;
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    if (ec)
        return false;
    auto tmp = p;
    tmp += ".tmp";
    if (fs::is_symlink(tmp, ec) || !z_runtime_render_save(s, tmp.string().c_str()))
        return false;
    fs::rename(tmp, p, ec);
    return !ec;
}
bool z_script_quality_load(ZScene *s, const char *name) {
    fs::path p;
    return bounded(true, name, p) && z_runtime_render_load(s, p.string().c_str());
}
