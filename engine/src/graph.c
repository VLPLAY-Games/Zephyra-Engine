#include "zephyra/graph.h"
#include "graph_validation.h"
#include "zephyra/function.h"
#include "zephyra/data_type.h"
#include "zephyra/platform.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>

#define E Z_PIN_EXEC
#define F Z_PIN_FLOAT
#define B Z_PIN_BOOL
#define I Z_PIN_INT

static const ZNodeDef g_defs[ZN_COUNT] = {
    [ZN_TYPED_ARRAY_GET]={"typed_array_get","Get Typed Array Element","Data",2,1,{{"Array",Z_PIN_ARRAY,0},{"Index",I,0}},{{"Value",F,0}},0},
    [ZN_TYPED_ARRAY_WITH]={"typed_array_with","With Typed Array Element","Data",3,1,{{"Array",Z_PIN_ARRAY,0},{"Index",I,0},{"Value",F,0}},{{"Array",Z_PIN_ARRAY,0}},0},
    [ZN_TYPED_ARRAY_LENGTH]={"typed_array_length","Typed Array Length","Data",1,1,{{"Array",Z_PIN_ARRAY,0}},{{"Length",I,0}},0},
    [ZN_REFERENCE_GET]={"reference_get","Get Reference Variable","Objects",1,1,{{"Actor",Z_PIN_ENTITY,-1}},{{"Value",F,0}},ZP_TEXT|ZP_TEXT2},
    [ZN_REFERENCE_SET]={"reference_set","Set Reference Variable","Objects",3,1,{{"",E,0},{"Actor",Z_PIN_ENTITY,-1},{"Value",F,0}},{{"",E,0}},ZP_TEXT|ZP_TEXT2},
    [ZN_ACTOR_REFERENCE]={"actor_reference","Find Actor Reference","Objects",2,1,{{"Index",F,0},{"By class",B,0}},{{"Actor",Z_PIN_ENTITY,-1}},ZP_TEXT},
    [ZN_CLASS_LITERAL]={"class_literal","Actor Class","Objects",0,1,{{0}},{{"Class",Z_PIN_ACTOR_CLASS,0}},ZP_PREFAB|ZP_TEXT},
    [ZN_CLASS_MATCH]={"class_match","Actor Matches Class","Objects",2,1,{{"Actor",Z_PIN_ENTITY,-1},{"Class",Z_PIN_ACTOR_CLASS,0}},{{"Matches",B,0}},0},
    [ZN_STRUCT_GET]={"struct_get","Get Struct Member","Data",1,1,{{"Struct",Z_PIN_STRUCT,0}},{{"Value",F,0}},ZP_TEXT},
    [ZN_STRUCT_WITH]={"struct_with","With Struct Member","Data",2,1,{{"Struct",Z_PIN_STRUCT,0},{"Value",F,0}},{{"Struct",Z_PIN_STRUCT,0}},ZP_TEXT},
    [ZN_ENUM_EQUAL]={"enum_equal","Enum Equal","Data",2,1,{{"A",Z_PIN_ENUM,0},{"B",Z_PIN_ENUM,0}},{{"Equal",B,0}},0},
    [ZN_OBJECT_VALID]={"object_valid","Is Actor Reference Valid","Objects",1,1,{{"Actor",Z_PIN_ENTITY,-1}},{{"Valid",B,0}},0},
    [ZN_WIDGET_VALID]={"widget_valid","Is Widget Reference Valid","UI",1,1,{{"Widget",Z_PIN_WIDGET,-1}},{{"Valid",B,0}},0},
    [ZN_ACTOR_IS_A]={"actor_is_a","Actor Is A","Objects",1,1,{{"Actor",Z_PIN_ENTITY,-1}},{{"Matches",B,0}},ZP_TEXT},
    [ZN_WIDGET_CREATE]={"widget_create","Create Widget","UI",2,2,{{"",E,0},{"Parent (-1 root)",Z_PIN_ENTITY,-1}},{{"",E,0},{"Widget",Z_PIN_WIDGET,-1}},ZP_PREFAB|ZP_TEXT},
    [ZN_WIDGET_ATTACH]={"widget_attach","Attach Widget","UI",3,1,{{"",E,0},{"Widget",Z_PIN_WIDGET,-1},{"Parent (-1 root)",Z_PIN_ENTITY,-1}},{{"",E,0}},0},
    [ZN_WIDGET_REMOVE]={"widget_remove","Remove Widget","UI",2,1,{{"",E,0},{"Widget",Z_PIN_WIDGET,-1}},{{"",E,0}},0},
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
    [ZN_CALL_FUNCTION]  = {"call_function", "Call Function", "Flow", 5, 3, {{"", E, 0},{"Input 1",F,0},{"Input 2",F,0},{"Input 3",F,0},{"Input 4",F,0}}, {{"", E, 0},{"Output 1",F,0},{"Output 2",F,0}}, ZP_TEXT},
    [ZN_PURE_CALL] = {"pure_call","Pure Function","Flow",4,2,{{"Input 1",F,0},{"Input 2",F,0},{"Input 3",F,0},{"Input 4",F,0}},{{"Output 1",F,0},{"Output 2",F,0}},ZP_TEXT},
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

/* Read declarations without resolving links. Loading an entire Actor graph to
 * infer a self-reference pin would recursively load that same graph. */
static bool reference_schema(const char *path,const char *name,ZValue *out,int depth) {
    if(depth>=16||!path||!*path)return false;
    char *text=z_read_file(path,NULL);if(!text)return false;
    char *body=strstr(text,"\nactorgraph\n");body=body?body+strlen("\nactorgraph\n"):text;
    ZGraphVar *vars=z_alloc(sizeof(ZGraphVar)*Z_GRAPH_MAX_VARS);int count=0;char parent[256]={0};bool found=false,header=false;char *save=NULL;
    for(char *line=strtok_r(body,"\r\n",&save);line;line=strtok_r(NULL,"\r\n",&save)) {
        if(!header){if(strcmp(line,"ZGRAPH 1")&&strcmp(line,"ZGRAPH 2"))break;header=true;continue;}
        if(!strncmp(line,"var ",4)&&count<Z_GRAPH_MAX_VARS){char *start=strchr(line,'"'),*end=start?strchr(start+1,'"'):NULL;if(start&&end&&(size_t)(end-start-1)<sizeof vars[count].name){memcpy(vars[count].name,start+1,(size_t)(end-start-1));count++;}}
        else if(!strncmp(line,"value ",6)){int i,used=0;if(sscanf(line+6,"%d %n",&i,&used)==1&&i>=0&&i<count)z_value_decode(&vars[i].value,line+6+used);}
        else if(!strncmp(line,"scope ",6)){int i,role;if(sscanf(line+6,"%d %d",&i,&role)==2&&i>=0&&i<count)vars[i].role=role;}
        else if(!strncmp(line,"parent ",7)){char *start=strchr(line,'"'),*end=start?strchr(start+1,'"'):NULL;if(start&&end&&(size_t)(end-start-1)<sizeof parent)memcpy(parent,start+1,(size_t)(end-start-1));}
    }
    for(int i=0;i<count;i++)if(!vars[i].role&&!strcmp(vars[i].name,name)){*out=vars[i].value;found=true;break;}
    z_free(vars);z_free(text);return found||(header&&parent[0]&&reference_schema(parent,name,out,depth+1));
}
static int parameters_path(const char *path,const char *name,int role,ZGraphVar *out,int capacity,int depth) {
    if(!path||!*path||depth>=16)return 0;
    char *text=z_read_file(path,NULL);if(!text)return 0;
    char *body=strstr(text,"\nactorgraph\n");body=body?body+strlen("\nactorgraph\n"):text;
    ZGraphVar *vars=z_alloc(sizeof(ZGraphVar)*Z_GRAPH_MAX_VARS);int count=0;char parent[256]={0};bool header=false;char *save=NULL;
    for(char *line=strtok_r(body,"\r\n",&save);line;line=strtok_r(NULL,"\r\n",&save)) {
        if(!header){if(strcmp(line,"ZGRAPH 1")&&strcmp(line,"ZGRAPH 2"))break;header=true;continue;}
        if(!strncmp(line,"var ",4)&&count<Z_GRAPH_MAX_VARS){char *a=strchr(line,'"'),*b=a?strchr(a+1,'"'):NULL;if(a&&b&&(size_t)(b-a-1)<32){memcpy(vars[count].name,a+1,(size_t)(b-a-1));count++;}}
        else if(!strncmp(line,"value ",6)){int i,used=0;if(sscanf(line+6,"%d %n",&i,&used)==1&&i>=0&&i<count)z_value_decode(&vars[i].value,line+6+used);}
        else if(!strncmp(line,"scope ",6)){int i,r;if(sscanf(line+6,"%d %d",&i,&r)==2&&i>=0&&i<count){vars[i].role=r;char *a=strchr(line,'"'),*b=a?strchr(a+1,'"'):NULL;if(a&&b&&(size_t)(b-a-1)<64)memcpy(vars[i].owner,a+1,(size_t)(b-a-1));}}
        else if(!strncmp(line,"parent ",7)){char *a=strchr(line,'"'),*b=a?strchr(a+1,'"'):NULL;if(a&&b&&(size_t)(b-a-1)<256)memcpy(parent,a+1,(size_t)(b-a-1));}
    }
    int result=parameters_path(parent,name,role,out,capacity,depth+1);
    for(int i=0;i<count;i++)if(vars[i].role==role&&!strcmp(vars[i].owner,name)) {int slot=-1;for(int j=0;j<result;j++)if(!strcmp(out[j].name,vars[i].name))slot=j;if(slot>=0)out[slot]=vars[i];else if(result<capacity)out[result++]=vars[i];}
    z_free(vars);z_free(text);return result;
}
int z_graph_parameters(const ZGraph *g,const char *name,int role,ZGraphVar *out,int capacity) {
    if(!g||!name||!out||capacity<1)return 0;
    int count=parameters_path(g->parent,name,role,out,capacity,0);
    for(int i=0;i<g->var_count;i++)if(g->vars[i].role==role&&!strcmp(g->vars[i].owner,name)){int slot=-1;for(int j=0;j<count;j++)if(!strcmp(out[j].name,g->vars[i].name))slot=j;if(slot>=0)out[slot]=g->vars[i];else if(count<capacity)out[count++]=g->vars[i];}
    return count;
}
int z_graph_pin_count(const ZGraph *g,const ZGraphNode *n,bool output) {
    if(!n)return 0;
    if(n->type!=ZN_CALL_FUNCTION&&n->type!=ZN_PURE_CALL)return output?z_node_def(n->type)->n_out:z_node_def(n->type)->n_in;
    ZGraphVar *parameters=z_alloc(sizeof(ZGraphVar)*4);int count=z_graph_parameters(g,n->text,output?Z_VAR_OUTPUT:Z_VAR_INPUT,parameters,output?2:4);z_free(parameters);return count+(n->type==ZN_CALL_FUNCTION?1:0);
}
const char *z_graph_pin_name(const ZGraph *g,const ZGraphNode *n,bool output,int pin) {
    if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL){int index=pin-(n->type==ZN_CALL_FUNCTION?1:0);if(index>=0){ZGraphVar *parameters=z_alloc(sizeof(ZGraphVar)*4);int count=z_graph_parameters(g,n->text,output?Z_VAR_OUTPUT:Z_VAR_INPUT,parameters,4);static _Thread_local char names[8][32];static _Thread_local unsigned slot;char *name=names[slot++%8];name[0]=0;if(index<count)snprintf(name,32,"%s",parameters[index].name);z_free(parameters);return name;}}
    return output?z_node_def(n->type)->out[pin].name:z_node_def(n->type)->in[pin].name;
}
int z_graph_parameter_pin(const ZGraph *g,const ZGraphNode *n,bool output,const char *name) {
    if(!n||!name||!*name||(n->type!=ZN_CALL_FUNCTION&&n->type!=ZN_PURE_CALL))return -1;
    ZGraphVar *parameters=z_alloc(sizeof(ZGraphVar)*4);int count=z_graph_parameters(g,n->text,output?Z_VAR_OUTPUT:Z_VAR_INPUT,parameters,4),pin=-1;
    for(int i=0;i<count;i++)if(!strcmp(parameters[i].name,name))pin=i+(n->type==ZN_CALL_FUNCTION?1:0);
    z_free(parameters);return pin;
}
void z_graph_rebind_parameters(ZGraph *g,const ZGraph *before) {
    for(int i=g->link_count-1;i>=0;i--){ZGraphLink *link=&g->links[i];bool remove=false;
        for(int side=0;side<2;side++){int *pin=side?&link->to_pin:&link->from_pin;char *binding=side?link->to_parameter:link->from_parameter;ZGraphNode *node=z_graph_find_node(g,side?link->to_node:link->from_node);
            if(!node||(node->type!=ZN_CALL_FUNCTION&&node->type!=ZN_PURE_CALL)||*pin<(node->type==ZN_CALL_FUNCTION?1:0))continue;
            const char *oldname=*binding?binding:z_graph_pin_name(before,node,!side,*pin);char name[32];snprintf(name,sizeof name,"%s",oldname);
            for(int v=0;v<before->var_count&&v<g->var_count;v++)if(before->vars[v].role==(side?Z_VAR_INPUT:Z_VAR_OUTPUT)&&!strcmp(before->vars[v].owner,node->text)&&!strcmp(before->vars[v].name,name)&&g->vars[v].role==before->vars[v].role&&!strcmp(g->vars[v].owner,node->text))snprintf(name,sizeof name,"%s",g->vars[v].name);
            int updated=z_graph_parameter_pin(g,node,!side,name);if(updated<0){remove=true;break;}*pin=updated;snprintf(binding,32,"%s",name);
        }
        if(remove)z_graph_remove_link_at(g,i);
    }
}
static const ZPinType value_pins[]={Z_PIN_FLOAT,Z_PIN_INT,Z_PIN_BOOL,Z_PIN_CHAR,Z_PIN_STRING,Z_PIN_ENTITY,Z_PIN_VEC3,Z_PIN_ARRAY,Z_PIN_DOUBLE,Z_PIN_INT64,Z_PIN_ACTOR_CLASS,Z_PIN_WIDGET,Z_PIN_STRUCT,Z_PIN_ENUM};
static const ZValue *node_value_schema(const ZGraph *g,const ZGraphNode *n,int pin,int depth) {
    if(!n||depth>32)return NULL;
    if(n->type==ZN_GET_VAR&&n->ivalue>=0&&n->ivalue<g->var_count)return &g->vars[n->ivalue].value;
    if(n->type==ZN_REFERENCE_GET) {
        if(!strcmp(n->text2,g->path))for(int i=0;i<g->var_count;i++)if(!g->vars[i].role&&!strcmp(g->vars[i].name,n->text))return &g->vars[i].value;
        static _Thread_local ZValue value;if(reference_schema(n->text2,n->text,&value,0))return &value;
    }

    if(n->type==ZN_STRUCT_GET||n->type==ZN_TYPED_ARRAY_GET) {
        const ZGraphLink *l=z_graph_link_into(g,n->id,0);const ZValue *source=l?node_value_schema(g,z_graph_find_node(g,l->from_node),l->from_pin,depth+1):NULL;
        static _Thread_local ZValue fields[33];ZValue *field=&fields[depth];
        if(source&&n->type==ZN_STRUCT_GET){ZDataType *type=z_alloc(sizeof *type);bool found=false;if(z_data_type_load(type,source->schema))for(int i=0;i<type->count;i++)if((n->ivalue>0&&(uint32_t)n->ivalue==type->members[i].id)||(!n->ivalue&&!strcmp(n->text,type->members[i].name))){*field=type->members[i].value;found=true;break;}z_free(type);if(found)return field;}
        if(source&&source->type==Z_VALUE_ARRAY&&n->type==ZN_TYPED_ARRAY_GET){memset(field,0,sizeof *field);field->type=source->element_type;snprintf(field->schema,sizeof field->schema,"%s",source->schema);snprintf(field->identity,sizeof field->identity,"%s",source->identity);return field;}
    }
    if(n->type==ZN_STRUCT_WITH||n->type==ZN_TYPED_ARRAY_WITH){const ZGraphLink *l=z_graph_link_into(g,n->id,0);return l?node_value_schema(g,z_graph_find_node(g,l->from_node),l->from_pin,depth+1):NULL;}
 if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL) {
        int output=pin-(n->type==ZN_CALL_FUNCTION?1:0);
        static _Thread_local ZGraphVar results[4];int count=z_graph_parameters(g,n->text,Z_VAR_OUTPUT,results,4);if(output>=0&&output<count)return &results[output].value;
    }
    return NULL;
}
bool z_graph_value_schema(const ZGraph *g,const ZGraphNode *n,int pin,ZValue *out){const ZValue *v=node_value_schema(g,n,pin,0);if(!v||!out)return false;*out=*v;return true;}
ZPinType z_graph_pin_type(const ZGraph*g,const ZGraphNode*n,bool output,int pin){
 const ZNodeDef*d=z_node_def(n->type);ZPinType t=output?d->out[pin].type:d->in[pin].type;
 if((n->type==ZN_REFERENCE_GET&&output)||(n->type==ZN_REFERENCE_SET&&!output&&pin==2)) {
    ZValue value;bool found=false;
    if(n->text2[0]&&!strcmp(n->text2,g->path))for(int i=0;i<g->var_count;i++)if(!g->vars[i].role&&!strcmp(g->vars[i].name,n->text)){value=g->vars[i].value;found=true;break;}
    if(!found)found=reference_schema(n->text2,n->text,&value,0);
    if(found&&z_value_valid(&value))t=value_pins[value.type];
 }
 if((n->type==ZN_TYPED_ARRAY_GET&&output)||(n->type==ZN_TYPED_ARRAY_WITH&&!output&&pin==2)) {
    const ZGraphLink *l=z_graph_link_into(g,n->id,0);const ZValue *v=l?node_value_schema(g,z_graph_find_node(g,l->from_node),l->from_pin,0):NULL;
    if(v&&v->type==Z_VALUE_ARRAY)t=value_pins[v->element_type];
 }
 if((n->type==ZN_STRUCT_GET&&output)||(n->type==ZN_STRUCT_WITH&&!output&&pin==1)) {
    const ZGraphLink *l=z_graph_link_into(g,n->id,0);
    const ZValue *v=l?node_value_schema(g,z_graph_find_node(g,l->from_node),l->from_pin,0):NULL;
    if(v&&v->type==Z_VALUE_STRUCT) {ZDataType *type=z_alloc(sizeof *type);
        if(z_data_type_load(type,v->schema)){for(int i=0;i<type->count;i++)if((n->ivalue>0&&(uint32_t)n->ivalue==type->members[i].id)||(!n->ivalue&&!strcmp(type->members[i].name,n->text)))t=value_pins[type->members[i].value.type];}
        z_free(type);}
 }

 if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL) {
    int index=pin-(n->type==ZN_CALL_FUNCTION?1:0);if(index>=0){ZGraphVar *parameters=z_alloc(sizeof(ZGraphVar)*4);int count=z_graph_parameters(g,n->text,output?Z_VAR_OUTPUT:Z_VAR_INPUT,parameters,4);if(index<count)t=value_pins[parameters[index].value.type];z_free(parameters);}
 }

 if(((n->type==ZN_GET_VAR&&output&&pin==0)||(n->type==ZN_SET_VAR&&!output&&pin==1))&&n->ivalue>=0&&n->ivalue<g->var_count){static const ZPinType types[]={Z_PIN_FLOAT,Z_PIN_INT,Z_PIN_BOOL,Z_PIN_CHAR,Z_PIN_STRING,Z_PIN_ENTITY,Z_PIN_VEC3,Z_PIN_ARRAY,Z_PIN_DOUBLE,Z_PIN_INT64,Z_PIN_ACTOR_CLASS,Z_PIN_WIDGET,Z_PIN_STRUCT,Z_PIN_ENUM};int type=g->vars[n->ivalue].value.type;if(type>=0&&type<Z_VALUE_TYPE_COUNT)t=types[type];}return t;
}
static bool graph_link_valid(const ZGraph *g, const ZGraphNode *a, int fp, const ZGraphNode *b, int tp) {
    if (!a || !b || a->id == b->id) return false;
    const ZNodeDef *da = z_node_def(a->type), *db = z_node_def(b->type);
    if (fp < 0 || fp >= z_graph_pin_count(g,a,true) || tp < 0 || tp >= z_graph_pin_count(g,b,false)) return false;
    bool ea = da->out[fp].type == Z_PIN_EXEC, eb = db->in[tp].type == Z_PIN_EXEC;
    if (ea != eb) return false;
    ZPinType at=z_graph_pin_type(g,a,true,fp),bt=z_graph_pin_type(g,b,false,tp);
    if(at==Z_PIN_WIDGET&&bt==Z_PIN_ENTITY)return true;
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
    ZGraphLink link={.from_node=fn,.from_pin=fp,.to_node=tn,.to_pin=tp};
    if((a->type==ZN_CALL_FUNCTION&&fp>0)||a->type==ZN_PURE_CALL)snprintf(link.from_parameter,32,"%s",z_graph_pin_name(g,a,true,fp));
    if((b->type==ZN_CALL_FUNCTION&&tp>0)||b->type==ZN_PURE_CALL)snprintf(link.to_parameter,32,"%s",z_graph_pin_name(g,b,false,tp));
    g->links[g->link_count++]=link;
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
    if(!g||!path||g->var_count<0||g->var_count>Z_GRAPH_MAX_VARS)return false;
    for(int i=0;i<g->var_count;i++)if(!memchr(g->vars[i].name,0,sizeof g->vars[i].name)||!memchr(g->vars[i].owner,0,sizeof g->vars[i].owner)||strpbrk(g->vars[i].name,"\"\\\r\n")||strpbrk(g->vars[i].owner,"\"\\\r\n"))return false;
    for(int i=0;i<g->var_count;i++){char encoded[5000];ZValue value=g->vars[i].value;if(value.type==Z_VALUE_FLOAT)value.number[0]=g->vars[i].def;
        if(!z_value_encode(&value,encoded,sizeof encoded)){Z_ERROR("Cannot save variable %s: complete its type/default; runtime references cannot be persisted",g->vars[i].name);return false;}}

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
    bool rich=false;for(int i=0;i<g->var_count;i++)if(g->vars[i].role||g->vars[i].value.type>=Z_VALUE_ACTOR_CLASS||g->vars[i].value.element_type>=Z_VALUE_ACTOR_CLASS||g->vars[i].value.schema[0]||g->vars[i].value.identity[0])rich=true;
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type>=ZN_ACTOR_REFERENCE||(g->nodes[i].type==ZN_FUNCTION&&g->nodes[i].ivalue2))rich=true;
    fprintf(f, "ZGRAPH %d\nname \"%s\"\n", rich?2:1,g->name);
    if(g->parent[0])fprintf(f,"parent \"%s\"\n",g->parent);
    for (int i = 0; i < g->var_count; i++) fprintf(f, "var \"%s\" %.9g\n", g->vars[i].name, g->vars[i].def);
    for(int i=0;i<g->var_count;i++)if(g->vars[i].role)fprintf(f,"scope %d %d \"%s\"\n",i,g->vars[i].role,g->vars[i].owner);
    for(int i=0;i<g->var_count;i++) { char encoded[5000]; ZValue v=g->vars[i].value;if(v.type==Z_VALUE_FLOAT)v.number[0]=g->vars[i].def;if(z_value_encode(&v,encoded,sizeof encoded))fprintf(f,"value %d %s\n",i,encoded); }
    for (int i = 0; i < g->node_count; i++) {
        const ZGraphNode *n = &g->nodes[i];
        fprintf(f, "node %d %s %g %g %d %d %g %g %g %g %g \"%s\" \"%s\"\n", n->id, z_node_def(n->type)->key, n->x, n->y, n->ivalue,
                n->ivalue2, n->defaults[0], n->defaults[1], n->defaults[2], n->defaults[3], n->defaults[4], clean(n->text, a), clean(n->text2, b));
    }
    for (int i = 0; i < g->link_count; i++)
        fprintf(f, "link %d %d %d %d\n", g->links[i].from_node, g->links[i].from_pin, g->links[i].to_node, g->links[i].to_pin);
    for(int i=0;i<g->link_count;i++){const ZGraphLink *l=&g->links[i];if(l->from_parameter[0]||l->to_parameter[0])fprintf(f,"bind %d %d %d %d \"%s\" \"%s\"\n",l->from_node,l->from_pin,l->to_node,l->to_pin,l->from_parameter,l->to_parameter);}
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
    bool header = false,rich_header=false;
    char *save = NULL;
    for (char *line = strtok_r(graph_text, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        if (!header) {
            if (strcmp(line, "ZGRAPH 1") != 0 && strcmp(line,"ZGRAPH 2")!=0) { Z_ERROR("'%s' is not a Zephyra graph", path); z_free(text); z_graph_free(&fresh); return false; }
            rich_header=!strcmp(line,"ZGRAPH 2");header = true;
        } else if (strncmp(line, "parent ", 7) == 0) {
            quoted(line,fresh.parent,sizeof fresh.parent);
        } else if (strncmp(line, "name ", 5) == 0) {
            quoted(line, fresh.name, sizeof fresh.name);
        } else if (strncmp(line, "var ", 4) == 0) {
            char nm[32]; float def = 0;
            if (quoted(line, nm, sizeof nm)) { sscanf(strrchr(line, '"') + 1, "%f", &def); z_graph_add_var(&fresh, nm, def); }
        } else if(strncmp(line,"scope ",6)==0) {
            int index,role;if(sscanf(line+6,"%d %d",&index,&role)!=2||index<0||index>=fresh.var_count||role<1||role>Z_VAR_LOCAL||!quoted(line,fresh.vars[index].owner,sizeof fresh.vars[index].owner)){z_graph_free(&fresh);z_free(text);return false;}fresh.vars[index].role=role;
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
            if (sscanf(line + 5, "%d %d %d %d", &a, &b, &c, &d) == 4) {
                if(!rich_header)z_graph_connect(&fresh,a,b,c,d);
                else {if(fresh.link_count>=8192){z_graph_free(&fresh);z_free(text);return false;}if(fresh.link_count==fresh.link_cap){fresh.link_cap=fresh.link_cap?fresh.link_cap*2:32;fresh.links=z_realloc(fresh.links,sizeof(ZGraphLink)*(size_t)fresh.link_cap);}ZGraphLink link={.from_node=a,.from_pin=b,.to_node=c,.to_pin=d};fresh.links[fresh.link_count++]=link;}
            }
        } else if(!strncmp(line,"bind ",5)&&rich_header) {
            int a,b,c,d;char from[32]={0},to[32]={0};if(sscanf(line+5,"%d %d %d %d",&a,&b,&c,&d)!=4||!quoted_n(line,0,from,sizeof from)||!quoted_n(line,1,to,sizeof to)){z_graph_free(&fresh);z_free(text);return false;}
            for(int i=0;i<fresh.link_count;i++)if(fresh.links[i].from_node==a&&fresh.links[i].from_pin==b&&fresh.links[i].to_node==c&&fresh.links[i].to_pin==d){strcpy(fresh.links[i].from_parameter,from);strcpy(fresh.links[i].to_parameter,to);break;}

        }
    }
    if(rich_header)for(int i=0;i<fresh.link_count;i++){ZGraphLink *l=&fresh.links[i];if(l->from_parameter[0]){int pin=z_graph_parameter_pin(&fresh,z_graph_find_node(&fresh,l->from_node),true,l->from_parameter);if(pin>=0)l->from_pin=pin;}if(l->to_parameter[0]){int pin=z_graph_parameter_pin(&fresh,z_graph_find_node(&fresh,l->to_node),false,l->to_parameter);if(pin>=0)l->to_pin=pin;}}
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
    size_t n=strlen(s),at=0;char *out=z_alloc(n*4+3);out[at++]='"';
    for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)s[i];if(c=='"'||c=='\\'){out[at++]='\\';out[at++]=(char)c;}
        else if(c<32||c==127){snprintf(out+at,5,"\\%03o",c);at+=4;}else out[at++]=(char)c;}
    out[at++]='"';out[at]=0;return out;
}
static const ZGraphNode *find_function(const ZGraph*,const char*);

#ifdef _MSC_VER
static __declspec(thread) const char *g_ident;
#else
static _Thread_local const char *g_ident;
#endif
static char *expr_out(const ZGraph *g, const ZGraphNode *n, int pin, int depth);

static char *expr_in(const ZGraph *g, const ZGraphNode *n, int pin, int depth) {
    const ZGraphLink *l = z_graph_link_into(g, n->id, pin);
    if (l && depth < 48) {
        const ZGraphNode *src = z_graph_find_node(g, l->from_node);
        if (src) return expr_out(g, src, l->from_pin, depth + 1);
    }
    if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL){ZPinType type=z_graph_pin_type(g,n,false,pin);if(type==Z_PIN_ENTITY||type==Z_PIN_WIDGET||type==Z_PIN_STRING||type==Z_PIN_ARRAY||type==Z_PIN_VEC3||type==Z_PIN_DOUBLE||type==Z_PIN_INT64||type==Z_PIN_ACTOR_CLASS||type==Z_PIN_STRUCT||type==Z_PIN_ENUM)return lit(Z_FUNCTION_DEFAULT_WIRE);}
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
    case ZN_OBJECT_VALID:case ZN_WIDGET_VALID:{char *a=expr_in(g,n,0,depth);r=dupf("z_sapi_object_valid(c,%s,%s)",a,n->type==ZN_WIDGET_VALID?"true":"false");z_free(a);break;}
    case ZN_ACTOR_IS_A:{char *a=expr_in(g,n,0,depth),*t=cstr(n->text);r=dupf("z_sapi_actor_is_a(c,%s,%s)",a,t);z_free(a);z_free(t);break;}
    case ZN_TYPED_ARRAY_GET:case ZN_TYPED_ARRAY_WITH:case ZN_TYPED_ARRAY_LENGTH:{char *a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth),*v=expr_in(g,n,2,depth);
        r=n->type==ZN_TYPED_ARRAY_GET?dupf("z_sapi_typed_array_get(c,%s,%s)",a,b):n->type==ZN_TYPED_ARRAY_WITH?dupf("z_sapi_typed_array_with(c,%s,%s,%s)",a,b,v):dupf("z_sapi_typed_array_length(c,%s)",a);z_free(a);z_free(b);z_free(v);break;}
    case ZN_REFERENCE_GET:{char *a=expr_in(g,n,0,depth),*t=cstr(n->text);r=dupf("z_sapi_reference_get(c,%s,%s)",a,t);z_free(a);z_free(t);break;}
    case ZN_ACTOR_REFERENCE:{char *a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth),*t=cstr(n->text);r=dupf("z_sapi_actor_find(c,%s,%s,%s)",t,a,b);z_free(a);z_free(b);z_free(t);break;}
    case ZN_CLASS_LITERAL:{char *t=cstr(n->text);r=dupf("z_sapi_class_literal(c,%s)",t);z_free(t);break;}
    case ZN_CLASS_MATCH:{char *a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth);r=dupf("z_sapi_class_match(c,%s,%s)",a,b);z_free(a);z_free(b);break;}
    case ZN_STRUCT_GET:case ZN_STRUCT_WITH:{char *a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth),*field=NULL;char stable_field[32];snprintf(stable_field,sizeof stable_field,"#%d",n->ivalue);field=cstr(n->ivalue>0?stable_field:n->text);r=n->type==ZN_STRUCT_GET?dupf("z_sapi_struct_get(c,%s,%s)",a,field):dupf("z_sapi_struct_with(c,%s,%s,%s)",a,field,b);z_free(a);z_free(b);z_free(field);break;}
    case ZN_ENUM_EQUAL:{char *a=expr_in(g,n,0,depth),*b=expr_in(g,n,1,depth);r=dupf("z_sapi_enum_equal(c,%s,%s)",a,b);z_free(a);z_free(b);break;}
    case ZN_PURE_CALL:{const ZGraphNode *fn=find_function(g,n->text);if(!fn){r=lit(0);break;}
        char *a[4];for(int i=0;i<4;i++)a[i]=expr_in(g,n,i,depth);
        r=dupf("zg_%s_fn_%d(c,%s,%s,%s,%s).value[%d]",g_ident,fn->id,a[0],a[1],a[2],a[3],pin);
        for(int i=0;i<4;i++)z_free(a[i]);
        break;}
    case ZN_CALL_FUNCTION:r=dupf("function_%d.value[%d]",n->id,pin-1);break;
    case ZN_WIDGET_CREATE:r=dupf("widget_%d",n->id);break;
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
    if (depth > Z_GRAPH_MAX_NODES) { sb_add(sb, "%*s/* exec chain too deep or cyclic */\n", ind, ""); return; }
    sb_add(sb,"%*sif(!z_function_step(c))return;\n",ind,"");
    switch (n->type) {
    case ZN_REFERENCE_SET:{char *a=expr_in(g,n,1,depth),*b=expr_in(g,n,2,depth),*t=cstr(n->text);sb_add(sb,"%*sz_sapi_reference_set(c,%s,%s,%s);\n",ind,"",a,t,b);z_free(a);z_free(b);z_free(t);break;}
    case ZN_WIDGET_CREATE:{char *t=cstr(n->text),*a=expr_in(g,n,1,depth);sb_add(sb,"%*swidget_%d=z_sapi_widget_create(c,%s,%s);\n",ind,"",n->id,t,a);z_free(t);z_free(a);break;}
    case ZN_WIDGET_ATTACH:emit_call(g,sb,n,"widget_attach",2,ind,depth);break;
    case ZN_WIDGET_REMOVE:emit_call(g,sb,n,"widget_remove",1,ind,depth);break;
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
        sb_add(sb, "%*sfor (int loop_%d = 0, loop_%d_n = z_sapi_repeat_count(%s); loop_%d < loop_%d_n && loop_%d < 100000; loop_%d++) {\n", ind, "", n->id, n->id, count,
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
        const ZGraphNode *fn=find_function(g,n->text);
        if(fn){char *a[4];for(int i=0;i<4;i++)a[i]=expr_in(g,n,i+1,depth);
        sb_add(sb,"%*sfunction_%d=zg_%s_fn_%d(c,%s,%s,%s,%s);\n",ind,"",n->id,g_ident,fn->id,a[0],a[1],a[2],a[3]);for(int i=0;i<4;i++)z_free(a[i]);}break;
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

static void emit_widget_locals(const ZGraph *g,SB *sb) {
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_CALL_FUNCTION)
        sb_add(sb,"    ZFunctionResult function_%d={{0,0},false}; (void)function_%d;\n",g->nodes[i].id,g->nodes[i].id);
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_WIDGET_CREATE)
        sb_add(sb,"    float widget_%d=-1; (void)widget_%d;\n",g->nodes[i].id,g->nodes[i].id);
}

static void emit_event_fn(const ZGraph *g, SB *sb, const char *ident, const char *fn, ZNodeType type, bool has_key) {
    int count = 0;
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].type == type && z_graph_link_from(g, g->nodes[i].id, 0)) count++;
    if (!count) return;
    sb_add(sb, "static void zg_%s_%s(ZGraphCtx *c%s) {\n    (void)c;\n", ident, fn, has_key ? ", int key" : "");
    sb_add(sb,"    z_function_budget_reset(c);\n");
    emit_widget_locals(g,sb);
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
    sb_add(&sb, "#include \"zephyra/function.h\"\n\n");
    g_ident = ident;
    for (int i = 0; i < g->node_count; i++)
        if (g->nodes[i].type == ZN_FUNCTION) sb_add(&sb, "static ZFunctionResult zg_%s_fn_%d(ZGraphCtx *c,float,float,float,float);\n", ident, g->nodes[i].id);
    sb_add(&sb, "static void zg_%s_init(ZScript *s) {\n    (void)s;\n", ident);
    for (int i = 0; i < g->var_count && i < Z_GRAPH_MAX_VARS; i++) {
        char *v = lit(g->vars[i].def);
        sb_add(&sb, "    s->vars[%d] = %s;   /* %s */\n", i, v, g->vars[i].name);
        char encoded[5000];ZValue value=g->vars[i].value;if(value.type==Z_VALUE_FLOAT)value.number[0]=g->vars[i].def;
        if(z_value_encode(&value,encoded,sizeof encoded)){char *name=cstr(g->vars[i].role?"":g->vars[i].name),*data=cstr(encoded);sb_add(&sb,"    z_script_value_init(s, %d, %s, %s);\n",i,name,data);z_free(name);z_free(data);}
        z_free(v);
    }
    sb_add(&sb, "}\n\n");
    for (int i = 0; i < g->node_count; i++) {   /* user functions: guarded against runaway recursion */
        const ZGraphNode *fn = &g->nodes[i];
        if (fn->type != ZN_FUNCTION) continue;
        sb_add(&sb, "static void zg_%s_fn_%d_body(ZGraphCtx *c) {\n    (void)c;\n", ident, fn->id);
        emit_widget_locals(g,&sb);
        const ZGraphLink *l = z_graph_link_from(g, fn->id, 0);
        if (l) emit_chain(g, &sb, l->to_node, 4, 0);
        sb_add(&sb,"}\n\nstatic ZFunctionResult zg_%s_fn_%d(ZGraphCtx *c,float a0,float a1,float a2,float a3) {\n",ident,fn->id);
        sb_add(&sb,"    ZFunctionResult failed={{0,0},false};\n    ZGraphVar *vars=z_alloc(sizeof(ZGraphVar)*%d);\n",g->var_count?g->var_count:1);
        for(int j=0;j<g->var_count;j++)if(g->vars[j].role&&!strcmp(g->vars[j].owner,fn->text[0]=='@'&&strrchr(fn->text,'/')?strrchr(fn->text,'/')+1:fn->text)) {
            char encoded[5000];z_value_encode(&g->vars[j].value,encoded,sizeof encoded);char *data=cstr(encoded),*owner=cstr(fn->text);
            sb_add(&sb,"    vars[%d].role=%d; strcpy(vars[%d].owner,%s); z_value_decode(&vars[%d].value,%s);\n",j,g->vars[j].role,j,owner,j,data);z_free(data);z_free(owner);
        }
        char *name=cstr(fn->text);
        sb_add(&sb,"    float args[4]={a0,a1,a2,a3};\n    ZFunctionFrame *frame=z_function_enter(c,vars,%d,%s,args);z_free(vars);\n    if(!frame)return failed;\n    zg_%s_fn_%d_body(c);\n    return z_function_leave(c,frame);\n}\n\n",g->var_count,name,ident,fn->id);z_free(name);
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
            emit_widget_locals(g,&sb);
            for (int k = 0; k < g->node_count; k++)
                if (g->nodes[k].type == ZN_REPEAT) sb_add(&sb, "    int loop_%d = 0; (void)loop_%d;   /* loop indices do not survive a delay */\n", g->nodes[k].id, g->nodes[k].id);
            const ZGraphLink *l = z_graph_link_from(g, dn->id, 0);
            if (l) emit_chain(g, &sb, l->to_node, 4, 0);
            sb_add(&sb, "}\n\n");
        }
        sb_add(&sb, "static void zg_%s_on_timer(ZGraphCtx *c, int id) {\n    z_function_budget_reset(c);\n    (void)c;\n    switch (id) {\n", ident);
        for (int i = 0; i < g->node_count; i++)
            if (g->nodes[i].type == ZN_DELAY) sb_add(&sb, "    case %d: zg_%s_delay_%d(c); break;\n", g->nodes[i].id, ident, g->nodes[i].id);
        sb_add(&sb, "    default: break;\n    }\n}\n\n");
    }
    static const struct { const char *fn; ZNodeType t; } evs[] = {
        {"on_start", ZN_ON_START}, {"on_update", ZN_ON_UPDATE}, {"on_collision_enter", ZN_ON_COLLISION_ENTER},
        {"on_collision_exit", ZN_ON_COLLISION_EXIT}, {"on_trigger_enter", ZN_ON_TRIGGER_ENTER}, {"on_key_pressed", ZN_ON_KEY_PRESSED},
        {"on_ui_click", ZN_ON_UI_CLICK}};
    sb_add(&sb,"static void zg_%s_on_named(ZGraphCtx *c,const char *name){\n    z_function_budget_reset(c);\n    (void)c;(void)name;\n",ident);
    for(int i=0;i<g->node_count;i++)if(g->nodes[i].type==ZN_FUNCTION&&g->nodes[i].text[0]!='@'){
        char *name=cstr(g->nodes[i].text);sb_add(&sb,"    if(!strcmp(name,%s))zg_%s_fn_%d(c,0,0,0,0);\n",name,ident,g->nodes[i].id);z_free(name);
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

static bool scope_visit(const ZGraph *g,const ZGraphNode *n,const char *owner,bool pure,bool *seen,int depth,int *problem,char *error,size_t cap) {
    if(!n||depth>512)return false;
    int index=(int)(n-g->nodes);if(seen[index])return true;seen[index]=true;
    bool bad=*owner&&n->type==ZN_DELAY;
    if(n->type==ZN_GET_VAR||n->type==ZN_SET_VAR) {
        if(n->ivalue<0||n->ivalue>=g->var_count)bad=true;
        else {const ZGraphVar *v=&g->vars[n->ivalue];if(v->role&&strcmp(v->owner,owner))bad=true;
            if(pure&&n->type==ZN_SET_VAR&&!v->role)bad=true;}
    }
    if(pure) {
        if(n->type==ZN_RANDOM)bad=true;
        const ZNodeDef *d=z_node_def(n->type);
        if(d->n_in&&d->in[0].type==Z_PIN_EXEC&&n->type!=ZN_SET_VAR&&n->type!=ZN_BRANCH&&n->type!=ZN_SEQUENCE&&n->type!=ZN_REPEAT&&n->type!=ZN_CALL_FUNCTION)bad=true;
    }
    if(bad){if(problem)*problem=n->id;if(error&&cap)snprintf(error,cap,"Node %d violates function scope or purity in %s",n->id,*owner?owner:"event");return false;}
    for(int i=0;i<g->link_count;i++) {
        const ZGraphLink *l=&g->links[i];
        if(l->to_node==n->id&&z_node_def(n->type)->in[l->to_pin].type!=Z_PIN_EXEC) {
            if(!scope_visit(g,z_graph_find_node(g,l->from_node),owner,pure,seen,depth+1,problem,error,cap))return false;
        }
        if(l->from_node==n->id&&z_node_def(n->type)->out[l->from_pin].type==Z_PIN_EXEC) {
            if(!scope_visit(g,z_graph_find_node(g,l->to_node),owner,pure,seen,depth+1,problem,error,cap))return false;
        }
    }
    return true;
}

static bool exec_cycle_free(const ZGraph *g,int index,unsigned char *state) {
    if(state[index]==1)return false;
    if(state[index]==2)return true;
    state[index]=1;
    const ZGraphNode *n=&g->nodes[index];const ZNodeDef *d=z_node_def(n->type);
    if(n->type!=ZN_DELAY)for(int i=0;i<g->link_count;i++)if(g->links[i].from_node==n->id&&d->out[g->links[i].from_pin].type==Z_PIN_EXEC) {
        ZGraphNode *next=z_graph_find_node(g,g->links[i].to_node);if(next&&!exec_cycle_free(g,(int)(next-g->nodes),state))return false;
    }
    state[index]=2;return true;
}
static int expression_cost(const ZGraph *g,int index,unsigned char *state,int *costs,int depth) {
    if(depth>40||state[index]==1)return -1;
    if(state[index]==2)return costs[index];
    state[index]=1;
    const ZGraphNode *n=&g->nodes[index];const ZNodeDef *d=z_node_def(n->type);int cost=1;
    if(!(d->n_in&&d->in[0].type==Z_PIN_EXEC))for(int i=0;i<g->link_count;i++)if(g->links[i].to_node==n->id&&d->in[g->links[i].to_pin].type!=Z_PIN_EXEC) {
        ZGraphNode *from=z_graph_find_node(g,g->links[i].from_node);if(!from)return -1;int child=expression_cost(g,(int)(from-g->nodes),state,costs,depth+1);if(child<0||cost+child>4096)return -1;cost+=child;
    }
    state[index]=2;costs[index]=cost;return cost;
}

bool z_graph_resolve_checked(const ZGraph *g,ZGraph *out,int *problem_node,char *error,size_t capacity) {
    if (problem_node) *problem_node = -1;
    if (error && capacity) error[0] = 0;
    if (!g || !out || g->var_count<0 || g->var_count>Z_GRAPH_MAX_VARS || g->node_count<0 || g->node_count>Z_GRAPH_MAX_NODES || g->node_count>g->node_cap || g->link_count<0 || g->link_count>g->link_cap || (g->node_count&&!g->nodes) || (g->link_count&&!g->links)) return false;
    for (int i = 0; i < g->var_count; ++i) {
        char encoded[5000];
        bool invalid = !memchr(g->vars[i].name,0,sizeof g->vars[i].name) || !memchr(g->vars[i].owner,0,sizeof g->vars[i].owner) || strpbrk(g->vars[i].name,"\"\\\n\r") || strpbrk(g->vars[i].owner,"\"\\\n\r") || !g->vars[i].name[0] || !isfinite(g->vars[i].def) || !z_value_encode(&g->vars[i].value,encoded,sizeof encoded) || g->vars[i].role<0 || g->vars[i].role>Z_VAR_LOCAL;
        for (int j = 0; j < i; ++j)
            if (!strcmp(g->vars[j].name, g->vars[i].name) && !strcmp(g->vars[j].owner,g->vars[i].owner)) invalid = true;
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
    for(int i=0;i<g->link_count;i++){const ZGraphLink *l=&g->links[i];if(!memchr(l->from_parameter,0,32)||!memchr(l->to_parameter,0,32)||(l->from_parameter[0]&&z_graph_parameter_pin(g,z_graph_find_node(g,l->from_node),true,l->from_parameter)<0)||(l->to_parameter[0]&&z_graph_parameter_pin(g,z_graph_find_node(g,l->to_node),false,l->to_parameter)<0)){if(error&&capacity)snprintf(error,capacity,"Function parameter was renamed/removed. Reconnect node %d.",l->to_node);if(problem_node)*problem_node=l->to_node;return false;}}
    ZGraph resolved;
    z_graph_init(&resolved, "");
    if (!z_graph_resolve(g, &resolved)) {
        z_graph_free(&resolved);
        if (error && capacity) snprintf(error, capacity, "Cannot resolve graph inheritance. Check parent paths, cycles and overrides.");
        return false;
    }
    for(int i=0;i<resolved.link_count;i++){ZGraphLink *l=&resolved.links[i];if(l->from_parameter[0])l->from_pin=z_graph_parameter_pin(&resolved,z_graph_find_node(&resolved,l->from_node),true,l->from_parameter);if(l->to_parameter[0])l->to_pin=z_graph_parameter_pin(&resolved,z_graph_find_node(&resolved,l->to_node),false,l->to_parameter);}
    for(int i=0;i<resolved.var_count;i++)if(!z_data_value_current(&resolved.vars[i].value)){if(error&&capacity)snprintf(error,capacity,"Type asset missing/changed for variable %s. Load/migrate its declared type before Compile.",resolved.vars[i].name);goto bad_resolved;}
    for(int i=0;i<resolved.var_count;i++)if(resolved.vars[i].role) {
        const ZGraphNode *fn=find_function(&resolved,resolved.vars[i].owner);
        int inputs=0,outputs=0;
        for(int j=0;j<resolved.var_count;j++)if(!strcmp(resolved.vars[j].owner,resolved.vars[i].owner)) {inputs+=resolved.vars[j].role==Z_VAR_INPUT;outputs+=resolved.vars[j].role==Z_VAR_OUTPUT;}
        if(!fn||inputs>4||outputs>2) {if(error&&capacity)snprintf(error,capacity,"Function scope needs an existing function, at most 4 inputs and 2 outputs");goto bad_resolved;}
    }
    for(int i=0;i<resolved.node_count;i++) {
        const ZGraphNode *n=&resolved.nodes[i];
        if(n->type==ZN_FUNCTION) {
            bool duplicate=!n->text[0];for(int j=0;j<i;j++)if(resolved.nodes[j].type==ZN_FUNCTION&&!strcmp(resolved.nodes[j].text,n->text))duplicate=true;
            if(duplicate){if(error&&capacity)snprintf(error,capacity,"Function names must be non-empty and unique: node %d",n->id);if(problem_node)*problem_node=n->id;goto bad_resolved;}
        }
        if(n->type==ZN_CALL_FUNCTION||n->type==ZN_PURE_CALL) {
            const ZGraphNode *fn=find_function(&resolved,n->text);
            if(!fn||(n->type==ZN_PURE_CALL&&!fn->ivalue2)) {if(error&&capacity)snprintf(error,capacity,"Node %d needs an existing %sfunction",n->id,n->type==ZN_PURE_CALL?"pure ":"");if(problem_node)*problem_node=n->id;goto bad_resolved;}
        }
        if(n->type==ZN_FUNCTION&&n->ivalue2) {
            bool seen[Z_GRAPH_MAX_NODES]={0};int pending[Z_GRAPH_MAX_NODES],count=0;pending[count++]=i;
            while(count) {int ix=pending[--count];if(seen[ix])continue;seen[ix]=true;const ZGraphNode *body=&resolved.nodes[ix];
                bool allowed=body->type==ZN_FUNCTION||body->type==ZN_BRANCH||body->type==ZN_SEQUENCE||body->type==ZN_REPEAT;
                if(body->type==ZN_SET_VAR&&body->ivalue>=0&&body->ivalue<resolved.var_count)allowed=resolved.vars[body->ivalue].role && !strcmp(resolved.vars[body->ivalue].owner,n->text);
                if(body->type==ZN_CALL_FUNCTION){const ZGraphNode *f=find_function(&resolved,body->text);allowed=f&&f->ivalue2;}
                if(!allowed){if(error&&capacity)snprintf(error,capacity,"Pure function %s contains side-effect node %d",n->text,body->id);if(problem_node)*problem_node=body->id;goto bad_resolved;}
                for(int j=0;j<resolved.link_count;j++)if(resolved.links[j].from_node==body->id) {
                    const ZNodeDef *d=z_node_def(body->type);if(resolved.links[j].from_pin<0||resolved.links[j].from_pin>=d->n_out)goto bad_resolved;if(d->out[resolved.links[j].from_pin].type!=Z_PIN_EXEC)continue;
                    ZGraphNode *next=z_graph_find_node(&resolved,resolved.links[j].to_node);int ni=next?(int)(next-resolved.nodes):-1;
                    if(ni>=0&&!seen[ni]){if(count>=Z_GRAPH_MAX_NODES)goto bad_resolved;pending[count++]=ni;}
                }
            }
        }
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
    {unsigned char exec_state[Z_GRAPH_MAX_NODES]={0},data_state[Z_GRAPH_MAX_NODES]={0};int costs[Z_GRAPH_MAX_NODES]={0};
    for(int i=0;i<resolved.node_count;i++)if(!exec_cycle_free(&resolved,i,exec_state)||expression_cost(&resolved,i,data_state,costs,0)<0){
        if(error&&capacity)snprintf(error,capacity,"Node %d has a synchronous/data cycle or exceeds expression budget. Use Repeat, Delay in events, variables or smaller functions.",resolved.nodes[i].id);
        if(problem_node)*problem_node=resolved.nodes[i].id;
        goto bad_resolved;
    }}
    for(int i=0;i<resolved.node_count;i++) {
        ZGraphNode *n=&resolved.nodes[i];if(!z_node_is_event(n->type)&&n->type!=ZN_FUNCTION)continue;
        bool seen[Z_GRAPH_MAX_NODES]={0};const char *owner=n->type==ZN_FUNCTION?n->text:"";
        if(owner[0]=='@'&&strrchr(owner,'/'))owner=strrchr(owner,'/')+1;
        if(!scope_visit(&resolved,n,owner,n->type==ZN_FUNCTION&&n->ivalue2,seen,0,problem_node,error,capacity))goto bad_resolved;
    }
    z_graph_free(out);*out=resolved;return true;
bad_resolved:
    z_graph_free(&resolved);return false;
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
