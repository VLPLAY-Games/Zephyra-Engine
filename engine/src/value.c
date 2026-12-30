#include "zephyra/value.h"
#include "zephyra/composite.h"
#include <stdio.h>
#include <limits.h>
#include <inttypes.h>
#include <ctype.h>
const char *z_value_type_name(int t) {
    static const char *names[] = {"Float",           "Integer", "Boolean", "Char",   "String",
                                  "Actor reference", "Vector3", "Array",   "Double", "Int64", "Actor Class", "UI Widget Reference", "Struct", "Enum"};
    return t >= 0 && t < Z_VALUE_TYPE_COUNT ? names[t] : "Invalid";
}
bool z_value_valid(const ZValue *v) {
    if(v&&z_value_composite(v)){if(!memchr(v->schema,0,sizeof v->schema)||!memchr(v->identity,0,sizeof v->identity))return false;return z_composite_valid(v);}
    if (!v || v->type < 0 || v->type >= Z_VALUE_TYPE_COUNT || v->element_type < 0 || v->element_type >= Z_VALUE_TYPE_COUNT ||
        v->element_type == Z_VALUE_ARRAY || v->count < 0 || v->count > Z_VALUE_ELEMENTS)
        return false;
    for(int i=0;i<Z_VALUE_ELEMENTS;i++)if(!isfinite(v->number[i])||!memchr(v->text[i],0,64))return false;
    if(!memchr(v->schema,0,sizeof v->schema)||!memchr(v->identity,0,sizeof v->identity))return false;
    if((v->type==Z_VALUE_STRUCT||v->type==Z_VALUE_ENUM)&&(!v->schema[0]||!v->identity[0]))return false;
    if(v->type==Z_VALUE_ARRAY && v->element_type==Z_VALUE_STRUCT)return false;
    if(v->type==Z_VALUE_ENUM&&(v->count!=1||!v->member_ids[0]))return false;
    if(v->type==Z_VALUE_STRUCT) {
        if(v->count<1)return false;
        for(int i=0;i<v->count;i++) {
            int t=v->member_types[i];if(!v->member_ids[i]||t==Z_VALUE_ARRAY||t==Z_VALUE_STRUCT)return false;
            if(t==Z_VALUE_ENUM){const char *p=strchr(v->text[i],':');if(!p||(p-v->text[i]!=22&&p-v->text[i]!=43)||!p[1])return false;for(p++;*p;p++)if(!isdigit((unsigned char)*p))return false;}
            if(t==Z_VALUE_VEC3){float x,y,z;int used=0;if(sscanf(v->text[i],"%f %f %f%n",&x,&y,&z,&used)!=3||v->text[i][used]||!isfinite(x)||!isfinite(y)||!isfinite(z))return false;}
            for(int j=0;j<i;j++)if(v->member_ids[j]==v->member_ids[i])return false;
        }
    }
    if(v->type==Z_VALUE_ARRAY&&v->element_type==Z_VALUE_ENUM){if(!v->schema[0]||!v->identity[0])return false;for(int i=0;i<v->count;i++)if(!v->member_ids[i])return false;}
    for(int i=0;i<Z_VALUE_ELEMENTS;i++)if(v->member_types[i]<0||v->member_types[i]>=Z_VALUE_TYPE_COUNT)return false;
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
    else if (t == Z_VALUE_ENTITY || t == Z_VALUE_WIDGET)
        n = trunc(fmax(-1, fmin(16777215, n)));
    else if (t == Z_VALUE_INT64)
        n = trunc(fmax(-9007199254740991.0, fmin(9007199254740991.0, n)));
    v->number[i] = n;
    if (t == Z_VALUE_INT64)
        v->integer[i] = (int64_t)n;
}
bool z_value_encode(const ZValue *v, char *out, size_t cap) {
    if(z_value_composite(v))return z_composite_encode(v,out,cap);
    if (!z_value_valid(v) || cap < 5000)
        return false;
    for(int i=0;i<(v->type==Z_VALUE_ARRAY||v->type==Z_VALUE_STRUCT?v->count:1);i++) {
        int t=v->type==Z_VALUE_ARRAY?v->element_type:v->type==Z_VALUE_STRUCT?v->member_types[i]:v->type;
        if((t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)&&v->number[i]>0)return false;
    }
    int at = snprintf(out, cap, "%d %d %d", v->type, v->element_type, v->count);
    for (int i = 0; i < Z_VALUE_ELEMENTS; i++) {
        at += snprintf(out + at, cap - at, " %.17g %" PRId64 " ", v->number[i], v->integer[i]);
        if (!v->text[i][0])
            out[at++] = '-';
        else
            for (const unsigned char *p = (const unsigned char *)v->text[i]; *p; p++)
                at += snprintf(out + at, cap - at, "%02x", *p);
    }
    if(v->schema[0]||v->identity[0]) {
        at+=snprintf(out+at,cap-at," schema ");
        const char *parts[]={v->schema,v->identity};
        for(int j=0;j<2;j++){if(!parts[j][0])out[at++]='-';else for(const unsigned char *p=(const unsigned char*)parts[j];*p;p++)at+=snprintf(out+at,cap-at,"%02x",*p);out[at++]=' ';}
        for(int i=0;i<Z_VALUE_ELEMENTS;i++)at+=snprintf(out+at,cap-at,"%u %d ",v->member_ids[i],v->member_types[i]);
    }
    out[at] = 0;
    return true;
}
bool z_value_decode(ZValue *v, const char *s) {
    if(!v||!s)return false;
    if(!strncmp(s,"TREE ",5))return z_composite_decode(v,s);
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
    while(isspace((unsigned char)*s))s++;
    if(*s) {
        char schema[512],identity[130];
        if(sscanf(s,"schema %511s %129s%n",schema,identity,&used)!=2)return false;
        s+=used;
        char *dest[]={n.schema,n.identity};char *src[]={schema,identity};size_t caps[]={sizeof n.schema,sizeof n.identity};
        for(int j=0;j<2;j++)if(strcmp(src[j],"-")) {
            size_t len=strlen(src[j]);if(len%2||len/2>=caps[j])return false;
            for(size_t k=0;k<len;k+=2){unsigned c;if(!isxdigit((unsigned char)src[j][k])||!isxdigit((unsigned char)src[j][k+1])||sscanf(src[j]+k,"%2x",&c)!=1||!c)return false;dest[j][k/2]=(char)c;}
        }
        for(int i=0;i<Z_VALUE_ELEMENTS;i++){if(sscanf(s," %" SCNu32 " %d%n",&n.member_ids[i],&n.member_types[i],&used)!=2)return false;
        s+=used;}
        while(isspace((unsigned char)*s))s++;
        if(*s)return false;
    }
    if (!z_value_valid(&n))
        return false;
    *v = n;
    return true;
}
