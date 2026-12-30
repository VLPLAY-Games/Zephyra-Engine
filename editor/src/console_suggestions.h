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
    result.matches.resize(z_command_count());
    int count=z_command_suggest(input,result.matches.data(),(int)result.matches.size(),&result.arguments);
    result.matches.resize(count);
    return result;
}
