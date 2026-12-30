#ifndef ZEPHYRA_VALUE_H
#define ZEPHYRA_VALUE_H
#include "zephyra/core.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Stable, bounded value storage, no owning pointers. Numeric wires use float;
 * named typed values and copies preserve double / int64 precision. */
typedef enum ZValueType {
    Z_VALUE_FLOAT,
    Z_VALUE_INT,
    Z_VALUE_BOOL,
    Z_VALUE_CHAR,
    Z_VALUE_STRING,
    Z_VALUE_ENTITY,
    Z_VALUE_VEC3,
    Z_VALUE_ARRAY,
    Z_VALUE_DOUBLE,
    Z_VALUE_INT64,
    Z_VALUE_ACTOR_CLASS,
    Z_VALUE_WIDGET,
    Z_VALUE_STRUCT,
    Z_VALUE_ENUM,
    Z_VALUE_TYPE_COUNT
} ZValueType;
#define Z_VALUE_ELEMENTS 16
typedef struct ZValue {
    int type, element_type, count;
    char schema[256], identity[65];
    uint32_t member_ids[Z_VALUE_ELEMENTS];
    int member_types[Z_VALUE_ELEMENTS];
    double number[Z_VALUE_ELEMENTS];
    int64_t integer[Z_VALUE_ELEMENTS];
    char text[Z_VALUE_ELEMENTS][64];
} ZValue;
const char *z_value_type_name(int type);
bool z_value_valid(const ZValue *value);
void z_value_number(ZValue *value, double number, int index);
/* Stable textual encoding (hex UTF-8 strings, decimal numbers); cap >= 5000. */
bool z_value_encode(const ZValue *value, char *out, size_t cap);
bool z_value_decode(ZValue *value, const char *text);
#ifdef __cplusplus
}
#endif
#endif
