#include "editor.h"
#include "zephyra/interface_language.h"

const char *ed_text(const char *english) {
    return z_interface_text(editor_preferences.language,nullptr,english);
}

const char *ed_label(const char *english) {
    static thread_local std::string labels[64];static thread_local unsigned next=0;
    auto &label=labels[next++%64];label=ed_text(english);
    if(strcmp(label.c_str(),english)) {label+="###";label+=english;}
    return label.c_str();
}

bool ed_combo(const char *label,int *selected,const char* const items[],int count,int height) {
    std::vector<const char*> translated;translated.reserve(count);
    for(int i=0;i<count;i++)translated.push_back(ed_text(items[i]));
    return ImGui::Combo(ed_label(label),selected,translated.data(),count,height);
}
bool ed_combo(const char *label,int *selected,const char *items,int height) {
    std::vector<const char*> translated;
    for(const char *p=items;*p;p+=strlen(p)+1)translated.push_back(ed_text(p));
    return ImGui::Combo(ed_label(label),selected,translated.data(),(int)translated.size(),height);
}
