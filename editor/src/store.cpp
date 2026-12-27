#include "asset_import.h"
#include "content_browser.h"
#include "content_search.h"
#include "editor.h"
#include "starter.h"
#include <algorithm>
#include <fstream>
#include <future>
#include <nlohmann/json.hpp>
#include <set>

bool show_store = false;
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
struct Entry {
    StorePackage package;
    std::string name, id, description, license, version, engine, search;
    std::set<std::string> categories;
    bool compatible = false;
};
std::vector<Entry> entries;
std::future<std::string> result;
StarterJob job;
std::string message, category = "All";
bool loading = false, loaded = false, refresh = false;
ZTexture preview;
std::string previewId;
void parse(const std::string &data) {
    auto catalog = Json::parse(data);
    if (catalog.at("schema") != 1 || !catalog.at("packages").is_array())
        throw std::runtime_error("Invalid catalog");
    std::vector<Entry> next;
    for (auto &item : catalog.at("packages")) {
        Entry e;
        e.package.kind = item.at("kind");
        if (e.package.kind != "assets" && e.package.kind != "plugin")
            continue;
        e.id = item.at("id");
        e.name = item.at("name");
        e.description = item.at("description");
        e.license = item.at("license");
        e.version = item.at("version");
        e.engine = item.at("engine");
        e.package.folder = item.at("folder");
        e.package.bytes = item.at("bytes");
        e.package.digest = item.at("sha256");
        e.package.url = item.at("url");
        e.search = e.name + " " + e.description;
        for (std::string c : item.at("categories")) {
            e.categories.insert(c);
            e.search += " " + c;
        }
        e.search = content_search_fold(e.search);
#ifdef _WIN32
        const char *host = "windows-x64";
#else
        const char *host = "linux-x64";
#endif
        auto &hosts = item.at("hosts");
        e.compatible = e.engine == ZEPHYRA_VERSION_STRING && item.at("dependencies").empty() &&
                       std::find(hosts.begin(), hosts.end(), host) != hosts.end();
        next.push_back(std::move(e));
    }
    entries.swap(next);
    category = "All";
}
void reload(const std::string &text) try {
    parse(text);
    message = "Catalog ready";
} catch (const std::exception &e) {
    message = std::string("Cannot update catalog. ") + e.what();
}
} // namespace
void panel_store() {
    if (result.valid() && result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto response = result.get();
        if (loading) {
            if (response.empty())
                message = "Catalog unavailable. Showing last loaded packages.";
            else
                reload(response);
        } else if (response.empty()) {
            message = "Installed in current project";
            refresh = true;
        } else
            message = response;
    }
    if (refresh && !content_browser_working() && !asset_import_busy() && !ed.build_running) {
        asset_import_request();
        content_browser_reindex();
        refresh = false;
    }
    if (!show_store)
        return;
    auto folder = fs::u8path(ed.exe_dir) / "assets/catalog";
    if (!loaded) {
        loaded = true;
        std::ifstream f(folder / "index.json");
        reload(std::string(std::istreambuf_iterator<char>(f), {}));
    }
    ImGui::SetNextWindowSize({720, 540}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Asset Store", &show_store)) {
        ImGui::End();
        return;
    }
    static char search[160]{}, offline[1024]{};
    static int type = 0;
    ImGui::TextWrapped("Project: %s", fs::current_path().u8string().c_str());
    ImGui::SetNextItemWidth(245);
    ImGui::InputTextWithHint("##search", "Search assets and plugins", search, sizeof search);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130);
    ImGui::Combo("##kind", &type, "All types\0Assets\0Plugins\0");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(132);
    if (ImGui::BeginCombo("##category", category.c_str())) {
        std::set<std::string> categories{"All"};
        for (auto &e : entries)
            categories.insert(e.categories.begin(), e.categories.end());
        for (auto &c : categories)
            if (ImGui::Selectable(c.c_str(), category == c))
                category = c;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(result.valid());
    if (ImGui::Button(ed_text("Refresh online"))) {
        loading = true;
        job.cancel = false;
        job.received = 0;
        message.clear();
        result = std::async(std::launch::async, [] { return job.catalog(); });
    }
    ImGui::EndDisabled();
    ImGui::InputTextWithHint("##offline", "Optional offline ZIP path", offline, sizeof offline);
    if (result.valid()) {
        if (!loading)
            ImGui::ProgressBar(float(job.received) / job.package.bytes);
        ImGui::TextUnformatted(loading ? "Loading catalog..." : "Installing...");
        ImGui::SameLine();
        if (ImGui::Button(ed_text("Cancel")))
            job.cancel = true;
    }
    ImGui::TextWrapped("%s", message.c_str());
    ImGui::Separator();
    int found = 0;
    for (auto &e : entries) {
        if ((type == 1 && e.package.kind != "assets") || (type == 2 && e.package.kind != "plugin") ||
            (category != "All" && !e.categories.count(category)) ||
            e.search.find(content_search_fold(search)) == std::string::npos)
            continue;
        ++found;
        ImGui::PushID(e.id.c_str());
        if (ImGui::CollapsingHeader(e.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            if (e.id == "zephyra.starter") {
                if (previewId != e.id) {
                    preview = z_texture_load((folder / "zephyra.starter.png").u8string().c_str(), true);
                    previewId = e.id;
                }
                if (preview.id)
                    ImGui::Image((ImTextureID)(intptr_t)preview.id, {128, 128});
            }
            ImGui::Text("%s  /  %s  /  %.1f KiB  /  Engine %s", e.version.c_str(), e.license.c_str(),
                        e.package.bytes / 1024.f, e.engine.c_str());
            ImGui::TextWrapped("%s", e.description.c_str());
            if (!e.compatible)
                ImGui::TextDisabled("Check host, engine version or package dependencies.");
            ImGui::BeginDisabled(!e.compatible || result.valid() || asset_import_busy() ||
                                 content_browser_working() || ed.build_running || ed.play != PlayState::Edit);
            if (ImGui::Button("Install into Project")) {
                job.cancel = false;
                job.received = 0;
                job.package = e.package;
                loading = false;
                message.clear();
                result = std::async(std::launch::async, [project = fs::current_path(), zip = fs::u8path(offline)] {
                    return job.install(project, zip);
                });
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }
    if (!found)
        ImGui::TextDisabled("No matching packages");
    ImGui::End();
}
void store_shutdown() {
    job.cancel = true;
    if (result.valid())
        result.wait();
    if (preview.id)
        z_texture_destroy(&preview);
}
