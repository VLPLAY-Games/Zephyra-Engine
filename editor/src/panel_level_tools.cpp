#include "level_tools.h"
#include "editor_history.h"
#include "stb_image_write.h"
#include <filesystem>
#include <algorithm>
#include <memory>
#include <chrono>
#include <limits>
#include <map>

bool show_level_tools = false;
namespace {
using Brush = std::unique_ptr<ZBrushMesh, decltype(&z_brush_free)>;
Brush brush(nullptr, z_brush_free);
ZSpline spline = {};
std::string loaded, message;
uint64_t loaded_id = 0;
int vertex = 0, face = 0, edge_a = 0, edge_b = 1, point = 0, element = 0, terrain_mode = 0, paint_layer = 0;
float extrude = .5f, inset = .2f, uv_scale = 1, width = 2, spacing = 1, flatten = 1;
int subdivisions = 64;
bool elements = false, collider = true;
ZEntity stroke_entity = 0;
uint64_t stroke_id = 0;
ZTerrain3D stroke_before = {};
int stroke_mode = 0;
std::string stroke_path;
std::vector<unsigned char> weights;
int weight_res = 0;
std::string fresh(const char *ext) {
    std::error_code ec;
    std::filesystem::create_directories("Assets/Level", ec);
    if (ec) {
        message = ec.message();
        return {};
    }
    static uint64_t serial = 0;
    auto tick = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    std::string path;
    do {
        path = "Assets/Level/edit_" + std::to_string(tick) + "_" + std::to_string(++serial) + ext;
    } while (std::filesystem::exists(path));
    return path;
}
void geometry_changed(ZEntity entity, const ZMesh *mesh) {
    auto *d = z_entity_get(&ed.scene, entity);
    if (!d)
        return;
    d->mesh.lightmap[0] = 0;
    for (int i = 0; i < Z_SCENE_LODS; i++)
        d->mesh.optimization.lod_mesh[i][0] = 0;
    d->mesh.optimization.impostor[0] = 0;
    d->mesh.optimization.vegetation_count = 0;
    if (collider && mesh) {
        if (!(d->mask & Z_COMP_COLLIDER3D))
            z_entity_add_collider3d(d, Z_SHAPE3_BOX);
        d->collider3d.shape = Z_SHAPE3_BOX;
        d->collider3d.size = z_v3_sub(mesh->bounds_max, mesh->bounds_min);
        d->collider3d.offset = z_v3_mul(z_v3_add(mesh->bounds_min, mesh->bounds_max), .5f);
    }
    ed_mark_edited();
}
void sync() {
    auto *d = z_entity_get(&ed.scene, ed.selected);
    std::string source = d && (d->mask & Z_COMP_MESH) ? d->level_source : "";
    uint64_t id = d ? d->persistent_id : 0;
    if (source == loaded && id == loaded_id)
        return;
    loaded = source;
    loaded_id = id;
    brush.reset();
    spline = {};
    if (source.size() > 7 && source.substr(source.size() - 7) == ".zbrush") {
        brush.reset(z_brush_load(source.c_str()));
        if (brush)
            uv_scale = z_brush_uv_scale(brush.get());
    }
    if (source.size() > 8 && source.substr(source.size() - 8) == ".zspline" && z_spline_load(&spline, source.c_str())) {
        width = spline.ribbon_width > 0 ? spline.ribbon_width : 2;
        uv_scale = spline.uv_per_unit > 0 ? spline.uv_per_unit : 1;
        subdivisions = spline.subdivisions > 0 ? spline.subdivisions : 64;
    }
}
bool publish_brush(ZEntity entity) {
    auto source = fresh(".zbrush");
    if (source.empty())
        return false;
    auto obj = source + ".obj";
    z_brush_set_uv_scale(brush.get(), uv_scale);
    auto *mesh = z_brush_build(brush.get(), uv_scale);
    bool ok = mesh && z_brush_save(brush.get(), source.c_str()) && z_level_save_obj(mesh, obj.c_str());
    if (ok) {
        auto *d = z_entity_get(&ed.scene, entity);
        snprintf(d->mesh.mesh, sizeof d->mesh.mesh, "%s", obj.c_str());
        d->mask |= Z_COMP_LEVEL_SOURCE;
        snprintf(d->level_source, sizeof d->level_source, "%s", source.c_str());
        loaded = source;
        loaded_id = d->persistent_id;
        geometry_changed(entity, mesh);
    } else {
        message = "Mesh publication failed";
        std::error_code error;
        std::filesystem::remove(source, error);
        std::filesystem::remove(obj, error);
        loaded.clear();
    }
    z_mesh_free(mesh);
    return ok;
}
bool publish_spline(ZEntity entity) {
    auto source = fresh(".zspline");
    if (source.empty())
        return false;
    auto obj = source + ".obj";
    spline.ribbon_width = width;
    spline.uv_per_unit = uv_scale;
    spline.subdivisions = subdivisions;
    auto *mesh = z_spline_ribbon(&spline, width, subdivisions, uv_scale);
    bool ok = mesh && z_spline_save(&spline, source.c_str()) && z_level_save_obj(mesh, obj.c_str());
    if (ok) {
        auto *d = z_entity_get(&ed.scene, entity);
        snprintf(d->mesh.mesh, sizeof d->mesh.mesh, "%s", obj.c_str());
        d->mask |= Z_COMP_LEVEL_SOURCE;
        snprintf(d->level_source, sizeof d->level_source, "%s", source.c_str());
        loaded = source;
        loaded_id = d->persistent_id;
        geometry_changed(entity, mesh);
    } else {
        message = "Spline publication failed";
        std::error_code error;
        std::filesystem::remove(source, error);
        std::filesystem::remove(obj, error);
        loaded.clear();
    }
    z_mesh_free(mesh);
    return ok;
}
ZEntity create_brush() {
    auto e = ed_create_mesh("cube");
    brush.reset(z_brush_cube());
    if (!publish_brush(e)) {
        z_entity_destroy(&ed.scene, e);
        return 0;
    }
    ed.selected = e;
    ed.view3d = true;
    return e;
}
ZEntity create_spline() {
    auto e = ed_create_mesh("plane");
    z_entity_get(&ed.scene, e)->transform.scale = {1, 1};
    z_entity_get(&ed.scene, e)->transform.scale_z = 1;
    spline = {};
    spline.count = 4;
    spline.points[0] = {-5, .1f, 0};
    spline.points[1] = {-2, .1f, 2};
    spline.points[2] = {2, .1f, -2};
    spline.points[3] = {5, .1f, 0};
    if (!publish_spline(e)) {
        z_entity_destroy(&ed.scene, e);
        return 0;
    }
    ed.selected = e;
    ed.view3d = true;
    return e;
}
struct NavGeometry {
    uint64_t hash;
    ZVec3 lo, hi;
};
using NavSnapshot = std::map<uint64_t, NavGeometry>;
struct NavDelete {
    void operator()(ZPolyNav *n) { z_poly_nav_free(n); }
};
std::unique_ptr<ZPolyNav, NavDelete> navigation;
NavSnapshot nav_geometry;
std::string nav_scene, nav_path;
NavSnapshot snapshot() {
    NavSnapshot out;
    Z_SCENE_FOREACH(&ed.scene, e) {
        auto *d = z_entity_get(&ed.scene, e);
        if (!z_entity_active_in_hierarchy(&ed.scene, e) || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN)) ||
            (d->mask & Z_COMP_AI) || ((d->mask & Z_COMP_BODY3D) && d->body3d.type != Z_BODY_STATIC))
            continue;
        auto world = z_entity_world_matrix(&ed.scene, e);
        NavGeometry entry = {1469598103934665603ull, {}, {}};
        auto hash = [&](const void *ptr, size_t bytes) {
            auto *p = (const unsigned char *)ptr;
            for (size_t i = 0; i < bytes; ++i) {
                entry.hash ^= p[i];
                entry.hash *= 1099511628211ull;
            }
        };
        hash(&world, sizeof world);
        if (d->mask & Z_COMP_TERRAIN) {
            auto &t = d->terrain;
            hash(&t, offsetof(ZTerrain3D, color_sand));
            ZVec3 lo = {1e30f, 1e30f, 1e30f}, hi = {-1e30f, -1e30f, -1e30f};
            for (int i = 0; i < 8; i++) {
                auto p = z_mat4_point3(world, {(i & 1 ? 1 : -1) * t.size.x * .5f, (i & 2) ? t.height : 0,
                                               (i & 4 ? 1 : -1) * t.size.y * .5f});
                lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
                hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
            }
            entry.lo = lo;
            entry.hi = hi;
        } else {
            hash(d->mesh.mesh, strlen(d->mesh.mesh));
            if (!z_entity_mesh_bounds(&ed.scene, e, &entry.lo, &entry.hi))
                continue;
        }
        out[d->persistent_id] = entry;
    }
    return out;
}
void nav_ui() {
    ImGui::TextWrapped("%s",ed_text("Full bake establishes a fixed tile grid. Rebuild changed regions compares geometry with that "
                       "bake and rasterizes only overlapping tiles plus borders. Moving beyond original bounds "
                       "requires a full bake. Loaded navmeshes need a full bake first."));
    static ZNavBuild config = z_poly_nav_defaults();
    ImGui::DragFloat(ed_label("Cell size"), &config.cell, .01f, .02f, 2);
    ImGui::DragFloat(ed_label("Agent radius"), &config.radius, .01f, 0, 10);
    ImGui::DragFloat(ed_label("Agent height"), &config.height, .05f, .1f, 10);
    bool full = ImGui::Button(ed_label("Full polygon bake"));
    ImGui::SameLine();
    bool partial = ImGui::Button(ed_label("Rebuild changed regions"));
    if (!full && !partial)
        return;
    if (partial && (!navigation || nav_scene != ed.scene_path)) {
        message = "Full bake required for this scene";
        return;
    }
    auto current = snapshot();
    ZPolyNav *next = nullptr;
    if (full)
        next = z_poly_nav_build_scene(&ed.scene, config);
    else {
        ZVec3 lo = {1e30f, 1e30f, 1e30f}, hi = {-1e30f, -1e30f, -1e30f};
        bool changed = false;
        auto include = [&](const NavGeometry &g) {
            changed = true;
            lo = {std::min(lo.x, g.lo.x), std::min(lo.y, g.lo.y), std::min(lo.z, g.lo.z)};
            hi = {std::max(hi.x, g.hi.x), std::max(hi.y, g.hi.y), std::max(hi.z, g.hi.z)};
        };
        for (auto &[id, g] : nav_geometry) {
            auto it = current.find(id);
            if (it == current.end() || g.hash != it->second.hash)
                include(g);
        }
        for (auto &[id, g] : current) {
            auto it = nav_geometry.find(id);
            if (it == nav_geometry.end() || g.hash != it->second.hash)
                include(g);
        }
        if (!changed) {
            message = "Navigation geometry is unchanged";
            return;
        }
        next = z_poly_nav_rebuild_region(navigation.get(), &ed.scene, lo, hi);
    }
    auto path = fresh(".znav");
    if (!next || path.empty() || !z_poly_nav_save(next, path.c_str())) {
        z_poly_nav_free(next);
        message = "Bake failed. Expanded bounds require a full bake; keep the previous asset.";
        return;
    }
    Z_SCENE_FOREACH(&ed.scene, e) {
        auto *d = z_entity_get(&ed.scene, e);
        if ((d->mask & Z_COMP_AI) && (d->ai.navigation[0] == 0 || nav_path == d->ai.navigation))
            snprintf(d->ai.navigation, sizeof d->ai.navigation, "%s", path.c_str());
    }
    nav_path = path;
    nav_scene = ed.scene_path;
    nav_geometry = std::move(current);
    navigation.reset(next);
    ed_mark_edited();
    message = "Saved " + std::to_string(z_poly_nav_tiles(next)) + " tiles; rasterized " +
              std::to_string(z_poly_nav_rebuilt_tiles(next)) + ". " + path;
}
void sculpt_ui(ZEntityData *d) {
    ImGui::TextWrapped("%s",ed_text("Select a terrain; T / Paint tool, LMB stroke. Shift lowers. Each stroke is one Undo command."));
    ImGui::Combo("Brush mode", &terrain_mode, "Raise / Lower\0Smooth\0Flatten\0Paint layer\0");
    ImGui::DragFloat(ed_label("Radius"), &ed.brush3_radius, .05f, .1f, 100);
    ImGui::DragFloat(ed_label("Strength"), &ed.brush3_strength, .05f, .01f, 20);
    if (terrain_mode == 2)
        ImGui::DragFloat(ed_label("Flatten height"), &flatten, .1f, 0, 1000);
    if (ImGui::Button(ed_label("Activate terrain brush")))
        ed.tool = Tool::Paint;
    if (!d || !(d->mask & Z_COMP_TERRAIN))
        return;
    auto &t = d->terrain;
    for (int k = 0; k < 4; k++) {
        ImGui::PushID(k);
        ImGui::RadioButton("Paint", &paint_layer, k);
        ImGui::SameLine();
        if (ImGui::InputText(ed_label("Layer texture"), t.layer_textures[k], 256))
            ed_mark_edited();
        if (ImGui::DragFloat(ed_label("Tiling (0 = 1)"), &t.layer_tiling[k], .1f, 0, 1000))
            ed_mark_edited();
        ImGui::PopID();
    }
}
ZEntity publish_scatter(const ZScatterPoint *points, int count, const ZScatterAsset &recipe,
                        const ZMeshRenderer *material, ZEntity old) {
    if (count <= 0)
        return 0;
    auto source = fresh(".zscatter");
    if (source.empty() || !z_scatter_asset_save(&recipe, source.c_str())) {
        message = "Cannot save scatter recipe";
        return 0;
    }
    auto root = z_entity_create(&ed.scene, "Foliage scatter", 0);
    auto *root_data = z_entity_get(&ed.scene, root);
    root_data->mask |= Z_COMP_LEVEL_SOURCE;
    snprintf(root_data->level_source, 256, "%s", source.c_str());
    const auto *foliage_mesh = z_mesh_get(recipe.mesh);
    for (int i = 0; i < count; ++i) {
        auto e = z_entity_create(&ed.scene, "Foliage", root);
        auto *item = z_entity_get(&ed.scene, e);
        z_entity_add_mesh(item, recipe.mesh);
        if (material)
            item->mesh = *material;
        item->mesh.optimization.vegetation_count = 0;
        item->mesh.lightmap[0] = 0;
        item->transform.position = {points[i].position.x,
                                    points[i].position.y -
                                        (foliage_mesh ? foliage_mesh->bounds_min.y : 0) * points[i].scale};
        item->transform.z = points[i].position.z;
        item->transform.rot_y = points[i].yaw;
        item->transform.scale = {points[i].scale, points[i].scale};
        item->transform.scale_z = points[i].scale;
    }
    if (old)
        z_entity_destroy(&ed.scene, old);
    ed.selected = root;
    ed_mark_edited();
    return root;
}
int erase_scatter(ZEntity root, ZVec3 center, float radius) {
    auto *d = z_entity_get(&ed.scene, root);
    std::vector<ZEntity> remove;
    if (d)
        for (auto child = d->first_child; child; child = z_entity_get(&ed.scene, child)->next_sibling)
            if (z_v3_len(z_v3_sub(z_entity_world_position3(&ed.scene, child), center)) <= radius)
                remove.push_back(child);
    for (auto e : remove)
        z_entity_destroy(&ed.scene, e);
    if (!remove.empty())
        ed_mark_edited();
    return (int)remove.size();
}
void scatter_ui() {
    static ZScatterSettings config = {123,  256, {0, 0, 0}, {20, 20}, 100, 200,     45, -1000,
                                      1000, .8f, 1.3f,      .6f,      1,   nullptr, 0,  0};
    static char mesh[256] = "primitive:cone", mask_path[256] = "";
    static uint64_t root_id = 0, template_id = 0, workspace = 0;
    static std::string scene_path;
    if (scene_path != ed.scene_path || workspace != editor_scenes_active()) {
        scene_path = ed.scene_path;
        workspace = editor_scenes_active();
        root_id = template_id = 0;
    }
    static float erase_radius = 2;
    static ZVec3 erase_center = {};
    static int mode = 0;
    static float corridor = 1;
    ImGui::Combo("Placement", &mode, "Surface rectangle / terrain\0Along selected spline\0");
    ImGui::InputText(ed_label("Foliage mesh"), mesh, sizeof mesh);
    if (ImGui::Button(ed_label("Use selected mesh as template"))) {
        auto *d = z_entity_get(&ed.scene, ed.selected);
        if (d && (d->mask & Z_COMP_MESH))
            template_id = d->persistent_id;
    }
    ImGui::TextDisabled(ed_text("Template ID: %llu"), (unsigned long long)template_id);
    ImGui::InputScalar("Seed", ImGuiDataType_U32, &config.seed);
    ImGui::DragInt(ed_label("Attempts"), &config.attempts, 1, 1, 4096);
    config.attempts = std::clamp(config.attempts, 1, 4096);
    ImGui::DragFloat3(ed_label("Center"), &config.center.x, .1f);
    ImGui::DragFloat2(ed_label("XZ extent"), &config.area.x, .1f, .1f, 1000);
    ImGui::SliderFloat(ed_label("Density"), &config.density, 0, 1);
    ImGui::DragFloat(ed_label("Min spacing"), &config.min_spacing, .1f, 0, 100);
    ImGui::SliderFloat(ed_label("Max slope"), &config.max_slope, 0, 90);
    ImGui::DragFloat(ed_label("Min height"), &config.min_height, .1f);
    ImGui::DragFloat(ed_label("Max height"), &config.max_height, .1f);
    ImGui::DragFloat(ed_label("Min scale"), &config.min_scale, .01f, .01f, 100);
    ImGui::DragFloat(ed_label("Max scale"), &config.max_scale, .01f, .01f, 100);
    ImGui::InputText(ed_label("Mask image"), mask_path, sizeof mask_path);
    if (mode == 1) {
        ImGui::DragFloat(ed_label("Spline spacing"), &spacing, .1f, .1f, 100);
        ImGui::DragFloat(ed_label("Corridor width"), &corridor, .1f, 0, 100);
    }
    ImGui::TextWrapped("%s",ed_text("Instances are ordinary child renderers: existing frustum/LOD/GPU instancing and texture "
                       "streaming apply. No colliders are added to foliage."));
    if (ImGui::Button(ed_label("Generate / Replace scatter"))) {
        auto *d = z_entity_get(&ed.scene, ed.selected);
        auto old = z_scene_find_id(&ed.scene, root_id);
        ZEntity templ = z_scene_find_id(&ed.scene, template_id);
        ZMeshRenderer material = {};
        bool use_template = false;
        if (auto *td = z_entity_get(&ed.scene, templ)) {
            material = td->mesh;
            material.optimization.vegetation_count = 0;
            use_template = true;
        }
        const char *path = use_template ? material.mesh : mesh;
        if (!z_mesh_get(path)) {
            message = "Choose a rigid OBJ or primitive mesh";
            return;
        }
        std::vector<ZScatterPoint> points(4096);
        int count = 0;
        std::vector<unsigned char> mask;
        int mw = 0, mh = 0;
        auto *px = mask_path[0] ? z_image_load_rgba(mask_path, &mw, &mh) : nullptr;
        if (mask_path[0] && !px) {
            message = "Cannot load scatter mask";
            return;
        }
        if (px) {
            mask.resize((size_t)mw * mh);
            for (size_t i = 0; i < mask.size(); ++i)
                mask[i] = px[i * 4];
            z_image_free(px);
            config.mask = mask.data();
            config.mask_width = mw;
            config.mask_height = mh;
        } else
            config.mask = nullptr;
        if (mode == 0)
            count = z_level_scatter(&ed.scene, &config, old, points.data(), (int)points.size());
        else if (d && spline.count >= 2) {
            ZVec3 samples[4096];
            int n = z_spline_resample(&spline, spacing, samples, 4096);
            auto world = z_entity_world_matrix(&ed.scene, ed.selected);
            for (int i = 0; i < n; ++i) {
                auto s = config;
                s.center = z_mat4_point3(world, samples[i]);
                s.area = {std::max(corridor, .01f), std::max(corridor, .01f)};
                s.seed += i;
                s.attempts = 1;
                ZScatterPoint p;
                if (z_level_scatter(&ed.scene, &s, old, &p, 1)) {
                    bool close = false;
                    for (int j = 0; j < count; ++j)
                        if (z_v3_len(z_v3_sub(points[j].position, p.position)) < config.min_spacing)
                            close = true;
                    if (!close)
                        points[count++] = p;
                }
            }
        }
        config.mask = nullptr;
        if (count == 0) {
            message = "No accepted placements; existing scatter kept";
            return;
        }
        ZScatterAsset recipe = {};
        recipe.settings = config;
        recipe.mode = mode;
        recipe.spline_spacing = spacing;
        recipe.corridor_width = corridor;
        snprintf(recipe.mesh, 256, "%s", path);
        snprintf(recipe.mask_path, 256, "%s", mask_path);
        auto root = publish_scatter(points.data(), count, recipe, use_template ? &material : nullptr, old);
        if (root) {
            root_id = z_entity_get(&ed.scene, root)->persistent_id;
            message = "Placed " + std::to_string(count) + " instances. Save the scene.";
        }
    }
    if (ImGui::Button(ed_label("Use selected scatter group"))) {
        auto *d = z_entity_get(&ed.scene, ed.selected);
        if (d) {
            ZScatterAsset recipe = {};
            if (d->level_source[0] && z_scatter_asset_load(&recipe, d->level_source)) {
                root_id = d->persistent_id;
                config = recipe.settings;
                mode = recipe.mode;
                spacing = recipe.spline_spacing;
                corridor = recipe.corridor_width;
                snprintf(mesh, 256, "%s", recipe.mesh);
                snprintf(mask_path, 256, "%s", recipe.mask_path);
                template_id = 0;
                if (d->first_child) {
                    auto *child = z_entity_get(&ed.scene, d->first_child);
                    if (child && (child->mask & Z_COMP_MESH))
                        template_id = child->persistent_id;
                }
            }
        }
    }
    ImGui::DragFloat3(ed_label("Erase world center"), &erase_center.x, .1f);
    ImGui::DragFloat(ed_label("Erase radius"), &erase_radius, .1f, .1f, 100);
    if (ImGui::Button(ed_label("Erase inside sphere")))
        erase_scatter(z_scene_find_id(&ed.scene, root_id), erase_center, erase_radius);
}
} // namespace
void panel_level_tools() {
    if (!show_level_tools)
        return;
    ImGui::SetNextWindowSize(ImVec2(460, 700), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Level Tools"), &show_level_tools)) {
        ImGui::End();
        return;
    }
    ImGui::BeginDisabled(ed.play != PlayState::Edit || ed.timeline_preview || ed.build_running);
    sync();
    if (ImGui::BeginTabBar("LevelTabs")) {
        if (ImGui::BeginTabItem("Model")) {
            if (ImGui::Button(ed_label("Create editable cube")))
                create_brush();
            ImGui::SameLine();
            if (ImGui::Button(ed_label("Convert selected mesh"))) {
                auto *d = z_entity_get(&ed.scene, ed.selected);
                if (d && (d->mask & Z_COMP_MESH)) {
                    brush.reset(z_brush_from_mesh(z_mesh_get(d->mesh.mesh)));
                    if (brush)
                        publish_brush(ed.selected);
                    else
                        message = "Cannot convert mesh";
                }
            }
            if (brush) {
                int nv = z_brush_vertex_count(brush.get()), nf = z_brush_face_count(brush.get());
                ImGui::Text(ed_text("%d vertices, %d polygon faces"), nv, nf);
                ImGui::Checkbox(ed_label("Pick elements in viewport"), &elements);
                ImGui::Combo("Element", &element, "Vertex\0Edge\0Face\0");
                ImGui::DragInt(ed_label("Vertex"), &vertex, 1, 0, nv - 1);
                vertex = std::clamp(vertex, 0, nv - 1);
                ZVec3 p;
                z_brush_vertex(brush.get(), vertex, &p);
                if (ImGui::DragFloat3(ed_label("Vertex position"), &p.x, .02f)) {
                    if (z_brush_move_vertex(brush.get(), vertex, p))
                        publish_brush(ed.selected);
                    else
                        message = "Move rejected: faces must remain convex and planar";
                }
                ImGui::DragInt(ed_label("Face"), &face, 1, 0, nf - 1);
                face = std::clamp(face, 0, nf - 1);
                ImGui::DragFloat(ed_label("Extrude distance"), &extrude, .05f);
                if (ImGui::Button(ed_label("Extrude face"))) {
                    if (z_brush_extrude(brush.get(), face, extrude))
                        publish_brush(ed.selected);
                    else
                        message = "Extrude rejected";
                }
                ImGui::SliderFloat(ed_label("Inset fraction"), &inset, .01f, .95f);
                if (ImGui::Button(ed_label("Inset face"))) {
                    if (z_brush_inset(brush.get(), face, inset))
                        publish_brush(ed.selected);
                    else
                        message = "Inset rejected";
                }
                ImGui::InputInt(ed_label("Edge A / keep"), &edge_a);
                ImGui::InputInt(ed_label("Edge B / merge"), &edge_b);
                if (ImGui::Button(ed_label("Split edge"))) {
                    if (z_brush_split_edge(brush.get(), edge_a, edge_b))
                        publish_brush(ed.selected);
                    else
                        message = "Choose an existing edge";
                }
                ImGui::SameLine();
                if (ImGui::Button(ed_label("Merge B into A"))) {
                    if (z_brush_merge(brush.get(), edge_a, edge_b))
                        publish_brush(ed.selected);
                    else
                        message = "Merge would produce invalid topology";
                }
                ImGui::DragFloat(ed_label("UV per unit"), &uv_scale, .05f, .01f, 100);
                if (ImGui::Button(ed_label("Rebuild normals / planar UV")))
                    publish_brush(ed.selected);
                ImGui::Checkbox(ed_label("Rebuild box collider"), &collider);
                ImGui::TextWrapped(
                    "Convex planar faces, hard normals and per-face planar UV. Moving a vertex triangulates affected "
                    "faces when needed. Generated versions remain under Assets/Level for Undo and saved scenes.");
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Spline")) {
            if (ImGui::Button(ed_label("Create spline ribbon")))
                create_spline();
            if (spline.count >= 2) {
                ImGui::Checkbox(ed_label("Pick elements in viewport"), &elements);
                point = std::clamp(point, 0, spline.count - 1);
                ImGui::SliderInt(ed_label("Control point"), &point, 0, spline.count - 1);
                if (ImGui::DragFloat3(ed_label("Local point"), &spline.points[point].x, .05f))
                    publish_spline(ed.selected);
                if (ImGui::Checkbox(ed_label("Closed"), &spline.closed))
                    publish_spline(ed.selected);
                if (ImGui::Button(ed_label("Insert after")) && spline.count < Z_SPLINE_MAX_POINTS) {
                    int next = std::min(point + 1, spline.count - 1);
                    ZVec3 p = z_v3_mul(z_v3_add(spline.points[point], spline.points[next]), .5f);
                    if (point == spline.count - 1 && !spline.closed)
                        p = z_v3_add(spline.points[point], z_v3(2, 0, 0));
                    for (int i = spline.count; i > point + 1; --i)
                        spline.points[i] = spline.points[i - 1];
                    spline.points[point + 1] = p;
                    ++spline.count;
                    ++point;
                    publish_spline(ed.selected);
                }
                ImGui::SameLine();
                if (ImGui::Button(ed_label("Remove point")) && spline.count > 2) {
                    for (int i = point; i + 1 < spline.count; ++i)
                        spline.points[i] = spline.points[i + 1];
                    --spline.count;
                    publish_spline(ed.selected);
                }
                if (ImGui::DragFloat(ed_label("Ribbon width"), &width, .1f, .05f, 100))
                    publish_spline(ed.selected);
                if (ImGui::SliderInt(ed_label("Subdivisions"), &subdivisions, 2, 512))
                    publish_spline(ed.selected);
                if (ImGui::DragFloat(ed_label("UV per unit"), &uv_scale, .05f, .01f, 100))
                    publish_spline(ed.selected);
                ImGui::Checkbox(ed_label("Rebuild box collider"), &collider);
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Terrain")) {
            sculpt_ui(z_entity_get(&ed.scene, ed.selected));
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Scatter")) {
            scatter_ui();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Navigation")) {
            nav_ui();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (!message.empty())
        ImGui::TextWrapped(ed_text("%s"), message.c_str());
    ImGui::EndDisabled();
    ImGui::End();
}
bool level_element_mode() {
    sync();
    return show_level_tools && elements && (brush || spline.count >= 2) && ed.play == PlayState::Edit;
}
void level_overlay(std::vector<LevelHandle> &points, std::vector<LevelLine> &lines) {
    if (!level_element_mode())
        return;
    auto w = z_entity_world_matrix(&ed.scene, ed.selected);
    if (brush) {
        for (int f = 0; f < z_brush_face_count(brush.get()); ++f) {
            uint32_t ids[64];
            int n = z_brush_face(brush.get(), f, ids, 64);
            ZVec3 center = {};
            for (int k = 0; k < n; ++k) {
                ZVec3 a, b;
                z_brush_vertex(brush.get(), ids[k], &a);
                z_brush_vertex(brush.get(), ids[(k + 1) % n], &b);
                center = z_v3_add(center, a);
                lines.push_back({z_mat4_point3(w, a), z_mat4_point3(w, b), f == face});
                if (element == 1)
                    points.push_back({z_mat4_point3(w, z_v3_mul(z_v3_add(a, b), .5f)), f * 64 + k,
                                      (int)ids[k] == edge_a && (int)ids[(k + 1) % n] == edge_b});
            }
            if (element == 2)
                points.push_back({z_mat4_point3(w, z_v3_mul(center, 1.f / n)), f, f == face});
        }
        if (element == 0)
            for (int i = 0; i < z_brush_vertex_count(brush.get()); ++i) {
                ZVec3 p;
                z_brush_vertex(brush.get(), i, &p);
                points.push_back({z_mat4_point3(w, p), i, i == vertex});
            }
    } else {
        for (int i = 0; i < spline.count; ++i)
            points.push_back({z_mat4_point3(w, spline.points[i]), i, i == point});
        ZVec3 previous;
        z_spline_sample(&spline, 0, &previous, nullptr);
        for (int i = 1; i <= 128; ++i) {
            ZVec3 p;
            z_spline_sample(&spline, i / 128.f, &p, nullptr);
            lines.push_back({z_mat4_point3(w, previous), z_mat4_point3(w, p), false});
            previous = p;
        }
    }
}
void level_select_handle(int id) {
    if (brush) {
        if (element == 0)
            vertex = id;
        else if (element == 2)
            face = id;
        else {
            uint32_t ids[64];
            int f = id / 64, k = id % 64, n = z_brush_face(brush.get(), f, ids, 64);
            if (k < n) {
                edge_a = ids[k];
                edge_b = ids[(k + 1) % n];
            }
        }
    } else
        point = id;
}
bool level_can_drag_handle() { return level_element_mode() && (!brush || element == 0); }
bool level_move_handle(int id, ZVec3 world) {
    if (!level_can_drag_handle())
        return false;
    auto inv = z_mat4_inverse(z_entity_world_matrix(&ed.scene, ed.selected));
    auto p = z_mat4_point3(inv, world);
    if (ed.snap) {
        float step = std::max(ed.snap_move, .001f);
        p = {roundf(p.x / step) * step, roundf(p.y / step) * step, roundf(p.z / step) * step};
    }
    if (brush) {
        ZVec3 old;
        if (!z_brush_vertex(brush.get(), id, &old) || z_v3_len(z_v3_sub(p, old)) < 1e-5f)
            return false;
        if (!z_brush_move_vertex(brush.get(), id, p))
            return false;
        return publish_brush(ed.selected);
    }
    if (id < 0 || id >= spline.count || z_v3_len(z_v3_sub(p, spline.points[id])) < 1e-5f)
        return false;
    spline.points[id] = p;
    return publish_spline(ed.selected);
}
void level_terrain_stroke(ZEntity e, ZVec3 local, float dt, bool lower) {
    auto *d = z_entity_get(&ed.scene, e);
    if (!d || !(d->mask & Z_COMP_TERRAIN))
        return;
    auto &t = d->terrain;
    if (stroke_entity != e || stroke_id != d->persistent_id) {
        level_terrain_end();
        stroke_entity = e;
        stroke_id = d->persistent_id;
        stroke_before = t;
        stroke_mode = terrain_mode;
        stroke_path = fresh(terrain_mode == 3 ? ".png" : ".zheight");
        if (stroke_path.empty()) {
            stroke_entity = 0;
            return;
        }
        if (terrain_mode == 3) {
            int w = 0, h = 0;
            auto *old = t.layer_weights[0] ? z_image_load_rgba(t.layer_weights, &w, &h) : nullptr;
            weight_res = 256;
            weights.assign((size_t)weight_res * weight_res * 4, 0);
            for (int y = 0; y < weight_res; ++y)
                for (int x = 0; x < weight_res; ++x) {
                    auto *out = &weights[((size_t)y * weight_res + x) * 4];
                    if (old) {
                        auto *in = old + 4 * ((size_t)(y * h / weight_res) * w + x * w / weight_res);
                        std::copy_n(in, 4, out);
                    } else
                        out[0] = 255;
                }
            z_image_free(old);
        } else {
            if (!z_terrain_save_heights(&t, stroke_path.c_str())) {
                message = "Cannot snapshot terrain";
                stroke_entity = 0;
                return;
            }
            snprintf(t.heightmap, sizeof t.heightmap, "%s", stroke_path.c_str());
            t.res = z_terrain_resolution(&t);
        }
    }
    if (terrain_mode == 3) {
        if (z_terrain_paint_weights(weights.data(), weight_res, t.size, local.x, local.z, ed.brush3_radius,
                                    ed.brush3_strength * dt, paint_layer)) {
            if (!stbi_write_png(stroke_path.c_str(), weight_res, weight_res, 4, weights.data(), weight_res * 4)) {
                t = stroke_before;
                stroke_entity = 0;
                weights.clear();
                ed_mark_edited();
                message = "Cannot save terrain weights; previous map restored";
                return;
            }
            snprintf(t.layer_weights, sizeof t.layer_weights, "%s", stroke_path.c_str());
            z_terrain_mark_dirty(&t);
            ed_mark_edited();
        }
    } else if (z_terrain_sculpt(&t, local.x, local.z, ed.brush3_radius, (lower ? -1 : 1) * ed.brush3_strength * dt * 4,
                                terrain_mode, flatten)) {
        t.lightmap[0] = 0;
        ed_mark_edited();
    }
}
void level_terrain_end() {
    if (stroke_entity) {
        auto *d = z_entity_get(&ed.scene, stroke_entity);
        if (d && d->persistent_id == stroke_id && stroke_mode != 3) {
            if (!z_terrain_save_heights(&d->terrain, stroke_path.c_str())) {
                d->terrain = stroke_before;
                ed_mark_edited();
                message = "Cannot save terrain stroke; previous heightmap restored";
            }
        }
        stroke_entity = 0;
        weights.clear();
    }
}
void level_tools_smoke(int step) {
    static uint64_t mesh_id = 0, spline_id = 0, terrain_id = 0, scatter_id = 0;
    static float old_point = 0;
    static ZVec3 erased = {};
    static int children = 0;
    auto require = [](bool ok, const char *label) {
        if (!ok) {
            Z_ERROR("Level tools smoke: %s failed", label);
            std::abort();
        }
    };
    auto child_count = [](ZEntity root) {
        int n = 0;
        if (auto *d = z_entity_get(&ed.scene, root))
            for (auto c = d->first_child; c; c = z_entity_get(&ed.scene, c)->next_sibling)
                ++n;
        return n;
    };
    if (step == 0) {
        show_level_tools = true;
        auto e = create_brush();
        z_entity_get(&ed.scene, e)->transform.position.y = 7;
        mesh_id = z_entity_get(&ed.scene, e)->persistent_id;
        elements = true;
    }
    if (step == 1)
        require(z_brush_extrude(brush.get(), 5, 1) && publish_brush(ed.selected), "mesh edit");
    if (step == 2)
        ed_undo();
    if (step == 3) {
        sync();
        auto *m = z_mesh_get(z_entity_get(&ed.scene, ed.selected)->mesh.mesh);
        require(m && m->bounds_max.y < .51f, "mesh undo");
        ed_redo();
    }
    if (step == 4) {
        sync();
        auto *m = z_mesh_get(z_entity_get(&ed.scene, ed.selected)->mesh.mesh);
        require(m && m->bounds_max.y > 1.49f, "mesh redo");
        Z_INFO("Level tools smoke: mesh Undo/Redo passed");
    }
    if (step == 5) {
        auto e = create_spline();
        spline_id = z_entity_get(&ed.scene, e)->persistent_id;
        old_point = spline.points[1].y;
    }
    if (step == 6) {
        spline.points[1].y = old_point + 2;
        require(publish_spline(ed.selected), "spline edit");
    }
    if (step == 7)
        ed_undo();
    if (step == 8) {
        sync();
        require(fabsf(spline.points[1].y - old_point) < .001f, "spline undo");
        ed_redo();
    }
    if (step == 9) {
        sync();
        require(fabsf(spline.points[1].y - old_point - 2) < .001f, "spline redo");
        Z_INFO("Level tools smoke: spline Undo/Redo passed");
    }
    if (step == 10) {
        auto e = ed_create_terrain();
        auto *d = z_entity_get(&ed.scene, e);
        d->terrain.res = 17;
        d->terrain.size = {10, 10};
        d->terrain.height = 10;
        auto *h = z_terrain_heights(&d->terrain);
        for (int i = 0; i < 17 * 17; i++)
            h[i] = .2f;
        z_terrain_mark_dirty(&d->terrain);
        auto path = fresh(".zheight");
        require(z_terrain_save_heights(&d->terrain, path.c_str()), "terrain base");
        snprintf(d->terrain.heightmap, 256, "%s", path.c_str());
        terrain_id = d->persistent_id;
        ed.selected = e;
        ed_mark_edited();
    }
    auto te = z_scene_find_id(&ed.scene, terrain_id);
    if (step == 11) {
        terrain_mode = 0;
        ed.brush3_strength = 2;
        level_terrain_stroke(te, {0, 0, 0}, .25f, false);
        level_terrain_end();
    }
    if (step == 12)
        ed_undo();
    if (step == 13) {
        float h;
        require(z_terrain_height_local(&z_entity_get(&ed.scene, te)->terrain, 0, 0, &h, nullptr) &&
                    fabsf(h - 2) < .001f,
                "terrain undo");
        ed_redo();
    }
    if (step == 14) {
        float h;
        require(z_terrain_height_local(&z_entity_get(&ed.scene, te)->terrain, 0, 0, &h, nullptr) &&
                    fabsf(h - 4) < .001f,
                "terrain redo");
        Z_INFO("Level tools smoke: sculpt Undo/Redo passed");
    }
    if (step == 15) {
        terrain_mode = 3;
        paint_layer = 2;
        level_terrain_stroke(te, {0, 0, 0}, 1, false);
        level_terrain_end();
    }
    if (step == 16)
        ed_undo();
    if (step == 17) {
        require(!z_entity_get(&ed.scene, te)->terrain.layer_weights[0], "paint undo");
        ed_redo();
    }
    if (step == 18) {
        int w, h;
        auto *p = z_image_load_rgba(z_entity_get(&ed.scene, te)->terrain.layer_weights, &w, &h);
        require(p && p[((h / 2) * w + w / 2) * 4 + 2] > 250, "paint redo");
        z_image_free(p);
        Z_INFO("Level tools smoke: paint Undo/Redo passed");
    }
    if (step == 19) {
        ZScatterAsset recipe = {};
        recipe.settings = {42, 24, {0, 0, 0}, {8, 8}, 20, 40, 90, -100, 100, .5f, 1, .1f, 1, nullptr, 0, 0};
        recipe.spline_spacing = 1;
        recipe.corridor_width = 1;
        strcpy(recipe.mesh, "primitive:cone");
        ZScatterPoint points[24];
        int count = z_level_scatter(&ed.scene, &recipe.settings, 0, points, 24);
        require(count > 0, "scatter generation");
        auto root = publish_scatter(points, count, recipe, nullptr, 0);
        require(root != 0, "scatter publication");
        scatter_id = z_entity_get(&ed.scene, root)->persistent_id;
        children = child_count(root);
        erased = z_entity_world_position3(&ed.scene, z_entity_get(&ed.scene, root)->first_child);
    }
    auto root = z_scene_find_id(&ed.scene, scatter_id);
    if (step == 20)
        require(erase_scatter(root, erased, .01f) == 1, "scatter erase");
    if (step == 21)
        ed_undo();
    if (step == 22) {
        require(child_count(root) == children, "erase undo");
        ed_redo();
    }
    if (step == 23) {
        require(child_count(root) == children - 1, "erase redo");
        ed_undo();
    }
    if (step == 24)
        ed_undo();
    if (step == 25) {
        require(!root, "scatter creation undo");
        ed_redo();
    }
    if (step == 26) {
        require(root && child_count(root) == children, "scatter creation redo");
        Z_INFO("Level tools smoke: scatter/erase Undo/Redo passed");
    }
    if (step == 27) {
        ed.selected = z_scene_find_id(&ed.scene, mesh_id);
        sync();
        require(z_scene_find_id(&ed.scene, spline_id) != 0, "spline retained");
        ed_save_scene(ed.scene_path);
        auto target = z_entity_world_position3(&ed.scene, ed.selected);
        ed.cam3.pos = z_v3_add(target, z_v3(5, 4, 7));
        auto direction = z_v3_norm(z_v3_sub(target, ed.cam3.pos));
        ed.cam3.yaw = atan2f(direction.x, -direction.z);
        ed.cam3.pitch = asinf(direction.y);
        ed.cam3.focus = 9.5f;
        Z_INFO("Level tools smoke: all tools saved successfully");
    }
}
