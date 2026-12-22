#include "zephyra/runtime_settings.h"
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cmath>
namespace fs = std::filesystem;
namespace {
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
    return nullptr;
}
} // namespace
bool z_runtime_render_set(ZScene *s, const char *k, float v) {
    if (!s || !k || !std::isfinite(v))
        return false;
    auto p = s->render_settings;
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
    } else if (!strcmp(k, "shadows"))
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
    s->render_pipeline[0] = 0;
    return true;
}
float z_runtime_render_get(const ZScene *s, const char *k, float fallback) {
    if (!s || !k)
        return fallback;
    auto p = s->render_settings;
    if (auto *f = field(p, k))
        return *f;
    if (!strcmp(k, "aa"))
        return (float)p.post.aa;
    if (!strcmp(k, "msaa_samples"))
        return (float)p.post.msaa_samples;
    if (!strcmp(k, "shadows"))
        return p.shadows;
    if (!strcmp(k, "ssao"))
        return p.ssao;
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
    auto p = s->render_settings;
    snprintf(p.post.lut, 256, "%s", path);
    p.post.lut_strength = strength;
    if (!z_render_pipeline_validate(&p))
        return false;
    s->render_settings = p;
    s->render_pipeline[0] = 0;
    return true;
}
bool z_runtime_render_save(const ZScene *s, const char *path) {
    return s && z_render_pipeline_save(&s->render_settings, path);
}
bool z_runtime_render_load(ZScene *s, const char *path) {
    if (!s)
        return false;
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
