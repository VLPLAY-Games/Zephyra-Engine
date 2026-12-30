#include "zephyra/graph.h"
#include "graph_validation.h"
#include "zephyra/platform.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>

#define E Z_PIN_EXEC
#define F Z_PIN_FLOAT
#define B Z_PIN_BOOL
#define I Z_PIN_INT

static const ZNodeDef g_defs[ZN_COUNT] = {
    [ZN_ON_SCENE_END]={"on_scene_end","On Scene End","Scene",0,1,{{0}},{{"",E,0}},0},
    [ZN_SCENE_OBJECT]={"scene_object","Scene Object (persistent ID)","Scene",0,1,{{0}},{{"Actor",F,0}},ZP_TEXT},
    [ZN_SCENE_INSTANCE]={"scene_instance","Scene Instance","Scene",0,1,{{0}},{{"Instance",F,0}},0},
    [ZN_SCENE_ADDITIVE]={"scene_additive","Load Scene Additive","Scene",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT|ZP_SCENE},
    [ZN_SCENE_UNLOAD]={"scene_unload","Unload Scene Instance","Scene",2,1,{{"",E,0},{"Instance (-1 this)",F,-1}},{{"",E,0}},0},
    [ZN_ON_START]           = {"on_start", "On Start", "Events", 0, 1, {{0}}, {{"", E, 0}}, 0},
    [ZN_ON_UPDATE]          = {"on_update", "On Update", "Events", 0, 2, {{0}}, {{"", E, 0}, {"Delta Time", F, 0}}, 0},
    [ZN_ON_COLLISION_ENTER] = {"on_collision_enter", "On Collision Enter", "Events", 0, 1, {{0}}, {{"", E, 0}}, 0},
    [ZN_ON_COLLISION_EXIT]  = {"on_collision_exit", "On Collision Exit", "Events", 0, 1, {{0}}, {{"", E, 0}}, 0},
    [ZN_ON_TRIGGER_ENTER]   = {"on_trigger_enter", "On Trigger Enter", "Events", 0, 1, {{0}}, {{"", E, 0}}, 0},
    [ZN_ON_KEY_PRESSED]     = {"on_key_pressed", "On Key Pressed", "Events", 0, 1, {{0}}, {{"", E, 0}}, ZP_KEY},

    [ZN_ON_UI_CLICK]        = {"on_ui_click", "On UI Click", "Events", 0, 1, {{0}}, {{"", E, 0}}, 0},

    [ZN_BRANCH]   = {"branch", "Branch", "Flow", 2, 2, {{"", E, 0}, {"Condition", B, 0}}, {{"True", E, 0}, {"False", E, 0}}, 0},
    [ZN_SEQUENCE] = {"sequence", "Sequence", "Flow", 1, 3, {{"", E, 0}}, {{"Then 0", E, 0}, {"Then 1", E, 0}, {"Then 2", E, 0}}, 0},
    [ZN_REPEAT]   = {"repeat", "Repeat", "Flow", 2, 3, {{"", E, 0}, {"Count", F, 3}}, {{"Body", E, 0}, {"Done", E, 0}, {"Index", F, 0}}, 0},

    [ZN_ACTOR_FIND] = {"actor_find", "Find Actor by Name / Class", "Variables", 2, 1, {{"Index", F, 0}, {"By class", B, 0}}, {{"Actor", F, 0}}, ZP_TEXT},
    [ZN_ACTOR_COUNT] = {"actor_count", "Get All Actors Count", "Variables", 1, 1, {{"By class", B, 1}}, {{"Count", F, 0}}, ZP_TEXT},
    [ZN_ACTOR_GET] = {"actor_get", "Get Actor Variable / Array Element", "Variables", 2, 1, {{"Actor (0 self)", F, 0},{"Index", F, 0}}, {{"Value", F, 0}}, ZP_TEXT},
    [ZN_ACTOR_SET] = {"actor_set", "Set Actor Variable / Array Element", "Variables", 4, 1, {{"", E, 0},{"Actor (0 self)",F,0},{"Index",F,0},{"Value",F,0}}, {{"",E,0}}, ZP_TEXT},
    [ZN_VALUE_TEXT_GET] = {"value_text_get", "Get Actor String to Text Variable", "Variables", 3, 1, {{"",E,0},{"Actor (0 self)",F,0},{"Index",F,0}}, {{"",E,0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_VALUE_TEXT_SET] = {"value_text_set", "Set Actor String from Text Variable", "Variables", 3, 1, {{"",E,0},{"Actor (0 self)",F,0},{"Index",F,0}}, {{"",E,0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_VALUE_COPY] = {"value_copy", "Copy Typed Variable to Actor", "Variables", 2, 1, {{"",E,0},{"Actor (0 self)",F,0}}, {{"",E,0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_VALUE_LENGTH]={"value_length","Actor Array / String Length","Variables",1,1,{{"Actor (0 self)",F,0}},{{"Length",F,0}},ZP_TEXT},
    [ZN_VALUE_RESIZE]={"value_resize","Resize Actor Array","Variables",3,1,{{"",E,0},{"Actor (0 self)",F,0},{"Length",F,0}},{{"",E,0}},ZP_TEXT},
    [ZN_GET_VAR] = {"get_var", "Get Variable", "Variables", 0, 1, {{0}}, {{"Value", F, 0}}, ZP_VAR},
    [ZN_SET_VAR] = {"set_var", "Set Variable", "Variables", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_VAR},

    [ZN_ADD]    = {"add", "Add", "Math", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_SUB]    = {"sub", "Subtract", "Math", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_MUL]    = {"mul", "Multiply", "Math", 2, 1, {{"A", F, 1}, {"B", F, 1}}, {{"Result", F, 0}}, 0},
    [ZN_DIV]    = {"div", "Divide", "Math", 2, 1, {{"A", F, 1}, {"B", F, 1}}, {{"Result", F, 0}}, 0},
    [ZN_MIN]    = {"min", "Min", "Math", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_MAX]    = {"max", "Max", "Math", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_ABS]    = {"abs", "Abs", "Math", 1, 1, {{"Value", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_SIN]    = {"sin", "Sin", "Math", 1, 1, {{"Radians", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_COS]    = {"cos", "Cos", "Math", 1, 1, {{"Radians", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_SQRT]   = {"sqrt", "Square Root", "Math", 1, 1, {{"Value", F, 0}}, {{"Result", F, 0}}, 0},
    [ZN_CLAMP]  = {"clamp", "Clamp", "Math", 3, 1, {{"Value", F, 0}, {"Min", F, 0}, {"Max", F, 1}}, {{"Result", F, 0}}, 0},
    [ZN_LERP]   = {"lerp", "Lerp", "Math", 3, 1, {{"A", F, 0}, {"B", F, 1}, {"T", F, 0.5f}}, {{"Result", F, 0}}, 0},
    [ZN_RANDOM] = {"random", "Random Range", "Math", 2, 1, {{"Min", F, 0}, {"Max", F, 1}}, {{"Result", F, 0}}, 0},

    [ZN_GREATER] = {"greater", "Greater Than", "Logic", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", B, 0}}, 0},
    [ZN_LESS]    = {"less", "Less Than", "Logic", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", B, 0}}, 0},
    [ZN_EQUAL]   = {"equal", "Equal", "Logic", 2, 1, {{"A", F, 0}, {"B", F, 0}}, {{"Result", B, 0}}, 0},
    [ZN_AND]     = {"and", "And", "Logic", 2, 1, {{"A", B, 0}, {"B", B, 0}}, {{"Result", B, 0}}, 0},
    [ZN_OR]      = {"or", "Or", "Logic", 2, 1, {{"A", B, 0}, {"B", B, 0}}, {{"Result", B, 0}}, 0},
    [ZN_NOT]     = {"not", "Not", "Logic", 1, 1, {{"Value", B, 0}}, {{"Result", B, 0}}, 0},

    [ZN_KEY_DOWN]   = {"key_down", "Key Down", "Input", 0, 1, {{0}}, {{"Down", B, 0}}, ZP_KEY},
    [ZN_KEY_AXIS]   = {"key_axis", "Key Axis", "Input", 0, 1, {{0}}, {{"Axis", F, 0}}, ZP_KEY | ZP_KEY2},
    [ZN_ACTION_VALUE]   = {"action_value", "Action Value", "Input", 0, 1, {{0}}, {{"Value", F, 0}}, ZP_TEXT},
    [ZN_ACTION_DOWN]    = {"action_down", "Action Down", "Input", 0, 1, {{0}}, {{"Down", B, 0}}, ZP_TEXT},
    [ZN_ACTION_PRESSED] = {"action_pressed", "Action Pressed", "Input", 0, 1, {{0}}, {{"Pressed", B, 0}}, ZP_TEXT},
    [ZN_ACTION_AXIS]    = {"action_axis", "Action Axis", "Input", 0, 1, {{0}}, {{"Axis", F, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_RAYCAST_HIT]      = {"raycast_hit", "Raycast Hit", "Physics", 3, 1, {{"Dir X", F, 0}, {"Dir Y", F, -1}, {"Max Distance", F, 1}}, {{"Hit", B, 0}}, 0},
    [ZN_RAYCAST_DISTANCE] = {"raycast_distance", "Raycast Distance", "Physics", 3, 1, {{"Dir X", F, 0}, {"Dir Y", F, -1}, {"Max Distance", F, 1}}, {{"Distance", F, 0}}, 0},
    [ZN_DELTA_TIME] = {"delta_time", "Delta Time", "Time", 0, 1, {{0}}, {{"Seconds", F, 0}}, 0},
    [ZN_TIME]       = {"time", "Time", "Time", 0, 1, {{0}}, {{"Seconds", F, 0}}, 0},

    [ZN_GET_POS_X]    = {"get_pos_x", "Get Position X", "Transform", 0, 1, {{0}}, {{"X", F, 0}}, 0},
    [ZN_GET_POS_Y]    = {"get_pos_y", "Get Position Y", "Transform", 0, 1, {{0}}, {{"Y", F, 0}}, 0},
    [ZN_SET_POSITION] = {"set_position", "Set Position", "Transform", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}}, {{"", E, 0}}, 0},
    [ZN_TRANSLATE]    = {"translate", "Translate", "Transform", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}}, {{"", E, 0}}, 0},
    [ZN_GET_ROTATION] = {"get_rotation", "Get Rotation", "Transform", 0, 1, {{0}}, {{"Degrees", F, 0}}, 0},
    [ZN_SET_ROTATION] = {"set_rotation", "Set Rotation", "Transform", 2, 1, {{"", E, 0}, {"Degrees", F, 0}}, {{"", E, 0}}, 0},
    [ZN_ROTATE]       = {"rotate", "Rotate", "Transform", 2, 1, {{"", E, 0}, {"Degrees", F, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_SCALE]    = {"set_scale", "Set Scale", "Transform", 3, 1, {{"", E, 0}, {"X", F, 1}, {"Y", F, 1}}, {{"", E, 0}}, 0},
    [ZN_DESTROY_SELF] = {"destroy_self", "Destroy Self", "Transform", 1, 0, {{"", E, 0}}, {{0}}, 0},
    [ZN_DESTROY_OTHER]= {"destroy_other", "Destroy Other", "Transform", 1, 1, {{"", E, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_ACTIVE]   = {"set_active", "Set Active", "Transform", 2, 1, {{"", E, 0}, {"Active", B, 1}}, {{"", E, 0}}, 0},

    [ZN_GET_VEL_X]    = {"get_vel_x", "Get Velocity X", "Physics", 0, 1, {{0}}, {{"X", F, 0}}, 0},
    [ZN_GET_VEL_Y]    = {"get_vel_y", "Get Velocity Y", "Physics", 0, 1, {{0}}, {{"Y", F, 0}}, 0},
    [ZN_SET_VELOCITY] = {"set_velocity", "Set Velocity", "Physics", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_VEL_X]    = {"set_vel_x", "Set Velocity X", "Physics", 2, 1, {{"", E, 0}, {"X", F, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_VEL_Y]    = {"set_vel_y", "Set Velocity Y", "Physics", 2, 1, {{"", E, 0}, {"Y", F, 0}}, {{"", E, 0}}, 0},
    [ZN_ADD_IMPULSE]  = {"add_impulse", "Add Impulse", "Physics", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}}, {{"", E, 0}}, 0},

    [ZN_SET_COLOR]     = {"set_color", "Set Sprite Color", "Sprite", 5, 1, {{"", E, 0}, {"R", F, 1}, {"G", F, 1}, {"B", F, 1}, {"A", F, 1}}, {{"", E, 0}}, 0},
    [ZN_OTHER_NAME_IS] = {"other_name_is", "Other Name Is", "Events", 0, 1, {{0}}, {{"Match", B, 0}}, ZP_TEXT},
    [ZN_PRINT]         = {"print", "Print", "Debug", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_TEXT},

    [ZN_PLAY_SOUND]     = {"play_sound", "Play Sound", "Audio", 2, 1, {{"", E, 0}, {"Volume", F, 1}}, {{"", E, 0}}, ZP_AUDIO},
    [ZN_STOP_SOUNDS]    = {"stop_sounds", "Stop All Sounds", "Audio", 1, 1, {{"", E, 0}}, {{"", E, 0}}, 0},
    [ZN_PLAY_ANIMATION] = {"play_animation", "Play Animation", "Animation", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_ANIM},
    [ZN_STOP_ANIMATION] = {"stop_animation", "Stop Animation", "Animation", 1, 1, {{"", E, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_ANIM_SPEED] = {"set_anim_speed", "Set Animation Speed", "Animation", 2, 1, {{"", E, 0}, {"Speed", F, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_UI_TEXT]       = {"set_ui_text", "Set UI Text", "UI", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_PLAY_MUSIC]        = {"play_music", "Play Music", "Audio", 3, 1, {{"", E, 0}, {"Volume", F, 1}, {"Fade (s)", F, 1}}, {{"", E, 0}}, ZP_AUDIO},
    [ZN_STOP_MUSIC]        = {"stop_music", "Stop Music", "Audio", 2, 1, {{"", E, 0}, {"Fade (s)", F, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_BUS_VOLUME]    = {"set_bus_volume", "Set Bus Volume", "Audio", 2, 1, {{"", E, 0}, {"Volume", F, 1}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_LANGUAGE]      = {"set_language", "Set Language", "Game", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_MOVE_ALONG_PATH]   = {"move_along_path", "Move Along Path", "Physics", 4, 1, {{"", E, 0}, {"Target X", F, 0}, {"Target Y", F, 0}, {"Speed", F, 3}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_ANIM_PARAM]    = {"set_anim_param", "Set Animator Parameter", "Animation", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_SAVE_UI_TEXT]      = {"save_ui_text", "Save UI Text", "UI", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_SET_UI_VALUE]      = {"set_ui_value", "Set UI Value", "UI", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_GET_UI_VALUE]      = {"get_ui_value", "Get UI Value", "UI", 0, 1, {{0}}, {{"Value", F, 0}}, ZP_TEXT},
    [ZN_SET_ACTIVE_BY_NAME]= {"set_active_by_name", "Set Active By Name", "UI", 2, 1, {{"", E, 0}, {"Active", B, 1}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SPAWN_PREFAB]      = {"spawn_prefab", "Spawn Prefab", "Prefab", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}}, {{"", E, 0}}, ZP_PREFAB},
    [ZN_LOAD_SCENE]        = {"load_scene", "Load Scene", "Game", 1, 0, {{"", E, 0}}, {{0}}, ZP_SCENE},
    [ZN_QUIT_GAME]         = {"quit_game", "Quit Game", "Game", 1, 0, {{"", E, 0}}, {{0}}, 0},
    [ZN_PLAY_PARTICLES] = {"play_particles", "Play Particles", "Particles", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_STOP_PARTICLES] = {"stop_particles", "Stop Particles", "Particles", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_EMIT_BURST]     = {"emit_burst", "Emit Burst", "Particles", 2, 1, {{"", E, 0}, {"Count", F, 20}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_TILE]       = {"set_tile", "Set Tile", "Tilemap", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Tile", F, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_GET_TILE]       = {"get_tile", "Get Tile", "Tilemap", 2, 1, {{"X", F, 0}, {"Y", F, 0}}, {{"Tile", F, 0}}, ZP_TEXT},
    [ZN_TEXT_SET]       = {"text_set", "Set Text Variable", "Text", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_FROM_UI]   = {"text_from_ui", "Text Variable From UI", "Text", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_TO_UI]     = {"text_to_ui", "Text Variable To UI", "Text", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_TO_SAVE]   = {"text_to_save", "Text Variable To Save", "Text", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_FROM_SAVE] = {"text_from_save", "Text Variable From Save", "Text", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_EQUALS]    = {"text_equals", "Text Equals", "Text", 0, 1, {{0}}, {{"Equal", B, 0}}, ZP_TEXT | ZP_TEXT2},
    [ZN_TEXT_LENGTH]    = {"text_length", "Text Length", "Text", 0, 1, {{0}}, {{"Length", F, 0}}, ZP_TEXT},
    [ZN_NAV_MOVE3] = {"nav_move3", "Move Along Nav Mesh 3D", "3D Physics", 5, 1, {{"", E, 0}, {"Target X", F, 0}, {"Target Y", F, 0}, {"Target Z", F, 0}, {"Speed", F, 3}}, {{"", E, 0}}, 0},
    [ZN_PLAY_MODEL_ANIM] = {"play_model_anim", "Play Model Animation", "3D", 2, 1, {{"", E, 0}, {"Speed", F, 1}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_VELOCITY3]  = {"set_velocity3", "Set Velocity 3D", "3D Physics", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_MOVE3]          = {"move3", "Move 3D (keep Y)", "3D Physics", 3, 1, {{"", E, 0}, {"X", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_ADD_IMPULSE3]   = {"add_impulse3", "Add Impulse 3D", "3D Physics", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_GET_VEL_Y3]     = {"get_vel_y3", "Get Velocity Y 3D", "3D Physics", 0, 1, {{0}}, {{"Y", F, 0}}, 0},
    [ZN_RAYCAST3_HIT]   = {"raycast3_hit", "Raycast 3D Hit", "3D Physics", 4, 1, {{"Dir X", F, 0}, {"Dir Y", F, -1}, {"Dir Z", F, 0}, {"Max Distance", F, 1}}, {{"Hit", B, 0}}, 0},
    [ZN_RAYCAST3_DISTANCE] = {"raycast3_distance", "Raycast 3D Distance", "3D Physics", 4, 1, {{"Dir X", F, 0}, {"Dir Y", F, -1}, {"Dir Z", F, 0}, {"Max Distance", F, 1}}, {{"Distance", F, 0}}, 0},
    [ZN_IS_GROUNDED3]   = {"is_grounded3", "Is Grounded 3D", "3D Physics", 0, 1, {{0}}, {{"Grounded", B, 0}}, 0},
    [ZN_GET_POS_Z]      = {"get_pos_z", "Get Position Z", "3D", 0, 1, {{0}}, {{"Z", F, 0}}, 0},
    [ZN_SET_POSITION3]  = {"set_position3", "Set Position 3D", "3D", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_TRANSLATE3]     = {"translate3", "Translate 3D", "3D", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_ROTATE3]        = {"rotate3", "Rotate 3D (deg)", "3D", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_ROTATION3]  = {"set_rotation3", "Set Rotation 3D", "3D", 4, 1, {{"", E, 0}, {"X", F, 0}, {"Y", F, 0}, {"Z", F, 0}}, {{"", E, 0}}, 0},
    [ZN_SET_SCALE3]     = {"set_scale3", "Set Scale 3D", "3D", 4, 1, {{"", E, 0}, {"X", F, 1}, {"Y", F, 1}, {"Z", F, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_MESH_COLOR] = {"set_mesh_color", "Set Mesh Color", "3D", 4, 1, {{"", E, 0}, {"R", F, 1}, {"G", F, 1}, {"B", F, 1}}, {{"", E, 0}}, 0},
    [ZN_EVENT_VALUE] = {"event_value","Event Value","Timeline",0,1,{{0}},{{"Value",F,0}},0},
    [ZN_TO_INT] = {"to_int","To Integer","Math",1,1,{{"Value",F,0}},{{"Integer",I,0}},0},
    [ZN_ARRAY_GET] = {"array_get","Array Get","Arrays",2,1,{{"Array (0..3)",I,0},{"Index (0..31)",I,0}},{{"Value",F,0}},0},
    [ZN_ARRAY_SET] = {"array_set","Array Set","Arrays",4,1,{{"",E,0},{"Array",I,0},{"Index",I,0},{"Value",F,0}},{{"",E,0}},0},
    [ZN_ARRAY_CLEAR] = {"array_clear","Array Clear","Arrays",2,1,{{"",E,0},{"Array",I,0}},{{"",E,0}},0},
    [ZN_RENDER_SAVE] = {"render_save","Save User Graphics","Graphics",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT},
    [ZN_RENDER_LOAD] = {"render_load","Load User Graphics","Graphics",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT},
    [ZN_RENDER_SET] = {"render_set","Set Render Setting","Graphics",2,1,{{"",E,0},{"Value",F,0}},{{"",E,0}},ZP_TEXT},
    [ZN_RENDER_GET] = {"render_get","Get Render Setting","Graphics",1,1,{{"Fallback",F,0}},{{"Value",F,0}},ZP_TEXT},
    [ZN_LUT_SET] = {"lut_set","Set Color LUT","Graphics",2,1,{{"",E,0},{"Strength",F,1}},{{"",E,0}},ZP_TEXT},
    [ZN_FILE_READ_PROJECT] = {"file_read_project","Read Project Text","Files",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT|ZP_TEXT2},
    [ZN_FILE_READ_USER] = {"file_read_user","Read User Text","Files",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT|ZP_TEXT2},
    [ZN_FILE_WRITE_USER] = {"file_write_user","Write User Text","Files",1,1,{{"",E,0}},{{"",E,0}},ZP_TEXT|ZP_TEXT2},
    [ZN_SET_RESOLUTION] = {"set_resolution","Set Resolution","Graphics",3,1,{{"",E,0},{"Width",F,1280},{"Height",F,720}},{{"",E,0}},0},
    [ZN_FLOOR] = {"floor","Floor","Math",1,1,{{"Value",F,0}},{{"Value",F,0}},0},
    [ZN_CEIL] = {"ceil","Ceil","Math",1,1,{{"Value",F,0}},{{"Value",F,0}},0},
    [ZN_ATAN2] = {"atan2","Atan2","Math",2,1,{{"Y",F,0},{"X",F,1}},{{"Radians",F,0}},0},
    [ZN_MOD] = {"mod","Modulo","Math",2,1,{{"Value",F,0},{"Divisor",F,1}},{{"Remainder",F,0}},0},
    [ZN_CALL_PARENT] = {"call_parent", "Call Parent", "Flow", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_FUNCTION]       = {"function", "Function", "Flow", 0, 1, {{0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_CALL_FUNCTION]  = {"call_function", "Call Function", "Flow", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_DELAY]          = {"delay", "Delay", "Flow", 2, 1, {{"", E, 0}, {"Seconds", F, 1}}, {{"Then", E, 0}}, 0},
    [ZN_CANCEL_DELAYS]  = {"cancel_delays", "Cancel Delays", "Flow", 1, 1, {{"", E, 0}}, {{"", E, 0}}, 0},
    [ZN_PLAY_TIMELINE]  = {"play_timeline", "Play Timeline", "Timeline", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_STOP_TIMELINE]  = {"stop_timeline", "Stop Timeline", "Timeline", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_CAMERA_SHAKE]      = {"camera_shake", "Camera Shake", "Camera", 2, 1, {{"", E, 0}, {"Amount", F, 0.6f}}, {{"", E, 0}}, 0},
    [ZN_SET_CAMERA_ZOOM]   = {"set_camera_zoom", "Set Camera Zoom", "Camera", 2, 1, {{"", E, 0}, {"Size", F, 5}}, {{"", E, 0}}, 0},
    [ZN_SET_CAMERA_TARGET] = {"set_camera_target", "Set Camera Target", "Camera", 1, 1, {{"", E, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_LIGHT_INTENSITY] = {"set_light_intensity", "Set Light Intensity", "Light", 2, 1, {{"", E, 0}, {"Intensity", F, 1}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_SET_SAVED]      = {"set_saved", "Set Saved Value", "Save", 2, 1, {{"", E, 0}, {"Value", F, 0}}, {{"", E, 0}}, ZP_TEXT},
    [ZN_GET_SAVED]      = {"get_saved", "Get Saved Value", "Save", 1, 1, {{"Default", F, 0}}, {{"Value", F, 0}}, ZP_TEXT},
    [ZN_HAS_SAVED]      = {"has_saved", "Has Saved Value", "Save", 0, 1, {{0}}, {{"Exists", B, 0}}, ZP_TEXT},
    [ZN_SAVE_TO_DISK]   = {"save_to_disk", "Save To Disk", "Save", 1, 1, {{"", E, 0}}, {{"", E, 0}}, 0},
    [ZN_LOAD_SLOT]      = {"load_slot", "Load Save Slot", "Save", 2, 1, {{"", E, 0}, {"Slot", F, 1}}, {{"", E, 0}}, 0},
    [ZN_DELETE_SAVE]    = {"delete_save", "Delete Save Slot", "Save", 2, 1, {{"", E, 0}, {"Slot", F, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_FULLSCREEN] = {"set_fullscreen", "Set Fullscreen", "Game", 2, 1, {{"", E, 0}, {"On", B, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_VOLUME]     = {"set_volume", "Set Master Volume", "Audio", 2, 1, {{"", E, 0}, {"Volume", F, 1}}, {{"", E, 0}}, 0},
    [ZN_SET_FLIP_X]     = {"set_flip_x", "Set Flip X", "Sprite", 2, 1, {{"", E, 0}, {"Flip", B, 0}}, {{"", E, 0}}, 0},
};

#undef E
#undef F
#undef B

const ZNodeDef *z_node_def(ZNodeType t) { return (t >= 0 && t < ZN_COUNT) ? &g_defs[t] : &g_defs[0]; }
bool z_node_is_event(ZNodeType t) { return (t >= ZN_ON_START && t <= ZN_ON_UI_CLICK) || t==ZN_ON_SCENE_END; }

/* ---- keys ---- */

static const struct { int code; const char *name; } g_keys[] = {
    {Z_KEY_LEFT, "Left"}, {Z_KEY_RIGHT, "Right"}, {Z_KEY_UP, "Up"}, {Z_KEY_DOWN, "Down"}, {Z_KEY_SPACE, "Space"},
    {Z_KEY_ENTER, "Enter"}, {Z_KEY_ESCAPE, "Escape"}, {Z_KEY_TAB, "Tab"}, {Z_KEY_LSHIFT, "Left Shift"}, {Z_KEY_LCTRL, "Left Ctrl"},
    {Z_KEY_A, "A"}, {Z_KEY_A + 1, "B"}, {Z_KEY_A + 2, "C"}, {Z_KEY_A + ('D' - 'A'), "D"}, {Z_KEY_A + ('E' - 'A'), "E"}, {Z_KEY_A + 5, "F"}, {Z_KEY_A + ('G' - 'A'), "G"}, {Z_KEY_A + ('H' - 'A'), "H"},
    {Z_KEY_A + ('I' - 'A'), "I"}, {Z_KEY_A + ('J' - 'A'), "J"}, {Z_KEY_A + ('K' - 'A'), "K"}, {Z_KEY_A + ('L' - 'A'), "L"}, {Z_KEY_A + ('M' - 'A'), "M"}, {Z_KEY_A + ('N' - 'A'), "N"}, {Z_KEY_A + ('O' - 'A'), "O"}, {Z_KEY_A + ('P' - 'A'), "P"},
    {Z_KEY_A + ('Q' - 'A'), "Q"}, {Z_KEY_A + ('R' - 'A'), "R"}, {Z_KEY_A + ('S' - 'A'), "S"}, {Z_KEY_A + ('T' - 'A'), "T"}, {Z_KEY_A + ('U' - 'A'), "U"}, {Z_KEY_A + ('V' - 'A'), "V"}, {Z_KEY_A + ('W' - 'A'), "W"}, {Z_KEY_A + ('X' - 'A'), "X"},
    {Z_KEY_A + ('Y' - 'A'), "Y"}, {Z_KEY_A + ('Z' - 'A'), "Z"},
    {Z_KEY_0, "0"}, {Z_KEY_0 + 1, "1"}, {Z_KEY_0 + 2, "2"}, {Z_KEY_0 + 3, "3"}, {Z_KEY_0 + 4, "4"}, {Z_KEY_0 + 5, "5"},
    {Z_KEY_0 + 6, "6"}, {Z_KEY_0 + 7, "7"}, {Z_KEY_0 + 8, "8"}, {Z_KEY_0 + 9, "9"},
};
int z_graph_key_count(void) { return (int)Z_ARRAY_LEN(g_keys); }
int z_graph_key_code(int i) { return g_keys[i].code; }
const char *z_graph_key_name(int i) { return g_keys[i].name; }
int z_graph_key_index(int code) {
    for (int i = 0; i < z_graph_key_count(); i++) if (g_keys[i].code == code) return i;
    return 0;
}

/* ---- graph editing ---- */

void z_graph_init(ZGraph *g, const char *name) {
    memset(g, 0, sizeof *g);
    snprintf(g->name, sizeof g->name, "%s", name ? name : "Graph");
    g->next_id = 1;
}

void z_graph_free(ZGraph *g) {
    z_free(g->nodes);
    z_free(g->links);
    memset(g, 0, sizeof *g);
}

ZGraphNode *z_graph_find_node(const ZGraph *g, int id) {
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].id == id) return &g->nodes[i];
    return NULL;
}

int z_graph_add_node(ZGraph *g, ZNodeType type, float x, float y) {
    if (g->node_count >= Z_GRAPH_MAX_NODES) return -1;
    if (g->node_count == g->node_cap) {
        g->node_cap = g->node_cap ? g->node_cap * 2 : 32;
        g->nodes = z_realloc(g->nodes, sizeof(ZGraphNode) * (size_t)g->node_cap);
    }
    ZGraphNode *n = &g->nodes[g->node_count++];
    memset(n, 0, sizeof *n);
    n->id = g->next_id++;
    n->type = type;
    n->x = x; n->y = y;
    const ZNodeDef *d = z_node_def(type);
    for (int i = 0; i < d->n_in; i++) n->defaults[i] = d->in[i].def;
    if (d->params & ZP_KEY) n->ivalue = Z_KEY_SPACE;
    if (d->params & ZP_KEY2) { n->ivalue = Z_KEY_LEFT; n->ivalue2 = Z_KEY_RIGHT; }
    return n->id;
}

void z_graph_remove_link_at(ZGraph *g, int i) {
    if (i < 0 || i >= g->link_count) return;
    g->links[i] = g->links[--g->link_count];
}

void z_graph_remove_node(ZGraph *g, int id) {
    for (int i = g->link_count - 1; i >= 0; i--)
        if (g->links[i].from_node == id || g->links[i].to_node == id) z_graph_remove_link_at(g, i);
    for (int i = 0; i < g->node_count; i++)
        if (g->nodes[i].id == id) { memmove(&g->nodes[i], &g->nodes[i + 1], sizeof(ZGraphNode) * (size_t)(g->node_count - i - 1)); g->node_count--; return; }
}

const ZGraphLink *z_graph_link_into(const ZGraph *g, int node, int pin) {
    for (int i = 0; i < g->link_count; i++)
        if (g->links[i].to_node == node && g->links[i].to_pin == pin) return &g->links[i];
    return NULL;
}

const ZGraphLink *z_graph_link_from(const ZGraph *g, int node, int pin) {
    for (int i = 0; i < g->link_count; i++)
        if (g->links[i].from_node == node && g->links[i].from_pin == pin) return &g->links[i];
    return NULL;
}

void z_graph_disconnect(ZGraph *g, int node, int pin) {
    for (int i = 0; i < g->link_count; i++)
        if (g->links[i].to_node == node && g->links[i].to_pin == pin) { z_graph_remove_link_at(g, i); return; }
}

ZPinType z_graph_pin_type(const ZGraph*g,const ZGraphNode*n,bool output,int pin){
 const ZNodeDef*d=z_node_def(n->type);ZPinType t=output?d->out[pin].type:d->in[pin].type;
 if(((n->type==ZN_GET_VAR&&output&&pin==0)||(n->type==ZN_SET_VAR&&!output&&pin==1))&&n->ivalue>=0&&n->ivalue<g->var_count){static const ZPinType types[]={Z_PIN_FLOAT,Z_PIN_INT,Z_PIN_BOOL,Z_PIN_CHAR,Z_PIN_STRING,Z_PIN_ENTITY,Z_PIN_VEC3,Z_PIN_ARRAY,Z_PIN_DOUBLE,Z_PIN_INT64};int type=g->vars[n->ivalue].value.type;if(type>=0&&type<10)t=types[type];}return t;
}
static bool graph_link_valid(const ZGraph *g, const ZGraphNode *a, int fp, const ZGraphNode *b, int tp) {
    if (!a || !b || a->id == b->id) return false;
    const ZNodeDef *da = z_node_def(a->type), *db = z_node_def(b->type);
    if (fp < 0 || fp >= da->n_out || tp < 0 || tp >= db->n_in) return false;
    bool ea = da->out[fp].type == Z_PIN_EXEC, eb = db->in[tp].type == Z_PIN_EXEC;
    if (ea != eb) return false;
    ZPinType at=z_graph_pin_type(g,a,true,fp),bt=z_graph_pin_type(g,b,false,tp);
    if((at>=Z_PIN_STRING||bt>=Z_PIN_STRING)&&at!=bt)return false;
    if(bt==Z_PIN_INT && at!=Z_PIN_INT)return false;
    return true;
}

bool z_graph_connect(ZGraph *g, int fn, int fp, int tn, int tp) {
    ZGraphNode *a = z_graph_find_node(g, fn), *b = z_graph_find_node(g, tn);
    if (!graph_link_valid(g, a, fp, b, tp)) return false;
    bool ea = z_node_def(a->type)->out[fp].type == Z_PIN_EXEC;
    bool eb = ea;
    if (ea) {   /* an exec output has a single successor */
        const ZGraphLink *old = z_graph_link_from(g, fn, fp);
        if (old) z_graph_remove_link_at(g, (int)(old - g->links));
    }
    if (!eb) z_graph_disconnect(g, tn, tp);   /* data inputs take one link; exec inputs may have many */
    if (g->link_count == g->link_cap) {
        g->link_cap = g->link_cap ? g->link_cap * 2 : 32;
        g->links = z_realloc(g->links, sizeof(ZGraphLink) * (size_t)g->link_cap);
    }
    g->links[g->link_count++] = (ZGraphLink){fn, fp, tn, tp};
    return true;
}

int z_graph_add_var(ZGraph *g, const char *name, float def) {
    if (g->var_count >= Z_GRAPH_MAX_VARS) return -1;
    ZGraphVar *v = &g->vars[g->var_count];
    snprintf(v->name, sizeof v->name, "%s", name);
    memset(v,0,sizeof *v);
    snprintf(v->name,sizeof v->name,"%s",name);
    v->def = def; v->value.number[0]=def;
    return g->var_count++;
}

/* ---- persistence ----
 *   ZGRAPH 1
 *   name "<name>"
 *   var "<name>" <default>
 *   node <id> <key> <x> <y> <ivalue> <ivalue2> <d0> <d1> <d2> <d3> "<text>"
 *   link <from_node> <from_pin> <to_node> <to_pin>
 */

/* Strings are stored between double quotes, so quotes and line breaks are replaced. */
static const char *clean(const char *in, char *out) {
    size_t i = 0;
    for (; in[i] && i < 127; i++) out[i] = (in[i] == '"' || in[i] == '\n') ? '\'' : in[i];
    out[i] = 0;
    return out;
}

bool z_graph_save(const ZGraph *g, const char *path) {
    char a[128], b[128];
    size_t prefix_size = 0;
    char *prefix = NULL;
    size_t path_len = strlen(path);
    bool actor = path_len >= 7 && !strcmp(path + path_len - 7, ".zactor");
    if (actor) {
        prefix = z_read_file(path, &prefix_size);
        if (!prefix) return false;
        char *marker = strstr(prefix, "\nactorgraph\n");
        if (marker) prefix_size = (size_t)(marker - prefix);
    }
    char temporary[1024];
    if (snprintf(temporary, sizeof temporary, "%s.graph-tmp", path) >= (int)sizeof temporary) { z_free(prefix); return false; }
    FILE *f = fopen(temporary, "wb");
    if (!f) { z_free(prefix); Z_ERROR("Cannot write graph '%s'", path); return false; }
    if (actor) { fwrite(prefix, 1, prefix_size, f); fputs("\nactorgraph\n", f); }
    z_free(prefix);
    fprintf(f, "ZGRAPH 1\nname \"%s\"\n", g->name);
    if(g->parent[0])fprintf(f,"parent \"%s\"\n",g->parent);
    for (int i = 0; i < g->var_count; i++) fprintf(f, "var \"%s\" %.9g\n", g->vars[i].name, g->vars[i].def);
    for(int i=0;i<g->var_count;i++) { char encoded[5000]; ZValue v=g->vars[i].value;if(v.type==Z_VALUE_FLOAT)v.number[0]=g->vars[i].def;if(z_value_encode(&v,encoded,sizeof encoded))fprintf(f,"value %d %s\n",i,encoded); }
    for (int i = 0; i < g->node_count; i++) {
        const ZGraphNode *n = &g->nodes[i];
        fprintf(f, "node %d %s %g %g %d %d %g %g %g %g %g \"%s\" \"%s\"\n", n->id, z_node_def(n->type)->key, n->x, n->y, n->ivalue,
                n->ivalue2, n->defaults[0], n->defaults[1], n->defaults[2], n->defaults[3], n->defaults[4], clean(n->text, a), clean(n->text2, b));
    }
    for (int i = 0; i < g->link_count; i++)
        fprintf(f, "link %d %d %d %d\n", g->links[i].from_node, g->links[i].from_pin, g->links[i].to_node, g->links[i].to_pin);
    bool ok = !ferror(f);
    if (fclose(f)) ok = false;
    if (ok) ok = z_replace_file(temporary, path);
    if (!ok) remove(temporary);
    return ok;
}

static bool quoted_n(const char *line, int n, char *out, size_t cap) {
    const char *p = line;
    for (int i = 0;; i++) {
        const char *a = strchr(p, '"');
        const char *b = a ? strchr(a + 1, '"') : NULL;
        if (!b) { if (cap) out[0] = 0; return false; }
        if (i == n) {
            size_t len = (size_t)(b - a - 1);
            if (len >= cap) len = cap - 1;
            memcpy(out, a + 1, len);
            out[len] = 0;
            return true;
        }
        p = b + 1;
    }
}

static bool quoted(const char *line, char *out, size_t cap) {
    const char *a = strchr(line, '"'), *b = strrchr(line, '"');
    if (!a || b <= a) { if (cap) out[0] = 0; return false; }
    size_t n = (size_t)(b - a - 1);
    if (n >= cap) n = cap - 1;
    memcpy(out, a + 1, n);
    out[n] = 0;
    return true;
}

bool z_graph_load(ZGraph *g, const char *path) {
    char *text = z_read_file(path, NULL);
    if (!text) { Z_ERROR("Cannot read graph '%s'", path); return false; }
    char *graph_text = text;
    size_t path_len = strlen(path);
    if (path_len >= 7 && !strcmp(path + path_len - 7, ".zactor")) {
        char *marker = strstr(text, "\nactorgraph\n");
        if (!marker) { z_free(text); return false; }
        graph_text = marker + strlen("\nactorgraph\n");
    }
    ZGraph fresh;
    z_graph_init(&fresh, "Graph");
    snprintf(fresh.path, sizeof fresh.path, "%s", path);
    bool header = false;
    char *save = NULL;
    for (char *line = strtok_r(graph_text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZGRAPH 1") != 0) { Z_ERROR("'%s' is not a Zephyra graph", path); z_free(text); z_graph_free(&fresh); return false; }
            header = true;
        } else if (strncmp(line, "parent ", 7) == 0) {
            quoted(line,fresh.parent,sizeof fresh.parent);
        } else if (strncmp(line, "name ", 5) == 0) {
            quoted(line, fresh.name, sizeof fresh.name);
        } else if (strncmp(line, "var ", 4) == 0) {
            char nm[32]; float def = 0;
            if (quoted(line, nm, sizeof nm)) { sscanf(strrchr(line, '"') + 1, "%f", &def); z_graph_add_var(&fresh, nm, def); }
        } else if (strncmp(line,"value ",6)==0) {
            int index,used=0;if(sscanf(line+6,"%d %n",&index,&used)!=1||index<0||index>=fresh.var_count||!z_value_decode(&fresh.vars[index].value,line+6+used)){z_graph_free(&fresh);z_free(text);return false;}if(fresh.vars[index].value.type==Z_VALUE_FLOAT)fresh.vars[index].def=(float)fresh.vars[index].value.number[0];
        } else if (strncmp(line, "node ", 5) == 0) {
            int id, iv, iv2; char key[48]; float x, y, d[5] = {0};
            if (sscanf(line + 5, "%d %47s %f %f %d %d %f %f %f %f %f", &id, key, &x, &y, &iv, &iv2, &d[0], &d[1], &d[2], &d[3], &d[4]) < 6) continue;
            int type = -1;
            for (int t = 0; t < ZN_COUNT; t++) if (strcmp(g_defs[t].key, key) == 0) type = t;
            if (type < 0) { Z_WARN("Graph '%s': unknown node type '%s'", path, key); continue; }
            int nid = z_graph_add_node(&fresh, (ZNodeType)type, x, y);
            if (nid < 0) continue;
            ZGraphNode *n = z_graph_find_node(&fresh, nid);
            n->id = id;
            if (id >= fresh.next_id) fresh.next_id = id + 1;
            n->ivalue = iv; n->ivalue2 = iv2;
            memcpy(n->defaults, d, sizeof d);
            quoted_n(line, 0, n->text, sizeof n->text);
            quoted_n(line, 1, n->text2, sizeof n->text2);
        } else if (strncmp(line, "link ", 5) == 0) {
            int a, b, c, d;
            if (sscanf(line + 5, "%d %d %d %d", &a, &b, &c, &d) == 4) z_graph_connect(&fresh, a, b, c, d);
        }
    }
    z_free(text);
    if (!header) { z_graph_free(&fresh); return false; }
    z_graph_free(g);
    *g = fresh;
    return true;
}

/* ---- C code generation ---- */

typedef struct SB { char *s; size_t n, cap; } SB;

static void sb_add(SB *sb, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    for (;;) {
        size_t room = sb->cap - sb->n;
        va_list cp;
        va_copy(cp, ap);
        int w = vsnprintf(sb->s ? sb->s + sb->n : NULL, room, fmt, cp);
        va_end(cp);
        if (w >= 0 && (size_t)w < room) { sb->n += (size_t)w; break; }
        sb->cap = sb->cap ? sb->cap * 2 : 1024;
        while (sb->cap - sb->n <= (size_t)(w > 0 ? w : 0)) sb->cap *= 2;
        sb->s = z_realloc(sb->s, sb->cap);
    }
    va_end(ap);
}

static char *dupf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char tmp[1024];
    vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    char *r = z_alloc(strlen(tmp) + 1);
    strcpy(r, tmp);
    return r;
}

static char *lit(float v) {
    char b[48];
    snprintf(b, sizeof b, "%.9g", v);
    if (!strpbrk(b, ".en")) strcat(b, ".0");
    strcat(b, "f");
    return dupf("%s", b);
}

static char *cstr(const char *s) {
    char tmp[320]; size_t k = 0;
    tmp[k++] = '"';
    for (; *s && k < sizeof tmp - 3; s++) {
        if (*s == '"' || *s == '\\') tmp[k++] = '\\';
        if ((unsigned char)*s >= 32) tmp[k++] = *s;
    }
    tmp[k++] = '"'; tmp[k] = 0;
    return dupf("%s", tmp);
}

static char *expr_out(const ZGraph *g, const ZGraphNode *n, int pin, int depth);

static char *expr_in(const ZGraph *g, const ZGraphNode *n, int pin, int depth) {
    const ZGraphLink *l = z_graph_link_into(g, n->id, pin);
    if (l && depth < 48) {
        const ZGraphNode *src = z_graph_find_node(g, l->from_node);
        if (src) return expr_out(g, src, l->from_pin, depth + 1);
    }
    return lit(n->defaults[pin]);
}

#define BIN(op) do { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("(%s " op " %s)", a, b); z_free(a); z_free(b); } while (0)
#define FN1(fn) do { char *a = expr_in(g, n, 0, depth); r = dupf(fn "(%s)", a); z_free(a); } while (0)
#define FN2(fn) do { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf(fn "(%s, %s)", a, b); z_free(a); z_free(b); } while (0)
#define FN3(fn) do { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth), *c = expr_in(g, n, 2, depth); r = dupf(fn "(%s, %s, %s)", a, b, c); z_free(a); z_free(b); z_free(c); } while (0)
#define CMP(op) do { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("((%s) " op " (%s) ? 1.0f : 0.0f)", a, b); z_free(a); z_free(b); } while (0)

static char *expr_out(const ZGraph *g, const ZGraphNode *n, int pin, int depth) {
    char *r = NULL;
    switch (n->type) {
    case ZN_ON_UPDATE: r = dupf("c->dt"); break;
    case ZN_REPEAT: r = dupf("(float)loop_%d", n->id); break;
    case ZN_SCENE_OBJECT: { char *text=cstr(n->text); r=dupf("z_sapi_scene_object(c,%s)",text); z_free(text); break; }
    case ZN_SCENE_INSTANCE: r=dupf("(float)z_sapi_scene_instance(c)");break;
    case ZN_ACTOR_FIND:case ZN_ACTOR_GET:case ZN_ACTOR_COUNT:{char *t=cstr(n->text),*a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth);if(n->type==ZN_ACTOR_FIND)r=dupf("z_sapi_actor_find(c,%s,%s,%s)",t,a,b);else if(n->type==ZN_ACTOR_COUNT)r=dupf("z_sapi_actor_count(c,%s,%s)",t,a);else r=dupf("z_sapi_actor_get(c,%s,%s,%s)",a,t,b);z_free(t);z_free(a);z_free(b);break;}
    case ZN_VALUE_LENGTH:{char*t=cstr(n->text),*a=expr_in(g,n,0,depth);r=dupf("z_sapi_value_length(c,%s,%s)",a,t);z_free(t);z_free(a);break;}
    case ZN_GET_VAR: r = dupf("z_sapi_var_get(c,%d)", n->ivalue < 0 ? 0 : n->ivalue % Z_GRAPH_MAX_VARS); break;
    case ZN_ADD: BIN("+"); break;
    case ZN_SUB: BIN("-"); break;
    case ZN_MUL: BIN("*"); break;
    case ZN_DIV: FN2("z_sapi_divide"); break;
    case ZN_MIN: FN2("fminf"); break;
    case ZN_MAX: FN2("fmaxf"); break;
    case ZN_ABS: FN1("fabsf"); break;
    case ZN_SIN: FN1("sinf"); break;
    case ZN_COS: FN1("cosf"); break;
    case ZN_SQRT: FN1("z_sapi_sqrt"); break;
    case ZN_CLAMP: FN3("z_clamp"); break;
    case ZN_LERP: FN3("z_lerp"); break;
    case ZN_RANDOM: { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("z_sapi_random(c, %s, %s)", a, b); z_free(a); z_free(b); break; }
    case ZN_GREATER: CMP(">"); break;
    case ZN_LESS: CMP("<"); break;
    case ZN_EQUAL: { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("(fabsf((%s) - (%s)) < 0.0001f ? 1.0f : 0.0f)", a, b); z_free(a); z_free(b); break; }
    case ZN_AND: { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("(((%s) != 0.0f && (%s) != 0.0f) ? 1.0f : 0.0f)", a, b); z_free(a); z_free(b); break; }
    case ZN_OR: { char *a = expr_in(g, n, 0, depth), *b = expr_in(g, n, 1, depth); r = dupf("(((%s) != 0.0f || (%s) != 0.0f) ? 1.0f : 0.0f)", a, b); z_free(a); z_free(b); break; }
    case ZN_NOT: { char *a = expr_in(g, n, 0, depth); r = dupf("((%s) != 0.0f ? 0.0f : 1.0f)", a); z_free(a); break; }
    case ZN_KEY_DOWN: r = dupf("z_sapi_key_down(c, %d)", n->ivalue); break;
    case ZN_GET_UI_VALUE: { char *t = cstr(n->text); r = dupf("z_sapi_get_ui_value(c, %s)", t); z_free(t); break; }
    case ZN_TEXT_EQUALS: { char *t = cstr(n->text), *t2 = cstr(n->text2); r = dupf("z_sapi_text_equals(c, %s, %s)", t, t2); z_free(t); z_free(t2); break; }
    case ZN_EVENT_VALUE: r=dupf("c->event_value");break;
    case ZN_TO_INT: {char*a=expr_in(g,n,0,depth);r=dupf("z_sapi_integer(%s)",a);z_free(a);break;}
    case ZN_ARRAY_GET: {char*a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth);r=dupf("z_sapi_array_get(c,%s,%s)",a,b);z_free(a);z_free(b);break;}
    case ZN_RENDER_GET: {char*k=cstr(n->text),*a=expr_in(g,n,0,depth);r=dupf("z_sapi_render_get(c,%s,%s)",k,a);z_free(k);z_free(a);break;}
    case ZN_FLOOR: case ZN_CEIL: {char*a=expr_in(g,n,0,depth);r=dupf("%s(%s)",n->type==ZN_FLOOR?"floorf":"ceilf",a);z_free(a);break;}
    case ZN_ATAN2: case ZN_MOD: {char*a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth);r=n->type==ZN_ATAN2?dupf("atan2f(%s,%s)",a,b):dupf("((%s)!=0?fmodf(%s,%s):0)",b,a,b);z_free(a);z_free(b);break;}
    case ZN_TEXT_LENGTH: { char *t = cstr(n->text); r = dupf("z_sapi_text_length(c, %s)", t); z_free(t); break; }
    case ZN_ACTION_VALUE: { char *t = cstr(n->text); r = dupf("z_sapi_action_value(c, %s)", t); z_free(t); break; }
    case ZN_ACTION_DOWN: { char *t = cstr(n->text); r = dupf("z_sapi_action_down(c, %s)", t); z_free(t); break; }
    case ZN_ACTION_PRESSED: { char *t = cstr(n->text); r = dupf("z_sapi_action_pressed(c, %s)", t); z_free(t); break; }
    case ZN_ACTION_AXIS: { char *t = cstr(n->text), *t2 = cstr(n->text2); r = dupf("z_sapi_action_axis(c, %s, %s)", t, t2); z_free(t); z_free(t2); break; }
    case ZN_RAYCAST_HIT: case ZN_RAYCAST_DISTANCE: {
        char *x = expr_in(g, n, 0, depth), *y = expr_in(g, n, 1, depth), *d = expr_in(g, n, 2, depth);
        r = dupf(n->type == ZN_RAYCAST_HIT ? "z_sapi_raycast_hit(c, %s, %s, %s)" : "z_sapi_raycast_distance(c, %s, %s, %s)", x, y, d);
        z_free(x); z_free(y); z_free(d); break;
    }
    case ZN_KEY_AXIS: r = dupf("z_sapi_key_axis(c, %d, %d)", n->ivalue, n->ivalue2); break;
    case ZN_DELTA_TIME: r = dupf("c->dt"); break;
    case ZN_TIME: r = dupf("(float)c->time"); break;
    case ZN_GET_VEL_Y3: r = dupf("z_sapi_vel_y3(c)"); break;
    case ZN_IS_GROUNDED3: r = dupf("z_sapi_is_grounded3(c)"); break;
    case ZN_RAYCAST3_HIT: case ZN_RAYCAST3_DISTANCE: {
        char *x = expr_in(g, n, 0, depth), *y = expr_in(g, n, 1, depth), *z = expr_in(g, n, 2, depth), *m = expr_in(g, n, 3, depth);
        r = dupf(n->type == ZN_RAYCAST3_HIT ? "z_sapi_raycast3_hit(c, %s, %s, %s, %s)" : "z_sapi_raycast3_distance(c, %s, %s, %s, %s)", x, y, z, m);
        z_free(x); z_free(y); z_free(z); z_free(m); break;
    }
    case ZN_GET_POS_Z: r = dupf("z_sapi_pos_z(c)"); break;
    case ZN_GET_POS_X: r = dupf("z_sapi_pos_x(c)"); break;
    case ZN_GET_POS_Y: r = dupf("z_sapi_pos_y(c)"); break;
    case ZN_GET_ROTATION: r = dupf("z_sapi_rotation(c)"); break;
    case ZN_GET_VEL_X: r = dupf("z_sapi_vel_x(c)"); break;
    case ZN_GET_VEL_Y: r = dupf("z_sapi_vel_y(c)"); break;
    case ZN_GET_TILE: {
        char *t = cstr(n->text), *x = expr_in(g, n, 0, depth), *y = expr_in(g, n, 1, depth);
        r = dupf("z_sapi_get_tile(c, %s, %s, %s)", t, x, y);
        z_free(t); z_free(x); z_free(y);
        break;
    }
    case ZN_GET_SAVED: { char *t = cstr(n->text), *d = expr_in(g, n, 0, depth); r = dupf("z_sapi_get_saved(c, %s, %s)", t, d); z_free(t); z_free(d); break; }
    case ZN_HAS_SAVED: { char *t = cstr(n->text); r = dupf("z_sapi_has_saved(c, %s)", t); z_free(t); break; }
    case ZN_OTHER_NAME_IS: { char *s = cstr(n->text); r = dupf("z_sapi_other_name_is(c, %s)", s); z_free(s); break; }
    default: r = lit(0); break;
    }
    (void)pin;
    return r;
}

#ifdef _MSC_VER
static __declspec(thread) const char *g_ident;
#else
static _Thread_local const char *g_ident;
#endif
static const ZGraphNode *find_function(const ZGraph *g, const char *name);
static void emit_chain(const ZGraph *g, SB *sb, int node_id, int indent, int depth);

static void emit_next(const ZGraph *g, SB *sb, const ZGraphNode *n, int out_pin, int indent, int depth) {
    const ZGraphLink *l = z_graph_link_from(g, n->id, out_pin);
    if (l) emit_chain(g, sb, l->to_node, indent, depth + 1);
}

static void emit_call(const ZGraph *g, SB *sb, const ZGraphNode *n, const char *fn, int nargs, int indent, int depth) {
    char *args[Z_NODE_MAX_IN] = {0};
    for (int i = 0; i < nargs; i++) args[i] = expr_in(g, n, 1 + i, depth);
    sb_add(sb, "%*sz_sapi_%s(c", indent, "", fn);
    for (int i = 0; i < nargs; i++) { sb_add(sb, ", %s", args[i]); z_free(args[i]); }
    sb_add(sb, ");\n");
}

static void emit_chain(const ZGraph *g, SB *sb, int node_id, int ind, int depth) {
    const ZGraphNode *n = z_graph_find_node(g, node_id);
    if (!n) return;
    if (depth > 64) { sb_add(sb, "%*s/* exec chain too deep or cyclic */\n", ind, ""); return; }
    switch (n->type) {
    case ZN_BRANCH: {
        char *cond = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sif ((%s) != 0.0f) {\n", ind, "", cond);
        z_free(cond);
        const ZGraphLink *t = z_graph_link_from(g, n->id, 0), *f = z_graph_link_from(g, n->id, 1);
        if (t) emit_chain(g, sb, t->to_node, ind + 4, depth + 1);
        sb_add(sb, "%*s} else {\n", ind, "");
        if (f) emit_chain(g, sb, f->to_node, ind + 4, depth + 1);
        sb_add(sb, "%*s}\n", ind, "");
        return;
    }
    case ZN_SEQUENCE:
        for (int i = 0; i < 3; i++) {
            const ZGraphLink *l = z_graph_link_from(g, n->id, i);
            if (!l) continue;
            sb_add(sb, "%*s{\n", ind, "");
            emit_chain(g, sb, l->to_node, ind + 4, depth + 1);
            sb_add(sb, "%*s}\n", ind, "");
        }
        return;
    case ZN_REPEAT: {
        char *count = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sfor (int loop_%d = 0, loop_%d_n = (int)(%s); loop_%d < loop_%d_n && loop_%d < 100000; loop_%d++) {\n", ind, "", n->id, n->id, count,
               n->id, n->id, n->id, n->id);
        z_free(count);
        const ZGraphLink *body = z_graph_link_from(g, n->id, 0);
        if (body) emit_chain(g, sb, body->to_node, ind + 4, depth + 1);
        sb_add(sb, "%*s}\n", ind, "");
        emit_next(g, sb, n, 1, ind, depth);
        return;
    }
    case ZN_ACTOR_SET:case ZN_VALUE_TEXT_GET:case ZN_VALUE_TEXT_SET:case ZN_VALUE_COPY:{char *a=expr_in(g,n,1,depth),*b=expr_in(g,n,2,depth),*v=expr_in(g,n,3,depth),*t=cstr(n->text),*u=cstr(n->text2);if(n->type==ZN_ACTOR_SET)sb_add(sb,"%*sz_sapi_actor_set(c,%s,%s,%s,%s);\n",ind,"",a,t,b,v);else if(n->type==ZN_VALUE_COPY)sb_add(sb,"%*sz_sapi_value_copy(c,%s,%s,%s);\n",ind,"",a,t,u);else sb_add(sb,"%*sz_sapi_value_text(c,%s,%s,%s,%s,%s);\n",ind,"",a,t,u,b,n->type==ZN_VALUE_TEXT_SET?"true":"false");z_free(a);z_free(b);z_free(v);z_free(t);z_free(u);break;}
    case ZN_SCENE_ADDITIVE:{char*t=cstr(n->text);sb_add(sb,"%*sz_sapi_scene_additive(c,%s);\n",ind,"",t);z_free(t);break;}
    case ZN_SCENE_UNLOAD:{char*v=expr_in(g,n,1,depth);sb_add(sb,"%*sz_sapi_scene_unload(c,%s);\n",ind,"",v);z_free(v);break;}
    case ZN_VALUE_RESIZE:{char*t=cstr(n->text),*a=expr_in(g,n,1,depth),*b=expr_in(g,n,2,depth);sb_add(sb,"%*sz_sapi_value_resize(c,%s,%s,%s);\n",ind,"",a,t,b);z_free(t);z_free(a);z_free(b);break;}
    case ZN_SET_VAR: {
        char *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_var_set(c,%d,%s);\n", ind, "", n->ivalue < 0 ? 0 : n->ivalue % Z_GRAPH_MAX_VARS, v);
        z_free(v);
        break;
    }
    case ZN_NAV_MOVE3: emit_call(g, sb, n, "nav_move3", 4, ind, depth); break;
    case ZN_PLAY_MODEL_ANIM: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_play_model_anim(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SET_VELOCITY3: emit_call(g, sb, n, "set_velocity3", 3, ind, depth); break;
    case ZN_MOVE3: emit_call(g, sb, n, "move3", 2, ind, depth); break;
    case ZN_ADD_IMPULSE3: emit_call(g, sb, n, "add_impulse3", 3, ind, depth); break;
    case ZN_SET_POSITION3: emit_call(g, sb, n, "set_position3", 3, ind, depth); break;
    case ZN_TRANSLATE3: emit_call(g, sb, n, "translate3", 3, ind, depth); break;
    case ZN_ROTATE3: emit_call(g, sb, n, "rotate3", 3, ind, depth); break;
    case ZN_SET_ROTATION3: emit_call(g, sb, n, "set_rotation3", 3, ind, depth); break;
    case ZN_SET_SCALE3: emit_call(g, sb, n, "set_scale3", 3, ind, depth); break;
    case ZN_SET_MESH_COLOR: emit_call(g, sb, n, "set_mesh_color", 3, ind, depth); break;
    case ZN_SET_POSITION: emit_call(g, sb, n, "set_position", 2, ind, depth); break;
    case ZN_TRANSLATE: emit_call(g, sb, n, "translate", 2, ind, depth); break;
    case ZN_SET_ROTATION: emit_call(g, sb, n, "set_rotation", 1, ind, depth); break;
    case ZN_ROTATE: emit_call(g, sb, n, "rotate", 1, ind, depth); break;
    case ZN_SET_SCALE: emit_call(g, sb, n, "set_scale", 2, ind, depth); break;
    case ZN_DESTROY_SELF: emit_call(g, sb, n, "destroy_self", 0, ind, depth); return;
    case ZN_DESTROY_OTHER: emit_call(g, sb, n, "destroy_other", 0, ind, depth); break;
    case ZN_SET_ACTIVE: emit_call(g, sb, n, "set_active", 1, ind, depth); break;
    case ZN_SET_VELOCITY: emit_call(g, sb, n, "set_velocity", 2, ind, depth); break;
    case ZN_SET_VEL_X: emit_call(g, sb, n, "set_vel_x", 1, ind, depth); break;
    case ZN_SET_VEL_Y: emit_call(g, sb, n, "set_vel_y", 1, ind, depth); break;
    case ZN_ADD_IMPULSE: emit_call(g, sb, n, "add_impulse", 2, ind, depth); break;
    case ZN_SET_COLOR: emit_call(g, sb, n, "set_color", 4, ind, depth); break;
    case ZN_PLAY_SOUND: {
        char *s = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_play_sound(c, %s, %s);\n", ind, "", s, v);
        z_free(s); z_free(v);
        break;
    }
    case ZN_STOP_SOUNDS: emit_call(g, sb, n, "stop_sounds", 0, ind, depth); break;
    case ZN_SET_SAVED: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_saved(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SAVE_TO_DISK: emit_call(g, sb, n, "save_to_disk", 0, ind, depth); break;
    case ZN_LOAD_SLOT: emit_call(g, sb, n, "load_slot", 1, ind, depth); break;
    case ZN_DELETE_SAVE: emit_call(g, sb, n, "delete_save", 1, ind, depth); break;
    case ZN_SET_FULLSCREEN: emit_call(g, sb, n, "set_fullscreen", 1, ind, depth); break;
    case ZN_ARRAY_SET: emit_call(g,sb,n,"array_set",3,ind,depth);break;
    case ZN_ARRAY_CLEAR: emit_call(g,sb,n,"array_clear",1,ind,depth);break;
    case ZN_SET_RESOLUTION: emit_call(g,sb,n,"set_resolution",2,ind,depth);break;
    case ZN_RENDER_SAVE: case ZN_RENDER_LOAD:{char*p=cstr(n->text);sb_add(sb,"%*sz_sapi_%s(c,%s);\n",ind,"",n->type==ZN_RENDER_SAVE?"render_save":"render_load",p);z_free(p);break;}
    case ZN_RENDER_SET: case ZN_LUT_SET: {char*k=cstr(n->text),*v=expr_in(g,n,1,depth);sb_add(sb,"%*sz_sapi_%s(c,%s,%s);\n",ind,"",n->type==ZN_RENDER_SET?"render_set":"lut_set",k,v);z_free(k);z_free(v);break;}
    case ZN_FILE_READ_PROJECT: case ZN_FILE_READ_USER: case ZN_FILE_WRITE_USER:{char*p=cstr(n->text),*v=cstr(n->text2);sb_add(sb,"%*sz_sapi_%s(c,%s,%s);\n",ind,"",n->type==ZN_FILE_READ_PROJECT?"file_read_project":n->type==ZN_FILE_READ_USER?"file_read_user":"file_write_user",p,v);z_free(p);z_free(v);break;}
    case ZN_SET_VOLUME: emit_call(g, sb, n, "set_volume", 1, ind, depth); break;
    case ZN_CAMERA_SHAKE: emit_call(g, sb, n, "camera_shake", 1, ind, depth); break;
    case ZN_SET_CAMERA_ZOOM: emit_call(g, sb, n, "set_camera_zoom", 1, ind, depth); break;
    case ZN_SET_CAMERA_TARGET: {
        char *t = cstr(n->text);
        sb_add(sb, "%*sz_sapi_set_camera_target(c, %s);\n", ind, "", t);
        z_free(t);
        break;
    }
    case ZN_SET_LIGHT_INTENSITY: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_light_intensity(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_TEXT_SET: case ZN_TEXT_FROM_UI: case ZN_TEXT_TO_UI: case ZN_TEXT_TO_SAVE: case ZN_TEXT_FROM_SAVE: {
        static const char *fn[] = {"set", "from_ui", "to_ui", "to_save", "from_save"};
        char *t = cstr(n->text), *t2 = cstr(n->text2);
        sb_add(sb, "%*sz_sapi_text_%s(c, %s, %s);\n", ind, "", fn[n->type - ZN_TEXT_SET], t, t2);
        z_free(t); z_free(t2);
        break;
    }
    case ZN_CALL_FUNCTION: {
        const ZGraphNode *fn = find_function(g, n->text);
        if (fn) sb_add(sb, "%*szg_%s_fn_%d(c);   /* %s */\n", ind, "", g_ident, fn->id, fn->text);
        break;
    }
    case ZN_DELAY: {   /* the nodes after a delay run later, from a generated continuation function */
        char *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_delay(c, %s, %d);\n", ind, "", v, n->id);
        z_free(v);
        return;
    }
    case ZN_CANCEL_DELAYS: emit_call(g, sb, n, "cancel_delays", 0, ind, depth); break;
    case ZN_PLAY_TIMELINE: case ZN_STOP_TIMELINE: {
        char *t = cstr(n->text);
        sb_add(sb, "%*sz_sapi_%s_timeline(c, %s);\n", ind, "", n->type == ZN_PLAY_TIMELINE ? "play" : "stop", t);
        z_free(t);
        break;
    }
    case ZN_PLAY_PARTICLES: case ZN_STOP_PARTICLES: {
        char *t = cstr(n->text);
        sb_add(sb, "%*sz_sapi_%s_particles(c, %s);\n", ind, "", n->type == ZN_PLAY_PARTICLES ? "play" : "stop", t);
        z_free(t);
        break;
    }
    case ZN_EMIT_BURST: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_emit_burst(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SET_TILE: {
        char *t = cstr(n->text), *x = expr_in(g, n, 1, depth), *y = expr_in(g, n, 2, depth), *v = expr_in(g, n, 3, depth);
        sb_add(sb, "%*sz_sapi_set_tile(c, %s, %s, %s, %s);\n", ind, "", t, x, y, v);
        z_free(t); z_free(x); z_free(y); z_free(v);
        break;
    }
    case ZN_SET_UI_TEXT: {
        char *t = cstr(n->text), *p = cstr(n->text2), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_ui_text(c, %s, %s, %s);\n", ind, "", t, p, v);
        z_free(t); z_free(p); z_free(v);
        break;
    }
    case ZN_PLAY_MUSIC: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth), *f = expr_in(g, n, 2, depth);
        sb_add(sb, "%*sz_sapi_play_music(c, %s, %s, %s);\n", ind, "", t, v, f);
        z_free(t); z_free(v); z_free(f);
        break;
    }
    case ZN_STOP_MUSIC: {
        char *f = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_stop_music(c, %s);\n", ind, "", f);
        z_free(f);
        break;
    }
    case ZN_SET_BUS_VOLUME: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_bus_volume(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SET_LANGUAGE: {
        char *t = cstr(n->text);
        sb_add(sb, "%*sz_sapi_set_language(c, %s);\n", ind, "", t);
        z_free(t);
        break;
    }
    case ZN_MOVE_ALONG_PATH: {
        char *t = cstr(n->text), *x = expr_in(g, n, 1, depth), *y = expr_in(g, n, 2, depth), *v = expr_in(g, n, 3, depth);
        sb_add(sb, "%*sz_sapi_move_along_path(c, %s, %s, %s, %s);\n", ind, "", t, x, y, v);
        z_free(t); z_free(x); z_free(y); z_free(v);
        break;
    }
    case ZN_SET_ANIM_PARAM: {
        char *t = cstr(n->text), *t2 = cstr(n->text2), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_anim_param(c, %s, %s, %s);\n", ind, "", t2, t, v);
        z_free(t); z_free(t2); z_free(v);
        break;
    }
    case ZN_SAVE_UI_TEXT: {
        char *t = cstr(n->text), *k = cstr(n->text2);
        sb_add(sb, "%*sz_sapi_save_ui_text(c, %s, %s);\n", ind, "", t, k);
        z_free(t); z_free(k);
        break;
    }
    case ZN_SET_UI_VALUE: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_ui_value(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SET_ACTIVE_BY_NAME: {
        char *t = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_set_active_by_name(c, %s, %s);\n", ind, "", t, v);
        z_free(t); z_free(v);
        break;
    }
    case ZN_SPAWN_PREFAB: {
        char *t = cstr(n->text), *x = expr_in(g, n, 1, depth), *y = expr_in(g, n, 2, depth);
        sb_add(sb, "%*sz_sapi_spawn_prefab(c, %s, %s, %s);\n", ind, "", t, x, y);
        z_free(t); z_free(x); z_free(y);
        break;
    }
    case ZN_LOAD_SCENE: {
        char *t = cstr(n->text);
        sb_add(sb, "%*sz_sapi_load_scene(c, %s);\n", ind, "", t);
        z_free(t);
        return;
    }
    case ZN_QUIT_GAME: emit_call(g, sb, n, "quit_game", 0, ind, depth); return;
    case ZN_PLAY_ANIMATION: {
        char *s = cstr(n->text);
        sb_add(sb, "%*sz_sapi_play_animation(c, %s);\n", ind, "", s);
        z_free(s);
        break;
    }
    case ZN_STOP_ANIMATION: emit_call(g, sb, n, "stop_animation", 0, ind, depth); break;
    case ZN_SET_ANIM_SPEED: emit_call(g, sb, n, "set_anim_speed", 1, ind, depth); break;
    case ZN_SET_FLIP_X: emit_call(g, sb, n, "set_flip_x", 1, ind, depth); break;
    case ZN_PRINT: {
        char *s = cstr(n->text), *v = expr_in(g, n, 1, depth);
        sb_add(sb, "%*sz_sapi_print(c, %s, %s);\n", ind, "", s, v);
        z_free(s); z_free(v);
        break;
    }
    default: break;   /* events and pure nodes are not executable */
    }
    emit_next(g, sb, n, 0, ind, depth);
}

static const ZGraphNode *find_function(const ZGraph *g, const char *name) {
    for (int i = 0; i < g->node_count; i++)
        if (g->nodes[i].type == ZN_FUNCTION && !strcmp(g->nodes[i].text, name)) return &g->nodes[i];
    return NULL;
}

static void emit_event_fn(const ZGraph *g, SB *sb, const char *ident, const char *fn, ZNodeType type, bool has_key) {
    int count = 0;
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].type == type && z_graph_link_from(g, g->nodes[i].id, 0)) count++;
    if (!count) return;
    sb_add(sb, "static void zg_%s_%s(ZGraphCtx *c%s) {\n    (void)c;\n", ident, fn, has_key ? ", int key" : "");
    for (int i = 0; i < g->node_count; i++) {
        const ZGraphNode *n = &g->nodes[i];
        if (n->type != type) continue;
        const ZGraphLink *l = z_graph_link_from(g, n->id, 0);
        if (!l) continue;
        if (has_key) sb_add(sb, "    if (key == %d) {\n", n->ivalue);
        else sb_add(sb, "    {\n");
        emit_chain(g, sb, l->to_node, 8, 0);
        sb_add(sb, "    }\n");
    }
    sb_add(sb, "}\n\n");
}

static char *graph_to_c_flat(const ZGraph *g, const char *ident) {
    SB sb = {0};
    sb_add(&sb, "/* Generated by Zephyra Engine from graph \"%s\". Do not edit. */\n", g->name);
    sb_add(&sb, "#include \"zephyra/script.h\"\n\n");
    g_ident = ident;
    for (int i = 0; i < g->node_count; i++)
        if (g->nodes[i].type == ZN_FUNCTION) sb_add(&sb, "static void zg_%s_fn_%d(ZGraphCtx *c);\n", ident, g->nodes[i].id);
    sb_add(&sb, "static void zg_%s_init(ZScript *s) {\n    (void)s;\n", ident);
    for (int i = 0; i < g->var_count && i < Z_GRAPH_MAX_VARS; i++) {
        char *v = lit(g->vars[i].def);
        sb_add(&sb, "    s->vars[%d] = %s;   /* %s */\n", i, v, g->vars[i].name);
        char encoded[5000];ZValue value=g->vars[i].value;if(value.type==Z_VALUE_FLOAT)value.number[0]=g->vars[i].def;
        if(z_value_encode(&value,encoded,sizeof encoded)){char *name=cstr(g->vars[i].name),*data=cstr(encoded);sb_add(&sb,"    z_script_value_init(s, %d, %s, %s);\n",i,name,data);z_free(name);z_free(data);}
        z_free(v);
    }
    sb_add(&sb, "}\n\n");
    for (int i = 0; i < g->node_count; i++) {   /* user functions: guarded against runaway recursion */
        const ZGraphNode *fn = &g->nodes[i];
        if (fn->type != ZN_FUNCTION) continue;
        sb_add(&sb, "static void zg_%s_fn_%d_body(ZGraphCtx *c) {\n    (void)c;\n", ident, fn->id);
        const ZGraphLink *l = z_graph_link_from(g, fn->id, 0);
        if (l) emit_chain(g, &sb, l->to_node, 4, 0);
        sb_add(&sb, "}\n\nstatic void zg_%s_fn_%d(ZGraphCtx *c) {\n    static int depth;\n    if (depth >= 16) return;\n    depth++;\n    zg_%s_fn_%d_body(c);\n    depth--;\n}\n\n", ident, fn->id, ident, fn->id);
    }
    emit_event_fn(g, &sb, ident, "on_start", ZN_ON_START, false);
    emit_event_fn(g, &sb, ident, "on_update", ZN_ON_UPDATE, false);
    emit_event_fn(g, &sb, ident, "on_collision_enter", ZN_ON_COLLISION_ENTER, false);
    emit_event_fn(g, &sb, ident, "on_collision_exit", ZN_ON_COLLISION_EXIT, false);
    emit_event_fn(g, &sb, ident, "on_trigger_enter", ZN_ON_TRIGGER_ENTER, false);
    emit_event_fn(g, &sb, ident, "on_key_pressed", ZN_ON_KEY_PRESSED, true);
    emit_event_fn(g, &sb, ident, "on_ui_click", ZN_ON_UI_CLICK, false);
    emit_event_fn(g, &sb, ident, "on_scene_end", ZN_ON_SCENE_END, false);

    /* continuations of Delay nodes */
    int delays = 0;
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].type == ZN_DELAY) delays++;
    if (delays) {
        for (int i = 0; i < g->node_count; i++) {
            const ZGraphNode *dn = &g->nodes[i];
            if (dn->type != ZN_DELAY) continue;
            sb_add(&sb, "static void zg_%s_delay_%d(ZGraphCtx *c) {\n    (void)c;\n", ident, dn->id);
            for (int k = 0; k < g->node_count; k++)
                if (g->nodes[k].type == ZN_REPEAT) sb_add(&sb, "    int loop_%d = 0; (void)loop_%d;   /* loop indices do not survive a delay */\n", g->nodes[k].id, g->nodes[k].id);
            const ZGraphLink *l = z_graph_link_from(g, dn->id, 0);
            if (l) emit_chain(g, &sb, l->to_node, 4, 0);
            sb_add(&sb, "}\n\n");
        }
        sb_add(&sb, "static void zg_%s_on_timer(ZGraphCtx *c, int id) {\n    (void)c;\n    switch (id) {\n", ident);
        for (int i = 0; i < g->node_count; i++)
            if (g->nodes[i].type == ZN_DELAY) sb_add(&sb, "    case %d: zg_%s_delay_%d(c); break;\n", g->nodes[i].id, ident, g->nodes[i].id);
        sb_add(&sb, "    default: break;\n    }\n}\n\n");
    }
    static const struct { const char *fn; ZNodeType t; } evs[] = {
        {"on_start", ZN_ON_START}, {"on_update", ZN_ON_UPDATE}, {"on_collision_enter", ZN_ON_COLLISION_ENTER},
        {"on_collision_exit", ZN_ON_COLLISION_EXIT}, {"on_trigger_enter", ZN_ON_TRIGGER_ENTER}, {"on_key_pressed", ZN_ON_KEY_PRESSED},
        {"on_ui_click", ZN_ON_UI_CLICK}};
    sb_add(&sb,"static void zg_%s_on_named(ZGraphCtx *c,const char *name){\n    (void)c;(void)name;\n",ident);
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_FUNCTION&&g->nodes[i].text[0]!='@'){
        char *name=cstr(g->nodes[i].text);sb_add(&sb,"    if(!strcmp(name,%s))zg_%s_fn_%d(c);\n",name,ident,g->nodes[i].id);z_free(name);
    }
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_FUNCTION&&g->nodes[i].text[0]=='@')sb_add(&sb,"    (void)zg_%s_fn_%d;\n",ident,g->nodes[i].id);
    sb_add(&sb,"}\n");
    sb_add(&sb, "const ZScriptVTable zg_%s_vtable = {\n    \"%s\",\n    zg_%s_init,\n", ident, g->path, ident);
    for (size_t i = 0; i < Z_ARRAY_LEN(evs); i++) {
        bool used = false;
        for (int k = 0; k < g->node_count; k++) if (g->nodes[k].type == evs[i].t && z_graph_link_from(g, g->nodes[k].id, 0)) used = true;
        if (used) sb_add(&sb, "    zg_%s_%s,\n", ident, evs[i].fn); else sb_add(&sb, "    0,\n");
    }
    if (delays) sb_add(&sb, "    zg_%s_on_timer,\n", ident); else sb_add(&sb, "    0,\n");
    sb_add(&sb,"    zg_%s_on_named,\n",ident);
    bool scene_end_used=false;
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_ON_SCENE_END&&z_graph_link_from(g,g->nodes[i].id,0))scene_end_used=true;
    if(scene_end_used)sb_add(&sb,"    zg_%s_on_scene_end,\n",ident);else sb_add(&sb,"    0,\n");
    sb_add(&sb, "};\n");
    return sb.s;
}

bool z_graph_resolve_checked(const ZGraph *g,ZGraph *out,int *problem_node,char *error,size_t capacity) {
    if (problem_node) *problem_node = -1;
    if (error && capacity) error[0] = 0;
    if (!g || !out) return false;
    for (int i = 0; i < g->var_count; ++i) {
        bool invalid = !g->vars[i].name[0];
        for (int j = 0; j < i; ++j)
            if (!strcmp(g->vars[j].name, g->vars[i].name)) invalid = true;
        if (invalid) {
            if (error && capacity) snprintf(error, capacity, "Variable %d needs a unique, non-empty name", i+1);
            return false;
        }
    }
    for (int i = 0; i < g->node_count; ++i) {
        const ZGraphNode *node = &g->nodes[i];
        if (node->type == ZN_CALL_PARENT && !g->parent[0]) {
            if (problem_node) *problem_node = node->id;
            if (error && capacity) snprintf(error, capacity, "Node %d calls a parent but no parent graph is set", node->id);
            return false;
        }
    }
    ZGraph resolved;
    z_graph_init(&resolved, "");
    if (!z_graph_resolve(g, &resolved)) {
        z_graph_free(&resolved);
        if (error && capacity) snprintf(error, capacity, "Cannot resolve graph inheritance. Check parent paths, cycles and overrides.");
        return false;
    }
    // Revalidate existing links after changes to variable types.
    for (int i = 0; i < resolved.link_count; ++i) {
        const ZGraphLink *link = &resolved.links[i];
        ZGraphNode *a = z_graph_find_node(&resolved, link->from_node);
        ZGraphNode *b = z_graph_find_node(&resolved, link->to_node);
        if (!graph_link_valid(&resolved, a, link->from_pin, b, link->to_pin)) {
            if (problem_node && !g->parent[0]) *problem_node = link->to_node;
            if (error && capacity) snprintf(error, capacity, "Invalid pin connection from node %d to node %d", link->from_node, link->to_node);
            z_graph_free(&resolved);
            return false;
        }
    }
    z_graph_free(out);*out=resolved;return true;
}

char *z_graph_compile(const ZGraph *g, const char *ident, int *problem_node, char *error, size_t capacity) {
    if(problem_node)*problem_node=-1;
    if(error&&capacity)error[0]=0;
    if(!ident||!*ident)return NULL;
    ZGraph resolved;z_graph_init(&resolved,"");
    if(!z_graph_resolve_checked(g,&resolved,problem_node,error,capacity)){z_graph_free(&resolved);return NULL;}
    char *text = graph_to_c_flat(&resolved, ident);
    z_graph_free(&resolved);
    return text;
}

char *z_graph_to_c(const ZGraph *g, const char *ident) {
    return z_graph_compile(g, ident, NULL, NULL, 0);
}
