#pragma once
#include "console_log.h"
#include <mutex>
#include <utility>
#include <vector>
struct EditorLogLine {
    ZLogLevel level;
    std::string text;
    double time;
};
class EditorLogQueue {
    std::mutex mutex;
    std::vector<EditorLogLine> pending;
    size_t lost = 0;
public:
    static constexpr size_t max_lines = 2000, max_text = 16384;
    void push(ZLogLevel level, const char *message, double time) {
        size_t length = 0;
        if (message) while (length < max_text && message[length]) ++length;
        std::string text(message ? message : "", length);
        if (message && length == max_text && message[length]) text += " [truncated]";
        EditorLogLine line{console_log_severity(level, text), std::move(text), time};
        std::lock_guard<std::mutex> guard(mutex);
        if (pending.size() == max_lines) {
            pending.erase(pending.begin(), pending.begin() + 500);
            lost += 500;
        }
        pending.push_back(std::move(line));
    }
    std::vector<EditorLogLine> drain(size_t &dropped) {
        std::lock_guard<std::mutex> guard(mutex);
        std::vector<EditorLogLine> result;
        result.swap(pending);
        dropped = lost;
        lost = 0;
        return result;
    }
    void clear() {
        std::lock_guard<std::mutex> guard(mutex);
        pending.clear();
        lost = 0;
    }
};
