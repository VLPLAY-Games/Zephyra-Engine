#pragma once
#include "zephyra/diagnostics.h"
#include <string>
#include <vector>
struct ConsoleSuggestions {
    std::vector<int> matches;
    bool arguments = false;
};
inline ConsoleSuggestions console_command_suggestions(const char *input) {
    ConsoleSuggestions result;
    std::string text = input ? input : "";
    auto first = text.find_first_not_of(" \t");
    if (first == std::string::npos) return result;
    text.erase(0, first);
    for (char &c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    for (int i = 0; i < z_command_count(); ++i)
        if (std::string(z_command_name(i)).rfind(text, 0) == 0) result.matches.push_back(i);
    if (!result.matches.empty()) return result;
    size_t longest = 0;
    int selected = -1;
    for (int i = 0; i < z_command_count(); ++i) {
        std::string name = z_command_name(i);
        if (text.size() > name.size() && name.size() > longest && text.compare(0, name.size(), name) == 0 &&
            (text[name.size()] == ' ' || text[name.size()] == '\t')) {
            selected = i;
            longest = name.size();
        }
    }
    if (selected >= 0) {
        result.matches.push_back(selected);
        result.arguments = true;
    }
    return result;
}
