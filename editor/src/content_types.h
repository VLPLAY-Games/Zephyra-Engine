#pragma once
#include "content_search.h"
#include <filesystem>
#include <string>
inline std::string content_asset_type(const std::string &path, const std::string &registered = {}) {
    if (!registered.empty() && content_search_fold(registered) != "data") return content_search_fold(registered);
    auto extension = content_search_fold(std::filesystem::u8path(path).extension().u8string());
    struct Entry { const char *extension, *type; };
    static constexpr Entry entries[] = {
        {".zstruct", "struct"}, {".zenum", "enum"}, {".zactor", "actor"}, {".zscene", "scene"}, {".zprefab", "prefab"}, {".zmat", "material"},
        {".png", "texture"}, {".jpg", "texture"}, {".jpeg", "texture"}, {".ico", "texture"},
        {".bmp", "texture"}, {".tga", "texture"}, {".psd", "texture"}, {".hdr", "texture"},
        {".ase", "texture"}, {".aseprite", "texture"}, {".wav", "audio"}, {".ogg", "audio"},
        {".mp3", "audio"}, {".flac", "audio"}, {".zinput", "input"}, {".ttf", "font"},
        {".otf", "font"}, {".zfont", "font"}, {".obj", "model"}, {".gltf", "model"},
        {".glb", "model"}, {".fbx", "model"}, {".usd", "model"}, {".usda", "model"},
        {".usdc", "model"}, {".usdz", "model"}, {".zanim", "animation"}, {".zanim3d", "animation"},
        {".zctrl", "animation"}, {".zgraph", "script"}, {".zshadergraph", "shader"},
        {".zshader", "shader"}, {".glsl", "shader"}, {".vert", "shader"}, {".frag", "shader"}
    };
    for (const auto &entry : entries) if (extension == entry.extension) return entry.type;
    return "data";
}
inline std::string content_type_query(std::string query) {
    query = content_search_fold(query);
    auto first = query.find_first_not_of(" \t"), last = query.find_last_not_of(" \t");
    if (first == std::string::npos) return {};
    query = query.substr(first, last - first + 1);
    return query == "all" ? std::string{} : query;
}
inline bool content_type_matches(const std::string &path, const std::string &registered, std::string query) {
    query = content_type_query(query);
    if (query.empty()) return true;
    auto extension = content_search_fold(std::filesystem::u8path(path).extension().u8string());
    if (query == extension || (!extension.empty() && query == extension.substr(1))) return true;
    if (query == "mesh") query = "model";
    if (query == "image") query = "texture";
    if (query == "sound") query = "audio";
    return query == content_asset_type(path, registered);
}
