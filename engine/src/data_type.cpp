#include "zephyra/data_type.h"
#include "zephyra/composite.h"
#include "zephyra/package_protection.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <set>
#include <memory>
using Json=nlohmann::json;
bool z_data_type_valid(const ZDataType *t) {
    if(!t||!memchr(t->identity,0,sizeof t->identity)||!t->identity[0]||!memchr(t->name,0,sizeof t->name)||!t->name[0]||t->count<1||t->count>Z_DATA_MEMBERS||!t->next_id)return false;
    std::set<uint32_t> ids;std::set<std::string> names;std::set<int64_t> values;
    for(int i=0;i<t->count;i++) {
        const auto &m=t->members[i];
        if(!m.id||m.id>=t->next_id||!memchr(m.name,0,sizeof m.name)||!m.name[0]||!ids.insert(m.id).second||!names.insert(m.name).second)return false;
        if(t->enumeration) {if(!values.insert(m.enum_value).second)return false;}
        else if(!z_value_valid(&m.value))return false;
        if(!t->enumeration&&m.value.type==Z_VALUE_VEC3)for(int j=0;j<3;j++)if(fabs(m.value.number[j])>3.402823466e38)return false;
    }
    return true;
}
bool z_data_type_create(ZDataType *out,const char *name,bool enumeration) {
    if(!out||!name||!*name||strlen(name)>=64)return false;
    uint8_t key[32];if(!z_package_key_generate(key))return false;
    auto t=std::make_unique<ZDataType>();
    for(int i=0;i<32;i++)snprintf(t->identity+i*2,3,"%02x",key[i]);
    z_package_key_clear(key);snprintf(t->name,sizeof t->name,"%s",name);t->enumeration=enumeration;t->count=1;t->next_id=2;
    t->members[0].id=1;snprintf(t->members[0].name,64,"%s",enumeration?"Value":"Field");
    *out=*t;return true;
}
bool z_data_type_load(ZDataType *out,const char *path) {
    if(!out||!path)return false;
    size_t size=0;char *raw=z_read_file(path,&size);if(!raw)return false;
    Json j=Json::parse(raw,raw+size,nullptr,false);z_free(raw);if(j.is_discarded())return false;
    try {
        if(j.at("format")!="ZTYPE"||j.at("version")!=1)return false;
        auto t=std::make_unique<ZDataType>();
        auto copy=[](char *dst,size_t n,const Json &v){auto s=v.get<std::string>();if(s.size()>=n||s.find('\0')!=std::string::npos)throw std::runtime_error("Invalid text");memcpy(dst,s.c_str(),s.size()+1);};
        copy(t->identity,sizeof t->identity,j.at("id"));copy(t->name,sizeof t->name,j.at("name"));
        auto kind=j.at("kind").get<std::string>();if(kind!="enum"&&kind!="struct")return false;t->enumeration=kind=="enum";
        const auto &members=j.at("members");if(!members.is_array()||members.size()>Z_DATA_MEMBERS)return false;
        for(const auto &m:members) {
            auto &entry=t->members[t->count++];auto id=m.at("id").get<uint64_t>();if(!id||id>UINT32_MAX)return false;entry.id=(uint32_t)id;copy(entry.name,sizeof entry.name,m.at("name"));
            if(t->enumeration)entry.enum_value=m.at("value").get<int64_t>();
            else {auto value=m.at("default").get<std::string>();if(!z_value_decode(&entry.value,value.c_str()))return false;}
        }
        t->next_id=j.at("next_id").get<uint32_t>();
        if(!z_data_type_valid(t.get()))return false;
        *out=*t;return true;
    }catch(...){return false;}
}
static bool schema_acyclic(const ZDataType *type,std::set<std::string> &active,int depth) {
    if(depth>8||!active.insert(type->identity).second)return false;
    bool ok=true;
    if(!type->enumeration)for(int i=0;i<type->count&&ok;i++) {
        const ZValue &v=type->members[i].value;int kind=v.type==Z_VALUE_ARRAY?v.element_type:v.type;
        if(kind!=Z_VALUE_STRUCT&&kind!=Z_VALUE_ENUM)continue;
        auto child=std::make_unique<ZDataType>();ok=v.schema[0]&&z_data_type_load(child.get(),v.schema)&&!strcmp(child->identity,v.identity)&&child->enumeration==(kind==Z_VALUE_ENUM)&&schema_acyclic(child.get(),active,depth+1);
    }
    active.erase(type->identity);return ok;
}
bool z_data_type_save(const ZDataType *t,const char *path) {
    if(!path||!z_data_type_valid(t))return false;
    std::set<std::string> active;if(!schema_acyclic(t,active,0))return false;
    try {
        Json j={{"format","ZTYPE"},{"version",1},{"id",t->identity},{"name",t->name},{"kind",t->enumeration?"enum":"struct"},{"next_id",t->next_id},{"members",Json::array()}};
        for(int i=0;i<t->count;i++) {const auto &m=t->members[i];Json entry={{"id",m.id},{"name",m.name}};
            if(t->enumeration)entry["value"]=m.enum_value;else {char encoded[5000];if(!z_value_encode(&m.value,encoded,sizeof encoded))return false;entry["default"]=encoded;}j["members"].push_back(entry);}
        auto temp=std::filesystem::u8path(std::string(path)+".type-tmp");if(std::filesystem::exists(temp))return false;
        std::ofstream file(temp,std::ios::binary);file<<j.dump(2)<<'\n';file.close();if(!file){std::filesystem::remove(temp);return false;}
        if(!z_replace_file(temp.u8string().c_str(),path)){std::filesystem::remove(temp);return false;}return true;
    }catch(...){return false;}
}
bool z_data_value_init(ZValue *v,const ZDataType *t,const char *asset) {
    if(!v||!asset||strlen(asset)>=sizeof v->schema||!z_data_type_valid(t))return false;
    std::set<std::string> active;if(!schema_acyclic(t,active,0))return false;
    if(!t->enumeration)for(int i=0;i<t->count;i++)if(t->members[i].value.type==Z_VALUE_STRUCT||t->members[i].value.type==Z_VALUE_ARRAY)return z_composite_struct_init(v,t,asset);
    ZValue fresh={};fresh.type=t->enumeration?Z_VALUE_ENUM:Z_VALUE_STRUCT;fresh.count=t->enumeration?1:t->count;
    snprintf(fresh.schema,sizeof fresh.schema,"%s",asset);snprintf(fresh.identity,sizeof fresh.identity,"%s",t->identity);
    for(int i=0;i<(t->enumeration?1:t->count);i++) {
        const auto &m=t->members[i];fresh.member_ids[i]=m.id;fresh.member_types[i]=t->enumeration?Z_VALUE_INT64:m.value.type;
        fresh.number[i]=m.value.number[0];fresh.integer[i]=t->enumeration?m.enum_value:m.value.integer[0];memcpy(fresh.text[i],m.value.text[0],64);
        if(!t->enumeration&&m.value.type==Z_VALUE_ENUM&&!z_data_enum_field_pack(fresh.text[i],&m.value))return false;
        if(!t->enumeration&&m.value.type==Z_VALUE_VEC3)snprintf(fresh.text[i],64,"%.9g %.9g %.9g",(double)(float)m.value.number[0],(double)(float)m.value.number[1],(double)(float)m.value.number[2]);
    }
    *v=fresh;return true;
}
int z_data_member_index(const ZValue *v,uint32_t id) {if(!v||v->type!=Z_VALUE_STRUCT)return -1;for(int i=0;i<v->count;i++)if(v->member_ids[i]==id)return i;return -1;}
bool z_data_value_migrate(ZValue *v,const ZDataType *t) {
    if(!v||!t||strcmp(v->identity,t->identity))return false;
    if(z_value_composite(v))return z_composite_migrate(v,t);
    if(v->type==Z_VALUE_ARRAY&&v->element_type==Z_VALUE_ENUM&&t->enumeration) {
        if(!z_data_type_valid(t))return false;
        ZValue migrated=*v;
        for(int i=0;i<v->count;i++){bool found=false;for(int j=0;j<t->count;j++)if(v->member_ids[i]==t->members[j].id){migrated.integer[i]=t->members[j].enum_value;found=true;break;}if(!found)return false;}
        *v=migrated;return true;
    }
    ZValue fresh;if(!z_data_value_init(&fresh,t,v->schema))return false;
    if(v->type!=fresh.type)return false;
    if(t->enumeration) {
        if(v->type==Z_VALUE_ARRAY)return false;
        for(int i=0;i<t->count;i++)if(v->member_ids[0]==t->members[i].id) {fresh.member_ids[0]=t->members[i].id;fresh.integer[0]=t->members[i].enum_value;*v=fresh;return true;}
        return false;
    }
    for(int i=0;i<fresh.count;i++) {int old=z_data_member_index(v,fresh.member_ids[i]);if(old<0)continue;
        if(v->member_types[old]!=fresh.member_types[i])return false;
        fresh.number[i]=v->number[old];fresh.integer[i]=v->integer[old];memcpy(fresh.text[i],v->text[old],64);
        if(fresh.member_types[i]==Z_VALUE_ENUM) {ZValue entry;if(!z_data_enum_field_unpack(&entry,v->text[old],v->integer[old],&t->members[i].value))return false;
            auto enumeration=std::make_unique<ZDataType>();if(!z_data_type_load(enumeration.get(),entry.schema)||!z_data_value_migrate(&entry,enumeration.get())||!z_data_enum_field_pack(fresh.text[i],&entry))return false;fresh.integer[i]=entry.integer[0];}

    }
    *v=fresh;return true;
}


bool z_data_value_current(const ZValue *v) {
    if(!z_value_valid(v))return false;
    if(v->type!=Z_VALUE_STRUCT&&v->type!=Z_VALUE_ENUM&&!(v->type==Z_VALUE_ARRAY&&(v->element_type==Z_VALUE_ENUM||v->element_type==Z_VALUE_STRUCT)))return true;
    auto type=std::make_unique<ZDataType>();if(!z_data_type_load(type.get(),v->schema))return false;
    if(!type->enumeration)for(int i=0;i<type->count;i++)if(type->members[i].value.type==Z_VALUE_ENUM&&!z_data_value_current(&type->members[i].value))return false;
    ZValue migrated=*v;if(!z_data_value_migrate(&migrated,type.get()))return false;
    char a[5000],b[5000];return z_value_encode(v,a,sizeof a)&&z_value_encode(&migrated,b,sizeof b)&&!strcmp(a,b);
}

/* Compact encoding of a nested enum identity and stable entry ID, not encryption.
 * Generated identities are 32/64 hexadecimal digits; the record fits text[64]. */
bool z_data_enum_field_pack(char out[64],const ZValue *v) {
    if(!out||!z_value_valid(v)||v->type!=Z_VALUE_ENUM)return false;
    size_t length=strlen(v->identity);if(length!=32&&length!=64)return false;
    const char *alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    unsigned bits=0,value=0;size_t at=0;
    for(size_t i=0;i<length;i++){char c=v->identity[i];int nibble=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;if(nibble<0)return false;value=(value<<4)|(unsigned)nibble;bits+=4;while(bits>=6){bits-=6;out[at++]=alphabet[(value>>bits)&63];}}
    if(bits)out[at++]=alphabet[(value<<(6-bits))&63];
    snprintf(out+at,64-at,":%u",v->member_ids[0]);return true;
}
bool z_data_enum_field_unpack(ZValue *out,const char *text,int64_t number,const ZValue *definition) {
    if(!out||!text||!definition||definition->type!=Z_VALUE_ENUM)return false;
    const char *separator=strchr(text,':');if(!separator)return false;size_t count=(size_t)(separator-text),length=count==22?32:count==43?64:0;if(!length)return false;
    const char *alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_",*hex="0123456789abcdef";
    unsigned bits=0,value=0;size_t at=0;char identity[65]={0};
    for(size_t i=0;i<count;i++){const char *p=strchr(alphabet,text[i]);if(!p)return false;value=(value<<6)|(unsigned)(p-alphabet);bits+=6;while(bits>=4&&at<length){bits-=4;identity[at++]=hex[(value>>bits)&15];}}
    if(at!=length||(bits&&(value&((1u<<bits)-1)))||strcmp(identity,definition->identity))return false;
    if(!separator[1])return false;
    for(const char *p=separator+1;*p;p++)if(*p<'0'||*p>'9')return false;
    char *end=nullptr;unsigned long long id=strtoull(separator+1,&end,10);if(!id||id>UINT32_MAX||!end||*end)return false;
    *out=*definition;out->count=1;out->member_ids[0]=(uint32_t)id;out->integer[0]=number;return z_value_valid(out);
}
