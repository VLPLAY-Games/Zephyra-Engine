#include "zephyra/xr_app.h"
#include "zephyra/assets.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cmath>
using json = nlohmann::json;
static json vector(ZVec3 v) { return json::array({v.x, v.y, v.z}); }
static ZVec3 vector(const json &v) {
    if (!v.is_array() || v.size() != 3)
        throw std::runtime_error("Expected XYZ vector");
    return z_v3(v.at(0).get<float>(), v.at(1).get<float>(), v.at(2).get<float>());
}
void z_xr_settings_defaults(ZXrSettings *s) {
    if (!s)
        return;
    memset(s, 0, sizeof *s);
    s->mirror = true;
    s->near_z = .05f;
    s->far_z = 500;
    s->comfort = {true, 30, 90, .25f, 1.5f, 10, .25f, .15f};
    s->canvas = {z_v3(-1, 2, -2), z_v3(1, 0, 0), z_v3(0, -1, 0), .002f, 1000, 700};
    z_xr_render_defaults(&s->render);
}
bool z_xr_settings_validate(const ZXrSettings *s) {
    if (!s || !z_render_pipeline_validate(&s->render))
        return false;
    float values[] = {s->near_z,
                      s->far_z,
                      s->origin.x,
                      s->origin.y,
                      s->origin.z,
                      s->yaw,
                      s->comfort.snap_degrees,
                      s->comfort.smooth_degrees_per_second,
                      s->comfort.deadzone,
                      s->comfort.move_speed,
                      s->comfort.teleport_distance,
                      s->comfort.teleport_tolerance,
                      s->comfort.fade_seconds,
                      s->canvas.meters_per_pixel,
                      s->canvas.origin.x,
                      s->canvas.origin.y,
                      s->canvas.origin.z,
                      s->canvas.right.x,
                      s->canvas.right.y,
                      s->canvas.right.z,
                      s->canvas.down.x,
                      s->canvas.down.y,
                      s->canvas.down.z};
    for (float v : values)
        if (!std::isfinite(v))
            return false;
    return s->near_z >= .01f && s->far_z > s->near_z && s->far_z <= 10000 && s->comfort.deadzone >= 0 &&
           s->comfort.deadzone < 1 && s->comfort.snap_degrees > 0 && s->comfort.snap_degrees <= 180 &&
           s->comfort.smooth_degrees_per_second >= 0 && s->comfort.smooth_degrees_per_second <= 360 &&
           s->comfort.move_speed >= 0 && s->comfort.move_speed <= 10 && s->comfort.teleport_distance > 0 &&
           s->comfort.teleport_distance <= 100 && s->comfort.teleport_tolerance > 0 &&
           s->comfort.teleport_tolerance <= 1 && s->comfort.fade_seconds >= 0 && s->comfort.fade_seconds <= 1 &&
           s->canvas.width > 0 && s->canvas.width <= 4096 && s->canvas.height > 0 && s->canvas.height <= 4096 &&
           s->canvas.meters_per_pixel > 0 && fabsf(z_v3_len(s->canvas.right) - 1) < .001f &&
           fabsf(z_v3_len(s->canvas.down) - 1) < .001f && fabsf(z_v3_dot(s->canvas.right, s->canvas.down)) < .001f &&
           memchr(s->left_actions, 0, sizeof s->left_actions) && memchr(s->right_actions, 0, sizeof s->right_actions);
}
static bool path(char *out, const json &root, const char *key) {
    std::string value = root.value(key, std::string());
    if (value.size() > 255 || value.find('\0') != std::string::npos)
        return false;
    memcpy(out, value.c_str(), value.size() + 1);
    return true;
}
bool z_xr_settings_load(ZXrSettings *out, const char *name, char *error, size_t capacity) {
    auto fail = [&](const char *why) {
        if (error && capacity)
            snprintf(error, capacity, "XR settings: %s", why);
        return false;
    };
    if (!out || !name)
        return fail("missing destination/path");
    size_t size = 0;
    char *text = z_read_file(name, &size);
    if (!text)
        return fail("file missing");
    json root;
    try {
        if (size > 65536) {
            z_free(text);
            return fail("file exceeds 64 KiB");
        }
        root = json::parse(text, text + size);
    } catch (...) {
        z_free(text);
        return fail("invalid JSON");
    }
    z_free(text);
    try {
        if (root.at("format") != "ZXR" || root.at("version") != 1)
            return fail("unsupported format/version");
        ZXrSettings s;
        z_xr_settings_defaults(&s);
        s.enabled = root.value("enabled", false);
        s.required = root.value("required", false);
        s.stage = root.value("stage", false);
        s.mirror = root.value("mirror", true);
        s.world_ui = root.value("world_ui", false);
        s.pause_unfocused = root.value("pause_unfocused", false);
        s.near_z = root.value("near", s.near_z);
        s.far_z = root.value("far", s.far_z);
        if (root.contains("origin"))
            s.origin = vector(root.at("origin"));
        s.yaw = root.value("yaw", 0.f);
        if (!path(s.left_actions, root, "left_actions") || !path(s.right_actions, root, "right_actions"))
            return fail("action path too long");
        if (root.contains("comfort")) {
            auto c = root.at("comfort");
            s.comfort.snap_turn = c.value("snap", true);
            s.comfort.snap_degrees = c.value("snap_degrees", 30.f);
            s.comfort.smooth_degrees_per_second = c.value("smooth_degrees", 90.f);
            s.comfort.deadzone = c.value("deadzone", .25f);
            s.comfort.move_speed = c.value("speed", 1.5f);
            s.comfort.teleport_distance = c.value("teleport_distance", 10.f);
            s.comfort.teleport_tolerance = c.value("teleport_tolerance", .25f);
            s.comfort.fade_seconds = c.value("fade", .15f);
        }
        if (root.contains("canvas")) {
            auto c = root.at("canvas");
            s.canvas.origin = vector(c.at("origin"));
            s.canvas.right = vector(c.at("right"));
            s.canvas.down = vector(c.at("down"));
            s.canvas.width = c.at("width");
            s.canvas.height = c.at("height");
            s.canvas.meters_per_pixel = c.at("meters_per_pixel");
        }
        if (root.contains("render")) {
            auto r = root.at("render");
            s.render.depth_prepass = r.value("depth_prepass", s.render.depth_prepass);
            s.render.sky = r.value("sky", s.render.sky);
            s.render.transparent = r.value("transparent", s.render.transparent);
            s.render.instancing = r.value("instancing", s.render.instancing);
            s.render.static_batching = r.value("static_batching", s.render.static_batching);
            s.render.batch_limit = r.value("batch_limit", s.render.batch_limit);
            s.render.tone_mapping = (ZToneMapping)r.value("tone_mapping", (int)s.render.tone_mapping);
            s.render.shadows = r.value("shadows", s.render.shadows);
            s.render.ssao = r.value("ssao", s.render.ssao);
            s.render.bloom = r.value("bloom", s.render.bloom);
            s.render.exposure = r.value("exposure", s.render.exposure);
            s.render.post.aa = (ZAntiAliasing)r.value("aa", (int)s.render.post.aa);
            s.render.post.msaa_samples = r.value("msaa", 4);
            s.render.post.motion_blur = r.value("motion_blur", false);
            s.render.post.dof = r.value("dof", false);
            s.render.post.ssr = r.value("ssr", false);
            s.render.post.fog = r.value("fog", false);
            std::string encoded = r.value("post", std::string());
            if (!encoded.empty() && !z_post3d_decode(&s.render.post, encoded.c_str()))
                return fail("invalid post policy");
        }
        if (!z_xr_settings_validate(&s))
            return fail("invalid bounds/policy");
        *out = s;
        if (error && capacity)
            *error = 0;
        return true;
    } catch (...) {
        return fail("invalid setting types");
    }
}
bool z_xr_settings_save(const ZXrSettings *s, const char *name) {
    if (!name || !z_xr_settings_validate(s))
        return false;
    try {
        char post[4096];
        if (!z_post3d_encode(&s->render.post, post, sizeof post))
            return false;
        json c = {{"snap", s->comfort.snap_turn},
                  {"snap_degrees", s->comfort.snap_degrees},
                  {"smooth_degrees", s->comfort.smooth_degrees_per_second},
                  {"deadzone", s->comfort.deadzone},
                  {"speed", s->comfort.move_speed},
                  {"teleport_distance", s->comfort.teleport_distance},
                  {"teleport_tolerance", s->comfort.teleport_tolerance},
                  {"fade", s->comfort.fade_seconds}};
        json root = {{"format", "ZXR"},
                     {"version", 1},
                     {"enabled", s->enabled},
                     {"required", s->required},
                     {"stage", s->stage},
                     {"mirror", s->mirror},
                     {"world_ui", s->world_ui},
                     {"pause_unfocused", s->pause_unfocused},
                     {"near", s->near_z},
                     {"far", s->far_z},
                     {"origin", vector(s->origin)},
                     {"yaw", s->yaw},
                     {"left_actions", s->left_actions},
                     {"right_actions", s->right_actions},
                     {"comfort", c},
                     {"canvas",
                      {{"origin", vector(s->canvas.origin)},
                       {"right", vector(s->canvas.right)},
                       {"down", vector(s->canvas.down)},
                       {"width", s->canvas.width},
                       {"height", s->canvas.height},
                       {"meters_per_pixel", s->canvas.meters_per_pixel}}},
                     {"render",
                      {{"depth_prepass", s->render.depth_prepass},
                       {"sky", s->render.sky},
                       {"transparent", s->render.transparent},
                       {"instancing", s->render.instancing},
                       {"static_batching", s->render.static_batching},
                       {"batch_limit", s->render.batch_limit},
                       {"tone_mapping", (int)s->render.tone_mapping},
                       {"shadows", s->render.shadows},
                       {"ssao", s->render.ssao},
                       {"bloom", s->render.bloom},
                       {"exposure", s->render.exposure},
                       {"post", post}}}};
        std::string data = root.dump(2) + "\n", temp = std::string(name) + ".tmp";
        if (!z_write_file(temp.c_str(), data.data(), data.size()))
            return false;
        return z_replace_file(temp.c_str(), name);
    } catch (...) {
        return false;
    }
}
