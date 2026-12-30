#include "content_search.h"
bool auxiliary_workspace_can_edit();
#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"
#include "console_log.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <thread>
#include <algorithm>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#else
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif
struct CacheLock {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
    OVERLAPPED overlapped{};
    CacheLock() {
        handle = CreateFileA(".zephyra-jobs.lock", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, 0, nullptr);
        if (handle != INVALID_HANDLE_VALUE &&
            !LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped)) {
            CloseHandle(handle);
            handle = INVALID_HANDLE_VALUE;
        }
    }
    ~CacheLock() {
        if (handle != INVALID_HANDLE_VALUE) {
            UnlockFileEx(handle, 0, 1, 0, &overlapped);
            CloseHandle(handle);
        }
    }
    bool valid() { return handle != INVALID_HANDLE_VALUE; }
#else
    int fd = -1;
    CacheLock() {
        fd = open(".zephyra-jobs.lock", O_CREAT | O_RDWR, 0600);
        if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB)) {
            close(fd);
            fd = -1;
        }
    }
    ~CacheLock() {
        if (fd >= 0) {
            flock(fd, LOCK_UN);
            close(fd);
        }
    }
    bool valid() { return fd >= 0; }
#endif
};
namespace fs = std::filesystem;
#include "project_association.h"
EditorPreferences editor_preferences;
namespace {
fs::path config() {
    const char *override = getenv("ZEPHYRA_EDITOR_CONFIG");
    if (override && *override)
        return override;
    char dir[1024];
    z_user_data_dir("ZephyraEditor", dir, sizeof dir);
    return fs::path(dir) / "settings.txt";
}
uintmax_t bytes(fs::path path) {
    std::error_code ec;
    uintmax_t n = 0;
    for (fs::recursive_directory_iterator i(path, fs::directory_options::skip_permission_denied, ec), e; !ec && i != e;
         i.increment(ec))
        if (i->is_regular_file(ec))
            n += i->file_size(ec);
    return n;
}
std::string message;
bool idle() { return !ed.build_running && !asset_import_busy() && !content_browser_working(); }
// Preserve Library paths used by editor, cooker, reference journals and artifact keys.
// A directory link is switched only while every job is idle; old cache is retained.
bool cache_within(const fs::path &child, const fs::path &parent) {
    auto c = child.begin();
    for (auto p = parent.begin(); p != parent.end(); ++p, ++c) {
        if (c == child.end()) return false;
#ifdef _WIN32
        const auto a = c->wstring(), b = p->wstring();
        if (CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) != CSTR_EQUAL) return false;
#else
        if (*c != *p) return false;
#endif
    }
    return true;
}
bool directory_link(const fs::path &target, const fs::path &link, std::error_code &ec) {
    fs::create_directory_symlink(target, link, ec);
#ifndef _WIN32
    return !ec;
#else
    if (!ec) return true;
    ec.clear();
    if (!fs::create_directory(link, ec)) return false;
    HANDLE handle = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        ec = std::error_code(GetLastError(), std::system_category());
        std::error_code ignored; fs::remove(link, ignored); return false;
    }
    const auto print = fs::absolute(target).make_preferred().wstring();
    const auto substitute = print.rfind(L"\\\\", 0) == 0 ? L"\\??\\UNC\\" + print.substr(2) : L"\\??\\" + print;
    const size_t names = (substitute.size() + print.size() + 2) * sizeof(wchar_t);
    if (names + 16 > MAXIMUM_REPARSE_DATA_BUFFER_SIZE) {
        CloseHandle(handle); ec = std::make_error_code(std::errc::filename_too_long);
        std::error_code ignored; fs::remove(link, ignored); return false;
    }
    std::vector<unsigned char> bytes(16 + names, 0);
    DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    WORD length = static_cast<WORD>(8 + names);
    WORD fields[4] = {0, static_cast<WORD>(substitute.size()*2), static_cast<WORD>((substitute.size()+1)*2), static_cast<WORD>(print.size()*2)};
    memcpy(bytes.data(), &tag, 4); memcpy(bytes.data()+4, &length, 2);
    memcpy(bytes.data()+8, fields, 8);
    memcpy(bytes.data()+16, substitute.c_str(), (substitute.size()+1)*2);
    memcpy(bytes.data()+16+(substitute.size()+1)*2, print.c_str(), (print.size()+1)*2);
    DWORD returned;
    bool ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, bytes.data(), (DWORD)bytes.size(), nullptr, 0, &returned, nullptr) != 0;
    DWORD error = ok ? ERROR_SUCCESS : GetLastError(); CloseHandle(handle);
    if (!ok) { ec = std::error_code(error, std::system_category()); std::error_code ignored; fs::remove(link, ignored); }
    return ok;
#endif
}
bool relocate(const fs::path &destination) {
    CacheLock lock;
    if (!lock.valid()) {
        message = "Another process is using the cache";
        return false;
    }
    std::error_code ec;
    fs::path source = fs::weakly_canonical("Library", ec);
    if (ec)
        return false;
    auto dest = fs::weakly_canonical(destination, ec);
    if (ec) return false;
    const bool inside = cache_within(dest, source), outside = cache_within(source, dest);
    if (inside && outside) return true;
    if (inside || outside) {
        message = "Cache roots cannot contain one another";
        return false;
    }
    if (fs::exists(dest) && !fs::is_empty(dest)) {
        message = "Choose a new, empty per-project cache directory";
        return false;
    }
    fs::create_directories(dest, ec);
    if (ec) {
        message = ec.message();
        return false;
    }
    auto space = fs::space(dest, ec);
    if (ec || space.available < bytes(source)) {
        message = "Insufficient free space";
        return false;
    }
    for (fs::directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
        fs::copy(it->path(), dest / it->path().filename(), fs::copy_options::recursive, ec);
        if (ec) break;
    }
    if (ec) {
        message = ec.message();
        return false;
    }
    fs::path link = "Library.next";
    if (fs::exists(link) || fs::is_symlink(link)) {
        message = "Library.next already exists";
        return false;
    }
    directory_link(dest, link, ec);
    if (ec) {
        message = "Directory links unavailable: " + ec.message();
        return false;
    }
    fs::path backup = "Library.before-move";
    if (fs::exists(backup) || fs::is_symlink(backup)) {
        fs::remove(link, ec);
        message = "Move retained Library.before-move elsewhere first";
        return false;
    }
    fs::rename("Library", backup, ec);
    if (ec) {
        fs::remove(link);
        message = ec.message();
        return false;
    }
    fs::rename(link, "Library", ec);
    if (ec) {
        fs::rename(backup, "Library");
        message = ec.message();
        return false;
    }
    message = "Cache moved; Library.before-move retained as rollback copy";
    return true;
}
} // namespace
int editor_build_jobs() {
    int n = (int)std::max(1u, std::thread::hardware_concurrency());
    return editor_preferences.jobs ? std::clamp(editor_preferences.jobs, 1, n) : std::min(n, 8);
}
void editor_preferences_load() {
    std::ifstream f(config());
    std::string k;
    while (f >> k) {
        if (k == "language") {
            f >> editor_preferences.language;
            if (editor_preferences.language < 0 || editor_preferences.language > 2) editor_preferences.language = 0;
        } else if (k == "shortcuts") {
            for (int &i : editor_preferences.shortcuts) {
                f >> i;
                i = std::clamp(i, 0, 25);
            }
        } else if (k == "preview_grid")
            f >> editor_preferences.preview_grid;
        else if (k == "console_scale") { f >> editor_preferences.console_scale; editor_preferences.console_scale=std::clamp(editor_preferences.console_scale,.75f,2.f); }
        else if (k == "jobs")
            f >> editor_preferences.jobs;
        else if (k == "scale")
            f >> editor_preferences.ui_scale;
        else if (k == "fly")
            f >> editor_preferences.fly_speed;
        else if (k == "autosave")
            f >> editor_preferences.autosave_seconds;
        else if (k == "dark")
            f >> editor_preferences.dark;
        else {
            std::string v;
            f >> std::quoted(v);
            char *out = k == "library"   ? editor_preferences.library
                        : k == "cache"   ? editor_preferences.build_cache
                        : k == "assimp" ? editor_preferences.assimp
                                         : nullptr;
            if (out)
                snprintf(out, 512, "%s", v.c_str());
        }
    }
    if (!std::isfinite(editor_preferences.ui_scale))
        editor_preferences.ui_scale = 1;
    editor_preferences.ui_scale = z_clamp(editor_preferences.ui_scale, .5f, 2);
    editor_preferences.fly_speed = z_clamp(editor_preferences.fly_speed, 1, 100);
    editor_preferences.autosave_seconds = std::clamp(editor_preferences.autosave_seconds, 0, 3600);
}
bool editor_preferences_save() {
    std::error_code ec;
    fs::create_directories(config().parent_path(), ec);
    auto tmp = config();
    tmp += ".tmp";
    std::ofstream f(tmp);
    f << "console_scale " << editor_preferences.console_scale << "\n";
    f << "language " << editor_preferences.language << "\n";
    f << "jobs " << editor_preferences.jobs << "\nscale " << editor_preferences.ui_scale << "\nfly "
      << editor_preferences.fly_speed << "\nautosave " << editor_preferences.autosave_seconds << "\ndark "
      << editor_preferences.dark << "\nlibrary " << std::quoted(editor_preferences.library) << "\ncache "
      << std::quoted(editor_preferences.build_cache) << "\nassimp " << std::quoted(editor_preferences.assimp) << "\n";
    f << "shortcuts";
    for (int key : editor_preferences.shortcuts)
        f << " " << key;
    f << "\npreview_grid " << editor_preferences.preview_grid << "\n";
    f.close();
    return f.good() && z_replace_file(tmp.string().c_str(), config().string().c_str());
}
void panel_editor_settings() {
    if (!ed.show_editor_settings)
        return;
    ImGui::SetNextWindowSize(ImVec2(620, 620), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Editor Settings"), &ed.show_editor_settings)) {
        ImGui::End();
        return;
    }
    if (auxiliary_workspace_can_edit() && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::GetIO().KeyCtrl && !ImGui::GetIO().WantTextInput &&
        ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A+editor_preferences.shortcuts[0]), false)) editor_preferences_save();
    ImGui::TextWrapped(ed_text("Personal settings: %s. Project defaults are in Project Settings."), config().string().c_str());
    static char search[128];
    ImGui::InputTextWithHint(ed_label("Search"), ed_text("Search preferences"), search, sizeof search);
    auto section = [&](const char *s) { return !*search || content_search_contains(s,search); };
    auto &p = editor_preferences;
#ifdef _WIN32
    if (ImGui::Button(ed_label("Associate .zproject files with this editor"))) {
        message = register_project_association(fs::u8path(ed.exe_dir)/"zephyra_editor.exe") ? "Project association registered for this Windows account." : "Could not register project association.";
    }
#endif
    ed_combo("Interface language", &p.language, "English\0Русский\0日本語\0");
    ImGui::BeginDisabled(ed.build_running);
    if (section("Appearance navigation preview shortcuts autosave") &&
        ImGui::CollapsingHeader(ed_label("Appearance / Navigation"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox(ed_label("Dark theme"), &p.dark);
        ImGui::SliderFloat(ed_label("UI scale"), &p.ui_scale, .5, 2);
        ImGui::TextDisabled(ed_text("%s"),ed_text("Scale and theme apply now; font atlas is unchanged."));
        ImGui::SliderFloat(ed_label("Viewport fly speed"), &p.fly_speed, 1, 100);
        ImGui::SliderInt(ed_label("Autosave seconds (0 off)"), &p.autosave_seconds, 0, 3600);
        ImGui::TextWrapped(ed_text("%s"),ed_text("Autosave writes Library/autosave.zscene while idle; original scene is preserved."));
        ImGui::Checkbox(ed_label("Actor preview grid"), &p.preview_grid);
        const char *names[] = {"Save", "New scene", "Open scene", "Undo",       "Redo",       "Duplicate",
                               "Copy", "Cut",       "Paste",      "Select all", "Play / Stop"};
        for (int action = 0; action < 11; action++) {
            ImGui::PushID(action);
            char selected[2] = {(char)('A' + p.shortcuts[action]), 0};
            if (ImGui::BeginCombo(names[action], selected)) {
                for (int key = 0; key < 26; key++) {
                    char label[2] = {(char)('A' + key), 0};
                    if (ImGui::Selectable(label, key == p.shortcuts[action])) {
                        bool used = false;
                        for (int i = 0; i < 11; i++)
                            if (i != action && p.shortcuts[i] == key)
                                used = true;
                        if (!used)
                            p.shortcuts[action] = key;
                        else
                            message = "Key is already assigned";
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        ImGui::TextDisabled(ed_text("%s"),ed_text("Shortcuts use Ctrl + selected letter; Shift+Save = Save As."));
        ImGui::TextWrapped(ed_text("%s"),ed_text("Shortcuts: Ctrl+S save, Ctrl+Z / Ctrl+Y undo/redo, F focus, RMB+WASDQE fly. Actor document "
                           "has its own Undo/Redo."));
    }
    if (section("Cache Build jobs tools Library") &&
        ImGui::CollapsingHeader(ed_label("Cache and Build"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text(ed_text("Logical processors: %u; effective compile jobs: %d"), std::thread::hardware_concurrency(),
                    editor_build_jobs());
        ImGui::SliderInt(ed_label("Compile jobs (0 Auto)"), &p.jobs, 0, (int)std::max(1u, std::thread::hardware_concurrency()));
        ImGui::InputText(ed_label("Build cache root"), p.build_cache, 512);
        ImGui::InputText(ed_label("Assimp CLI executable"), p.assimp, 512);
        ImGui::TextDisabled(ed_text("%s"),ed_text("Build cache / tool paths apply to the next job. Separate project subdirectory is used."));
        ImGui::InputText(ed_label("This project's Library destination"), p.library, 512);
        ImGui::BeginDisabled(!idle());
        if (ImGui::Button(ed_label("Move Library safely")) && *p.library)
            relocate(p.library);
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Measure cache")))
            message = "Library: " + std::to_string(bytes("Library") / 1048576) + " MiB";
        static bool confirm = false;
        ImGui::Checkbox(ed_label("Confirm remove cooked artifacts (sources preserved)"), &confirm);
        if (confirm && ImGui::Button(ed_label("Clear cooked artifacts"))) {
            CacheLock lock;
            if (!lock.valid()) {
                message = "Another process is using the cache";
                ImGui::EndDisabled();
                ImGui::EndDisabled();
                ImGui::End();
                return;
            }
            std::error_code ec;
            fs::remove_all("Library/artifacts", ec);
            fs::remove_all("Library/cache", ec);
            message = ec ? ec.message() : "Cooked artifacts cleared; next import regenerates them";
            confirm = false;
        }
        ImGui::EndDisabled();
        ImGui::TextWrapped(ed_text("%s"),ed_text("Move/clear blocked during jobs. Use a distinct empty destination per project. "
                           "Directory-link privilege required on Windows. Old Library is retained."));
    }
    if (ImGui::Button(ed_label("Save Personal Settings")))
        message = editor_preferences_save() ? "Saved" : "Cannot save";
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Reset defaults"))) {
        p = EditorPreferences{};
    }
    ImGui::TextWrapped(ed_text("%s"), message.c_str());
    ImGui::EndDisabled();
    ImGui::End();
}
void editor_preferences_tick() {
    auto &p = editor_preferences;
    ImGui::GetStyle().FontScaleMain = p.ui_scale;
    static int old_theme = -1;
    if (old_theme != (int)p.dark) {
        old_theme = p.dark;
        if (p.dark)
            apply_theme();
        else
            ImGui::StyleColorsLight();
    }
    static double last = z_time_now();
    if (p.autosave_seconds > 0 && z_time_now() - last > p.autosave_seconds && idle() && ed.play == PlayState::Edit &&
        !ImGui::IsAnyItemActive()) {
        std::error_code ec;
        fs::create_directories("Library", ec);
        z_scene_save(&ed.scene, "Library/autosave.zscene");
        last = z_time_now();
    }
}

void editor_preferences_smoke() {
    if (!getenv("ZEPHYRA_EDITOR_CONFIG") || !idle())
        return;
    const auto original = editor_preferences;
    editor_preferences.jobs = 2;
    editor_preferences.language = 2;
    editor_preferences.preview_grid = false;
    if (!editor_preferences_save()) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    editor_preferences = {};
    editor_preferences_load();
    if (strcmp(ed_text("Save"), "保存") || strcmp(ed_text("NoTranslation"), "NoTranslation")) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    editor_preferences.language = 1;
    if (strcmp(ed_text("Save"), "Сохранить")) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    if (editor_preferences.jobs != 2 || editor_preferences.preview_grid) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    editor_preferences = original;
    if (!editor_preferences_save()) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    const auto destination = fs::absolute("Library.smoke-moved");
    {
        CacheLock held;
        if (!held.valid() || relocate(destination)) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    }
    const auto initial = bytes("Library");
    if (!relocate(destination)) {
        if (message.rfind("Directory links unavailable:", 0) == 0 && bytes("Library") == initial && !fs::exists("Library.before-move")) {
            std::error_code cleanup; fs::remove_all(destination, cleanup);
            if (cleanup) abort();
            Z_WARN("Cache relocation capability unavailable on this filesystem: %s. Verified that the original cache is intact; native filesystem validation remains required.", message.c_str());
            return;
        }
        Z_ERROR("Editor settings smoke failed: %s", message.c_str()); fflush(stdout); abort();
    }
    if (!fs::equivalent("Library", destination) || bytes("Library") != initial) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    std::error_code error;
    fs::remove("Library", error);
    if (error) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    fs::rename("Library.before-move", "Library", error);
    if (error) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    fs::remove_all(destination, error);
    if (error) { Z_ERROR("Editor settings smoke failed at line %d: %s", __LINE__, message.c_str()); fflush(stdout); abort(); }
    Z_INFO("Editor settings smoke passed: persistence, writer lock, cache move and rollback");
}
