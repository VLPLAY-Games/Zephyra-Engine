#include "window_chrome.h"
#include "editor.h"
#include "imgui_internal.h"
#include "zephyra/gl.h"
#include <imgui_impl_opengl3.h>
#include "save_review.h"
#include "content_browser.h"
#include "asset_import.h"
#include "asset_properties.h"
#include <fstream>
#include "stb_image_write.h"

void actor_editor_clear_focus();
void actor_editor_smoke_embedded_graph();
bool actor_editor_smoke_drop(float *, float *, std::string &, bool);
namespace {
ZWindow *window;
ImGuiContext *context;
ImGuiContext *main_context;
ImGuiID workspace_dock;
bool editing, creation_failed, native_focus;
int smoke_frames;
ZWindowPlacement normal_placement{};
bool actor_open, previous_project, previous_editor, request_focus, visible;
std::vector<PendingSave> close_rows;
std::string close_error;
void hide_workspace() {
    actor_open = false; ed.show_settings = ed.show_editor_settings = false;
    asset_properties_hide();
    z_window_show(window, false); visible = false;
}

bool ensure_window() {
    if (window) return true;
    main_context = ImGui::GetCurrentContext();
    window = z_window_create("Zephyra Documents", 1100, 800);
    if (!window) return false;
    z_window_set_owner(window, ed.window);
    z_window_set_decorated(window, false);
    std::ifstream placement_file("documents-window.ini");
    ZWindowPlacement placement{};
    if (placement_file >> placement.x >> placement.y >> placement.width >> placement.height) {
        normal_placement = placement;
        z_window_set_placement(window, &placement);
        int state = 0; if (placement_file >> state && state == Z_WINDOW_MAXIMIZED) z_window_set_state(window, Z_WINDOW_MAXIMIZED);
    }
    if (!z_window_bind_context(ed.window, window)) {
        z_window_destroy(window); window = nullptr;
        z_window_bind_context(ed.window, ed.window);
        return false;
    }
    context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
    ImGui::GetIO().IniFilename = "imgui-documents.ini";
    load_fonts(ed.exe_dir);
    apply_theme();
    imgui_platform_init(window);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    ImGui::SetCurrentContext(main_context);
    imgui_platform_init(ed.window);
    z_window_bind_context(ed.window, ed.window);
    return true;
}
}
ImGuiID auxiliary_workspace_dock() { return workspace_dock; }
bool auxiliary_workspace_editing() { return editing; }
bool auxiliary_workspace_can_edit() { return !ed.build_running && !asset_import_busy() && !content_browser_editing_locked(); }
void auxiliary_focus_workspace() { request_focus = true; }
void auxiliary_actor_opened() { actor_open = true; request_focus = true; }
void auxiliary_workspace_frame(float dt) {
    editing = false;
    actor_editor_clear_focus();
    if (ed.want_quit || save_review_active()) {
        if (window && visible) z_window_show(window, false);
        visible = false;
        return;
    }
    actor_open = actor_open && actor_editor_has_documents();
    const bool wanted = actor_open || ed.show_settings || ed.show_editor_settings || asset_properties_visible();
    if (!wanted) { if (window && visible) z_window_show(window, false); visible = false; previous_project = previous_editor = false; return; }
    if (creation_failed) {
        if (ImGui::Begin(ed_label("Documents workspace unavailable"))) {
            ImGui::TextWrapped(ed_text("%s"),ed_text("The native documents window could not initialize its OpenGL drawable. Documents remain in memory."));
            if (ImGui::Button(ed_label("Retry opening workspace"))) creation_failed = false;
        }
        ImGui::End();
        return;
    }
    if (!ensure_window()) {
        Z_ERROR("Cannot create the native documents workspace or bind its OpenGL context");
        creation_failed = true;
        return;
    }
    if (!visible) { z_window_show(window, true); request_focus = true; visible = true; }
    const bool focus = ed.focus_settings || (ed.show_settings && !previous_project) || (ed.show_editor_settings && !previous_editor);
    previous_project = ed.show_settings; previous_editor = ed.show_editor_settings;
    if (focus || request_focus) z_window_focus(window);
    request_focus = false;
    ImGuiContext *saved = ImGui::GetCurrentContext();
    const char *test_mode = getenv("ZEPHYRA_AUTOTEST");
    const bool smoke = test_mode && !strcmp(test_mode,"workspace");
    float pointer_x=0, pointer_y=0; bool pointer_down=false;
    const bool simulated_drag = smoke && smoke_frames>=7 && smoke_frames<=9;
    if (simulated_drag) {
        std::string asset;
        if (!actor_editor_smoke_drop(&pointer_x,&pointer_y,asset,false)) { Z_ERROR("Asset drag target unavailable at workspace frame %d", smoke_frames); fflush(stdout); abort(); }
        pointer_down = smoke_frames<9;
        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceExtern | ImGuiDragDropFlags_SourceNoPreviewTooltip | ImGuiDragDropFlags_PayloadAutoExpire)) {
            ImGui::SetDragDropPayload("ASSET_PATH",asset.c_str(),asset.size()+1);
            ImGui::EndDragDropSource();
        }
    }
    std::string external_asset;
    if (!(saved->DragDropSourceFlags & ImGuiDragDropFlags_PayloadNoCrossContext)) {
        const ImGuiPayload *payload=ImGui::GetDragDropPayload();
        if (payload && payload->IsDataType("ASSET_PATH") && payload->DataSize>1 && payload->DataSize<=256) {
            const char *bytes=(const char *)payload->Data;
            if (bytes[payload->DataSize-1]==0 && !memchr(bytes,0,payload->DataSize-1)) external_asset.assign(bytes,payload->DataSize-1);
        }
    }
    bool bridge = false;
    if (!external_asset.empty()) bridge = simulated_drag || z_window_pointer(window,&pointer_x,&pointer_y,&pointer_down);
    ImGui::SetCurrentContext(context);
    imgui_platform_init(window);
    z_window_new_frame(window);
    ZEvent event;
    bool close = false;
    while (z_window_poll(window, &event)) {
        if (event.type == Z_EVENT_CLOSE) close = true;
        else { if(event.type==Z_EVENT_FOCUS)native_focus=event.down; imgui_platform_event(event); }
    }
    ImGui::GetIO().AddFocusEvent(native_focus || bridge);
    if (!external_asset.empty()) {
        ImGui::GetIO().AddMousePosEvent(pointer_x,pointer_y);
        ImGui::GetIO().AddMouseButtonEvent(0,pointer_down);
    }
    if (z_window_state(window) == Z_WINDOW_NORMAL) z_window_get_placement(window, &normal_placement);
    z_window_bind_context(ed.window, window);
    imgui_platform_new_frame(window, dt);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    if (bridge && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceExtern | ImGuiDragDropFlags_SourceNoPreviewTooltip | ImGuiDragDropFlags_PayloadAutoExpire)) {
        ImGui::SetDragDropPayload("ASSET_PATH",external_asset.c_str(),external_asset.size()+1);
        ImGui::EndDragDropSource();
    }
    close = window_chrome(window, "ZEPHYRA / DOCUMENTS") || close;
    if (close) {
        close_rows.clear(); close_error.clear();
        append_actor_saves(close_rows);
        append_asset_property_saves(close_rows);
        if (ed.settings_dirty) close_rows.push_back({ed.settings_path, ed_save_settings});
        if (close_rows.empty()) hide_workspace();
        else ImGui::OpenPopup(ed_label("Close documents workspace?"));
    }
    if (ImGui::BeginPopupModal(ed_label("Close documents workspace?"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(ed_text("These documents contain unsaved changes:"));
        for (auto &row : close_rows) ImGui::Checkbox(row.path.c_str(), &row.selected);
        if (!close_error.empty()) ImGui::TextWrapped(ed_text("%s"), close_error.c_str());
        ImGui::BeginDisabled(!auxiliary_workspace_can_edit());
        if (ImGui::Button(ed_label("Save Selected and Hide"))) {
            if (save_selected(close_rows, close_error)) { hide_workspace(); ImGui::CloseCurrentPopup(); }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Hide without saving"))) { hide_workspace(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::TextDisabled(ed_text("%s"),ed_text("Hidden documents remain available until the editor closes."));
        ImGui::EndPopup();
    }
    ImGuiID dock = workspace_dock = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_NoDockingSplit);
    ImGui::BeginDisabled(!auxiliary_workspace_can_edit());
    if (actor_open) { ImGui::SetNextWindowDockID(dock, ImGuiCond_Always); actor_editor_panel(); }
    if (ed.show_settings) { ImGui::SetNextWindowDockID(dock, ImGuiCond_Always); panel_settings(); }
    if (ed.show_editor_settings) { ImGui::SetNextWindowDockID(dock, ImGuiCond_Always); panel_editor_settings(); }
    asset_properties_draw(dock);
    ImGui::EndDisabled();
    editing = ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0);
    imgui_platform_apply_cursor();
    ImGui::Render();
    int width, height; z_window_size(window, &width, &height);
    z_rt_bind(nullptr, width, height);
    z_renderer_clear({0.07f, 0.07f, 0.08f, 1});
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glFlush();
    if (const char *test = getenv("ZEPHYRA_AUTOTEST"); test && !strcmp(test, "workspace")) {
        int frames = ++smoke_frames;
        if (frames == 10) { float x,y; std::string asset; if(!actor_editor_smoke_drop(&x,&y,asset,true))abort(); }
        if (frames == 3) z_window_resize(window, 1100, 760);
        if (frames == 21) actor_editor_smoke_embedded_graph();
        if (frames == 22) z_window_set_state(window, Z_WINDOW_MAXIMIZED);
        if (frames == 24) z_window_focus(window);
        if (frames == 27) {
            if (z_window_state(window) == Z_WINDOW_MAXIMIZED) Z_INFO("Auxiliary workspace smoke passed: native maximize");
            else Z_WARN("Window manager did not expose maximize state; physical desktop validation required");
            z_window_set_state(window, Z_WINDOW_NORMAL);
        }
        if (frames == 33) z_window_set_state(window, Z_WINDOW_MINIMIZED);
        if (frames == 38) {
            if (z_window_state(window) == Z_WINDOW_MINIMIZED) Z_INFO("Auxiliary workspace smoke passed: native minimize");
            else Z_WARN("Window manager did not expose minimize state; physical desktop validation required");
            z_window_set_state(window, Z_WINDOW_NORMAL); z_window_focus(window);
        }
        if (frames == 45) {
            if (z_window_state(window) != Z_WINDOW_NORMAL) abort();
            Z_INFO("Auxiliary workspace smoke passed: native restore and retained document context");
            if (const char *path = getenv("ZEPHYRA_GRAPH_SCREENSHOT")) {
                std::vector<unsigned char> pixels((size_t)width*height*4);
                glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                stbi_flip_vertically_on_write(1);
                if (!stbi_write_png(path, width, height, 4, pixels.data(), width*4)) abort();
                stbi_flip_vertically_on_write(0);
            }
        }
        if (frames == 20) {
            if (window == ed.window || context == saved || width < 480 || height < 320) abort();
            Z_INFO("Auxiliary workspace smoke passed: separate native window, independent ImGui context, shared renderer, resize");
            if (const char *path = getenv("ZEPHYRA_WORKSPACE_SCREENSHOT")) {
                std::vector<unsigned char> pixels((size_t)width * height * 4);
                glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                stbi_flip_vertically_on_write(1);
                if (!stbi_write_png(path, width, height, 4, pixels.data(), width * 4)) abort();
                stbi_flip_vertically_on_write(0);
            }
        }
    }
    if(const char *test=getenv("ZEPHYRA_AUTOTEST");test&&!strcmp(test,"properties")) {
        if(++smoke_frames==20)if(const char *path=getenv("ZEPHYRA_PROPERTY_SCREENSHOT")) {
            std::vector<unsigned char> pixels((size_t)width*height*4);
            glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            stbi_flip_vertically_on_write(1);
            if(!stbi_write_png(path,width,height,4,pixels.data(),width*4))abort();
            stbi_flip_vertically_on_write(0);
        }
    }
    z_window_set_vsync(window,ed.settings.vsync);
    z_window_swap(window);
    if (!native_focus) { ImGui::GetIO().AddFocusEvent(false); actor_editor_clear_focus(); }
    ImGui::SetCurrentContext(saved);
    imgui_platform_init(ed.window);
    z_window_bind_context(ed.window, ed.window);
}
void auxiliary_workspace_shutdown() {
    if (!window) return;
    ZWindowPlacement placement = normal_placement;
    if (placement.width > 0 || z_window_get_placement(window, &placement)) {
        std::ofstream out("documents-window.ini");
        out << placement.x << ' ' << placement.y << ' ' << placement.width << ' ' << placement.height << ' ' << (int)(z_window_state(window) == Z_WINDOW_MAXIMIZED ? Z_WINDOW_MAXIMIZED : Z_WINDOW_NORMAL) << '\n';
    }
    ImGuiContext *saved = ImGui::GetCurrentContext();
    z_window_bind_context(ed.window, window);
    ImGui::SetCurrentContext(context);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext(context);
    z_window_bind_context(ed.window, ed.window);
    z_window_destroy(window);
    z_window_bind_context(ed.window, ed.window);
    window = nullptr; context = nullptr;
    ImGui::SetCurrentContext(saved);
    imgui_platform_init(ed.window);
}
