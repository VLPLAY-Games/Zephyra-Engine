#include "asset_import.h"
#include "content_browser.h"
#include "content_search.h"
#include "editor.h"
#include "starter.h"
#include <algorithm>
#include <fstream>
#include <future>
#include <map>
#include <regex>
#include <nlohmann/json.hpp>
#include <set>

bool show_store = false;
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
struct Entry {
    StorePackage package;
    std::string name, id, description, license, version, engine, search;
    std::set<std::string> categories, targets;
    std::vector<std::string> contents, dependencies;
    std::string reason;
    bool compatible = false, installed = false, occupied = false;
};
std::vector<Entry> entries;
std::future<std::string> result;
StarterJob job;
std::string message, category = "All", target = "All";
bool loading = false, loaded = false, refresh = false;
std::map<std::string, ZTexture> previews;
double nextScan = 0;
fs::path lastProject;
void clearPreviews() {
    for (auto &item : previews)
        if (item.second.id) z_texture_destroy(&item.second);
    previews.clear();
}
void parse(const std::string &data) {
    auto catalog = Json::parse(data);
    if (catalog.at("schema") != 1 || !catalog.at("packages").is_array())
        throw std::runtime_error("Invalid catalog");
    std::vector<Entry> next;
    std::set<std::string> ids;
    static const std::regex safeId("[a-zA-Z0-9][a-zA-Z0-9._-]{0,95}");
    for (auto &item : catalog.at("packages")) {
        Entry e;
        e.package.kind = item.at("kind");
        if (e.package.kind != "assets" && e.package.kind != "plugin")
            continue;
        e.id = item.at("id");
        if (!std::regex_match(e.id, safeId) || !ids.insert(e.id).second)
            throw std::runtime_error("Invalid or duplicate package ID");
        e.name = item.at("name");
        e.description = item.at("description");
        e.license = item.at("license");
        e.version = item.at("version");
        e.engine = item.at("engine");
        e.package.folder = item.at("folder");
        e.package.bytes = item.at("bytes");
        e.package.digest = item.at("sha256");
        e.package.url = item.at("url");
        if (e.package.destination().empty()) throw std::runtime_error("Invalid package folder");
        e.search = e.name + " " + e.description + " " + e.id + " " + e.license;
        e.contents = item.value("contents", std::vector<std::string>{});
        e.dependencies = item.at("dependencies").get<std::vector<std::string>>();
        e.targets = item.at("targets").get<std::set<std::string>>();
        for (auto &line : e.contents) e.search += " " + line;
        for (auto &platform : e.targets) e.search += " " + platform;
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
        if (e.engine != ZEPHYRA_VERSION_STRING) e.reason = "Requires engine " + e.engine;
        else if (!hosts.is_array() || std::find(hosts.begin(), hosts.end(), host) == hosts.end())
            e.reason = std::string("Unavailable on ") + host;
        e.compatible = e.reason.empty();
        next.push_back(std::move(e));
    }
    clearPreviews();
    entries.swap(next);
    nextScan = 0;
    category = target = "All";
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
            nextScan = 0;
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
    ImGui::SetNextWindowSize({760, 650}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Asset Store"), &show_store)) {
        ImGui::End();
        return;
    }
    static char search[160]{}, offline[1024]{};
    static int type = 0;
    ImGui::TextWrapped(ed_text("Project: %s"), fs::current_path().u8string().c_str());
    ImGui::SetNextItemWidth(245);
    ImGui::InputTextWithHint("##search", ed_text("Search assets and plugins"), search, sizeof search);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130);
    ed_combo("##kind", &type, "All types\0Assets\0Plugins\0");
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
    if (ImGui::Button(ed_label("Refresh online"))) {
        loading = true;
        job.cancel = false;
        job.received = 0;
        message.clear();
        result = std::async(std::launch::async, [] { return job.catalog(); });
    }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(160);
    if (ImGui::BeginCombo(ed_label("Target"), target.c_str())) {
        std::set<std::string> choices{"All"};
        for (auto &entry : entries) choices.insert(entry.targets.begin(), entry.targets.end());
        for (auto &choice : choices)
            if (ImGui::Selectable(choice.c_str(), target == choice)) target = choice;
        ImGui::EndCombo();
    }
    static bool compatibleOnly = false;
    ImGui::SameLine();
    ImGui::Checkbox(ed_label("Compatible only"), &compatibleOnly);
    ImGui::InputTextWithHint("##offline", ed_text("Optional offline ZIP path"), offline, sizeof offline);
    if (result.valid()) {
        if (!loading)
            ImGui::ProgressBar(float(job.received) / job.package.bytes);
        ImGui::TextUnformatted(ed_text(loading ? "Loading catalog..." : "Installing..."));
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Cancel")))
            job.cancel = true;
    }
    ImGui::TextWrapped(ed_text("%s"), ed_text(message.c_str()));
    ImGui::Separator();
    int found = 0;
    const auto query = content_search_fold(search);
    const auto project = fs::current_path();
    if (lastProject != project || ImGui::GetTime() >= nextScan) {
        lastProject = project;
        nextScan = ImGui::GetTime() + 2;
        for (auto &entry : entries) {
            std::error_code ec;
            entry.occupied = fs::exists(project / entry.package.destination(), ec);
            entry.installed = entry.occupied && entry.package.installed(project);
        }
    }
    for (auto &e : entries) {
        if ((type == 1 && e.package.kind != "assets") || (type == 2 && e.package.kind != "plugin") ||
            (category != "All" && !e.categories.count(category)) ||
            (target != "All" && !e.targets.count(target)) ||
            e.search.find(query) == std::string::npos)
            continue;
        auto reason = e.reason;
        for (auto &id : e.dependencies) {
            auto dep = std::find_if(entries.begin(), entries.end(), [&](const Entry &p) { return p.id == id; });
            if (dep == entries.end() || !dep->compatible || !dep->installed) {
                if (reason.empty()) reason = "Install dependency first: " + id;
                break;
            }
        }
        if (compatibleOnly && !reason.empty()) continue;
        ++found;
        ImGui::PushID(e.id.c_str());
        if (ImGui::CollapsingHeader(e.name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            if (!previews.count(e.id)) {
                auto path = folder / (e.id + ".png");
                auto &texture = previews[e.id];
                std::error_code ec;
                if (fs::is_regular_file(path, ec)) texture = z_texture_load(path.u8string().c_str(), true);
            }
            auto &preview = previews.at(e.id);
            if (preview.id) ImGui::Image((ImTextureID)(intptr_t)preview.id, {128, 128});
            ImGui::Text(ed_text("%s  /  %s  /  %.1f KiB  /  Engine %s"), e.version.c_str(), e.license.c_str(),
                        e.package.bytes / 1024.f, e.engine.c_str());
            ImGui::TextWrapped(ed_text("%s"), e.description.c_str());
            for (const auto &line : e.contents) ImGui::BulletText(ed_text("%s"), line.c_str());
            const auto dest = e.package.destination();
            ImGui::TextDisabled(ed_text("%s"), dest.generic_u8string().c_str());
            if (e.occupied)
                reason = e.installed ? "Installed in this project" : "Destination already exists";
            if (!reason.empty()) ImGui::TextDisabled(ed_text("%s"), reason.c_str());
            ImGui::BeginDisabled(!reason.empty() || result.valid() || asset_import_busy() ||
                                 content_browser_working() || ed.build_running || ed.play != PlayState::Edit);
            if (ImGui::Button(ed_label("Install into Project"))) {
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
        ImGui::TextDisabled(ed_text("%s"),ed_text("No matching packages"));
    ImGui::End();
}
void store_shutdown() {
    job.cancel = true;
    if (result.valid())
        result.wait();
    clearPreviews();
}
