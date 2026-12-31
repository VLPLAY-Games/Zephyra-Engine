#pragma once
#include <nlohmann/json.hpp>
static std::string xr_project_state(bool &enabled) {
    enabled = false;
    if (!z_file_exists("Assets/XR.zxr"))
        return {};
    size_t size = 0;
    char *text = z_read_file("Assets/XR.zxr", &size);
    if (!text)
        return "Cannot read Assets/XR.zxr";
    try {
        if (size > 65536) {
            z_free(text);
            return "XR settings exceed 64 KiB";
        }
        auto root = nlohmann::json::parse(text, text + size);
        z_free(text);
        text = nullptr;
        if (root.at("format") != "ZXR" || root.at("version") != 1)
            return "Unsupported XR settings version";
        enabled = root.value("enabled", false);
        return {};
    } catch (...) {
        if (text)
            z_free(text);
        return "Invalid XR settings";
    }
}
static bool xr_project_enabled() {
    bool value = false;
    xr_project_state(value);
    return value;
}
static std::string xr_export_check(const BuildOptions &options, const fs::path &sdk, bool portable) {
    bool enabled = false;
    auto issue = xr_project_state(enabled);
    if (!issue.empty() || !enabled)
        return issue;
#ifndef ZEPHYRA_HAS_XR
    return "This editor was built without OpenXR. Use an XR-enabled editor build.";
#endif
    if (options.target == "switch")
        return "OpenXR is not a Switch export target";
    if (options.renderer_mode == 1)
        return "XR requires the 3D or Mixed renderer";
    if (options.dependency_only)
        return "XR export requires all project assets";
    if (portable) {
        std::ifstream abi(sdk / "xr.abi");
        std::string tag;
        int version = 0;
        if (!(abi >> tag >> version) || tag != "ZXRSDK" || version != 1)
            return "Matching OpenXR SDK is not installed. Install an XR-capable desktop SDK through Hub or build the "
                   "optional XR SDK.";
    }
    return {};
}
