#include "zephyra/xr_rig.h"
#include <stdio.h>
static bool finite3(ZVec3 p) { return isfinite(p.x) && isfinite(p.y) && isfinite(p.z); }
static ZVec3 yaw_rotate(ZVec3 v, float yaw) {
    float c = cosf(yaw), s = sinf(yaw);
    return z_v3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
}
static bool valid(const ZXrPose *p) {
    float norm = 0;
    for (int i = 0; i < 4; i++)
        norm += p->rotation[i] * p->rotation[i];
    return isfinite(norm) && fabsf(norm - 1) < .01f && p->position_valid && p->orientation_valid &&
           finite3(p->position) && isfinite(p->rotation[0]) && isfinite(p->rotation[1]) && isfinite(p->rotation[2]) &&
           isfinite(p->rotation[3]);
}
static ZVec3 rotate(const float q[4], ZVec3 v) {
    ZVec3 a = z_v3(q[0], q[1], q[2]);
    ZVec3 t = z_v3_mul(z_v3_cross(a, v), 2);
    return z_v3_add(v, z_v3_add(z_v3_mul(t, q[3]), z_v3_cross(a, t)));
}
static ZVec3 unrotate(const float q[4], ZVec3 v) {
    float inv[] = {-q[0], -q[1], -q[2], q[3]};
    return rotate(inv, v);
}
static ZMat4 pose_matrix(ZXrPose p) {
    ZMat4 m = z_mat4_identity();
    ZVec3 x = rotate(p.rotation, z_v3(1, 0, 0)), y = rotate(p.rotation, z_v3(0, 1, 0)),
          z = rotate(p.rotation, z_v3(0, 0, 1));
    m.m[0] = x.x;
    m.m[1] = x.y;
    m.m[2] = x.z;
    m.m[4] = y.x;
    m.m[5] = y.y;
    m.m[6] = y.z;
    m.m[8] = z.x;
    m.m[9] = z.y;
    m.m[10] = z.z;
    m.m[12] = p.position.x;
    m.m[13] = p.position.y;
    m.m[14] = p.position.z;
    return m;
}
static ZXrPose world(const ZXrRig *r, ZXrPose p) {
    if (!valid(&p)) {
        memset(&p, 0, sizeof p);
        p.rotation[3] = 1;
        return p;
    }
    float s = sinf(r->yaw * .5f), c = cosf(r->yaw * .5f), q[4];
    memcpy(q, p.rotation, sizeof q);
    p.position = z_v3_add(r->origin, yaw_rotate(p.position, r->yaw));
    p.rotation[0] = c * q[0] + s * q[2];
    p.rotation[1] = c * q[1] + s * q[3];
    p.rotation[2] = c * q[2] - s * q[0];
    p.rotation[3] = c * q[3] - s * q[1];
    return p;
}
static float heading(const ZXrPose *pose) {
    ZVec3 f = rotate(pose->rotation, z_v3(0, 0, -1));
    return atan2f(-f.x, -f.z);
}
static void refresh(ZXrRig *r) {
    r->head = world(r, r->frame.head);
    for (unsigned h = 0; h < 2; h++) {
        r->grip[h] = world(r, r->frame.hands[h].grip);
        r->aim[h] = world(r, r->frame.hands[h].aim);
    }
}
void z_xr_rig_init(ZXrRig *r) {
    if (!r)
        return;
    memset(r, 0, sizeof *r);
    r->comfort = (ZXrComfort){true, 30, 90, .25f, 1.5f, 10, .25f, .15f};
    r->grabbed[0] = r->grabbed[1] = Z_NULL_ENTITY;
}
void z_xr_rig_release(ZXrRig *r, unsigned h) {
    if (!r || h > 1)
        return;
    ZEntityData *d = r->grab_scene[h] ? z_entity_get(r->grab_scene[h], r->grabbed[h]) : NULL;
    if (d && r->had_body[h] && (d->mask & Z_COMP_BODY3D) && d->body3d.type == Z_BODY_KINEMATIC) {
        d->body3d.type = (ZBodyType)r->saved_body_type[h];
        d->body3d.velocity = z_v3(0, 0, 0);
        d->body3d.angular_velocity = z_v3(0, 0, 0);
    }
    r->grabbed[h] = Z_NULL_ENTITY;
    r->grab_scene[h] = NULL;
    r->had_body[h] = false;
}
void z_xr_rig_update(ZXrRig *r, const ZXrFrame *frame, float dt) {
    if (!r || !frame)
        return;
    if (frame->reference_changed) {
        if (valid(&frame->reference_delta)) {
            r->origin = z_v3_add(r->origin, yaw_rotate(frame->reference_delta.position, r->yaw));
            r->yaw = remainderf(r->yaw + heading(&frame->reference_delta), 2 * Z_PI);
        } else if (valid(&r->head) && valid(&frame->head)) {
            /* Unknown/repeated runtime origin change: retain world continuity. */
            r->yaw = heading(&r->head) - heading(&frame->head);
            r->origin = z_v3_sub(r->head.position, yaw_rotate(frame->head.position, r->yaw));
        }
    }
    r->frame = *frame;
    r->focused = frame->running && frame->focused && !frame->loss_pending && !frame->exit_requested &&
                 valid(&frame->head) && frame->head.tracked;
    refresh(r);
    if (isfinite(dt) && dt > 0)
        r->fade = fmaxf(0, r->fade - fminf(dt, .1f));
    if (!r->focused || frame->reference_changed)
        r->turn_latched = false;
    for (unsigned h = 0; h < 2; h++)
        if (!r->focused || frame->reference_changed || !frame->hands[h].active) {
            ZEntityData *d = r->ui_scene[h] ? z_entity_get(r->ui_scene[h], r->ui_capture[h]) : NULL;
            if (d && (d->mask & Z_COMP_UI))
                d->ui.pressed = false;
            r->ui_capture[h] = Z_NULL_ENTITY;
            r->ui_down[h] = false;
            r->ui_scene[h] = NULL;
        }
    for (unsigned h = 0; h < 2; h++) {
        if (!r->focused || frame->reference_changed || !frame->hands[h].active || !valid(&r->grip[h])) {
            z_xr_rig_release(r, h);
            continue;
        }
        if (r->grab_scene[h]) {
            ZEntityData *d = z_entity_get(r->grab_scene[h], r->grabbed[h]);
            if (!d || !z_entity_active_in_hierarchy(r->grab_scene[h], r->grabbed[h])) {
                z_xr_rig_release(r, h);
                continue;
            }
            ZMat4 matrix = z_mat4_mul(pose_matrix(r->grip[h]), r->grab_transform[h]);
            if (d->parent != Z_NULL_ENTITY)
                matrix = z_mat4_mul(z_mat4_inverse(z_entity_world_matrix(r->grab_scene[h], d->parent)), matrix);
            ZVec3 position, angles, scale;
            z_mat4_decompose(matrix, &position, &angles, &scale);
            d->transform.position = z_v2(position.x, position.y);
            d->transform.z = position.z;
            d->transform.rot_x = angles.x;
            d->transform.rot_y = angles.y;
            d->transform.rotation = angles.z;
            d->transform.scale = z_v2(scale.x, scale.y);
            d->transform.scale_z = scale.z;
        }
    }
}
bool z_xr_rig_recenter(ZXrRig *r, ZVec3 head_floor, float yaw) {
    if (!r || !valid(&r->frame.head) || !finite3(head_floor) || !isfinite(yaw))
        return false;
    /* Preserve runtime head height, including seated LOCAL origin. */
    r->yaw = yaw - heading(&r->frame.head);
    ZVec3 p = yaw_rotate(r->frame.head.position, r->yaw);
    r->origin = z_v3(head_floor.x - p.x, head_floor.y, head_floor.z - p.z);
    for (unsigned h = 0; h < 2; h++)
        z_xr_rig_release(r, h);
    refresh(r);
    return true;
}
static void pivot_turn(ZXrRig *r, float angle) {
    ZVec3 head = r->head.position;
    r->yaw = remainderf(r->yaw + angle, 2 * Z_PI);
    refresh(r);
    r->origin.x += head.x - r->head.position.x;
    r->origin.z += head.z - r->head.position.z;
    refresh(r);
}
void z_xr_rig_turn(ZXrRig *r, float axis, float dt) {
    if (!r || !r->focused || !valid(&r->head) || !isfinite(axis) || !isfinite(dt) || dt < 0)
        return;
    float dead = z_clamp(r->comfort.deadzone, .05f, .9f);
    if (fabsf(axis) < dead) {
        r->turn_latched = false;
        return;
    }
    if (r->comfort.snap_turn) {
        if (!r->turn_latched) {
            pivot_turn(r, -copysignf(z_clamp(r->comfort.snap_degrees, 1, 180) * Z_DEG2RAD, axis));
            r->turn_latched = true;
            r->fade = z_clamp(r->comfort.fade_seconds, 0, 1);
        }
    } else
        pivot_turn(r, -z_clamp(axis, -1, 1) * z_clamp(r->comfort.smooth_degrees_per_second, 0, 360) * Z_DEG2RAD *
                          fminf(dt, .1f));
}
ZVec3 z_xr_rig_movement(const ZXrRig *r, ZVec2 axis, float dt) {
    if (!r || !r->focused || !valid(&r->head) || !isfinite(axis.x) || !isfinite(axis.y) || !isfinite(dt) || dt < 0)
        return z_v3(0, 0, 0);
    ZVec2 a = z_input_deadzone(axis, z_clamp(r->comfort.deadzone, 0, .9f), 1, 1, true);
    ZVec3 forward = rotate(r->head.rotation, z_v3(0, 0, -1));
    forward.y = 0;
    forward = z_v3_norm(forward);
    ZVec3 right = z_v3(-forward.z, 0, forward.x);
    return z_v3_mul(z_v3_add(z_v3_mul(right, a.x), z_v3_mul(forward, a.y)),
                    z_clamp(r->comfort.move_speed, 0, 10) * fminf(dt, .1f));
}
bool z_xr_rig_teleport(ZXrRig *r, ZPolyNav *nav, ZVec3 target, const ZNavFilter *filter) {
    if (!r || !nav || !r->focused || !valid(&r->head) || !finite3(target))
        return false;
    float tolerance = z_clamp(r->comfort.teleport_tolerance, .01f, 1),
          maximum = z_clamp(r->comfort.teleport_distance, 0, 100);
    ZVec3 floor = r->head.position;
    floor.y = r->origin.y;
    if (z_v3_len(z_v3_sub(target, floor)) > maximum)
        return false;
    ZNavFilter defaults = z_poly_nav_filter();
    if (!filter)
        filter = &defaults;
    ZVec3 extent = z_v3(tolerance, tolerance, tolerance), to, from;
    if (!z_poly_nav_nearest(nav, target, extent, filter, &to) || z_v3_len(z_v3_sub(to, target)) > tolerance ||
        !z_poly_nav_nearest(nav, floor, z_v3(.5f, 2, .5f), filter, &from))
        return false;
    ZNavPoint points[128];
    int n = z_poly_nav_path(nav, from, to, z_v3(.5f, 2, .5f), filter, points, 128);
    if (n < 1)
        return false;
    for (int i = 0; i < n; i++)
        if (points[i].link)
            return false; /* no teleport across disabled/jump links */
    r->origin.x += to.x - r->head.position.x;
    r->origin.z += to.z - r->head.position.z;
    r->origin.y += to.y - from.y;
    for (unsigned h = 0; h < 2; h++)
        z_xr_rig_release(r, h);
    r->fade = z_clamp(r->comfort.fade_seconds, 0, 1);
    refresh(r);
    return true;
}
bool z_xr_rig_raycast(const ZXrRig *r, unsigned h, ZScene *s, float distance, uint32_t layers, ZRayHit3D *hit) {
    if (!r || h > 1 || !s || !hit || !r->focused || !r->frame.hands[h].active || !valid(&r->aim[h]) ||
        !r->aim[h].tracked || !isfinite(distance) || distance <= 0)
        return false;
    return z_physics3d_raycast(s, r->aim[h].position, rotate(r->aim[h].rotation, z_v3(0, 0, -1)), distance, layers,
                               r->grabbed[h], hit);
}
bool z_xr_rig_grab(ZXrRig *r, unsigned h, ZScene *s, ZEntity entity) {
    if (!r || h > 1 || !s || !r->focused || !r->frame.hands[h].active || !valid(&r->grip[h]) || !r->grip[h].tracked)
        return false;
    ZEntityData *d = z_entity_get(s, entity);
    if (!d || entity == r->grabbed[1 - h] ||
        z_v3_len(z_v3_sub(z_entity_world_position3(s, entity), r->grip[h].position)) > .5f)
        return false;
    z_xr_rig_release(r, h);
    r->grabbed[h] = entity;
    r->grab_scene[h] = s;
    r->grab_transform[h] = z_mat4_mul(z_mat4_inverse(pose_matrix(r->grip[h])), z_entity_world_matrix(s, entity));
    r->had_body[h] = (d->mask & Z_COMP_BODY3D) != 0;
    r->saved_body_type[h] = d->body3d.type;
    if (r->had_body[h]) {
        d->body3d.type = Z_BODY_KINEMATIC;
        d->body3d.velocity = z_v3(0, 0, 0);
        d->body3d.angular_velocity = z_v3(0, 0, 0);
    }
    return true;
}
bool z_xr_ui_pointer(const ZXrRig *r, unsigned h, const ZXrCanvas *canvas, ZVec2 *pixel, float *distance) {
    if (!r || h > 1 || !canvas || !pixel || !r->focused || !r->frame.hands[h].active || !valid(&r->aim[h]) ||
        !r->aim[h].tracked || !finite3(canvas->origin) || !finite3(canvas->right) || !finite3(canvas->down) ||
        !isfinite(canvas->meters_per_pixel) || canvas->meters_per_pixel <= 0 || canvas->width <= 0 ||
        canvas->height <= 0)
        return false;
    if (fabsf(z_v3_len(canvas->right) - 1) > .001f || fabsf(z_v3_len(canvas->down) - 1) > .001f ||
        fabsf(z_v3_dot(canvas->right, canvas->down)) > .001f)
        return false;
    ZVec3 normal = z_v3_cross(canvas->right, canvas->down), dir = rotate(r->aim[h].rotation, z_v3(0, 0, -1));
    float denominator = z_v3_dot(normal, dir);
    if (denominator <= .00001f)
        return false; /* front face only */
    float t = z_v3_dot(normal, z_v3_sub(canvas->origin, r->aim[h].position)) / denominator;
    if (t < 0 || !isfinite(t))
        return false;
    ZVec3 local = z_v3_sub(z_v3_add(r->aim[h].position, z_v3_mul(dir, t)), canvas->origin);
    ZVec2 p = {z_v3_dot(local, canvas->right) / canvas->meters_per_pixel,
               z_v3_dot(local, canvas->down) / canvas->meters_per_pixel};
    if (p.x < 0 || p.y < 0 || p.x >= canvas->width || p.y >= canvas->height)
        return false;
    *pixel = p;
    if (distance)
        *distance = t;
    return true;
}
int z_xr_ui_update(ZXrRig *r, unsigned h, const ZXrCanvas *c, ZScene *s, ZEntity *clicked, int capacity) {
    if (!r || h > 1 || !c || !s || capacity < 0 || (capacity && !clicked))
        return 0;
    if (r->ui_scene[h] && r->ui_scene[h] != s) {
        ZEntityData *old = z_entity_get(r->ui_scene[h], r->ui_capture[h]);
        if (old && (old->mask & Z_COMP_UI))
            old->ui.pressed = false;
        r->ui_capture[h] = Z_NULL_ENTITY;
        r->ui_down[h] = false;
    }
    r->ui_scene[h] = s;
    ZVec2 p;
    bool hit = z_xr_ui_pointer(r, h, c, &p, NULL);
    bool down = hit && r->frame.hands[h].select;
    ZEntity over = hit ? z_ui_pick(s, c->width, c->height, p) : Z_NULL_ENTITY;
    bool interactive = r->focused && r->frame.hands[h].active;
    if (down && !r->ui_down[h]) {
        ZEntityData *d = z_entity_get(s, over);
        if (d && (d->mask & Z_COMP_UI) && d->ui.interactable) {
            if (d->ui.type == Z_UI_BUTTON || d->ui.type == Z_UI_SLIDER || d->ui.type == Z_UI_TOGGLE) {
                r->ui_capture[h] = over;
                d->ui.pressed = true;
            }
            if (d->ui.type == Z_UI_INPUT)
                z_ui_text_input(s, c->width, c->height, p, true, NULL);
        }
    }
    ZEntityData *captured = z_entity_get(s, r->ui_capture[h]);
    int n = 0;
    if (captured && (!(captured->mask & Z_COMP_UI) || !captured->ui.interactable ||
                     !z_entity_active_in_hierarchy(s, r->ui_capture[h]))) {
        captured->ui.pressed = false;
        captured = NULL;
    }
    if (captured) {
        if (captured->ui.type == Z_UI_SLIDER && down) {
            ZRect rect = z_ui_rect(s, r->ui_capture[h], c->width, c->height);
            float t = z_clamp((p.x - rect.x - 7) / fmaxf(1, rect.w - 14), 0, 1);
            captured->ui.value = captured->ui.min_value + t * (captured->ui.max_value - captured->ui.min_value);
        }
        if (!down) {
            /* Tracking/focus loss and leaving the panel cancel, never click. */
            if (interactive && hit && !r->frame.hands[h].select && over == r->ui_capture[h]) {
                if (captured->ui.type == Z_UI_TOGGLE)
                    captured->ui.checked = !captured->ui.checked;
                if (capacity)
                    clicked[n++] = r->ui_capture[h];
            }
            captured->ui.pressed = false;
        }
    }
    if (!down)
        r->ui_capture[h] = Z_NULL_ENTITY;
    for (int i = 0; i < s->count; i++) {
        ZEntityData *d = &s->slots[i];
        if (d->alive && (d->mask & Z_COMP_UI))
            d->ui.hovered = d->ui.interactable && over == z_entity_handle(d, i);
    }
    r->ui_down[h] = down;
    return n;
}
bool z_xr_audio_direction(const ZXrRig *r, ZVec3 source, ZVec3 *direction, float *distance) {
    if (!r || !r->focused || !direction || !distance || !valid(&r->head) || !finite3(source))
        return false;
    ZVec3 v = z_v3_sub(source, r->head.position);
    *distance = z_v3_len(v);
    *direction = unrotate(r->head.rotation, z_v3_norm(v));
    return true;
}
static bool input_init(void *user) { return user != NULL; }
static void input_poll(void *user, ZInputDevice out[Z_INPUT_PLAYERS]) {
    ZXrInputAdapter *a = user;
    memset(out, 0, sizeof(ZInputDevice) * Z_INPUT_PLAYERS);
    for (unsigned h = 0; h < 2; h++) {
        bool connected = a->frame.running && a->frame.focused && !a->frame.loss_pending && !a->frame.exit_requested &&
                         a->frame.hands[h].active && a->frame.head.tracked && valid(&a->frame.head);
        const ZXrHand *hand = &a->frame.hands[h];
        if (connected && (!a->connected[h] || strcmp(a->profile[h], hand->profile))) {
            a->generation[h]++;
            snprintf(a->profile[h], sizeof a->profile[h], "%s", hand->profile);
        }
        a->connected[h] = connected;
        ZInputDevice *d = &out[h];
        d->connected = connected;
        d->player = (int)h;
        d->id = (a->generation[h] << 2) | (h + 1);
        d->rumble = true;
        snprintf(d->name, sizeof d->name, "OpenXR %s controller", h ? "right" : "left");
        snprintf(d->guid, sizeof d->guid, "openxr-%u-%.48s", h, hand->profile);
        if (!connected)
            continue;
        d->button[Z_PAD_A] = hand->select;
        d->button[Z_PAD_START] = hand->menu;
        d->button[Z_PAD_RB] = hand->squeeze >= .5f;
        d->axis[Z_PAD_LX] = z_clamp(hand->stick.x, -1, 1);
        d->axis[Z_PAD_LY] = z_clamp(hand->stick.y, -1, 1);
        d->axis[Z_PAD_RT] = z_clamp(hand->trigger, 0, 1);
        d->axis[Z_PAD_LT] = z_clamp(hand->squeeze, 0, 1);
    }
}
static bool input_rumble(void *user, int slot, ZRumble v) {
    ZXrInputAdapter *a = user;
    if (slot < 0 || slot > 1 || !a->connected[slot])
        return false;
    return z_xr_haptic(a->xr, (unsigned)slot, fmaxf(v.low, v.high), fminf(v.milliseconds * .001f, 10),
                       v.high_hz > 0 ? v.high_hz : v.low_hz);
}
static void input_shutdown(void *user) {
    ZXrInputAdapter *a = user;
    for (unsigned h = 0; h < 2; h++) {
        if (a->xr)
            z_xr_haptic(a->xr, h, 0, 0, 0);
        a->connected[h] = false;
    }
    memset(&a->frame, 0, sizeof a->frame);
}
ZInputBackend z_xr_input_backend(ZXrInputAdapter *a) {
    return (ZInputBackend){a, input_init, input_poll, input_rumble, input_shutdown};
}
void z_xr_input_frame(ZXrInputAdapter *a, const ZXrFrame *frame) {
    if (a && frame)
        a->frame = *frame;
}

void z_xr_input_update(ZXrInputAdapter *a, ZInputSystem *system, const ZXrFrame *frame) {
    if (!a || !system || !frame || system->backend.user != a)
        return;
    z_xr_input_frame(a, frame);
    z_input_system_update(system);
    for (unsigned h = 0; h < 2; h++)
        if (a->connected[h])
            z_input_assign_player(system, (a->generation[h] << 2) | (h + 1), (int)h);
}

void z_xr_rig_detach(ZXrRig *r) {
    if (!r)
        return;
    for (unsigned h = 0; h < 2; h++) {
        z_xr_rig_release(r, h);
        ZEntityData *d = r->ui_scene[h] ? z_entity_get(r->ui_scene[h], r->ui_capture[h]) : NULL;
        if (d && (d->mask & Z_COMP_UI))
            d->ui.pressed = false;
        r->ui_capture[h] = Z_NULL_ENTITY;
        r->ui_scene[h] = NULL;
        r->ui_down[h] = false;
    }
    r->focused = false;
    r->turn_latched = false;
    memset(&r->frame, 0, sizeof r->frame);
}

bool z_xr_input_default_actions(ZInputMap *map) {
    if (!map || !map->context_count)
        return false;
    const char *names[] = {"select", "grab", "recenter"};
    int codes[] = {Z_PAD_A, Z_PAD_RB, Z_PAD_START};
    for (unsigned i = 0; i < 3; i++) {
        ZInputAction *a = z_input_action_add(map, names[i]);
        if (!a)
            return false;
        if (!a->binding_count && !z_input_action_bind(a, Z_BIND_PAD_BUTTON, codes[i]))
            return false;
    }
    ZInputAction *move = z_input_action_add(map, "move");
    if (!move)
        return false;
    if (!move->binding_count) {
        move->type = Z_ACTION_VECTOR2;
        if (!z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LX, 1, 0) ||
            !z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LX, -1, 0) ||
            !z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_POS, Z_PAD_LY, 0, 1) ||
            !z_input_action_bind_vector(move, Z_BIND_PAD_AXIS_NEG, Z_PAD_LY, 0, -1))
            return false;
    }
    return move->type == Z_ACTION_VECTOR2;
}
