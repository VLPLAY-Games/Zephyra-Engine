#include "editor.h"
#include "content_preview.h"
#include "ico_decode.h"
#include "content_search.h"
#include "zephyra/text.h"
#include "zephyra/gl.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <algorithm>
namespace fs = std::filesystem;
namespace {
std::string path, error, audio_path, project;
ZTexture image{};
ZRenderTarget font_target{};
std::vector<unsigned char> bytes;
std::vector<IconFrame> frames;
int frame = 0, voice = 0, font_size = 32, requested_size = 32;
float zoom = 1, volume = .7f, duration = 0;
bool visible = false, fit = true, font_mode = false;
char sample[4096] =
    "Zephyra — Typography\nThe quick brown fox 0123456789\n中文 日本語 한국어\nالعربية עברית — Latin 123";
void load_image() {
    z_texture_destroy(&image);
    error.clear();
    try {
        int w = 0, h = 0;
        unsigned char *rgba = nullptr;
        auto decode = [&](const unsigned char *data, size_t size) {
            int limit = 0;
            glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
            if (!z_image_info(data, size, &w, &h) || w < 1 || h < 1 || w > limit || h > limit ||
                uint64_t(w) * h > 32 * 1024 * 1024)
                throw std::runtime_error("Unsupported image dimensions or preview exceeds GPU / 32 megapixel limit");
            return z_image_decode_rgba(data, size, &w, &h);
        };
        if (!frames.empty()) {
            auto f = frames.at(frame);
            if (bytes[f.offset] == 137 && bytes[f.offset + 1] == 80) {
                rgba = decode(bytes.data() + f.offset, f.bytes);
                if (rgba && (w != f.width || h != f.height)) {
                    z_image_free(rgba);
                    throw std::runtime_error("ICO PNG dimensions differ from directory");
                }
            } else {
                auto pixels = ico_dib(bytes, f);
                image = z_texture_create(pixels.data(), f.width, f.height, true);
                return;
            }
        } else
            rgba = decode(bytes.data(), bytes.size());
        if (!rgba)
            throw std::runtime_error("Image decoding failed");
        if (w > 16384 || h > 16384) {
            z_image_free(rgba);
            throw std::runtime_error("Preview limit: 16384 pixels per axis");
        }
        image = z_texture_create(rgba, w, h, true);
        z_image_free(rgba);
    } catch (const std::exception &e) {
        error = e.what();
    }
}
void stop_audio() {
    if (voice)
        z_audio_stop(voice);
    voice = 0;
    audio_path.clear();
}
} // namespace
void content_audio_toggle(const std::string &p) {
    if (content_audio_playing(p)) {
        stop_audio();
        return;
    }
    stop_audio();
    const ZAudioClip *clip = z_audio_clip_get(p.c_str());
    if (!clip) {
        Z_WARN("Cannot preview audio: %s (import the asset first)", p.c_str());
        return;
    }
    z_audio_set_bus_volume(Z_BUS_EDITOR, volume);
    voice = z_audio_play_asset(p.c_str(),1,Z_BUS_EDITOR);
    audio_path = p;
    duration = clip->duration;
}
void content_audio_preview(const std::string &p,ZAudioPlay settings) {
    stop_audio();const ZAudioClip *clip=z_audio_clip_get(p.c_str());if(!clip)return;
    settings.bus=Z_BUS_EDITOR;z_audio_set_bus_volume(Z_BUS_EDITOR,volume);
    voice=z_audio_play_ex(clip,settings);audio_path=p;duration=clip->duration;
}
bool content_audio_playing(const std::string &p) { return audio_path == p && z_audio_voice_playing(voice); }
void content_preview_poll() {
    std::string cwd = fs::current_path().string();
    if (project != cwd) {
        stop_audio();
        project = cwd;
    }
    if (!audio_path.empty() && !fs::exists(audio_path))
        stop_audio();
}
void content_audio_controls() {
    if (audio_path.empty()) return;
    ImGui::SetNextItemWidth(110);
    if (ImGui::SliderFloat(ed_label("Preview volume"), &volume, 0, 1, "%.2f"))
        z_audio_set_bus_volume(Z_BUS_EDITOR, volume);
    if (!audio_path.empty()) {
        ImGui::SameLine();
        ImGui::Text(ed_text("%s: %s (%.2f s)"), z_audio_voice_playing(voice) ? "Playing" : "Stopped",
                    fs::path(audio_path).filename().string().c_str(), duration);
        ImGui::SameLine();
        if (ImGui::SmallButton(ed_label("Stop preview")))
            stop_audio();
    }
}
void content_preview_open(const std::string &p) {
    path = p;
    visible = true;
    fit = true;
    zoom = 1;
    frame = 0;
    frames.clear();
    bytes.clear();
    error.clear();
    z_texture_destroy(&image);
    auto ext = content_search_fold(fs::path(p).extension().string());
    font_mode = ext == ".ttf" || ext == ".otf" || ext == ".zfont";
    if (font_mode)
        return;
    try {
        if (fs::file_size(p) > 128 * 1024 * 1024)
            throw std::runtime_error("Preview source exceeds 128 MiB");
        std::ifstream f(p, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(f), {});
        if (ext == ".ico")
            frames = ico_frames(bytes);
        load_image();
    } catch (const std::exception &e) {
        error = e.what();
    }
}
void content_preview_panel() {
    if (!visible)
        return;
    ImGui::SetNextWindowSize(ImVec2(760, 560), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ed_label("Asset Preview"), &visible)) {
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted(path.c_str());
    if (font_mode) {
        ImGui::SetNextItemWidth(100);
        ImGui::InputInt(ed_label("Size"), &requested_size);
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Apply size")))
            font_size = std::clamp(requested_size, 6, 128);
        ImGui::InputTextMultiline(ed_label("Sample"), sample, sizeof sample, ImVec2(-1, 115));
        ZFont *font = z_font_get(path.c_str(), float(font_size));
        if (!font)
            ImGui::TextWrapped(ed_text("%s"),ed_text("Cannot load this face (unsupported/corrupt font, or the runtime font cache is full)."));
        else {
            char family[256] = "Unknown", style[256] = "Unknown";
            z_font_face_name(font, false, family, sizeof family);
            z_font_face_name(font, true, style, sizeof style);
            ImGui::Text(ed_text("Family: %s | Available face in file: %s"), family, style);
            ImGui::Text(ed_text("Selected face: %s | %d glyphs | %d px"), fs::path(path).filename().string().c_str(),
                        z_font_glyph_total(font), font_size);
            ImGui::Text(
                "Primary coverage: Latin A %s, CJK U+4E2D %s, Arabic U+0627 %s, Hebrew U+05D0 %s",
                z_font_has_codepoint(font, 'A') ? "yes" : "no", z_font_has_codepoint(font, 0x4e2d) ? "yes" : "no",
                z_font_has_codepoint(font, 0x627) ? "yes" : "no", z_font_has_codepoint(font, 0x5d0) ? "yes" : "no");
            for (int i = 1; z_font_face_path(font, i); ++i)
                ImGui::Text(ed_text("Fallback %d: %s"), i, z_font_face_path(font, i));
            ImGui::TextDisabled(ed_text("%s"),ed_text("One face per TTF/OTF file. Use a .zfont asset to select fallback faces."));
            int w = std::clamp((int)ImGui::GetContentRegionAvail().x, 64, 2048), h = 256;
            ZTextLayout *layout = z_text_layout(font, sample, float(w - 24));
            if (layout) {
                int missing = 0, fallback = 0;
                const ZTextGlyph *g = z_text_glyphs(layout);
                for (int i = 0; i < z_text_glyph_count(layout); ++i) {
                    missing += g[i].glyph == 0;
                    fallback += g[i].font > 0;
                }
                ImGui::Text(ed_text("Shaped glyphs: %d | missing: %d | substituted by fallback: %d"), z_text_glyph_count(layout),
                            missing, fallback);
                if (!font_target.fbo)
                    z_rt_create(&font_target, w, h);
                else
                    z_rt_resize(&font_target, w, h);
                int ww, wh;
                z_window_size(ed.window, &ww, &wh);
                z_rt_bind(&font_target, ww, wh);
                z_renderer_clear({.08f, .08f, .09f, 1});
                z_renderer_begin(z_mat4_ortho(0, float(w), float(h), 0, -1, 1));
                z_text_draw(layout, 12, 12, {1, 1, 1, 1});
                z_renderer_end();
                z_rt_bind(nullptr, ww, wh);
                ImGui::Image((ImTextureID)(intptr_t)font_target.color.id, ImVec2(float(w), float(h)), ImVec2(0, 1),
                             ImVec2(1, 0));
                z_text_free(layout);
            }
        }
    } else if (!error.empty())
        ImGui::TextWrapped(ed_text("%s"), error.c_str());
    else if (image.id) {
        ImGui::Text(ed_text("%s | %d x %d | %zu bytes"), fs::path(path).extension().string().c_str(), image.width, image.height,
                    bytes.size());
        if (!frames.empty()) {
            int old = frame;
            ImGui::SetNextItemWidth(200);
            if (ImGui::BeginCombo(ed_label("ICO frame"), std::to_string(frame + 1).c_str())) {
                for (int i = 0; i < (int)frames.size(); ++i) {
                    std::string label = std::to_string(i + 1) + ": " + std::to_string(frames[i].width) + " x " +
                                        std::to_string(frames[i].height);
                    if (ImGui::Selectable(label.c_str(), frame == i))
                        frame = i;
                }
                ImGui::EndCombo();
            }
            if (old != frame)
                load_image();
        }
        if (ImGui::Button(ed_label("Fit")))
            fit = true;
        ImGui::SameLine();
        if (ImGui::Button(ed_label("1:1"))) {
            fit = false;
            zoom = 1;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180);
        if (ImGui::SliderFloat(ed_label("Zoom"), &zoom, .05f, 16, "%.2fx"))
            fit = false;
        ImGui::TextDisabled(ed_text("%s"),ed_text("Mouse wheel: zoom | middle mouse drag: pan"));
        ImGui::BeginChild(ed_label("Image canvas"), ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImVec2 avail = ImGui::GetContentRegionAvail();
        if (fit)
            zoom = std::max(.01f, std::min(avail.x / image.width, avail.y / image.height));
        if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel) {
            fit = false;
            zoom = std::clamp(zoom * powf(1.15f, ImGui::GetIO().MouseWheel), .05f, 16.f);
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            auto d = ImGui::GetIO().MouseDelta;
            ImGui::SetScrollX(ImGui::GetScrollX() - d.x);
            ImGui::SetScrollY(ImGui::GetScrollY() - d.y);
        }
        ImVec2 p = ImGui::GetCursorScreenPos(), sz(image.width * zoom, image.height * zoom);
        auto dl = ImGui::GetWindowDrawList();
        ImVec2 mn = ImGui::GetWindowPos(), mx(mn.x + ImGui::GetWindowWidth(), mn.y + ImGui::GetWindowHeight());
        // Bound checkerboard work by the visible viewport, even at 16x zoom.
        for (float y = std::max(p.y, mn.y); y < std::min(p.y + sz.y, mx.y); y += 16)
            for (float x = std::max(p.x, mn.x); x < std::min(p.x + sz.x, mx.x); x += 16) {
                int cell = int((x - p.x) / 16) + int((y - p.y) / 16);
                dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + 16, p.x + sz.x), std::min(y + 16, p.y + sz.y)),
                                  cell % 2 ? IM_COL32(105, 105, 105, 255) : IM_COL32(65, 65, 65, 255));
            }
        ImGui::Image((ImTextureID)(intptr_t)image.id, sz);
        ImGui::EndChild();
    }
    ImGui::End();
}
void content_preview_shutdown() {
    visible = false;
    bytes.clear();
    frames.clear();
    stop_audio();
    z_texture_destroy(&image);
    if (font_target.fbo)
        z_rt_destroy(&font_target);
}
