#pragma once
#include "save_review.h"
#include <string>
#include <imgui.h>
void asset_properties_open(const std::string &path);
void asset_properties_draw(ImGuiID dock);
bool asset_properties_visible();
bool asset_properties_clean();
bool asset_properties_dirty(const std::string &path);
void asset_properties_hide();
void asset_properties_shutdown();
void asset_properties_poll();
void asset_properties_content_changed(const std::string &from,const std::string &to);
void append_asset_property_saves(std::vector<PendingSave> &rows);
void asset_properties_smoke(int step); // explicit ZEPHYRA_AUTOTEST=properties only
