/* Small backend-independent render graph. Resources are logical handles; the backend
 * owns their storage. Passes declare reads/writes in submission order. Compilation
 * derives RAW/WAR/WAW edges and resource lifetimes before any callback can run. */
#ifndef ZEPHYRA_RENDER_GRAPH_H
#define ZEPHYRA_RENDER_GRAPH_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define Z_RG_MAX_RESOURCES 32
#define Z_RG_MAX_PASSES 32
#define Z_RG_BIT(resource) (UINT32_C(1) << (resource))
typedef void (*ZRGExecute)(void *context);
typedef struct ZRGResource { const char *name; bool imported; int first_use, last_use; } ZRGResource;
typedef struct ZRGPass {
    const char *name;
    uint32_t reads, writes, dependencies;
    ZRGExecute execute;
    void *context;
} ZRGPass;
typedef struct ZRenderGraph {
    ZRGResource resources[Z_RG_MAX_RESOURCES];
    ZRGPass passes[Z_RG_MAX_PASSES];
    int resource_count, pass_count, order[Z_RG_MAX_PASSES];
    bool compiled;
    const char *error;
} ZRenderGraph;
void z_rg_init(ZRenderGraph *g);
int z_rg_resource(ZRenderGraph *g, const char *name, bool imported);
int z_rg_pass(ZRenderGraph *g, const char *name, uint32_t reads, uint32_t writes, ZRGExecute execute, void *context);
/* Explicit ordering in addition to resource hazards. Supports forward references
 * to already registered passes; cycles fail compilation without executing work. */
bool z_rg_depend(ZRenderGraph *g, int pass, int dependency);
bool z_rg_compile(ZRenderGraph *g);
bool z_rg_execute(ZRenderGraph *g);
#ifdef __cplusplus
}
#endif
#endif
