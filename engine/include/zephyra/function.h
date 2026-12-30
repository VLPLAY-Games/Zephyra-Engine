#ifndef ZEPHYRA_FUNCTION_H
#define ZEPHYRA_FUNCTION_H
#include "zephyra/script.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_FUNCTION_DEFAULT_WIRE (-16777216.0f)
typedef struct ZFunctionFrame ZFunctionFrame;
typedef struct ZFunctionResult { float value[2]; bool ok; } ZFunctionResult;
/* Shared call frames for interpreted and generated graphs. At most 16 nested
 * calls, four inputs, two outputs; local slots are restored on every exit. */
bool z_function_step(ZGraphCtx*);
void z_function_budget_reset(ZGraphCtx*);
ZFunctionFrame *z_function_enter(ZGraphCtx*,const ZGraphVar*,int,const char*,const float inputs[4]);
ZFunctionResult z_function_leave(ZGraphCtx*,ZFunctionFrame*);
bool z_script_wire_value(ZGraphCtx*,float,int,ZValue*);
float z_script_temporary(ZGraphCtx*,const ZValue*);
float z_sapi_typed_array_get(ZGraphCtx*,float,float);
float z_sapi_typed_array_with(ZGraphCtx*,float,float,float);
float z_sapi_typed_array_length(ZGraphCtx*,float);
float z_sapi_struct_get(ZGraphCtx*,float,const char *field);
float z_sapi_struct_with(ZGraphCtx*,float,const char *field,float value);
float z_sapi_class_literal(ZGraphCtx*,const char*);
float z_sapi_class_match(ZGraphCtx*,float actor,float class_value);
float z_sapi_enum_equal(ZGraphCtx*,float,float);
void z_script_temporaries_clear(ZRuntime*);
#ifdef __cplusplus
}
#endif
#endif
