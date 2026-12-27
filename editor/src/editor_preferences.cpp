#include "editor.h"
#include "asset_import.h"
#include "content_browser.h"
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
    if (ec || dest == source)
        return !ec;
    auto a = source.generic_string() + "/", b = dest.generic_string() + "/";
    if (a.find(b) == 0 || b.find(a) == 0) {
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
    fs::copy(source, dest, fs::copy_options::recursive, ec);
    if (ec) {
        message = ec.message();
        return false;
    }
    fs::path link = "Library.next";
    if (fs::exists(link) || fs::is_symlink(link)) {
        message = "Library.next already exists";
        return false;
    }
    fs::create_directory_symlink(dest, link, ec);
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
    if (!ImGui::Begin("Editor Settings", &ed.show_editor_settings)) {
        ImGui::End();
        return;
    }
    ImGui::TextWrapped("Personal settings: %s. Project defaults are in Project Settings.", config().string().c_str());
    static char search[128];
    ImGui::InputTextWithHint("Search", "Search preferences", search, sizeof search);
    auto section = [&](const char *s) { return !*search || std::string(s).find(search) != std::string::npos; };
    auto &p = editor_preferences;
    ImGui::Combo(ed_text("Interface language"), &p.language, "English\0Русский\0日本語\0");
    ImGui::BeginDisabled(ed.build_running);
    if (section("Appearance navigation preview shortcuts autosave") &&
        ImGui::CollapsingHeader(ed_text("Appearance / Navigation"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox(ed_text("Dark theme"), &p.dark);
        ImGui::SliderFloat(ed_text("UI scale"), &p.ui_scale, .5, 2);
        ImGui::TextDisabled("Scale and theme apply now; font atlas is unchanged.");
        ImGui::SliderFloat(ed_text("Viewport fly speed"), &p.fly_speed, 1, 100);
        ImGui::SliderInt("Autosave seconds (0 off)", &p.autosave_seconds, 0, 3600);
        ImGui::TextWrapped("Autosave writes Library/autosave.zscene while idle; original scene is preserved.");
        ImGui::Checkbox(ed_text("Actor preview grid"), &p.preview_grid);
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
        ImGui::TextDisabled("Shortcuts use Ctrl + selected letter; Shift+Save = Save As.");
        ImGui::TextWrapped("Shortcuts: Ctrl+S save, Ctrl+Z / Ctrl+Y undo/redo, F focus, RMB+WASDQE fly. Actor document "
                           "has its own Undo/Redo.");
    }
    if (section("Cache Build jobs tools Library") &&
        ImGui::CollapsingHeader("Cache and Build", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Logical processors: %u; effective compile jobs: %d", std::thread::hardware_concurrency(),
                    editor_build_jobs());
        ImGui::SliderInt("Compile jobs (0 Auto)", &p.jobs, 0, (int)std::max(1u, std::thread::hardware_concurrency()));
        ImGui::InputText("Build cache root", p.build_cache, 512);
        ImGui::InputText("Assimp CLI executable", p.assimp, 512);
        ImGui::TextDisabled("Build cache / tool paths apply to the next job. Separate project subdirectory is used.");
        ImGui::InputText("This project's Library destination", p.library, 512);
        ImGui::BeginDisabled(!idle());
        if (ImGui::Button("Move Library safely") && *p.library)
            relocate(p.library);
        ImGui::SameLine();
        if (ImGui::Button("Measure cache"))
            message = "Library: " + std::to_string(bytes("Library") / 1048576) + " MiB";
        static bool confirm = false;
        ImGui::Checkbox("Confirm remove cooked artifacts (sources preserved)", &confirm);
        if (confirm && ImGui::Button("Clear cooked artifacts")) {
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
        ImGui::TextWrapped("Move/clear blocked during jobs. Use a distinct empty destination per project. "
                           "Directory-link privilege required on Windows. Old Library is retained.");
    }
    if (ImGui::Button("Save Personal Settings"))
        message = editor_preferences_save() ? "Saved" : "Cannot save";
    ImGui::SameLine();
    if (ImGui::Button("Reset defaults")) {
        p = EditorPreferences{};
    }
    ImGui::TextWrapped("%s", message.c_str());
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
    editor_preferences.preview_grid = false;
    if (!editor_preferences_save()) abort();
    editor_preferences = {};
    editor_preferences_load();
    if (editor_preferences.jobs != 2 || editor_preferences.preview_grid) abort();
    editor_preferences = original;
    if (!editor_preferences_save()) abort();
    const auto destination = fs::absolute("Library.smoke-moved");
    {
        CacheLock held;
        if (!held.valid() || relocate(destination)) abort();
    }
    const auto initial = bytes("Library");
    if (!relocate(destination) || !fs::is_symlink("Library") || bytes("Library") != initial) abort();
    std::error_code error;
    fs::remove("Library", error);
    if (error) abort();
    fs::rename("Library.before-move", "Library", error);
    if (error) abort();
    fs::remove_all(destination, error);
    if (error) abort();
    Z_INFO("Editor settings smoke passed: persistence, writer lock, cache move and rollback");
}

const char *ed_text(const char *english) {
    static const char *const strings[][3] = {
    {"Interface language", "Язык интерфейса", "表示言語"},
    {"File", "Файл", "ファイル"},
    {"New Scene", "Новая сцена", "新規シーン"},
    {"Open Scene...", "Открыть сцену...", "シーンを開く..."},
    {"Save", "Сохранить", "保存"},
    {"Save All...", "Сохранить всё...", "すべて保存..."},
    {"Save As...", "Сохранить как...", "名前を付けて保存..."},
    {"Switch Project...", "Сменить проект...", "プロジェクトを切り替え..."},
    {"Exit", "Выход", "終了"},
    {"Edit", "Правка", "編集"},
    {"Undo", "Отменить", "元に戻す"},
    {"Redo", "Повторить", "やり直す"},
    {"Cut", "Вырезать", "切り取り"},
    {"Copy", "Копировать", "コピー"},
    {"Paste", "Вставить", "貼り付け"},
    {"Select All", "Выделить всё", "すべて選択"},
    {"Duplicate", "Дублировать", "複製"},
    {"Delete", "Удалить", "削除"},
    {"Rename", "Переименовать", "名前を変更"},
    {"Create Prefab from Selection", "Создать префаб из выделения", "選択からプレハブを作成"},
    {"Refresh All Prefab Instances", "Обновить все экземпляры префабов", "すべてのプレハブを更新"},
    {"Deselect All", "Снять выделение", "選択解除"},
    {"Entity", "Объект", "オブジェクト"},
    {"Create Child", "Создать дочерний объект", "子を作成"},
    {"Build", "Сборка", "ビルド"},
    {"Build Window...", "Окно сборки...", "ビルド画面..."},
    {"Editor Settings...", "Настройки редактора...", "エディター設定..."},
    {"Build Game (generate C + compile)", "Собрать игру (генерация C и компиляция)", "ゲームをビルド（C生成とコンパイル）"},
    {"Build and Run", "Собрать и запустить", "ビルドして実行"},
    {"Project Settings...", "Настройки проекта...", "プロジェクト設定..."},
    {"Window", "Окно", "ウィンドウ"},
    {"Hierarchy", "Иерархия", "階層"},
    {"Scenes", "Сцены", "シーン一覧"},
    {"Level Tools", "Инструменты уровня", "レベルツール"},
    {"Animation Tools / Actor Classes", "Анимация и классы Actor", "アニメーションとアクタークラス"},
    {"Inspector", "Инспектор", "インスペクター"},
    {"Scene", "Сцена", "シーン"},
    {"Game", "Игра", "ゲーム"},
    {"Content Browser", "Браузер ассетов", "コンテンツブラウザー"},
    {"Asset Import", "Импорт ассетов", "アセットのインポート"},
    {"Asset Store", "Магазин ассетов", "アセットストア"},
    {"Console", "Консоль", "コンソール"},
    {"Visual Script", "Визуальный скрипт", "ビジュアルスクリプト"},
    {"Material / Shader Graph", "Граф материалов и шейдеров", "マテリアルとシェーダー"},
    {"Animation Clip", "Клип анимации", "アニメーションクリップ"},
    {"Animator Controller", "Контроллер анимации", "アニメーション制御"},
    {"Timeline", "Временная шкала", "タイムライン"},
    {"Profiler", "Профайлер", "プロファイラー"},
    {"Editor Settings", "Настройки редактора", "エディター設定"},
    {"Build Window", "Окно сборки", "ビルド画面"},
    {"Project Settings", "Настройки проекта", "プロジェクト設定"},
    {"Statistics", "Статистика", "統計"},
    {"Reset Layout", "Сбросить расположение окон", "レイアウトをリセット"},
    {"Help", "Справка", "ヘルプ"},
    {"Save Selected", "Сохранить выбранные", "選択項目を保存"},
    {"Save All", "Сохранить всё", "すべて保存"},
    {"Don't Save", "Не сохранять", "保存しない"},
    {"Cancel", "Отмена", "キャンセル"},
    {"Select all", "Выбрать всё", "すべて選択"},
    {"Select none", "Снять выделение", "選択解除"},
    {"Back", "Назад", "戻る"},
    {"Discard and leave", "Выйти без сохранения", "変更を破棄して終了"},
    {"Dark theme", "Тёмная тема", "ダークテーマ"},
    {"UI scale", "Масштаб интерфейса", "表示倍率"},
    {"Appearance / Navigation", "Оформление и навигация", "外観と操作"},
    {"Viewport fly speed", "Скорость полёта камеры", "カメラ移動速度"},
    {"Actor preview grid", "Сетка предпросмотра Actor", "アクターのグリッド"},
    {"Pack Assets", "Упаковать ассеты", "アセットをパック"},
    {"Obfuscation key", "Ключ обфускации", "難読化キー"},
    {"Localization", "Локализация", "ローカライズ"},
    {"Compile", "Компилировать", "コンパイル"},
    {"Refresh", "Обновить", "更新"},
    {"+ Add", "+ Добавить", "+ 追加"},
    {"Play", "Играть", "再生"},
    {"Stop", "Остановить", "停止"},
    {"Pause", "Пауза", "一時停止"},
    {"Resume", "Продолжить", "再開"},
    {"Open", "Открыть", "開く"},
    {"Close", "Закрыть", "閉じる"},
    {"Apply", "Применить", "適用"},
    {"Create", "Создать", "作成"},
    {"Search", "Поиск", "検索"},
    };
    int language = editor_preferences.language;
    if (language == 1 || language == 2)
        for (auto &entry : strings)
            if (!strcmp(entry[0], english)) return entry[language];
    return english;
}
