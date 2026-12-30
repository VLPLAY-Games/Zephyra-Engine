#ifndef ZEPHYRA_COMPOSITE_H
#define ZEPHYRA_COMPOSITE_H
#include "zephyra/data_type.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Bounded, inline CBOR storage: no owning pointers, safe scene/value copies.
 * Composite trees have at most 8 levels, 128 nodes and 1024 encoded bytes. */
#define Z_COMPOSITE_BYTES (Z_VALUE_ELEMENTS * 64)
bool z_value_composite(const ZValue*);
typedef void (*ZValueDependencyFn)(void*,const char*);
void z_value_dependencies(const ZValue*,ZValueDependencyFn,void*);
bool z_composite_valid(const ZValue*);
bool z_composite_encode(const ZValue*,char*,size_t);
bool z_composite_decode(ZValue*,const char*);
bool z_composite_struct_init(ZValue*,const ZDataType*,const char*);
bool z_composite_array_init(ZValue*,const ZValue *prototype,int count);
bool z_composite_get(const ZValue*,uint32_t member_id,int index,ZValue*);
bool z_composite_with(const ZValue*,uint32_t member_id,int index,const ZValue*,ZValue*);
bool z_composite_resize(const ZValue*,int count,ZValue*);
bool z_composite_migrate(ZValue*,const ZDataType*);
#ifdef __cplusplus
}
#endif
#endif
