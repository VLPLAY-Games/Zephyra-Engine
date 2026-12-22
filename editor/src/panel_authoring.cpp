#include "editor.h"
#include "zephyra/animation_tools.h"
#include "zephyra/actor.h"
#include <algorithm>
#include <filesystem>
#include <memory>
#include <cstring>
namespace {
bool show = false, dirty = false;
char path[256] = "Assets/Animation/New.zanim3d", model_path[256] = "", output[256] = "Assets/Animation/Rig.gltf",
     rig_path[256] = "Assets/Animation/Rig.zskel2d";
ZAnim3DAsset controller{};
std::unique_ptr<ZSkeleton2D> rig;
ZModel *model = nullptr;
int bone = 0, part = 0, clip = -1;
float clock_time = 0;
bool playing = false;
bool retarget_preview = false;
ZRetarget3D mapping{};
ZModel *source = nullptr;
char source_path[256] = "", map_path[256] = "Assets/Animation/Map.zretarget";
char actor_class_path[256] = "Assets/Actors/NewActor.zactor", actor_parent_path[256] = "";
std::string loaded_model_path;
std::string message;
bool initialized = false;
void default_controller() {
    z_anim3d_asset_default(&controller);
    controller.node_count = controller.state_count = 1;
    controller.nodes[0].speed = 1;
    controller.nodes[0].loop = true;
    snprintf(controller.states[0].name, 48, "Entry");
}
void init() {
    if (initialized)
        return;
    initialized = true;
    default_controller();
    rig = std::make_unique<ZSkeleton2D>();
}
void folders(const char *p) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(p).parent_path(), ec);
}
void changed() { dirty = true; }
void diagram() {
    ImVec2 p = ImGui::GetCursorScreenPos(), sz(ImGui::GetContentRegionAvail().x, 180);
    ImGui::InvisibleButton("State diagram", sz);
    auto *d = ImGui::GetWindowDrawList();
    std::vector<ImVec2> centers(controller.state_count);
    for (int i = 0; i < controller.state_count; i++)
        centers[i] = ImVec2(p.x + 75 + (i % 4) * 145, p.y + 25 + (i / 4) * 42);
    for (int i = 0; i < controller.transition_count; i++) {
        auto &t = controller.transitions[i];
        if (t.from >= 0 && t.from < controller.state_count && t.to >= 0 && t.to < controller.state_count)
            d->AddLine(centers[t.from], centers[t.to], IM_COL32(240, 190, 80, 255), 2);
    }
    for (int i = 0; i < controller.state_count; i++) {
        auto a = centers[i];
        d->AddRectFilled(ImVec2(a.x - 65, a.y - 14), ImVec2(a.x + 65, a.y + 14), IM_COL32(55, 85, 120, 255), 4);
        d->AddText(ImVec2(a.x - 60, a.y - 8), ~0u, controller.states[i].name);
    }
}
void animator() {
    ImGui::InputText("Controller", path, sizeof path);
    if (ImGui::Button("New controller")) {
        default_controller();
        changed();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load controller")) {
        message = z_anim3d_asset_load(&controller, path) ? "Controller loaded" : "Invalid controller";
    }
    ImGui::SameLine();
    if (ImGui::Button("Save controller")) {
        folders(path);
        message = z_anim3d_asset_save(&controller, path) ? "Controller saved" : "Validation/save failed";
    }
    diagram();
    if (controller.node_count && ImGui::CollapsingHeader("Blend tree diagram")) {
        ImVec2 p = ImGui::GetCursorScreenPos(),
               size(ImGui::GetContentRegionAvail().x, 80 * ((controller.node_count + 3) / 4));
        ImGui::InvisibleButton("Blend graph", size);
        auto *draw = ImGui::GetWindowDrawList();
        auto center = [&](int i) { return ImVec2(p.x + (i % 4 + .5f) * size.x / 4, p.y + 35 + (i / 4) * 80); };
        for (int i = 0; i < controller.node_count; i++)
            if (controller.nodes[i].type)
                for (int j = 0; j < controller.nodes[i].count; j++) {
                    int child = controller.nodes[i].children[j];
                    if (child >= 0 && child < controller.node_count)
                        draw->AddLine(center(i), center(child), IM_COL32(90, 190, 230, 255), 2);
                }
        for (int i = 0; i < controller.node_count; i++) {
            auto c = center(i);
            draw->AddRectFilled(ImVec2(c.x - 55, c.y - 20), ImVec2(c.x + 55, c.y + 20), IM_COL32(55, 80, 110, 255), 4);
            char label[64];
            snprintf(label, sizeof label, "%d: %s", i,
                     controller.nodes[i].type == 0   ? controller.nodes[i].clip
                     : controller.nodes[i].type == 1 ? "Blend 1D"
                                                     : "Blend 2D");
            draw->AddText(ImVec2(c.x - 50, c.y - 8), ~0u, label);
        }
    }
    if (ImGui::CollapsingHeader("Parameters")) {
        if (controller.parameter_count < Z_ANIM3D_PARAMS && ImGui::Button("Add parameter")) {
            int i = controller.parameter_count++;
            snprintf(controller.parameters[i], 32, "parameter%d", i);
            changed();
        }
        for (int i = 0; i < controller.parameter_count; i++) {
            ImGui::PushID(i);
            if (ImGui::InputText("Name", controller.parameters[i], 32) |
                ImGui::DragFloat("Default", &controller.defaults[i], .01f))
                changed();
            bool trigger = (controller.triggers & (1u << i)) != 0;
            if (ImGui::Checkbox("Trigger", &trigger)) {
                controller.triggers ^= 1u << i;
                changed();
            }
            ImGui::Separator();
            ImGui::PopID();
        }
    }
    if (ImGui::CollapsingHeader("Blend tree nodes")) {
        if (controller.node_count < Z_ANIM3D_NODES && ImGui::Button("Add clip / blend node")) {
            auto &n = controller.nodes[controller.node_count++];
            memset(&n, 0, sizeof n);
            n.speed = 1;
            n.loop = true;
            changed();
        }
        for (int i = 0; i < controller.node_count; i++) {
            ImGui::PushID(i + 1000);
            auto &n = controller.nodes[i];
            if (ImGui::TreeNode("Node", "Node %d", i)) {
                if (ImGui::Combo("Type", &n.type, "Clip\0Blend 1D\0Blend 2D\0") |
                    ImGui::InputText("Clip", n.clip, sizeof n.clip) |
                    ImGui::InputText("Source model", n.source, sizeof n.source) |
                    ImGui::InputText("Retarget map", n.retarget, sizeof n.retarget) |
                    ImGui::DragFloat("Speed", &n.speed, .01f) | ImGui::Checkbox("Loop", &n.loop) |
                    ImGui::InputInt("Parameter X", &n.param_x) | ImGui::InputInt("Parameter Y", &n.param_y))
                    changed();
                if (n.type) {
                    if (ImGui::SliderInt("Children", &n.count, 1, 8))
                        changed();
                    for (int j = 0; j < n.count; j++) {
                        ImGui::PushID(j);
                        if (ImGui::InputInt("Child node", &n.children[j]) |
                            ImGui::DragFloat2("Blend coordinates", &n.points[j].x, .01f))
                            changed();
                        ImGui::PopID();
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    if (ImGui::CollapsingHeader("States and transitions")) {
        if (controller.state_count < Z_ANIM3D_STATES && ImGui::Button("Add state")) {
            int i = controller.state_count++;
            snprintf(controller.states[i].name, 48, "State%d", i);
            controller.states[i].node = 0;
            changed();
        }
        if (ImGui::InputInt("Initial state", &controller.initial_state) |
            ImGui::InputInt("Root bone", &controller.root_node))
            changed();
        for (int i = 0; i < controller.state_count; i++) {
            ImGui::PushID(i + 2000);
            auto &s = controller.states[i];
            if (ImGui::InputText("State", s.name, sizeof s.name) | ImGui::InputInt("Node", &s.node) |
                ImGui::Checkbox("Synchronize", &s.sync))
                changed();
            ImGui::PopID();
        }
        if (controller.transition_count < Z_ANIM3D_TRANSITIONS && ImGui::Button("Add transition")) {
            auto &t = controller.transitions[controller.transition_count++];
            memset(&t, 0, sizeof t);
            t.duration = .2f;
            t.to = 1;
            changed();
        }
        for (int i = 0; i < controller.transition_count; i++) {
            ImGui::PushID(i + 3000);
            auto &t = controller.transitions[i];
            if (ImGui::TreeNode("Transition", "Transition %d", i)) {
                if (ImGui::InputInt("From (-1 any)", &t.from) | ImGui::InputInt("To", &t.to) |
                    ImGui::DragFloat("Duration", &t.duration, .01f, 0, 10) |
                    ImGui::DragFloat("Exit time", &t.exit_time, .01f) | ImGui::Checkbox("Interrupt", &t.interrupt) |
                    ImGui::SliderInt("Conditions", &t.count, 0, 4))
                    changed();
                for (int j = 0; j < t.count; j++) {
                    ImGui::PushID(j);
                    if (ImGui::InputInt("Parameter", &t.conditions[j].param) |
                        ImGui::Combo("Operation", &t.conditions[j].op, ">\0<\0>=\0<=\0==\0!=\0") |
                        ImGui::DragFloat("Threshold", &t.conditions[j].value, .01f))
                        changed();
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }
    if (ImGui::CollapsingHeader("Animation events")) {
        if (controller.event_count < Z_ANIM3D_EVENTS && ImGui::Button("Add event")) {
            auto &e = controller.events[controller.event_count++];
            memset(&e, 0, sizeof e);
            snprintf(e.name, 48, "event");
            changed();
        }
        for (int i = 0; i < controller.event_count; i++) {
            ImGui::PushID(i + 4000);
            auto &e = controller.events[i];
            if (ImGui::InputText("Clip", e.clip, 48) | ImGui::InputText("Event", e.name, 48) |
                ImGui::DragFloat("Time", &e.time, .01f, 0, 3600) | ImGui::DragFloat("Value", &e.value, .01f))
                changed();
            ImGui::PopID();
        }
    }
    if (ImGui::CollapsingHeader("Layers and IK")) {
        if (controller.layer_count < Z_ANIM3D_LAYERS && ImGui::Button("Add layer")) {
            auto &l = controller.layers[controller.layer_count++];
            memset(&l, 0, sizeof l);
            l.weight = 1;
            l.weight_param = -1;
            std::fill(l.mask, l.mask + Z_ANIM3D_BONES, 1);
            changed();
        }
        for (int i = 0; i < controller.layer_count; i++) {
            ImGui::PushID(i + 5000);
            auto &l = controller.layers[i];
            if (ImGui::InputInt("Layer node", &l.node) | ImGui::SliderFloat("Weight", &l.weight, 0, 1) |
                ImGui::InputInt("Weight parameter", &l.weight_param) | ImGui::Checkbox("Additive", &l.additive))
                changed();
            int n = model ? model->node_count : 1;
            for (int j = 0; j < n; j++) {
                ImGui::PushID(j);
                if (ImGui::SliderFloat(model ? model->nodes[j].name : "Root mask", &l.mask[j], 0, 1))
                    changed();
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        if (controller.ik_count < Z_ANIM3D_IK && ImGui::Button("Add IK chain")) {
            auto &k = controller.ik[controller.ik_count++];
            memset(&k, 0, sizeof k);
            k.count = 3;
            k.chain[1] = 1;
            k.chain[2] = 2;
            k.iterations = 16;
            k.tolerance = .001f;
            changed();
        }
        for (int i = 0; i < controller.ik_count; i++) {
            ImGui::PushID(i + 6000);
            auto &k = controller.ik[i];
            if (ImGui::Combo("Solver", &k.type, "Two bone\0FABRIK\0") |
                ImGui::SliderInt("Chain length", &k.count, 3, 32) |
                ImGui::SliderInt("Iterations", &k.iterations, 1, 64) |
                ImGui::DragFloat("Tolerance", &k.tolerance, .0001f, .00001f, 1))
                changed();
            for (int j = 0; j < k.count; j++) {
                ImGui::PushID(j);
                if (ImGui::InputInt("Bone", &k.chain[j]) | ImGui::SliderFloat("Swing limit", &k.max_swing[j], 0, 180) |
                    ImGui::SliderFloat("Twist limit", &k.max_twist[j], 0, 180))
                    changed();
                ImGui::PopID();
            }
            ImGui::PopID();
        }
    }
    if (ImGui::Button("Assign saved controller to selected mesh")) {
        if (auto *d = z_entity_get(&ed.scene, ed.selected); d && (d->mask & Z_COMP_MESH)) {
            snprintf(d->mesh.animator3d.controller, 256, "%s", path);
            ed_mark_edited();
            z_anim3d_cache_clear();
        }
    }
    ImGui::TextColored(z_anim3d_asset_validate(&controller) ? ImVec4(.4, 1, .5, 1) : ImVec4(1, .4, .3, 1), "%s",
                       z_anim3d_asset_validate(&controller) ? "Valid runtime controller"
                                                            : "Invalid references / parameters: save is blocked");
}
void preview(bool two) {
    ImVec2 p = ImGui::GetCursorScreenPos(), sz(ImGui::GetContentRegionAvail().x, 300);
    ImGui::InvisibleButton("Rig preview", sz);
    auto *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), IM_COL32(22, 25, 30, 255));
    static float zoom = 70, yaw = 0, pitch = 0;
    ImGui::SetNextItemWidth(140);
    ImGui::SliderFloat("Preview zoom", &zoom, 5, 300);
    if (!two) {
        ImGui::SliderAngle("Orbit yaw", &yaw, -180, 180);
        ImGui::SliderAngle("Orbit pitch", &pitch, -85, 85);
    }
    auto screen = [&](ZVec3 v) {
        if (!two) {
            float x = v.x * cosf(yaw) + v.z * sinf(yaw), z = -v.x * sinf(yaw) + v.z * cosf(yaw);
            v.x = x;
            v.y = v.y * cosf(pitch) - z * sinf(pitch);
        }
        return ImVec2(p.x + sz.x * .5f + v.x * zoom, p.y + sz.y * .85f - v.y * zoom);
    };
    std::vector<ZVec3> points;
    std::vector<ZMat4> world;
    if (two) {
        std::vector<ZMat4> skin(rig->bone_count);
        world.resize(rig->bone_count);
        z_skeleton2d_pose(rig.get(), clip, clock_time, -1, 0, 0, skin.data());
        std::vector<ZVec2> pos(rig->vertex_count);
        z_skeleton2d_skin(rig.get(), skin.data(), pos.data());
        for (auto v : pos)
            points.push_back(z_v3(v.x, v.y, 0));
        for (int i = 0; i < rig->bone_count; i++)
            world[i] = z_mat4_mul(skin[i], z_mat4_inverse_affine(rig->inverse_bind[i]));
    } else if (model) {
        world.resize(model->node_count);
        z_model_pose(model, clip, clock_time, true, world.data());
        if (retarget_preview && source && source->node_count <= Z_ANIM3D_BONES) {
            std::vector<ZPose3> sp(source->node_count), tp(model->node_count);
            std::vector<unsigned char> scratch(model->node_count);
            if (z_pose3_sample(source, clip, clock_time, true, sp.data()) &&
                z_retarget3d_pose(source, sp.data(), model, &mapping, tp.data()))
                z_pose3_world(model, tp.data(), world.data(), scratch.data());
        }
        if (part >= 0 && part < model->part_count) {
            auto &pt = model->parts[part];
            auto *m = pt.mesh;
            if (m) {
                points.resize(m->vertex_count);
                if (pt.skin >= 0) {
                    ZMat4 joints[Z_MODEL_MAX_JOINTS];
                    z_model_skin_matrices(model, pt.skin, world.data(), joints);
                    z_pose3_skin_cpu(m, joints, model->skins[pt.skin].joint_count, points.data());
                } else
                    for (int i = 0; i < m->vertex_count; i++)
                        points[i] = z_mat4_point3(world[pt.node],
                                                  z_v3(m->verts[i].pos[0], m->verts[i].pos[1], m->verts[i].pos[2]));
            }
        }
    }
    for (size_t i = 0; i < points.size(); i++) {
        float w = 0;
        if (two) {
            for (int j = 0; j < 4; j++)
                if (rig->vertices[i].bones[j] == bone)
                    w += rig->vertices[i].weights[j];
        } else if (model && part < model->part_count) {
            auto &pt = model->parts[part];
            if (pt.mesh->skin_weights && pt.skin >= 0)
                for (int j = 0; j < 4; j++) {
                    int joint = (int)pt.mesh->skin_joints[i * 4 + j];
                    if (joint < model->skins[pt.skin].joint_count && model->skins[pt.skin].joints[joint] == bone)
                        w += pt.mesh->skin_weights[i * 4 + j];
                }
        }
        dl->AddCircleFilled(screen(points[i]), 2, ImGui::ColorConvertFloat4ToU32(ImVec4(w, .25f, 1 - w, 1)));
    }
    int count = two ? rig->bone_count : model ? model->node_count : 0;
    for (int i = 0; i < count; i++) {
        int parent = two ? rig->bones[i].parent : model->nodes[i].parent;
        ZVec3 v = z_v3(world[i].m[12], world[i].m[13], world[i].m[14]);
        auto a = screen(v);
        if (parent >= 0) {
            auto &m = world[parent];
            dl->AddLine(a, screen(z_v3(m.m[12], m.m[13], m.m[14])), IM_COL32(180, 200, 100, 255), 2);
        }
        dl->AddCircleFilled(a, i == bone ? 6 : 4, i == bone ? IM_COL32(255, 190, 40, 255) : ~0u);
        if (ImGui::IsMouseClicked(0) && hypotf(ImGui::GetIO().MousePos.x - a.x, ImGui::GetIO().MousePos.y - a.y) < 10)
            bone = i;
    }
    static bool paint = false;
    static float radius = 25, strength = .04f;
    ImGui::Checkbox("Paint selected bone (Shift erases)", &paint);
    ImGui::SliderFloat("Brush pixels", &radius, 3, 100);
    ImGui::SliderFloat("Strength", &strength, .001f, .25f);
    auto mouse = ImGui::GetIO().MousePos;
    if (paint && ImGui::IsMouseDown(0) && mouse.x >= p.x && mouse.x <= p.x + sz.x && mouse.y >= p.y &&
        mouse.y <= p.y + sz.y) {
        for (size_t i = 0; i < points.size(); i++) {
            auto v = screen(points[i]);
            float distance = hypotf(v.x - mouse.x, v.y - mouse.y);
            if (distance >= radius)
                continue;
            float amount = strength * (1 - distance / radius) * (ImGui::GetIO().KeyShift ? -1 : 1);
            if (two) {
                auto &v = rig->vertices[i];
                float joints[4];
                for (int j = 0; j < 4; j++)
                    joints[j] = v.bones[j];
                if (z_weights_paint(v.weights, joints, bone, amount)) {
                    for (int j = 0; j < 4; j++)
                        v.bones[j] = (uint16_t)joints[j];
                    changed();
                }
            } else if (model && part < model->part_count) {
                auto &pt = model->parts[part];
                int joint = -1;
                if (pt.skin >= 0)
                    for (int j = 0; j < model->skins[pt.skin].joint_count; j++)
                        if (model->skins[pt.skin].joints[j] == bone)
                            joint = j;
                if (joint >= 0 && pt.mesh->skin_weights &&
                    z_weights_paint(pt.mesh->skin_weights + i * 4, pt.mesh->skin_joints + i * 4, joint, amount))
                    changed();
            }
        }
    }
}
void skeleton3() {
    if (ImGui::Button("New skinned 3D rig")) {
        z_model_free(model);
        model = z_model_authoring_new();
        loaded_model_path = "@new";
        bone = part = 0;
        clip = -1;
        changed();
    }
    ImGui::InputText("Model", model_path, sizeof model_path);
    if (ImGui::Button("Load model (CPU authoring copy)")) {
        auto *m = z_model_load_cpu(model_path);
        if (m && m->node_count <= Z_ANIM3D_BONES) {
            z_model_free(model);
            model = m;
            loaded_model_path = model_path;
            bone = part = 0;
            clip = -1;
        } else {
            z_model_free(m);
            message = "Invalid model / too many nodes";
        }
    }
    ImGui::InputText("Export glTF", output, sizeof output);
    if (ImGui::Button("Export rig + weights + animation")) {
        folders(output);
        message = z_model_export_gltf(model, output) ? "glTF exported; import through Library" : "Export failed";
    }
    if (!model)
        return;
    bone = std::max(0, std::min(bone, model->node_count - 1));
    preview(false);
    if (ImGui::InputInt("Preview clip (-1 bind)", &clip))
        clip = std::max(-1, std::min(model->anim_count - 1, clip));
    ImGui::SliderInt("Mesh part", &part, 0, std::max(0, model->part_count - 1));
    for (int i = 0; i < model->node_count; i++) {
        ImGui::PushID(i);
        if (ImGui::Selectable(model->nodes[i].name, i == bone))
            bone = i;
        ImGui::PopID();
    }
    if (bone >= 0 && bone < model->node_count) {
        auto &b = model->nodes[bone];
        if (ImGui::InputText("Bone name", b.name, 48) | ImGui::DragFloat3("Bind translation", &b.t.x, .01f) |
            ImGui::DragFloat4("Bind quaternion", b.r, .005f) | ImGui::DragFloat3("Bind scale", &b.s.x, .01f)) {
            float len = 0;
            for (float q : b.r)
                len += q * q;
            if (len > 1e-8f)
                for (float &q : b.r)
                    q /= sqrtf(len);
            changed();
        }
    }
    if (model->node_count < Z_ANIM3D_BONES && ImGui::Button("Add child bone")) {
        int i = model->node_count++;
        model->nodes = (ZModelNode *)z_realloc(model->nodes, model->node_count * sizeof(ZModelNode));
        auto &n = model->nodes[i];
        memset(&n, 0, sizeof n);
        n.parent = bone;
        n.t.y = .5f;
        n.s = z_v3(1, 1, 1);
        n.r[3] = 1;
        snprintf(n.name, 48, "Bone%d", i);
        if (model->skin_count && model->skins[0].joint_count < Z_MODEL_MAX_JOINTS) {
            auto &s = model->skins[0];
            s.joints[s.joint_count++] = i;
        }
        bone = i;
        changed();
    }
    if (ImGui::Button("Recalculate inverse bind matrices")) {
        message = z_model_rebind(model) ? "Bind pose updated" : "Invalid hierarchy / singular bind";
        changed();
    }
    if (ImGui::Button("Add 3D animation clip")) {
        int i = model->anim_count++;
        model->anims = (ZModelAnim *)z_realloc(model->anims, model->anim_count * sizeof(ZModelAnim));
        memset(&model->anims[i], 0, sizeof(ZModelAnim));
        snprintf(model->anims[i].name, 48, "Clip%d", i);
        model->anims[i].duration = 2;
        clip = i;
        changed();
    }
    if (clip >= 0 && clip < model->anim_count) {
        static ZPose3 pose{};
        static int previous_bone = -1;
        if (previous_bone != bone) {
            pose.t = model->nodes[bone].t;
            pose.s = model->nodes[bone].s;
            memcpy(pose.r, model->nodes[bone].r, sizeof pose.r);
            previous_bone = bone;
        }
        ImGui::InputText("Animation name", model->anims[clip].name, 48);
        ImGui::DragFloat3("Key translation", &pose.t.x, .01f);
        ImGui::DragFloat4("Key quaternion", pose.r, .005f);
        ImGui::DragFloat3("Key scale", &pose.s.x, .01f);
        if (ImGui::Button("Record TRS key at cursor")) {
            float norm = 0;
            for (float q : pose.r)
                norm += q * q;
            if (norm > 1e-8f) {
                for (float &q : pose.r)
                    q /= sqrtf(norm);
                message = z_model_animation_key(model, clip, bone, clock_time, &pose) ? "Animation key recorded"
                                                                                      : "Invalid animation key";
                changed();
            }
        }
    }
    ImGui::Separator();
    ImGui::InputText("Retarget source", source_path, sizeof source_path);
    if (ImGui::Button("Load source / map by names")) {
        auto *m = z_model_load_cpu(source_path);
        if (m) {
            z_model_free(source);
            source = m;
            z_retarget3d_by_name(source, model, &mapping);
            changed();
        }
    }
    ImGui::Checkbox("Preview mapped source animation", &retarget_preview);
    ImGui::InputText("Retarget asset", map_path, sizeof map_path);
    if (source) {
        if (ImGui::Button("Load mapping"))
            message = z_retarget3d_load(&mapping, map_path, source, model) ? "Mapping loaded" : "Mapping invalid";
        ImGui::SameLine();
        if (ImGui::Button("Save mapping")) {
            folders(map_path);
            message = z_retarget3d_save(&mapping, map_path, source, model) ? "Mapping saved" : "Mapping invalid";
        }
        if (ImGui::DragFloat("Root scale", &mapping.root_scale, .01f, .001f, 100))
            changed();
        if (mapping.count < Z_ANIM3D_BONES && ImGui::Button("Add mapping")) {
            mapping.source[mapping.count] = 0;
            mapping.target[mapping.count++] = 0;
            changed();
        }
        for (int i = 0; i < mapping.count; i++) {
            ImGui::PushID(i + 7000);
            if (ImGui::SliderInt("Source bone", &mapping.source[i], 0, source->node_count - 1) |
                ImGui::SliderInt("Target bone", &mapping.target[i], 0, model->node_count - 1))
                changed();
            ImGui::PopID();
        }
    }
}
void skeleton2() {
    ImGui::InputText("2D rig", rig_path, sizeof rig_path);
    if (ImGui::Button("Load 2D rig")) {
        message = z_skeleton2d_load(rig.get(), rig_path) ? "2D rig loaded" : "Invalid 2D rig";
        bone = 0;
        clip = -1;
    }
    ImGui::SameLine();
    if (ImGui::Button("Save 2D rig")) {
        folders(rig_path);
        message = z_skeleton2d_save(rig.get(), rig_path) ? "2D rig saved" : "Invalid rig / save failed";
    }
    ImGui::InputText("Texture", rig->texture, sizeof rig->texture);
    if (ImGui::Button("New quad rig")) {
        *rig = ZSkeleton2D{};
        snprintf(rig->texture, 256, "Assets/Textures/White.png");
        rig->bone_count = 1;
        snprintf(rig->bones[0].name, 64, "Root");
        rig->bones[0].parent = -1;
        rig->bones[0].scale = z_v2(1, 1);
        rig->inverse_bind[0] = z_mat4_identity();
        rig->mesh_count = 1;
        auto &m = rig->meshes[0];
        snprintf(m.name, 64, "Mesh");
        m.color = {1, 1, 1, 1};
        m.vertex_count = rig->vertex_count = 4;
        m.index_count = rig->index_count = 6;
        for (int i = 0; i < 4; i++) {
            auto &v = rig->vertices[i];
            v.position = z_v2((i & 1) ? 1 : -1, (i & 2) ? 2 : 0);
            v.uv = z_v2((i & 1) ? 1 : 0, (i & 2) ? 0 : 1);
            v.weights[0] = 1;
        }
        uint16_t ix[] = {0, 1, 2, 1, 3, 2};
        memcpy(rig->indices, ix, sizeof ix);
        bone = 0;
        changed();
    }
    if (!rig->bone_count)
        return;
    bone = std::max(0, std::min(bone, rig->bone_count - 1));
    preview(true);
    for (int i = 0; i < rig->bone_count; i++) {
        ImGui::PushID(i);
        if (ImGui::Selectable(rig->bones[i].name, i == bone))
            bone = i;
        ImGui::PopID();
    }
    if (bone >= 0 && bone < rig->bone_count) {
        auto &b = rig->bones[bone];
        if (ImGui::InputText("Bone", b.name, 64) | ImGui::DragFloat2("Bind position", &b.position.x, .01f) |
            ImGui::DragFloat("Bind radians", &b.rotation, .01f) | ImGui::DragFloat2("Bind scale", &b.scale.x, .01f))
            changed();
    }
    if (rig->bone_count < Z_SKEL2D_BONES && ImGui::Button("Add 2D child")) {
        int i = rig->bone_count++;
        auto &b = rig->bones[i];
        snprintf(b.name, 64, "Bone%d", i);
        b.parent = bone;
        b.position.y = .5f;
        b.scale = z_v2(1, 1);
        bone = i;
        changed();
    }
    ZMat4 world[Z_SKEL2D_BONES];
    for (int i = 0; i < rig->bone_count; i++) {
        auto &b = rig->bones[i];
        world[i] = z_mat4_trs(b.position, b.rotation, b.scale);
        if (b.parent >= 0)
            world[i] = z_mat4_mul(world[b.parent], world[i]);
        rig->inverse_bind[i] = z_mat4_inverse_affine(world[i]);
    }
    if (ImGui::InputInt("2D preview clip", &clip))
        clip = std::max(-1, std::min(rig->clip_count - 1, clip));
    if (rig->clip_count < Z_SKEL2D_CLIPS && ImGui::Button("Add 2D clip")) {
        int i = rig->clip_count++;
        snprintf(rig->clips[i].name, 64, "Clip%d", i);
        rig->clips[i].duration = 2;
        rig->clips[i].loop = true;
        clip = i;
        changed();
    }
    if (clip >= 0 && clip < rig->clip_count && rig->key_count < Z_SKEL2D_KEYS &&
        ImGui::Button("Key selected bone at cursor")) {
        int at = -1;
        for (int i = 0; i < rig->key_count; i++)
            if (rig->keys[i].clip == clip && rig->keys[i].bone == bone &&
                fabsf(rig->keys[i].time - clock_time) < .0001f)
                at = i;
        if (at < 0)
            at = rig->key_count++;
        auto &k = rig->keys[at];
        auto &b = rig->bones[bone];
        k = {clip, bone, std::min(clock_time, rig->clips[clip].duration), b.position, b.scale, b.rotation};
        changed();
    }
}
void actors() {
    auto &class_path = actor_class_path;
    auto &parent = actor_parent_path;
    static char mesh[256] = "primitive:cube", script[256] = "";
    ImGui::InputText("Class asset", class_path, sizeof class_path);
    ImGui::InputText("Parent Actor class", parent, sizeof parent);
    if (ImGui::Button("Create Actor root")) {
        ed.selected = z_entity_create(&ed.scene, "Actor", Z_NULL_ENTITY);
        ed_mark_edited();
    }
    ImGui::SameLine();
    if (ImGui::Button("Place / edit class instance")) {
        auto e = z_actor_instantiate(&ed.scene, class_path, Z_NULL_ENTITY);
        if (e) {
            ed.selected = e;
            ed_mark_edited();
        } else
            message = "Cannot instantiate class (missing / cyclic parent)";
    }
    auto *d = z_entity_get(&ed.scene, ed.selected);
    if (!d)
        return;
    ImGui::TextWrapped("Authoring selection: %s. Hierarchy + Inspector + Scene viewport edit and preview the component "
                       "tree. Inherited components can be overridden or reverted; remove them in the base class.",
                       d->name);
    if (ImGui::Button("Save selected tree as Actor class")) {
        folders(class_path);
        message = z_actor_class_save(&ed.scene, ed.selected, class_path, parent)
                      ? "Actor class saved"
                      : "Invalid class / parent cycle / save failed";
    }
    if (ImGui::Button("Refresh placed instances")) {
        z_prefab_cache_clear();
        z_scene_refresh_prefabs(&ed.scene);
        ed_mark_edited();
    }
    ImGui::Separator();
    ImGui::InputText("Static / skeletal mesh", mesh, sizeof mesh);
    ImGui::InputText("Visual script", script, sizeof script);
    static int kind = 0;
    ImGui::Combo("Component kind", &kind,
                 "Transform\0Static mesh\0Skeletal mesh\0Box collider\0Audio\0Light\0Script\0");
    if (ImGui::Button("Add component child")) {
        ZEntity child = z_entity_create(&ed.scene, "Component", ed.selected);
        auto *c = z_entity_get(&ed.scene, child);
        if (kind == 1 || kind == 2)
            z_entity_add_mesh(c, mesh);
        if (kind == 3)
            z_entity_add_collider3d(c, (ZShape3D)0);
        if (kind == 4)
            z_entity_add_audio(c);
        if (kind == 5)
            z_entity_add_light(c, Z_LIGHT_POINT);
        if (kind == 6) {
            c->mask |= Z_COMP_SCRIPT;
            snprintf(c->script.graph, 256, "%s", script);
        }
        ed.selected = child;
        ed_mark_edited();
    }
    d = z_entity_get(&ed.scene, ed.selected);
    if (d && (d->mask & Z_COMP_SCRIPT)) {
        ZGraph local{}, g{};
        z_graph_init(&local, "");
        z_graph_init(&g, "");
        if (z_graph_load(&local, d->script.graph) && z_graph_resolve(&local, &g)) {
            for (int i = 0; i < g.var_count; i++) {
                float value = g.vars[i].def;
                bool override = false;
                for (int j = 0; j < d->script.exposed_count; j++)
                    if (!strcmp(d->script.exposed[j].name, g.vars[i].name)) {
                        value = d->script.exposed[j].value;
                        override = true;
                    }
                ImGui::PushID(i);
                if (ImGui::DragFloat(g.vars[i].name, &value, .01f)) {
                    z_actor_property_set(&ed.scene, ed.selected, g.vars[i].name, value);
                    ed_mark_edited();
                }
                if (override) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Reset")) {
                        for (int j = 0; j < d->script.exposed_count; j++)
                            if (!strcmp(d->script.exposed[j].name, g.vars[i].name)) {
                                memmove(&d->script.exposed[j], &d->script.exposed[j + 1],
                                        (--d->script.exposed_count - j) * sizeof d->script.exposed[0]);
                                break;
                            }
                        ed_mark_edited();
                    }
                }
                ImGui::PopID();
            }
        }
        z_graph_free(&local);
        z_graph_free(&g);
    }
}

} // namespace
void panel_authoring() {
    init();
    if (!show)
        return;
    ImGui::SetNextWindowSize(ImVec2(620, 720), ImGuiCond_Appearing);
    if (!ImGui::Begin("Animation Tools / Actor Classes", &show)) {
        ImGui::End();
        return;
    }
    if (ed.play != PlayState::Edit) {
        ImGui::TextUnformatted("Stop Play to edit assets");
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted(dirty ? "Modified authoring document" : "Animation authoring");
    ImGui::Checkbox("Play pose preview", &playing);
    ImGui::SameLine();
    ImGui::DragFloat("Time", &clock_time, .01f, 0, 3600);
    if (playing)
        clock_time += ImGui::GetIO().DeltaTime;
    if (ImGui::BeginTabBar("Authoring")) {
        if (ImGui::BeginTabItem("Actor Classes")) {
            actors();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Animator 3D")) {
            animator();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Skeleton 3D")) {
            skeleton3();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Skeleton 2D")) {
            skeleton2();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::TextWrapped("%s", message.c_str());
    ImGui::End();
}
void panel_authoring_show() { show = true; }
void panel_authoring_shutdown() {
    z_model_free(model);
    model = nullptr;
    z_model_free(source);
    source = nullptr;
}
std::vector<unsigned char> panel_authoring_capture() {
    init();
    std::vector<unsigned char> b;
    auto add = [&](const void *p, size_t n) {
        auto *c = (const unsigned char *)p;
        b.insert(b.end(), c, c + n);
    };
    char source_id[256] = {0};
    snprintf(source_id, 256, "%s", loaded_model_path.c_str());
    add(source_id, 256);
    add(path, 256);
    add(rig_path, 256);
    add(&controller, sizeof controller);
    add(rig.get(), sizeof *rig);
    add(&mapping, sizeof mapping);
    int n = model ? model->node_count : 0;
    add(&n, sizeof n);
    if (n) {
        add(model->nodes, n * sizeof(ZModelNode));
        add(model->skins, model->skin_count * sizeof(ZModelSkin));
        add(&model->anim_count, sizeof(int));
        for (int i = 0; i < model->anim_count; i++) {
            auto &a = model->anims[i];
            add(a.name, 48);
            add(&a.duration, sizeof(float));
            add(&a.channel_count, sizeof(int));
            for (int j = 0; j < a.channel_count; j++) {
                auto &c = a.channels[j];
                add(&c.node, sizeof(int));
                add(&c.path, sizeof(int));
                add(&c.linear, sizeof(int));
                add(&c.count, sizeof(int));
                add(c.times, c.count * sizeof(float));
                add(c.values, c.count * (c.path == 1 ? 4 : 3) * (c.linear == 2 ? 3 : 1) * sizeof(float));
            }
        }
    }
    if (model)
        for (int i = 0; i < model->part_count; i++) {
            auto *m = model->parts[i].mesh;
            if (m && m->skin_weights) {
                add(m->skin_weights, m->vertex_count * 4 * sizeof(float));
                add(m->skin_joints, m->vertex_count * 4 * sizeof(float));
            }
        }
    return b;
}
void panel_authoring_restore(const std::vector<unsigned char> &b) {
    init();
    size_t offset = 0;
    auto read = [&](void *p, size_t n) {
        if (offset + n > b.size())
            return false;
        memcpy(p, b.data() + offset, n);
        offset += n;
        return true;
    };
    char source_id[256] = {0};
    read(source_id, 256);
    read(path, 256);
    read(rig_path, 256);
    if (loaded_model_path != source_id) {
        z_model_free(model);
        model = source_id[0] ? (strcmp(source_id, "@new") ? z_model_load_cpu(source_id) : z_model_authoring_new())
                             : nullptr;
        loaded_model_path = source_id;
    }
    read(&controller, sizeof controller);
    read(rig.get(), sizeof *rig);
    read(&mapping, sizeof mapping);
    int n = 0;
    read(&n, sizeof n);
    if (!n && model) {
        z_model_free(model);
        model = nullptr;
        loaded_model_path.clear();
    }
    if (n && model && n <= Z_ANIM3D_BONES) {
        model->nodes = (ZModelNode *)z_realloc(model->nodes, n * sizeof(ZModelNode));
        model->node_count = n;
        read(model->nodes, n * sizeof(ZModelNode));
        read(model->skins, model->skin_count * sizeof(ZModelSkin));
        for (int i = 0; i < model->anim_count; i++) {
            for (int j = 0; j < model->anims[i].channel_count; j++) {
                z_free(model->anims[i].channels[j].times);
                z_free(model->anims[i].channels[j].values);
            }
            z_free(model->anims[i].channels);
        }
        z_free(model->anims);
        model->anims = nullptr;
        model->anim_count = 0;
        read(&model->anim_count, sizeof(int));
        model->anims = (ZModelAnim *)z_alloc(model->anim_count * sizeof(ZModelAnim));
        for (int i = 0; i < model->anim_count; i++) {
            auto &a = model->anims[i];
            read(a.name, 48);
            read(&a.duration, sizeof(float));
            read(&a.channel_count, sizeof(int));
            a.channels = (ZModelChannel *)z_alloc(a.channel_count * sizeof(ZModelChannel));
            for (int j = 0; j < a.channel_count; j++) {
                auto &c = a.channels[j];
                read(&c.node, sizeof(int));
                read(&c.path, sizeof(int));
                read(&c.linear, sizeof(int));
                read(&c.count, sizeof(int));
                size_t values = c.count * (c.path == 1 ? 4 : 3) * (c.linear == 2 ? 3 : 1) * sizeof(float);
                c.times = (float *)z_alloc(c.count * sizeof(float));
                c.values = (float *)z_alloc(values);
                read(c.times, c.count * sizeof(float));
                read(c.values, values);
            }
        }

        for (int i = 0; i < model->part_count; i++) {
            auto *m = model->parts[i].mesh;
            if (m && m->skin_weights) {
                read(m->skin_weights, m->vertex_count * 4 * sizeof(float));
                read(m->skin_joints, m->vertex_count * 4 * sizeof(float));
            }
        }
        z_model_rebind(model);
    }
    dirty = true;
}

void panel_authoring_open(const std::string &p) {
    init();
    show = true;
    auto ext = std::filesystem::path(p).extension();
    if (ext == ".zanim3d") {
        if (z_anim3d_asset_load(&controller, p.c_str()))
            snprintf(path, 256, "%s", p.c_str());
    } else if (ext == ".zskel2d") {
        if (z_skeleton2d_load(rig.get(), p.c_str()))
            snprintf(rig_path, 256, "%s", p.c_str());
    } else if (ext == ".zactor") {
        snprintf(actor_class_path, 256, "%s", p.c_str());
        ZScene definition{};
        z_scene_init(&definition, "");
        if (z_scene_load(&definition, p.c_str()) && definition.root_first)
            snprintf(actor_parent_path, 256, "%s", z_entity_get(&definition, definition.root_first)->prefab);
        z_scene_free(&definition);
        auto e = z_actor_instantiate(&ed.scene, p.c_str(), 0);
        if (e) {
            ed.selected = e;
            ed_mark_edited();
        }
    }
}

void panel_authoring_smoke(int step) {
    init();
    show = true;
    auto require = [](bool ok, const char *what) {
        if (!ok) {
            Z_ERROR("Authoring smoke failed: %s", what);
            abort();
        }
    };
    static uint64_t instance_id = 0;
    if (step == 0) {
        z_model_free(model);
        model = z_model_authoring_new();
        loaded_model_path = "@new";
        folders("Assets/Models/Authored.gltf");
        require(z_model_export_gltf(model, "Assets/Models/Authored.gltf"), "rig export");
    }
    if (step == 1) {
        model->nodes[1].t.y = 1;
        require(z_model_rebind(model), "bind edit");
        changed();
    }
    if (step == 2)
        ed_undo();
    if (step == 3) {
        require(model && fabsf(model->nodes[1].t.y - .5f) < .001f, "rig Undo");
        ed_redo();
    }
    if (step == 4) {
        require(model && fabsf(model->nodes[1].t.y - 1) < .001f, "rig Redo");
        Z_INFO("Authoring smoke: rig Undo/Redo passed");
    }
    if (step == 5) {
        folders("Assets/Scripts/Base.zgraph");
        ZGraph base{}, derived{};
        z_graph_init(&base, "Base");
        z_graph_init(&derived, "Derived");
        z_graph_add_var(&base, "health", 100);
        int start = z_graph_add_node(&base, ZN_ON_START, 0, 0), move = z_graph_add_node(&base, ZN_TRANSLATE3, 250, 0);
        z_graph_find_node(&base, move)->defaults[1] = 1;
        require(z_graph_connect(&base, start, 0, move, 0), "base links");
        require(z_graph_save(&base, "Assets/Scripts/Base.zgraph"), "base graph");
        snprintf(derived.parent, 256, "Assets/Scripts/Base.zgraph");
        z_graph_add_var(&derived, "health", 150);
        start = z_graph_add_node(&derived, ZN_ON_START, 0, 0);
        int parent = z_graph_add_node(&derived, ZN_CALL_PARENT, 250, 0);
        snprintf(z_graph_find_node(&derived, parent)->text, 128, "on_start");
        require(z_graph_connect(&derived, start, 0, parent, 0), "parent link");
        require(z_graph_save(&derived, "Assets/Scripts/Derived.zgraph"), "derived graph");
        z_graph_free(&base);
        z_graph_free(&derived);
        ZEntity root = z_entity_create(&ed.scene, "Authored Actor", 0);
        auto *d = z_entity_get(&ed.scene, root);
        d->mask |= Z_COMP_SCRIPT;
        snprintf(d->script.graph, 256, "Assets/Scripts/Derived.zgraph");
        auto mesh = z_entity_create(&ed.scene, "Skinned component", root);
        z_entity_add_mesh(z_entity_get(&ed.scene, mesh), "Assets/Models/Authored.gltf");
        folders("Assets/Actors/Base.zactor");
        require(z_actor_class_save(&ed.scene, root, "Assets/Actors/Base.zactor", ""), "Actor base save");
        ed.selected = root;
        require(z_actor_class_save(&ed.scene, root, "Assets/Actors/Derived.zactor", "Assets/Actors/Base.zactor"),
                "Actor derived save");
        auto e = z_actor_instantiate(&ed.scene, "Assets/Actors/Derived.zactor", 0);
        require(e != 0, "Actor instantiate");
        ed.selected = e;
        instance_id = z_entity_get(&ed.scene, e)->persistent_id;
        ed_mark_edited();
    }
    if (step == 6) {
        auto e = z_scene_find_id(&ed.scene, instance_id);
        require(z_actor_property_set(&ed.scene, e, "health", 42), "exposed override");
        ed_mark_edited();
    }
    if (step == 7)
        ed_undo();
    if (step == 8) {
        auto *d = z_entity_get(&ed.scene, z_scene_find_id(&ed.scene, instance_id));
        require(d && d->script.exposed_count == 0, "property Undo");
        ed_redo();
    }
    if (step == 9) {
        auto *d = z_entity_get(&ed.scene, z_scene_find_id(&ed.scene, instance_id));
        require(d && d->script.exposed_count == 1 && d->script.exposed[0].value == 42, "property Redo");
        Z_INFO("Authoring smoke: Actor properties Undo/Redo passed");
    }
    if (step == 10) {
        folders("Assets/Animation/Demo.ztimeline");
        auto t = std::make_unique<ZTimeline>();
        z_timeline_init(t.get());
        t->track_count = 1;
        t->tracks[0].type = Z_TRACK_POSITION3;
        snprintf(t->tracks[0].target, 64, "Authored Actor");
        ZKeyframe a{}, b{};
        b.time = 2;
        b.v[2] = 2;
        z_timeline_add_key(&t->tracks[0], &a);
        z_timeline_add_key(&t->tracks[0], &b);
        require(z_timeline_save(t.get(), "Assets/Animation/Demo.ztimeline"), "timeline export");
        ed.view3d = true;
        ed.cam3.pos = z_v3(4, 3, 6);
        ed.cam3.yaw = .55f;
        ed.cam3.pitch = -.3f;
        require(ed_save_scene(ed.scene_path), "scene save");
        Z_INFO("Authoring smoke: assets and scene saved");
    }
}
