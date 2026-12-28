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
    if (level == Z_LOG_ERROR || console_log_contains(text, "[error]")) return Z_LOG_ERROR;
    if (level == Z_LOG_WARN || console_log_contains(text, "[warn]") || console_log_contains(text, "[warning]")) return Z_LOG_WARN;
    return level;
}
