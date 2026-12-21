#pragma once
#include <string>
#include <vector>
#include <functional>
void ed_history_begin_frame();
void ed_history_commit();
void ed_history_reset();
bool ed_history_can_undo();
bool ed_history_can_redo();
void ed_history_undo();
void ed_history_redo();
// Document snapshots contain only authoring data, never GPU handles/caches.
std::vector<unsigned char> panel_material_capture();
void panel_material_restore(const std::vector<unsigned char> &state);

void ed_history_record(const std::string &label, size_t bytes, std::function<bool(bool)> replay);

void ed_history_external_begin();
void ed_history_external_end(const std::string &label, size_t bytes, std::function<bool(bool)> replay);
void ed_history_external_cancel();
