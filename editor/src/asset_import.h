#pragma once
#include <string>
#include <vector>
using AssetImportLog = void (*)(const char *, void *);
bool asset_pipeline_command(const std::vector<std::string> &args, AssetImportLog log, void *user);
void panel_asset_import();
void asset_import_poll();
void asset_import_shutdown();
extern bool show_asset_import;
