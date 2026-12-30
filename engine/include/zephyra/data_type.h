#ifndef ZEPHYRA_DATA_TYPE_H
#define ZEPHYRA_DATA_TYPE_H
#include "zephyra/value.h"
#ifdef __cplusplus
extern "C" {
#endif
#define Z_DATA_MEMBERS 16
typedef struct ZDataMember {
    uint32_t id;
    char name[64];
    ZValue value;
    int64_t enum_value;
} ZDataMember;
typedef struct ZDataType {
    char identity[65], name[64];
    bool enumeration;
    int count;
    uint32_t next_id;
    ZDataMember members[Z_DATA_MEMBERS];
} ZDataType;
/* Transactional readers. Stable member IDs survive display-name changes/order.
 * Struct fields are scalar values; recursive/container fields are rejected. */
bool z_data_type_load(ZDataType*,const char *path);
bool z_data_type_save(const ZDataType*,const char *path);
bool z_data_type_valid(const ZDataType*);
bool z_data_type_create(ZDataType*,const char *name,bool enumeration);
bool z_data_value_init(ZValue*,const ZDataType*,const char *asset);
bool z_data_enum_field_pack(char out[64],const ZValue*);
bool z_data_enum_field_unpack(ZValue*,const char*,int64_t,const ZValue *definition);
bool z_data_value_current(const ZValue*);
bool z_data_value_migrate(ZValue*,const ZDataType*);
int z_data_member_index(const ZValue*,uint32_t id);
#ifdef __cplusplus
}
#endif
#endif
