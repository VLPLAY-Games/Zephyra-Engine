#pragma once
#include "zephyra/interface_language.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
/* Explicit opt-in integration fixture, shared by the native Hub and editor.
 * Exercises actual bundled fonts and the same committed-text event bridge as IME. */
inline void interface_smoke_frame(int frame,int language) {
    static char buffers[3][256]{};char *input=buffers[language];
    const int phase=frame%12;
    ImGui::SetNextWindowPos(ImVec2(32,64),ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(680,560),ImGuiCond_Always);
    if(phase<2)ImGui::SetNextWindowFocus();
    ImGui::Begin("Interface acceptance###interface_acceptance",nullptr,ImGuiWindowFlags_NoSavedSettings);
    auto fail=[](const char *message){Z_ERROR("Interface acceptance: %s",message);fflush(stdout);abort();};
    ImGui::PushID(language);
    if(phase==0)input[0]=0;
    if(phase<2)ImGui::SetKeyboardFocusHere();
    ImGui::InputText("UTF-8###entry",input,256);
    if(phase==2) {ZEvent composing{};composing.type=Z_EVENT_COMPOSITION;composing.down=true;snprintf(composing.text,sizeof composing.text,"にほん");imgui_platform_event(composing);ImGui::GetIO().AddInputCharactersUTF8("Русский 日本語");}
    if(phase==4){ZEvent committed{};committed.type=Z_EVENT_COMPOSITION;imgui_platform_event(committed);if(strcmp(input,"Русский 日本語")){Z_ERROR("Interface input received: [%s]",input);fail("UTF-8 commit was lost or duplicated");}}
    for(unsigned codepoint:{0x65e5u,0x672cu,0x8a9eu})if(!ImGui::GetFontBaked()->FindGlyphNoFallback((ImWchar)codepoint))fail("Missing language-name glyph");
    for(const char *english:{"Save","Cancel","Editor Settings","Project Settings","Load / migrate type"}) {
        const char *caption=z_interface_text(language,nullptr,english);
        if(!ImGui::Button(caption)){}ImVec2 size=ImGui::GetItemRectSize();if(size.x<ImGui::CalcTextSize(caption).x)fail("Button label clipped");
    }
    ImGui::BeginChild("catalog",ImVec2(0,0),ImGuiChildFlags_Borders);
    for(int i=phase;i<z_interface_entry_count();i+=12) {
        const char *text=z_interface_entry(i,language+1);ImGui::TextWrapped("%s",text);
        const unsigned char *p=(const unsigned char*)text;
        while(*p){unsigned c=*p++;int extra=0;if(c>=0xf0){c&=7;extra=3;}else if(c>=0xe0){c&=15;extra=2;}else if(c>=0xc0){c&=31;extra=1;}while(extra--&&*p)c=(c<<6)|(*p++&63);if(c>=32&&!ImGui::GetFontBaked()->FindGlyphNoFallback((ImWchar)c))fail("Missing bundled catalog glyph");}
    }
    ImGui::EndChild();ImGui::PopID();ImGui::End();
    if(frame==35)Z_INFO("Interface acceptance passed: en/ru/ja, bundled glyphs, expanded captions and UTF-8 composition/commit bridge");
}
