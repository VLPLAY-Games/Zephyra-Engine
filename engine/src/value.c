#include "zephyra/value.h"
#include <stdio.h>
#include <limits.h>
#include <inttypes.h>
#include <ctype.h>
const char *z_value_type_name(int t) {
    static const char *names[] = {"Float",           "Integer", "Boolean", "Char",   "String",
                                  "Actor reference", "Vector3", "Array",   "Double", "Int64"};
    return t >= 0 && t < 10 ? names[t] : "Invalid";
}
bool z_value_valid(const ZValue *v) {
    if (!v || v->type < 0 || v->type > 9 || v->element_type < 0 || v->element_type > 9 ||
        v->element_type == Z_VALUE_ARRAY || v->count < 0 || v->count > Z_VALUE_ELEMENTS)
        return false;
    for (int i = 0; i < Z_VALUE_ELEMENTS; i++)
        if (!isfinite(v->number[i]) || !memchr(v->text[i], 0, 64))
            return false;
    return true;
}
void z_value_number(ZValue *v, double n, int i) {
    if (!v || i < 0 || i >= Z_VALUE_ELEMENTS || !isfinite(n))
        return;
    int t = v->type == Z_VALUE_ARRAY ? v->element_type : v->type;
    if (t == Z_VALUE_BOOL)
        n = n != 0;
    else if (t == Z_VALUE_CHAR)
        n = trunc(fmax(0, fmin(0x10ffff, n)));
    else if (t == Z_VALUE_INT)
        n = trunc(fmax(INT32_MIN, fmin(INT32_MAX, n)));
    else if (t == Z_VALUE_ENTITY)
        n = trunc(fmax(0, fmin(UINT32_MAX, n)));
    else if (t == Z_VALUE_INT64)
        n = trunc(fmax(-9007199254740991.0, fmin(9007199254740991.0, n)));
    v->number[i] = n;
    if (t == Z_VALUE_INT64)
        v->integer[i] = (int64_t)n;
}
bool z_value_encode(const ZValue *v, char *out, size_t cap) {
    if (!z_value_valid(v) || cap < 5000)
        return false;
    int at = snprintf(out, cap, "%d %d %d", v->type, v->element_type, v->count);
    for (int i = 0; i < Z_VALUE_ELEMENTS; i++) {
        at += snprintf(out + at, cap - at, " %.17g %" PRId64 " ", v->number[i], v->integer[i]);
        if (!v->text[i][0])
            out[at++] = '-';
        else
            for (const unsigned char *p = (const unsigned char *)v->text[i]; *p; p++)
                at += snprintf(out + at, cap - at, "%02x", *p);
    }
    out[at] = 0;
    return true;
}
bool z_value_decode(ZValue *v, const char *s) {
    ZValue n = {0};
    int used = 0;
    if (sscanf(s, "%d %d %d%n", &n.type, &n.element_type, &n.count, &used) != 3)
        return false;
    s += used;
    for (int i = 0; i < Z_VALUE_ELEMENTS; i++) {
        char hex[128];
        if (sscanf(s, " %lf %" SCNd64 " %127s%n", &n.number[i], &n.integer[i], hex, &used) != 3)
            return false;
        s += used;
        if (strcmp(hex, "-")) {
            size_t len = strlen(hex);
            if (len % 2 || len > 126)
                return false;
            for (size_t k = 0; k < len; k += 2) {
                unsigned c;
                if (!isxdigit((unsigned char)hex[k]) || !isxdigit((unsigned char)hex[k + 1]))
                    return false;
                if (sscanf(hex + k, "%2x", &c) != 1 || c == 0)
                    return false;
                n.text[i][k / 2] = (char)c;
            }
        }
    }
    if (!z_value_valid(&n))
        return false;
    *v = n;
    return true;
}
