#include "player_plugins.h"
#include "project.h"
#include "starter.h"
#include <future>
#ifdef _WIN32
#define NOMINMAX
#include <shobjidl.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>

#include "backends/imgui_impl_opengl3.h"
#include "editor.h"
#include "zephyra/gl.h"

namespace fs = std::filesystem;

/* ------------------------------------------------------------ project files */

static std::string home_dir() {
#ifdef _WIN32
    const char *h = getenv("USERPROFILE");
#else
    const char *h = getenv("HOME");
#endif
    return h ? h : ".";
}

std::string default_projects_dir() { return (fs::path(home_dir()) / "ZephyraProjects").generic_string(); }

static fs::path config_dir() {
#ifdef _WIN32
    const char *a = getenv("APPDATA");
    return fs::path(a ? a : home_dir()) / "Zephyra";
#else
    const char *x = getenv("XDG_CONFIG_HOME");
    return x && *x ? fs::path(x) / "zephyra" : fs::path(home_dir()) / ".config" / "zephyra";
#endif
}

static bool find_zproject(const fs::path &dir, fs::path &file) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && it->path().extension() == ".zproject") { file = it->path(); return true; }
    return false;
}

bool project_read(const std::string &dir, ProjectInfo &out) {
    fs::path file;
    out = ProjectInfo();
    out.path = fs::absolute(dir).generic_string();
    out.name = fs::path(out.path).filename().string();
    out.template_id = "sandbox";   // legacy folders without a project file keep the demo behaviour
    if (find_zproject(dir, file)) {
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line)) {
            auto q1 = line.find('"'), q2 = line.rfind('"');
            if (q1 == std::string::npos || q2 <= q1) continue;
            std::string v = line.substr(q1 + 1, q2 - q1 - 1);
            if (line.rfind("name ", 0) == 0) out.name = v;
            else if (line.rfind("template ", 0) == 0) out.template_id = v;
        }
        return true;
    }
    return fs::exists(fs::path(dir) / "Assets");
}

bool project_create(const std::string &parent, const std::string &name, const std::string &tmpl, std::string &error, std::string &out_path) {
    if (name.empty()) { error = "Enter a project name."; return false; }
    for (char c : name)
        if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == ' ')) { error = "Use letters, digits, space, '-' or '_' in the name."; return false; }
    fs::path root = fs::path(parent) / name;
    std::error_code ec;
    if (fs::exists(root, ec) && !fs::is_empty(root, ec)) { error = "That folder already exists and is not empty."; return false; }
    for (const char *sub : {"Assets/Scenes", "Assets/Sprites", "Assets/Scripts", "Assets/Audio", "Assets/Animations"}) {
        fs::create_directories(root / sub, ec);
        if (ec) { error = "Cannot create folders: " + ec.message(); return false; }
    }
    std::string text = "ZPROJECT 1\nname \"" + name + "\"\ntemplate \"" + tmpl + "\"\nengine \"" ZEPHYRA_VERSION_STRING "\"\n";
    std::ofstream(root / (name + ".zproject")) << text;
    out_path = root.generic_string();
    return true;
}

std::vector<RecentProject> recent_projects() {
    std::vector<RecentProject> list;
    std::ifstream in(config_dir() / "recent.txt");
    std::string line;
    while (std::getline(in, line)) {
        size_t a = line.find('\t'), b = line.find('\t', a == std::string::npos ? 0 : a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        RecentProject r;
        r.path = line.substr(0, a);
        r.name = line.substr(a + 1, b - a - 1);
        r.last_opened = atoll(line.c_str() + b + 1);
        if (fs::exists(r.path)) list.push_back(r);
    }
    return list;
}

static void save_recent(const std::vector<RecentProject> &list) {
    std::error_code ec;
    fs::create_directories(config_dir(), ec);
    std::ofstream out(config_dir() / "recent.txt");
    for (auto &r : list) out << r.path << '\t' << r.name << '\t' << r.last_opened << '\n';
}

void recent_projects_add(const ProjectInfo &p) {
    auto list = recent_projects();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const RecentProject &r) { return r.path == p.path; }), list.end());
    list.insert(list.begin(), {p.path, p.name, (long long)std::time(nullptr)});
    if (list.size() > 20) list.resize(20);
    save_recent(list);
}

void recent_projects_remove(const std::string &path) {
    auto list = recent_projects();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const RecentProject &r) { return r.path == path; }), list.end());
    save_recent(list);
}

/* ------------------------------------------------------------------- hub UI */

namespace {

struct Hub {
    StarterJob starter;
    std::future<std::string> install;
    char archive[1024]{};
    std::string status;
    ~Hub() {
        starter.cancel = true;
        if (install.valid()) install.wait();
    }
    int tab = 0;                       // 0 = Projects, 1 = New project
    char open_path[512] = "";
    char new_name[64] = "MyGame";
    char new_dir[512] = "";
    int tmpl = 1;
    std::string error;
    std::vector<RecentProject> recent;
    bool browse_open = false;
    bool browse_for_new = false;
    std::string browse_dir;
    bool done = false;
    ProjectInfo chosen;
};

std::string ago(long long t) {
    long long d = (long long)std::time(nullptr) - t;
    char b[48];
    if (d < 90) return "just now";
    if (d < 3600 * 2) snprintf(b, sizeof b, "%lld minutes ago", d / 60);
    else if (d < 86400 * 2) snprintf(b, sizeof b, "%lld hours ago", d / 3600);
    else snprintf(b, sizeof b, "%lld days ago", d / 86400);
    return b;
}

void open_project(Hub &h, const std::string &dir) {
    ProjectInfo info;
    if (!fs::is_directory(dir) || !project_read(dir, info)) { h.error = "Not a Zephyra project: no .zproject file or Assets folder in " + dir; return; }
    recent_projects_add(info);
    h.chosen = info;
    h.done = true;
}

// A cancelled native picker is a completed interaction, not a fallback request.
static bool native_folder(std::string &path) {
#ifdef _WIN32
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return false;
    IFileOpenDialog *dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr)) {
        hr = dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        IShellItem *item = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(fs::u8path(path).c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            dialog->SetFolder(item);
            item->Release();
        }
        if (SUCCEEDED(hr)) hr = dialog->Show(GetActiveWindow());
        if (SUCCEEDED(hr)) {
            hr = dialog->GetResult(&item);
            if (SUCCEEDED(hr)) {
                PWSTR name = nullptr;
                hr = item->GetDisplayName(SIGDN_FILESYSPATH, &name);
                if (SUCCEEDED(hr)) path = fs::path(name).generic_u8string();
                CoTaskMemFree(name);
                item->Release();
            }
        }
        dialog->Release();
    }
    CoUninitialize();
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) path.clear();
    return SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_CANCELLED);
#else
    for (const char *cmd : {"zenity --file-selection --directory", "kdialog --getexistingdirectory"}) {
        FILE *pipe = popen(cmd, "r");
        if (!pipe) continue;
        char buf[4096];
        std::string selected;
        while (fgets(buf, sizeof buf, pipe)) selected += buf;
        int status = pclose(pipe);
        if (status < 0 || !WIFEXITED(status)) continue;
        if (WEXITSTATUS(status) == 1) { path.clear(); return true; }
        if (WEXITSTATUS(status) || selected.empty()) continue;
        if (selected.back() == '\n') selected.pop_back();
        path = selected;
        return true;
    }
    return false;
#endif
}

void folder_browser(Hub &h) {
    if (h.browse_open && native_folder(h.browse_dir)) {
        h.browse_open = false;
        if (!h.browse_dir.empty()) {
            if (h.browse_dir.size() >= 512) Z_WARN("Selected folder path exceeds 511 bytes");
            else snprintf(h.browse_for_new ? h.new_dir : h.open_path, 512, "%s", h.browse_dir.c_str());
        }
    }
    if (h.browse_open) { ImGui::OpenPopup("Select Folder"); h.browse_open = false; }
    ImGui::SetNextWindowSize(ImVec2(520, 400), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Select Folder", nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::TextDisabled("%s", h.browse_dir.c_str());
    ImGui::BeginChild("##dirs", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() - 6), ImGuiChildFlags_Borders);
    fs::path cur = h.browse_dir;
    if (cur.has_parent_path() && cur.parent_path() != cur && ImGui::Selectable("..  (up)")) h.browse_dir = cur.parent_path().generic_string();
    std::vector<fs::path> dirs;
    std::error_code ec;
    for (fs::directory_iterator it(cur, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2) && it->path().filename().string()[0] != '.') dirs.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end());
    for (auto &d : dirs) {
        ImGui::PushID(d.string().c_str());
        if (ImGui::Selectable(d.filename().string().c_str(), false, ImGuiSelectableFlags_AllowDoubleClick) && ImGui::IsMouseDoubleClicked(0)) {
            h.browse_dir = d.generic_string();
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (ImGui::Button("Select this folder")) {
        char *dst = h.browse_for_new ? h.new_dir : h.open_path;
        snprintf(dst, 512, "%s", h.browse_dir.c_str());
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void draw_hub(Hub &h) {
    ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::Begin("##hub", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar(2);

    const float side_w = 220;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f, 0.095f, 0.105f, 1));
    ImGui::BeginChild("##side", ImVec2(side_w, 0));
    ImGui::PopStyleColor();
    ImGui::SetCursorPos(ImVec2(24, 28));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.38f, 0.62f, 1.0f, 1));
    ImGui::PushFont(nullptr, 1.7 * 15.0f);
    ImGui::TextUnformatted("ZEPHYRA");
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::SetCursorPosX(24);
    ImGui::TextDisabled("Engine  v%s", ZEPHYRA_VERSION_STRING);
    ImGui::SetCursorPosY(110);
    const char *tabs[] = {"Projects", "New Project", "Starter Assets", "Plugins"};
    for (int i = 0; i < IM_ARRAYSIZE(tabs); i++) {
        ImGui::SetCursorPosX(12);
        ImGui::PushStyleColor(ImGuiCol_Button, h.tab == i ? ImVec4(0.17f, 0.30f, 0.52f, 1) : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
        ImGui::BeginDisabled(h.install.valid() && i != 2);
        if (ImGui::Button(tabs[i], ImVec2(side_w - 24, 38))) { h.tab = i; h.error.clear(); }
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 0);

    ImGui::BeginChild("##main", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos(ImVec2(30, 26));
    ImGui::BeginGroup();
    float w = ImGui::GetContentRegionAvail().x - 30;

    if (h.tab == 3) {
        player_plugins_panel();
    } else if (h.tab == 2) {
        ImGui::TextUnformatted("Zephyra Starter 0.1.0");
        ImGui::TextDisabled("26 assets  /  19,014 bytes  /  Apache 2.0");
        ImGui::TextWrapped("Materials, shaders, grid textures, animated rigs and a warm LUT. Existing Starter folders are preserved.");
        if (h.install.valid() && h.install.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            h.error = h.install.get();
            if (h.error.empty()) h.status = "Installed in Assets/Starter";
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(h.install.valid());
        ImGui::SetNextItemWidth(w-120);
        ImGui::InputTextWithHint("##project", "Existing project folder", h.open_path, sizeof h.open_path);
        ImGui::SameLine();
        if (ImGui::Button("Browse...")) {
            h.browse_open = true;
            h.browse_for_new = false;
            h.browse_dir = home_dir();
        }
        ImGui::SetNextItemWidth(w);
        ImGui::InputTextWithHint("##zip", "Optional offline starter-0.1.0.zip path", h.archive, sizeof h.archive);
        if (ImGui::Button(*h.archive ? "Install offline" : "Download and install")) {
            h.status.clear();
            h.error.clear();
            h.starter.received = 0;
            h.starter.cancel = false;
            h.install = std::async(std::launch::async, [&h, dir=fs::u8path(h.open_path), zip=fs::u8path(h.archive)] {
                return h.starter.install(dir, zip);
            });
        }
        ImGui::EndDisabled();
        if (h.install.valid()) {
            ImGui::ProgressBar(float(h.starter.received.load()) / StarterJob::size);
            if (ImGui::Button("Cancel")) h.starter.cancel = true;
        }
        ImGui::TextUnformatted(h.status.c_str());
    } else if (h.tab == 0) {
        ImGui::PushFont(nullptr, 1.3 * 15.0f);
        ImGui::TextUnformatted("Projects");
        ImGui::PopFont();
        ImGui::Spacing();
        ImGui::SetNextItemWidth(w - 190);
        ImGui::InputTextWithHint("##open", "Path to an existing project folder...", h.open_path, sizeof h.open_path);
        ImGui::SameLine();
        if (ImGui::Button("Browse...")) { h.browse_open = true; h.browse_for_new = false; h.browse_dir = h.open_path[0] && fs::exists(h.open_path) ? h.open_path : default_projects_dir(); if (!fs::exists(h.browse_dir)) h.browse_dir = fs::path(h.browse_dir).parent_path().generic_string(); }
        ImGui::SameLine();
        if (ImGui::Button("Open", ImVec2(70, 0)) && h.open_path[0]) open_project(h, h.open_path);
        ImGui::Spacing();
        ImGui::TextDisabled("RECENT");
        ImGui::BeginChild("##recent", ImVec2(w, ImGui::GetContentRegionAvail().y - 40), ImGuiChildFlags_Borders);
        if (h.recent.empty()) {
            ImGui::Spacing();
            ImGui::TextDisabled("  No projects yet. Create one in the \"New Project\" tab.");
        }
        std::string remove;
        for (auto &r : h.recent) {
            ImGui::PushID(r.path.c_str());
            ImVec2 p = ImGui::GetCursorScreenPos();
            bool hit = ImGui::Selectable("##row", false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, 52));
            if (hit && ImGui::IsMouseDoubleClicked(0)) open_project(h, r.path);
            if (ImGui::BeginPopupContextItem("##ctx")) {
                if (ImGui::MenuItem("Open")) open_project(h, r.path);
                if (ImGui::MenuItem("Remove from list")) remove = r.path;
                ImGui::EndPopup();
            }
            ImDrawList *dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(ImVec2(p.x + 8, p.y + 8), ImVec2(p.x + 44, p.y + 44), IM_COL32(45, 90, 170, 255), 6);
            draw_icon(dl, Icon::Scene, ImVec2(p.x + 26, p.y + 26), 22, IM_COL32(255, 255, 255, 230));
            dl->AddText(ImVec2(p.x + 56, p.y + 8), IM_COL32(235, 236, 240, 255), r.name.c_str());
            dl->AddText(ImVec2(p.x + 56, p.y + 28), IM_COL32(130, 134, 142, 255), r.path.c_str());
            std::string a = ago(r.last_opened);
            dl->AddText(ImVec2(p.x + ImGui::GetItemRectSize().x - ImGui::CalcTextSize(a.c_str()).x - 12, p.y + 18), IM_COL32(130, 134, 142, 255), a.c_str());
            ImGui::PopID();
        }
        if (!remove.empty()) { recent_projects_remove(remove); h.recent = recent_projects(); }
        ImGui::EndChild();
    } else {
        ImGui::PushFont(nullptr, 1.3 * 15.0f);
        ImGui::TextUnformatted("New Project");
        ImGui::PopFont();
        ImGui::Spacing();
        ImGui::TextDisabled("TEMPLATE");
        struct T { const char *id, *title, *desc; } tmpls[] = {{"empty", "2D Empty", "A scene with just a camera."},
                                                                {"sandbox", "2D Physics Sandbox", "Player, crates, ground, walls and a\nvisual script - ready to press Play."},
                                                                {"3d", "3D Scene", "Ground, PBR objects, sun with shadows,\na spot light and a perspective camera."},
                                                                {"3d_empty", "3D Empty", "A perspective camera and a sun."}};
        for (int i = 0; i < 4; i++) {
            ImGui::PushID(i);
            ImVec2 p = ImGui::GetCursorScreenPos(), sz((w - 12) / 2, 86);
            if (ImGui::Selectable("##t", h.tmpl == i, 0, sz)) h.tmpl = i;
            ImDrawList *dl = ImGui::GetWindowDrawList();
            dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), h.tmpl == i ? IM_COL32(61, 139, 255, 255) : IM_COL32(60, 62, 68, 255), 6.0f, 2.0f);
            dl->AddText(ImVec2(p.x + 14, p.y + 12), IM_COL32(235, 236, 240, 255), tmpls[i].title);
            dl->AddText(ImVec2(p.x + 14, p.y + 36), IM_COL32(130, 134, 142, 255), tmpls[i].desc);
            ImGui::PopID();
            if (i % 2 == 0) ImGui::SameLine(0, 12);
        }
        ImGui::Spacing();
        ImGui::TextDisabled("PROJECT NAME");
        ImGui::SetNextItemWidth(w);
        ImGui::InputText("##name", h.new_name, sizeof h.new_name);
        ImGui::Spacing();
        ImGui::TextDisabled("LOCATION");
        ImGui::SetNextItemWidth(w - 100);
        ImGui::InputText("##dir", h.new_dir, sizeof h.new_dir);
        ImGui::SameLine();
        if (ImGui::Button("Browse...##n")) { h.browse_open = true; h.browse_for_new = true; h.browse_dir = fs::exists(h.new_dir) ? h.new_dir : home_dir(); }
        ImGui::TextDisabled("Project folder: %s/%s", h.new_dir, h.new_name);
        ImGui::Spacing();
        if (ImGui::Button("Create Project", ImVec2(160, 36))) {
            std::string err, path;
            std::error_code ec;
            fs::create_directories(h.new_dir, ec);
            if (project_create(h.new_dir, h.new_name, tmpls[h.tmpl].id, err, path)) open_project(h, path);
            else h.error = err;
        }
    }
    if (!h.error.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1));
        ImGui::TextWrapped("%s", h.error.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndGroup();
    folder_browser(h);
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace

bool run_hub(const std::string &exe_dir, ProjectInfo &chosen) {
    ZWindow *win = z_window_create("Zephyra - Projects", 980, 600);
    if (!win) return false;
    apply_editor_icon(win, exe_dir);
    z_window_set_vsync(win, true);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    load_fonts(exe_dir);
    apply_theme();
    imgui_platform_init(win);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    Hub h;
    snprintf(h.new_dir, sizeof h.new_dir, "%s", default_projects_dir().c_str());
    h.recent = recent_projects();
    h.tab = h.recent.empty() ? 1 : 0;

    bool quit = false;
    double last = z_time_now();
    while (!quit && !h.done) {
        double now = z_time_now();
        float dt = (float)(now - last);
        last = now;
        z_window_new_frame(win);
        ZEvent ev;
        while (z_window_poll(win, &ev)) {
            if (ev.type == Z_EVENT_CLOSE) quit = true;
            imgui_platform_event(ev);
        }
        imgui_platform_new_frame(win, dt);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        imgui_platform_apply_cursor();
        draw_hub(h);
        ImGui::Render();
        int w, hh;
        z_window_size(win, &w, &hh);
        glViewport(0, 0, w, hh);
        glClearColor(0.07f, 0.07f, 0.08f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        z_window_swap(win);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    z_window_destroy(win);
    if (h.done) chosen = h.chosen;
    return h.done;
}
