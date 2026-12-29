#pragma once
#include <filesystem>
#include <string>

std::string verify_player_package(const std::filesystem::path &folder, const std::string &target, const std::string &profile = "Release");
std::string install_player_package(const std::filesystem::path &source, const std::filesystem::path &sdk,
                                   const std::string &target);
void player_plugins_panel();
