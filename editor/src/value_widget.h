#pragma once
#include "editor.h"
inline bool value_widget(ZValue &v) {
    bool changed = false;
    int type = v.type;
    if (ImGui::BeginCombo("Type", z_value_type_name(type))) {
        for (int t = 0; t < 10; t++)
            if (ImGui::Selectable(z_value_type_name(t), t == type)) {
                v = {};
                v.type = t;
                v.count = t == Z_VALUE_ARRAY ? 1 : 0;
                changed = true;
            }
        ImGui::EndCombo();
    }
    int n = v.type == Z_VALUE_VEC3 ? 3 : 1;
    if (v.type == Z_VALUE_ARRAY) {
        if (ImGui::BeginCombo("Element type", z_value_type_name(v.element_type))) {
            for (int t = 0; t < 10; t++)
                if (t != Z_VALUE_ARRAY && t != Z_VALUE_VEC3 &&
                    ImGui::Selectable(z_value_type_name(t), v.element_type == t)) {
                    v.element_type = t;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        changed |= ImGui::SliderInt("Length", &v.count, 0, Z_VALUE_ELEMENTS);
        n = v.count;
    }
    for (int k = 0; k < n; k++) {
        ImGui::PushID(k);
        int t = v.type == Z_VALUE_ARRAY ? v.element_type : v.type;
        if (t == Z_VALUE_STRING)
            changed |= ImGui::InputText("Default", v.text[k], 64);
        else if (t == Z_VALUE_INT64)
            changed |= ImGui::InputScalar("Default", ImGuiDataType_S64, &v.integer[k]);
        else if (t == Z_VALUE_BOOL) {
            bool b = v.number[k] != 0;
            if (ImGui::Checkbox("Default", &b)) {
                v.number[k] = b;
                changed = true;
            }
        } else {
            double d = v.number[k];
            if (ImGui::InputDouble("Default", &d, 0, 0, "%.12g")) {
                z_value_number(&v, d, k);
                changed = true;
            }
        }
        ImGui::PopID();
    }
    return changed;
}
