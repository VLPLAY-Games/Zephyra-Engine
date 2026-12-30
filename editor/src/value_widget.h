#pragma once
#include "editor.h"
#include "zephyra/data_type.h"
#include "zephyra/composite.h"
#include <memory>
inline bool value_widget(ZValue &v,bool locked=false,int depth=0) {
    if(depth>8){ImGui::TextUnformatted(ed_text("Composite depth limit exceeded"));return false;}
    bool changed = false;
    int type = v.type;
    if (!locked && ImGui::BeginCombo(ed_label("Type"), ed_text(z_value_type_name(type)))) {
        for (int t = 0; t < Z_VALUE_TYPE_COUNT; t++)
            if (ImGui::Selectable(ed_text(z_value_type_name(t)), t == type)) {
                v = {};
                v.type = t;
                v.count = t == Z_VALUE_ARRAY ? 1 : 0;
                if(t==Z_VALUE_ENTITY || t==Z_VALUE_WIDGET)v.number[0]=-1;
                changed = true;
            }
        ImGui::EndCombo();
    }
    if(v.type==Z_VALUE_STRUCT||v.type==Z_VALUE_ENUM) {
        if(!locked)changed|=ImGui::InputText(ed_label("Type asset"),v.schema,sizeof v.schema);
        if(ImGui::Button(ed_label("Load / migrate type"))) {auto type=std::make_unique<ZDataType>();
            if(z_data_type_load(type.get(),v.schema)) {if(!v.identity[0])changed|=z_data_value_init(&v,type.get(),v.schema);else changed|=z_data_value_migrate(&v,type.get());}}
        ImGui::SameLine();if(ImGui::Button(ed_label("Reset to type defaults"))) {auto type=std::make_unique<ZDataType>();if(z_data_type_load(type.get(),v.schema))changed|=z_data_value_init(&v,type.get(),v.schema);}
        if(!v.identity[0]){ImGui::TextUnformatted(ed_text("Load a valid type asset before saving."));return changed;}
        if(v.type==Z_VALUE_ENUM) {auto type=std::make_unique<ZDataType>();if(z_data_type_load(type.get(),v.schema)&&type->enumeration) {
            if(ImGui::BeginCombo(ed_label("Value"),std::to_string(v.integer[0]).c_str())) {for(int i=0;i<type->count;i++)if(ImGui::Selectable(type->members[i].name,v.member_ids[0]==type->members[i].id)) {v.member_ids[0]=type->members[i].id;v.integer[0]=type->members[i].enum_value;changed=true;}ImGui::EndCombo();}}
            return changed;}
    }
    if(z_value_composite(&v)) {
        if(v.type==Z_VALUE_STRUCT) {
            auto owner=std::make_unique<ZDataType>();if(!z_data_type_load(owner.get(),v.schema)){ImGui::TextUnformatted(ed_text("Invalid / missing asset"));return changed;}
            for(int i=0;i<owner->count;i++){ZValue child;if(!z_composite_get(&v,owner->members[i].id,-1,&child))continue;ImGui::PushID((int)owner->members[i].id);
                if(ImGui::TreeNode(owner->members[i].name)){if(value_widget(child,true,depth+1)){ZValue next;if(z_composite_with(&v,owner->members[i].id,-1,&child,&next)){v=next;changed=true;}else ImGui::TextUnformatted(ed_text("Composite storage budget exceeded"));}ImGui::TreePop();}ImGui::PopID();}
        }else {
            int length=v.count;if(ImGui::SliderInt(ed_label("Length"),&length,0,Z_VALUE_ELEMENTS)){ZValue next;if(z_composite_resize(&v,length,&next)){v=next;changed=true;}}
            for(int i=0;i<v.count;i++){ZValue child;if(!z_composite_get(&v,0,i,&child))continue;ImGui::PushID(i);if(ImGui::TreeNode("##element","[%d]",i)){if(value_widget(child,true,depth+1)){ZValue next;if(z_composite_with(&v,0,i,&child,&next)){v=next;changed=true;}}ImGui::TreePop();}ImGui::PopID();}
        }
        return changed;
    }
    int n = v.type==Z_VALUE_STRUCT?v.count:v.type == Z_VALUE_VEC3 ? 3 : 1;
    if (v.type == Z_VALUE_ARRAY) {
        if (!locked && ImGui::BeginCombo(ed_label("Element type"), ed_text(z_value_type_name(v.element_type)))) {
            for (int t = 0; t < Z_VALUE_TYPE_COUNT; t++)
                if (t != Z_VALUE_ARRAY &&
                    ImGui::Selectable(ed_text(z_value_type_name(t)), v.element_type == t)) {
                    int count=v.count;v={};v.type=Z_VALUE_ARRAY;v.element_type=t;v.count=count;
                    if(t==Z_VALUE_VEC3){ZValue prototype{};prototype.type=Z_VALUE_VEC3;z_composite_array_init(&v,&prototype,count);}
                    if(t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET)for(int i=0;i<Z_VALUE_ELEMENTS;i++)v.number[i]=-1;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        if(z_value_composite(&v))return true;
        if(v.element_type==Z_VALUE_STRUCT) {
            if(!locked)changed|=ImGui::InputText(ed_label("Type asset"),v.schema,sizeof v.schema);
            if(ImGui::Button(ed_label("Load / migrate type"))) {auto type=std::make_unique<ZDataType>();ZValue prototype,next;if(z_data_type_load(type.get(),v.schema)&&!type->enumeration&&z_data_value_init(&prototype,type.get(),v.schema)&&z_composite_array_init(&next,&prototype,v.count)){v=next;return true;}}
            ImGui::TextUnformatted(ed_text("Load a valid type asset before saving."));return changed;
        }
        changed |= ImGui::SliderInt(ed_label("Length"), &v.count, 0, Z_VALUE_ELEMENTS);
        n = v.count;
    }
    std::unique_ptr<ZDataType> enum_type;
    if(v.type==Z_VALUE_ARRAY&&v.element_type==Z_VALUE_ENUM) {
        changed|=ImGui::InputText(ed_label("Type asset"),v.schema,sizeof v.schema);
        if(ImGui::Button(ed_label("Load / migrate type"))) {
            auto type=std::make_unique<ZDataType>();
            if(z_data_type_load(type.get(),v.schema)&&type->enumeration) {
                if(!v.identity[0]) {ZValue seed;if(z_data_value_init(&seed,type.get(),v.schema)){snprintf(v.identity,sizeof v.identity,"%s",seed.identity);for(int i=0;i<v.count;i++){v.member_ids[i]=seed.member_ids[0];v.integer[i]=seed.integer[0];}changed=true;}}
                else changed|=z_data_value_migrate(&v,type.get());
            }
        }
        ImGui::SameLine();if(ImGui::Button(ed_label("Reset to type defaults"))) {auto type=std::make_unique<ZDataType>();ZValue seed;if(z_data_type_load(type.get(),v.schema)&&type->enumeration&&z_data_value_init(&seed,type.get(),v.schema)){snprintf(v.identity,sizeof v.identity,"%s",seed.identity);for(int i=0;i<v.count;i++){v.member_ids[i]=seed.member_ids[0];v.integer[i]=seed.integer[0];}changed=true;}}
        enum_type=std::make_unique<ZDataType>();if(!z_data_type_load(enum_type.get(),v.schema)||!enum_type->enumeration||strcmp(enum_type->identity,v.identity))enum_type.reset();
        if(enum_type)for(int i=0;i<v.count;i++)if(!v.member_ids[i]){v.member_ids[i]=enum_type->members[0].id;v.integer[i]=enum_type->members[0].enum_value;changed=true;}
    }
    std::unique_ptr<ZDataType> owner_type;
    if(v.type==Z_VALUE_STRUCT){owner_type=std::make_unique<ZDataType>();if(!z_data_type_load(owner_type.get(),v.schema))owner_type.reset();}
    for (int k = 0; k < n; k++) {
        ImGui::PushID(k);
        int t = v.type==Z_VALUE_STRUCT?v.member_types[k]:v.type == Z_VALUE_ARRAY ? v.element_type : v.type;
        if(t==Z_VALUE_ACTOR_CLASS) {
            if(ImGui::BeginCombo(ed_label("Default"),v.text[k][0]?v.text[k]:ed_text("Null"))) {
                if(ImGui::Selectable(ed_label("Null"),!v.text[k][0])){v.text[k][0]=0;changed=true;}
                for(const auto &asset:ed.prefab_assets)if(asset.size()>=7&&asset.compare(asset.size()-7,7,".zactor")==0&&asset.size()<64)
                    if(ImGui::Selectable(asset.c_str(),asset==v.text[k])){snprintf(v.text[k],64,"%s",asset.c_str());changed=true;}
                ImGui::EndCombo();
            }
            if(ImGui::BeginDragDropTarget()){if(const ImGuiPayload *payload=ImGui::AcceptDragDropPayload("ASSET_PATH")){const char *path=(const char*)payload->Data;size_t length=strnlen(path,(size_t)payload->DataSize);if(length>=7&&length<64&&length<(size_t)payload->DataSize&&!strcmp(path+length-7,".zactor")){memcpy(v.text[k],path,length+1);changed=true;}}ImGui::EndDragDropTarget();}
        }
        else if (t == Z_VALUE_STRING)
            changed |= ImGui::InputText(ed_label("Default"), v.text[k], 64);
        else if(t==Z_VALUE_ENTITY||t==Z_VALUE_WIDGET) {
            if(ImGui::BeginCombo(ed_label("Default"),ed_text(v.number[k]<0?"Null":"Self"))) {
                if(ImGui::Selectable(ed_label("Null"),v.number[k]<0)){v.number[k]=-1;changed=true;}
                if(ImGui::Selectable(ed_label("Self"),v.number[k]==0)){v.number[k]=0;changed=true;}
                ImGui::EndCombo();
            }
        }
        else if(t==Z_VALUE_ENUM&&v.type==Z_VALUE_STRUCT&&owner_type) {
            ZValue entry{};bool valid=false;for(int i=0;i<owner_type->count;i++)if(owner_type->members[i].id==v.member_ids[k])valid=z_data_enum_field_unpack(&entry,v.text[k],v.integer[k],&owner_type->members[i].value);
            auto enumeration=std::make_unique<ZDataType>();if(valid&&z_data_type_load(enumeration.get(),entry.schema)&&enumeration->enumeration) {
                if(ImGui::BeginCombo(ed_label("Default"),std::to_string(entry.integer[0]).c_str())) {for(int i=0;i<enumeration->count;i++)if(ImGui::Selectable(enumeration->members[i].name,entry.member_ids[0]==enumeration->members[i].id)){entry.member_ids[0]=enumeration->members[i].id;entry.integer[0]=enumeration->members[i].enum_value;if(z_data_enum_field_pack(v.text[k],&entry)){v.integer[k]=entry.integer[0];changed=true;}}ImGui::EndCombo();}
            }else ImGui::TextUnformatted(ed_text("Invalid / missing asset"));
        }
        else if(t==Z_VALUE_ENUM&&enum_type) {
            if(ImGui::BeginCombo(ed_label("Default"),std::to_string(v.integer[k]).c_str())) {for(int i=0;i<enum_type->count;i++)if(ImGui::Selectable(enum_type->members[i].name,v.member_ids[k]==enum_type->members[i].id)){v.member_ids[k]=enum_type->members[i].id;v.integer[k]=enum_type->members[i].enum_value;changed=true;}ImGui::EndCombo();}
        }
        else if(t==Z_VALUE_VEC3&&v.type==Z_VALUE_STRUCT) {
            float vector[3]={};sscanf(v.text[k],"%f %f %f",&vector[0],&vector[1],&vector[2]);
            if(ImGui::InputFloat3(ed_label("Default"),vector)){snprintf(v.text[k],64,"%.9g %.9g %.9g",(double)vector[0],(double)vector[1],(double)vector[2]);changed=true;}
        }
        else if (t == Z_VALUE_INT64)
            changed |= ImGui::InputScalar(ed_label("Default"), ImGuiDataType_S64, &v.integer[k]);
        else if (t == Z_VALUE_BOOL) {
            bool b = v.number[k] != 0;
            if (ImGui::Checkbox(ed_label("Default"), &b)) {
                v.number[k] = b;
                changed = true;
            }
        } else {
            double d = v.number[k];
            if (ImGui::InputDouble(ed_label("Default"), &d, 0, 0, "%.12g")) {
                z_value_number(&v, d, k);
                changed = true;
            }
        }
        if(t==Z_VALUE_ACTOR_CLASS&&ImGui::BeginCombo(ed_label("Actor Class"),v.text[k][0]?v.text[k]:"Null")) {
            if(ImGui::Selectable(ed_label("Null"),!v.text[k][0])){v.text[k][0]=0;changed=true;}
            for(const auto &path:ed.prefab_assets)if(path.size()<sizeof v.text[k]&&path.size()>=7&&path.substr(path.size()-7)==".zactor") {
                if(ImGui::Selectable(path.c_str(),path==v.text[k])){snprintf(v.text[k],sizeof v.text[k],"%s",path.c_str());changed=true;}
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    return changed;
}
