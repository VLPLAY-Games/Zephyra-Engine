#include "zephyra/render_graph.h"
#include <string.h>
#include "zephyra/diagnostics.h"
void z_rg_init(ZRenderGraph *g) { memset(g, 0, sizeof *g); }
int z_rg_resource(ZRenderGraph *g, const char *name, bool imported) {
    g->compiled = false;
    if (g->resource_count == Z_RG_MAX_RESOURCES) { g->error = "Too many render resources"; return -1; }
    int i = g->resource_count++;
    g->resources[i] = (ZRGResource){name, imported, -1, -1};
    return i;
}
int z_rg_pass(ZRenderGraph *g, const char *name, uint32_t reads, uint32_t writes, ZRGExecute execute, void *context) {
    g->compiled = false;
    if (g->pass_count == Z_RG_MAX_PASSES || !execute) { g->error = "Invalid render pass"; return -1; }
    int i = g->pass_count++;
    g->passes[i] = (ZRGPass){name, reads, writes, 0, execute, context};
    return i;
}
bool z_rg_depend(ZRenderGraph *g, int pass, int dependency) {
    g->compiled = false;
    if (pass < 0 || dependency < 0 || pass >= g->pass_count || dependency >= g->pass_count) {
        g->error = "Invalid render dependency"; return false;
    }
    g->passes[pass].dependencies |= Z_RG_BIT(dependency);
    return true;
}
bool z_rg_compile(ZRenderGraph *g) {
    g->compiled = false;
    if (g->error) return false;
    uint32_t valid = g->resource_count == 32 ? UINT32_MAX : (Z_RG_BIT(g->resource_count) - 1);
    uint32_t initialized = 0, edges[Z_RG_MAX_PASSES] = {0};
    for (int r = 0; r < g->resource_count; r++) {
        g->resources[r].first_use = g->resources[r].last_use = -1;
        if (g->resources[r].imported) initialized |= Z_RG_BIT(r);
    }
    for (int i = 0; i < g->pass_count; i++) {
        ZRGPass *p = &g->passes[i];
        if ((p->reads | p->writes) & ~valid) { g->error = "Unknown render resource"; return false; }
        if (p->reads & ~initialized) { g->error = "Read before resource initialization"; return false; }
        initialized |= p->writes;
        edges[i] = p->dependencies;
        for (int j = 0; j < i; j++) {
            ZRGPass *q = &g->passes[j];
            if ((q->writes & (p->reads | p->writes)) || (q->reads & p->writes)) edges[i] |= Z_RG_BIT(j);
        }
    }
    uint32_t done = 0;
    for (int slot = 0; slot < g->pass_count; slot++) {
        int found = -1;
        for (int i = 0; i < g->pass_count; i++)
            if (!(done & Z_RG_BIT(i)) && !(edges[i] & ~done)) { found = i; break; }
        if (found < 0) { g->error = "Render graph cycle"; return false; }
        g->order[slot] = found; done |= Z_RG_BIT(found);
        ZRGPass *p = &g->passes[found];
        for (int r = 0; r < g->resource_count; r++) if ((p->reads | p->writes) & Z_RG_BIT(r)) {
            if (g->resources[r].first_use < 0) g->resources[r].first_use = slot;
            g->resources[r].last_use = slot;
        }
    }
    g->compiled = true; return true;
}
bool z_rg_execute(ZRenderGraph *g) {
    if (!g->compiled && !z_rg_compile(g)) return false;
#if !defined(NDEBUG) || defined(ZEPHYRA_EDITOR_DIAGNOSTICS)
    bool debug=z_debug_capturing();if(debug)z_debug_graph_begin(g);
    for (int i = 0; i < g->pass_count; i++) {int index=g->order[i]; ZRGPass *p = &g->passes[index];if(debug)z_debug_pass_begin(index); p->execute(p->context);if(debug)z_debug_pass_end(index); }
    if(debug)z_debug_graph_end();
#else
    for(int i=0;i<g->pass_count;i++){ZRGPass*p=&g->passes[g->order[i]];p->execute(p->context);}
#endif
    return true;
}
