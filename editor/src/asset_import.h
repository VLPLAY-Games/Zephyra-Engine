#pragma once
#include <string>
#include <vector>
using AssetImportLog = void (*)(const char *, void *);
bool asset_pipeline_command(const std::vector<std::string> &args, AssetImportLog log, void *user);
void panel_asset_import();
void asset_import_poll();
void asset_import_shutdown();
extern bool show_asset_import;

bool asset_import_busy();
void asset_import_request();

void asset_import_select(const std::string &path);

void asset_import_content_changed(const std::string &source, const std::string &destination);
