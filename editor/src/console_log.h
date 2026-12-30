#pragma once
#include "zephyra/core.h"
#include <algorithm>
#include <string>
inline bool console_log_contains(const std::string &text, const std::string &tag) {
    return std::search(text.begin(), text.end(), tag.begin(), tag.end(), [](unsigned char a, unsigned char b) {
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        return a == b;
    }) != text.end();
}
inline ZLogLevel console_log_severity(ZLogLevel level, const std::string &text) {
    return z_log_effective_level(level,text.c_str());
}
