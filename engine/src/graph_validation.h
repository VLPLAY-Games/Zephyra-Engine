#ifndef Z_GRAPH_VALIDATION_INTERNAL_H
#define Z_GRAPH_VALIDATION_INTERNAL_H
#include "zephyra/graph.h"
/* Shared resolver/type checks for code generation and interpreted execution.
 * out must be initialized; failure preserves it. No C11 text is generated. */
bool z_graph_resolve_checked(const ZGraph *graph,ZGraph *out,int *problem_node,char *error,size_t capacity);
#endif
