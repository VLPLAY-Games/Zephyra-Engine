#pragma once
#include <functional>
#include <string>
#include <vector>
struct PendingSave {
    std::string path;
    std::function<bool()> save;
    std::string companion{};
    bool selected = true;
};
void append_scene_saves(std::vector<PendingSave> &rows);
void append_actor_saves(std::vector<PendingSave> &rows);
void append_material_save(std::vector<PendingSave> &rows);
void request_save_review();
void draw_save_review();
bool save_selected(std::vector<PendingSave> &rows, std::string &error);

bool save_review_active();
void save_review_smoke_input();
