#include "zephyra/diagnostics.h"
#include "zephyra/gl.h"
#include "zephyra/render3d.h"
#include "zephyra/runtime_settings.h"
#include <mutex>
#include <map>
#include <string>
#include <sstream>
#include <vector>
namespace {
#ifndef NDEBUG
struct Allocation {
    size_t size;
    std::string tag;
};
struct Memory {
    std::mutex mutex;
    std::map<void *, Allocation> allocations;
    size_t bytes = 0, peak = 0;
};
Memory &memory() {
    static Memory m;
    return m;
}
thread_local const char *tag = "General";
#endif
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
bool capture = false, frozen = false;
ZDebugFrame frame{}, current{};
int pass = -1;
struct Pending {
    unsigned query[Z_RG_MAX_PASSES * 2]{};
    bool busy = false;
    ZDebugFrame frame{};
};
Pending pending[4];
int active = -1;

#endif
} // namespace
void z_memory_tag(const char *t) {
#ifndef NDEBUG
    tag = t ? t : "General";
#else
    (void)t;
#endif
}
void z_memory_allocated(void *p, size_t n) {
#ifndef NDEBUG
    auto &m = memory();
    std::lock_guard<std::mutex> l(m.mutex);
    if (p) {
        m.allocations[p] = {n, tag};
        m.bytes += n;
        m.peak = std::max(m.peak, m.bytes);
    }
#else
    (void)p;
    (void)n;
#endif
}
void z_memory_freed(void *p) {
#ifndef NDEBUG
    auto &m = memory();
    std::lock_guard<std::mutex> l(m.mutex);
    auto i = m.allocations.find(p);
    if (i != m.allocations.end()) {
        m.bytes -= i->second.size;
        m.allocations.erase(i);
    }
#else
    (void)p;
#endif
}
ZMemorySnapshot z_memory_snapshot() {
#ifndef NDEBUG
    auto &m = memory();
    std::lock_guard<std::mutex> l(m.mutex);
    return {m.bytes, m.peak, m.allocations.size()};
#else
    return {};
#endif
}
bool z_memory_tracking_enabled() {
#ifndef NDEBUG
    return true;
#else
    return false;
#endif
}
static std::map<std::string, ZMemorySnapshot> tags() {
    std::map<std::string, ZMemorySnapshot> result;
#ifndef NDEBUG
    auto &m = memory();
    std::lock_guard<std::mutex> l(m.mutex);
    for (auto &a : m.allocations) {
        auto &s = result[a.second.tag];
        s.live_bytes += a.second.size;
        s.allocations++;
    }
#endif
    return result;
}
int z_memory_tag_count() { return (int)tags().size(); }
const char *z_memory_tag_at(int i, ZMemorySnapshot *s) {
    static thread_local std::string name;
    auto all = tags();
    if (i < 0 || i >= (int)all.size())
        return "";
    auto p = all.begin();
    std::advance(p, i);
    name = p->first;
    if (s)
        *s = p->second;
    return name.c_str();
}
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
void z_debug_capture(bool on, bool freeze) {
    capture = on;
    frozen = freeze;
}
bool z_debug_capturing() { return capture && !frozen; }
void z_debug_graph_begin(const ZRenderGraph *g) {
    if (!capture || frozen)
        return;
    for (auto &p : pending)
        if (p.busy) {
            GLuint ready = 0;
            if (glGetQueryObjectuiv && g_glGetQueryObjectui64v)
                glGetQueryObjectuiv(p.query[p.frame.graph.order[p.frame.graph.pass_count - 1] * 2 + 1],
                                    GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready) {
                p.frame.gpu_ready = true;
                for (int i = 0; i < p.frame.graph.pass_count; i++) {
                    uint64_t a = 0, b = 0;
                    g_glGetQueryObjectui64v(p.query[i * 2], GL_QUERY_RESULT, &a);
                    g_glGetQueryObjectui64v(p.query[i * 2 + 1], GL_QUERY_RESULT, &b);
                    p.frame.gpu_ms[i] = b >= a ? (b - a) / 1000000.0 : 0;
                }
                frame = p.frame;
                p.busy = false;
            }
        }
    current = {};
    current.graph = *g;
    for (int i = 0; i < current.graph.pass_count; i++) {
        current.graph.passes[i].execute = nullptr;
        current.graph.passes[i].context = nullptr;
    }
    active = -1;
    if (g_glQueryCounter && g_glGetQueryObjectui64v && g->pass_count)
        for (int i = 0; i < 4; i++)
            if (!pending[i].busy) {
                active = i;
                if (!pending[i].query[0])
                    glGenQueries(Z_RG_MAX_PASSES * 2, pending[i].query);
                break;
            }
}
void z_debug_pass_begin(int i) {
    if (!capture || frozen)
        return;
    pass = i;
    if (active >= 0)
        g_glQueryCounter(pending[active].query[i * 2], 0x8E28);
}
void z_debug_pass_end(int i) {
    if (!capture || frozen)
        return;
    if (active >= 0)
        g_glQueryCounter(pending[active].query[i * 2 + 1], 0x8E28);
    pass = -1;
}
void z_debug_draw(int n, int instances) {
    if (!capture || frozen || pass < 0)
        return;
    if (current.draw_count < Z_DEBUG_MAX_DRAWS)
        current.draws[current.draw_count++] = {pass, n, instances};
    else
        current.dropped_draws++;
}
void z_debug_graph_end() {
    if (!capture || frozen)
        return;
    if (active >= 0) {
        pending[active].frame = current;
        pending[active].busy = true;
    }
    if (!frame.gpu_ready)
        frame = current;
    active = -1;
}
const ZDebugFrame *z_debug_frame() { return &frame; }
void z_debug_shutdown() {
    for (auto &p : pending) {
        if (p.query[0] && glDeleteQueries)
            glDeleteQueries(Z_RG_MAX_PASSES * 2, p.query);
        p = {};
    }
    frame = {};
    capture = false;
}

static ZDebugQuery queries[64];
static int query_head = 0, query_count = 0;
void z_debug_query(int kind, ZVec3 origin, ZVec3 end, int hits) {
    if (!z_debug_capturing())
        return;
    queries[query_head] = {origin, end, hits, kind};
    query_head = (query_head + 1) % 64;
    if (query_count < 64)
        query_count++;
}
int z_debug_query_count() { return query_count; }
ZDebugQuery z_debug_query_at(int i) {
    return i >= 0 && i < query_count ? queries[(query_head - query_count + i + 64) % 64] : ZDebugQuery{};
}

#else
void z_debug_capture(bool,bool){}
bool z_debug_capturing(){return false;}
void z_debug_graph_begin(const ZRenderGraph*){}
void z_debug_pass_begin(int){}
void z_debug_pass_end(int){}
void z_debug_draw(int,int){}
void z_debug_graph_end(){}
const ZDebugFrame*z_debug_frame(){static const ZDebugFrame empty{};return &empty;}
void z_debug_shutdown(){}
void z_debug_query(int,ZVec3,ZVec3,int){}
int z_debug_query_count(){return 0;}
ZDebugQuery z_debug_query_at(int){return {};}
#endif
