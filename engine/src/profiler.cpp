#include "zephyra/profiler.h"
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
namespace {
struct State {
    std::atomic<bool> on{false};
    std::mutex mutex;
    bool in_frame = false;
    uint64_t epoch = 0;
    double start = 0, last = 0;
    std::vector<ZProfScope> current, done;
    float history[Z_PROF_HISTORY]{};
    int head = 0, count = 0;
};
State &state() {
    static State s;
    return s;
}
struct Open {
    int index;
    double start;
    uint64_t epoch;
};
thread_local std::vector<Open> stack;
} // namespace
void z_prof_set_enabled(bool on) { state().on = on; }
bool z_prof_enabled() { return state().on; }
void z_prof_frame_begin() {
    auto &s = state();
    if (!s.on)
        return;
    std::lock_guard<std::mutex> lock(s.mutex);
    s.epoch++;
    s.in_frame = true;
    s.current.clear();
    s.start = z_time_now();
    stack.clear();
}
void z_prof_frame_end() {
    auto &s = state();
    if (!s.on)
        return;
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.in_frame)
        return;
    s.in_frame = false;
    s.last = (z_time_now() - s.start) * 1000;
    s.done = s.current;
    s.history[s.head] = s.last;
    s.head = (s.head + 1) % Z_PROF_HISTORY;
    s.count = std::min(s.count + 1, Z_PROF_HISTORY);
}
void z_prof_begin(const char *name) {
    auto &s = state();
    if (!s.on)
        return;
    std::lock_guard<std::mutex> lock(s.mutex);
    uint64_t thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
    int index = -1;
    if (s.in_frame) {
        for (size_t i = 0; i < s.current.size(); i++)
            if (s.current[i].thread == thread && s.current[i].depth == (int)stack.size() &&
                !strcmp(s.current[i].name, name)) {
                index = (int)i;
                break;
            }
        if (index < 0 && s.current.size() < Z_PROF_MAX_SCOPES) {
            index = (int)s.current.size();
            s.current.push_back({name, 0, (int)stack.size(), 0, thread});
        }
    }
    stack.push_back({index, z_time_now(), s.in_frame ? s.epoch : 0});
}
void z_prof_end() {
    auto &s = state();
    if (!s.on || stack.empty())
        return;
    auto o = stack.back();
    stack.pop_back();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.in_frame || !o.epoch || o.epoch != s.epoch)
        return;
    if (o.index >= 0 && o.index < (int)s.current.size()) {
        auto &scope = s.current[o.index];
        scope.ms += (z_time_now() - o.start) * 1000;
        scope.calls++;
    }
}
int z_prof_scope_count() {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return (int)s.done.size();
}
ZProfScope z_prof_scope(int i) {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return i >= 0 && i < (int)s.done.size() ? s.done[i] : ZProfScope{"", 0, 0, 0, 0};
}
double z_prof_frame_ms() {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.last;
}
int z_prof_history(float *out, int max) {
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    int n = std::min(max, s.count);
    for (int i = 0; i < n; i++)
        out[i] = s.history[(s.head - n + i + Z_PROF_HISTORY) % Z_PROF_HISTORY];
    return n;
}
