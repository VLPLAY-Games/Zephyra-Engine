#pragma once
#include "editor.h"
extern bool show_level_tools;
void panel_level_tools();
struct LevelHandle {
    ZVec3 position;
    int id;
    bool selected;
};
struct LevelLine {
    ZVec3 a, b;
    bool selected;
};
void level_overlay(std::vector<LevelHandle> &points, std::vector<LevelLine> &lines);
void level_select_handle(int id);
bool level_move_handle(int id, ZVec3 world);
bool level_can_drag_handle();
bool level_element_mode();
void level_terrain_stroke(ZEntity entity, ZVec3 local, float dt, bool lower);
void level_terrain_end();
void level_tools_smoke(int step);
