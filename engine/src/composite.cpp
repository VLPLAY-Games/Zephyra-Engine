#include "zephyra/composite.h"
#include <nlohmann/json.hpp>
#include <memory>
#include <set>
#include <sstream>
#include <iomanip>
using J=nlohmann::json;
namespace {
constexpr int marker=Z_VALUE_TYPE_COUNT;
bool tree(const ZValue *v){return v&&v->member_types[15]==marker;}
J pack(const ZValue&,int);
bool unpack(const J&,ZValue&,int);
bool inspect(const J &j,int depth,int &nodes) {
    if(depth>8||++nodes>128||!j.is_object()||!j.contains("t")||!j["t"].is_number_integer())return false;
    if(j["t"]<0||j["t"]>=Z_VALUE_TYPE_COUNT)return false;
    int t=j["t"].get<int>();
    if(t==Z_VALUE_STRUCT||t==Z_VALUE_ENUM)if(!j.contains("s")||!j["s"].is_string()||j["s"].get<std::string>().empty()||j["s"].get<std::string>().size()>=256||!j.contains("i")||!j["i"].is_string()||j["i"].get<std::string>().empty()||j["i"].get<std::string>().size()>=65)return false;
    if(t==Z_VALUE_ARRAY||t==Z_VALUE_STRUCT) {
        if(!j.contains("v")||!j["v"].is_array()||j["v"].size()>16)return false;
        if(t==Z_VALUE_STRUCT&&j["v"].empty())return false;
        if(t==Z_VALUE_ARRAY&&(!j.at("e").is_number_integer()||j.at("e")<0||j.at("e")>=Z_VALUE_TYPE_COUNT))return false;
        int element=t==Z_VALUE_ARRAY?j.at("e").get<int>():0;if(element<0||element>=Z_VALUE_TYPE_COUNT||element==Z_VALUE_ARRAY)return false;
        if(t==Z_VALUE_ARRAY&&(element==Z_VALUE_STRUCT||element==Z_VALUE_ENUM))if(!j.at("s").is_string()||!j.at("i").is_string()||j.at("s").get<std::string>().empty()||j.at("i").get<std::string>().empty())return false;
        std::set<uint32_t> ids;
        for(const auto &entry:j["v"]) {
            if(t==Z_VALUE_STRUCT) {auto id=entry.at("k").get<uint64_t>();if(!id||id>UINT32_MAX||!ids.insert((uint32_t)id).second||!inspect(entry.at("v"),depth+1,nodes))return false;}
            else if(entry.at("t")!=element||!inspect(entry,depth+1,nodes)||((element==Z_VALUE_STRUCT||element==Z_VALUE_ENUM)&&(entry.at("i")!=j.at("i")||entry.at("s")!=j.at("s"))))return false;
        }
        return true;
    }
    ZValue scalar{};return unpack(j,scalar,depth)&&z_value_valid(&scalar);
}
std::vector<uint8_t> encode_tree(const J &tree) {
    J root=tree,dictionary=J::array();
    auto intern=[&](auto &&self,J &node)->void {if(node.is_object()){for(auto it=node.begin();it!=node.end();++it){if((it.key()=="s"||it.key()=="i")&&it.value().is_string()){size_t index=0;while(index<dictionary.size()&&dictionary[index]!=it.value())index++;if(index==dictionary.size())dictionary.push_back(it.value());it.value()=index;}else self(self,it.value());}}else if(node.is_array())for(auto &child:node)self(self,child);};intern(intern,root);
    return J::to_cbor(J{{"d",dictionary},{"r",root}});
}
J decode_tree(const uint8_t *first,size_t size) {
    J value=J::from_cbor(first,first+size,true,false);if(value.is_discarded())throw std::runtime_error("Invalid composite CBOR");
    if(value.contains("d")&&value.contains("r")){const auto &dictionary=value.at("d");if(!dictionary.is_array()||dictionary.size()>256)throw std::runtime_error("Invalid composite dictionary");J root=value.at("r");
        auto expand=[&](auto &&self,J &node,int depth)->void {if(depth>32)throw std::runtime_error("Composite depth exceeded");if(node.is_object()){for(auto it=node.begin();it!=node.end();++it){if(it.key()=="s"||it.key()=="i"){if(!it.value().is_number_unsigned())throw std::runtime_error("Invalid dictionary index");size_t index=it.value().get<size_t>();if(index>=dictionary.size()||!dictionary[index].is_string())throw std::runtime_error("Invalid dictionary entry");it.value()=dictionary[index];}else self(self,it.value(),depth+1);}}else if(node.is_array())for(auto &child:node)self(self,child,depth+1);};expand(expand,root,0);return root;
    }return value;
}
J read(const ZValue &v) {
    if(!tree(&v)||v.integer[15]<=0||v.integer[15]>Z_COMPOSITE_BYTES)throw std::runtime_error("Invalid composite storage");
    auto first=reinterpret_cast<const uint8_t*>(v.text);return decode_tree(first,(size_t)v.integer[15]);
}
bool write(const J &j,ZValue &out) {
    int nodes=0;if(!inspect(j,0,nodes)||(j.at("t")!=Z_VALUE_STRUCT&&j.at("t")!=Z_VALUE_ARRAY))return false;
    auto bytes=encode_tree(j);if(bytes.empty()||bytes.size()>Z_COMPOSITE_BYTES)return false;
    ZValue v{};v.type=j.at("t").get<int>();v.element_type=v.type==Z_VALUE_ARRAY?j.at("e").get<int>():0;v.count=(int)j.at("v").size();
    auto schema=j.value("s",std::string{}),identity=j.value("i",std::string{});if(schema.size()>=sizeof v.schema||identity.size()>=sizeof v.identity)return false;
    memcpy(v.schema,schema.c_str(),schema.size()+1);memcpy(v.identity,identity.c_str(),identity.size()+1);v.member_types[15]=marker;v.integer[15]=(int64_t)bytes.size();memcpy(v.text,bytes.data(),bytes.size());out=v;return true;
}
bool unpack(const J &j,ZValue &v,int depth) {
    if(depth>8)return false;
    int t=j.at("t").get<int>();if((t==Z_VALUE_INT64||t==Z_VALUE_ENUM)&&(!j.at("v").is_number_integer()||(j.at("v").is_number_unsigned()&&j.at("v").get<uint64_t>()>INT64_MAX)))return false;
    if(t==Z_VALUE_STRUCT||t==Z_VALUE_ARRAY)return write(j,v);
    v={};v.type=t;
    if(t==Z_VALUE_ENUM){auto s=j.at("s").get<std::string>(),i=j.at("i").get<std::string>();if(s.size()>=256||i.size()>=65)return false;strcpy(v.schema,s.c_str());strcpy(v.identity,i.c_str());v.count=1;auto id=j.at("k").get<uint64_t>();if(!j.at("k").is_number_integer()||!id||id>UINT32_MAX)return false;v.member_ids[0]=(uint32_t)id;v.member_types[0]=Z_VALUE_INT64;v.integer[0]=j.at("v").get<int64_t>();}
    else if(t==Z_VALUE_INT64)v.integer[0]=j.at("v").get<int64_t>();
    else if(t==Z_VALUE_STRING||t==Z_VALUE_ACTOR_CLASS){auto s=j.at("v").get<std::string>();if(s.size()>=64||s.find('\0')!=std::string::npos)return false;strcpy(v.text[0],s.c_str());}
    else if(t==Z_VALUE_VEC3){auto a=j.at("v");if(!a.is_array()||a.size()!=3)return false;for(int i=0;i<3;i++)v.number[i]=a[i].get<double>();}
    else v.number[0]=j.at("v").get<double>();
    return true;
}
J pack(const ZValue &v,int depth) {
    if(depth>8)throw std::runtime_error("Composite depth exceeded");
    if(tree(&v))return read(v);
    if(!z_value_valid(&v))throw std::runtime_error("Invalid value");
    J j={{"t",v.type}};
    if(v.type==Z_VALUE_STRUCT) {
        j["s"]=v.schema;j["i"]=v.identity;j["v"]=J::array();auto type=std::make_unique<ZDataType>();if(!z_data_type_load(type.get(),v.schema))throw std::runtime_error("Missing struct type");
        for(int i=0;i<v.count;i++){ZValue field{};field.type=v.member_types[i];field.number[0]=v.number[i];field.integer[0]=v.integer[i];memcpy(field.text[0],v.text[i],64);
            if(field.type==Z_VALUE_VEC3){float x,y,z;if(sscanf(v.text[i],"%f %f %f",&x,&y,&z)!=3)throw std::runtime_error("Invalid vector");field.number[0]=x;field.number[1]=y;field.number[2]=z;}
            if(field.type==Z_VALUE_ENUM){bool found=false;for(int k=0;k<type->count;k++)if(type->members[k].id==v.member_ids[i])found=z_data_enum_field_unpack(&field,v.text[i],v.integer[i],&type->members[k].value);if(!found)throw std::runtime_error("Invalid enum member");}
            j["v"].push_back({{"k",v.member_ids[i]},{"v",pack(field,depth+1)}});
        }
    }else if(v.type==Z_VALUE_ARRAY) {
        j["e"]=v.element_type;j["s"]=v.schema;j["i"]=v.identity;j["v"]=J::array();
        for(int k=0;k<v.count;k++){ZValue field{};field.type=v.element_type;field.number[0]=v.number[k];field.integer[0]=v.integer[k];memcpy(field.text[0],v.text[k],64);if(field.type==Z_VALUE_ENUM){strcpy(field.schema,v.schema);strcpy(field.identity,v.identity);field.count=1;field.member_ids[0]=v.member_ids[k];field.member_types[0]=Z_VALUE_INT64;}j["v"].push_back(pack(field,depth+1));}
    }else if(v.type==Z_VALUE_ENUM){j["s"]=v.schema;j["i"]=v.identity;j["k"]=v.member_ids[0];j["v"]=v.integer[0];}
    else if(v.type==Z_VALUE_INT64)j["v"]=v.integer[0];else if(v.type==Z_VALUE_STRING||v.type==Z_VALUE_ACTOR_CLASS)j["v"]=v.text[0];else if(v.type==Z_VALUE_VEC3)j["v"]={v.number[0],v.number[1],v.number[2]};else j["v"]=v.number[0];
    return j;
}
bool persistable(const J &j){int t=j.at("t");if((t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)&&j.at("v").get<double>()>0)return false;if(t==Z_VALUE_STRUCT||t==Z_VALUE_ARRAY)for(auto &e:j.at("v"))if(!persistable(t==Z_VALUE_STRUCT?e.at("v"):e))return false;return true;}
}
bool z_value_composite(const ZValue *v){return tree(v);}
bool z_composite_valid(const ZValue *v){try{if(!v||!memchr(v->schema,0,sizeof v->schema)||!memchr(v->identity,0,sizeof v->identity))return false;auto j=read(*v);int n=0;return inspect(j,0,n)&&j.at("t")==v->type&&(v->type!=Z_VALUE_ARRAY||j.at("e")==v->element_type)&&(int)j.at("v").size()==v->count&&j.value("s",std::string{})==v->schema&&j.value("i",std::string{})==v->identity;}catch(...){return false;}}
bool z_composite_encode(const ZValue *v,char *out,size_t cap){try{if(!v||!out||!z_composite_valid(v))return false;auto j=read(*v);if(!persistable(j))return false;auto bytes=encode_tree(j);if(cap<6+bytes.size()*2)return false;memcpy(out,"TREE ",5);const char *hex="0123456789abcdef";size_t at=5;for(auto b:bytes){out[at++]=hex[b>>4];out[at++]=hex[b&15];}out[at]=0;return true;}catch(...){return false;}}
bool z_composite_decode(ZValue *out,const char *text){try{if(!out||!text||strncmp(text,"TREE ",5))return false;std::string s=text+5;while(!s.empty()&&isspace((unsigned char)s.back()))s.pop_back();if(s.empty()||s.size()%2||s.size()>Z_COMPOSITE_BYTES*2)return false;std::vector<uint8_t> bytes;for(size_t i=0;i<s.size();i+=2){auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};int a=digit(s[i]),b=digit(s[i+1]);if(a<0||b<0)return false;bytes.push_back((uint8_t)(a*16+b));}auto j=decode_tree(bytes.data(),bytes.size());ZValue next{};if(j.is_discarded()||!write(j,next)||!persistable(j))return false;*out=next;return true;}catch(...){return false;}}
bool z_composite_struct_init(ZValue *out,const ZDataType *t,const char *path){try{if(!out||!t||!path||!z_data_type_valid(t)||t->enumeration)return false;J j={{"t",Z_VALUE_STRUCT},{"s",path},{"i",t->identity},{"v",J::array()}};for(int i=0;i<t->count;i++)j["v"].push_back({{"k",t->members[i].id},{"v",pack(t->members[i].value,1)}});return write(j,*out);}catch(...){return false;}}
bool z_composite_array_init(ZValue *out,const ZValue *prototype,int count){try{if(!out||!prototype||count<0||count>16)return false;J j={{"t",Z_VALUE_ARRAY},{"e",prototype->type},{"s",prototype->schema},{"i",prototype->identity},{"v",J::array()}};auto value=pack(*prototype,1);for(int i=0;i<count;i++)j["v"].push_back(value);return write(j,*out);}catch(...){return false;}}
bool z_composite_get(const ZValue *v,uint32_t id,int index,ZValue *out){try{if(!v||!out)return false;auto j=pack(*v,0);if(v->type==Z_VALUE_ARRAY){if(index<0||index>=(int)j["v"].size())return false;return unpack(j["v"][index],*out,0);}for(auto &e:j["v"])if(e["k"]==id)return unpack(e["v"],*out,0);return false;}catch(...){return false;}}
bool z_composite_with(const ZValue *v,uint32_t id,int index,const ZValue *value,ZValue *out){try{if(!v||!value||!out)return false;auto j=pack(*v,0),next=pack(*value,1);J *slot=nullptr;if(v->type==Z_VALUE_ARRAY){if(index<0||index>=(int)j["v"].size())return false;slot=&j["v"][index];}else for(auto &e:j["v"])if(e["k"]==id){slot=&e["v"];break;}if(!slot||slot->at("t")!=next.at("t")||slot->value("i",std::string{})!=next.value("i",std::string{})||(value->type==Z_VALUE_ARRAY&&slot->at("e")!=next.at("e")))return false;*slot=next;return write(j,*out);}catch(...){return false;}}
bool z_composite_resize(const ZValue *v,int count,ZValue *out){try{if(!v||!out||v->type!=Z_VALUE_ARRAY||count<0||count>16)return false;auto j=pack(*v,0);auto &values=j["v"];if(count>(int)values.size()){ZValue prototype{};prototype.type=v->element_type;if(prototype.type==Z_VALUE_STRUCT||prototype.type==Z_VALUE_ENUM){auto t=std::make_unique<ZDataType>();if(!z_data_type_load(t.get(),v->schema)||!z_data_value_init(&prototype,t.get(),v->schema))return false;}auto initial=pack(prototype,1);while((int)values.size()<count)values.push_back(initial);}else while((int)values.size()>count)values.erase(values.size()-1);return write(j,*out);}catch(...){return false;}}
bool z_composite_migrate(ZValue *v,const ZDataType *t){try{if(!v||!t||!z_data_type_valid(t)||strcmp(v->identity,t->identity))return false;auto old=read(*v);if(v->type==Z_VALUE_ARRAY){J next=old;for(auto &entry:next["v"]){ZValue child;if(!unpack(entry,child,0)||!z_data_value_migrate(&child,t))return false;entry=pack(child,1);}return write(next,*v);}ZValue defaults;if(!z_composite_struct_init(&defaults,t,v->schema))return false;auto next=read(defaults);for(auto &field:next["v"])for(const auto &previous:old["v"])if(previous["k"]==field["k"]){if(previous["v"].at("t")!=field["v"].at("t")||previous["v"].value("i",std::string{})!=field["v"].value("i",std::string{})||(previous["v"].at("t")==Z_VALUE_ARRAY&&previous["v"].at("e")!=field["v"].at("e")))return false;ZValue child;if(!unpack(previous["v"],child,0))return false;if(child.type==Z_VALUE_STRUCT||child.type==Z_VALUE_ENUM||(child.type==Z_VALUE_ARRAY&&child.schema[0])){auto type=std::make_unique<ZDataType>();if(!z_data_type_load(type.get(),child.schema)||!z_data_value_migrate(&child,type.get()))return false;}field["v"]=pack(child,1);}return write(next,*v);}catch(...){return false;}}

void z_value_dependencies(const ZValue *v,ZValueDependencyFn fn,void *user){try{if(!v||!fn)return;auto j=pack(*v,0);auto visit=[&](auto &&self,const J &part,const std::string &key)->void{if(part.is_string()){auto s=part.get<std::string>();if(!s.empty()&&(key=="s"||s.rfind("Assets/",0)==0||s.rfind("asset:",0)==0))fn(user,s.c_str());}else if(part.is_array()){for(const auto &child:part)self(self,child,"");}else if(part.is_object()){for(auto it=part.begin();it!=part.end();++it)self(self,it.value(),it.key());}};visit(visit,j,"");}catch(...){}}
