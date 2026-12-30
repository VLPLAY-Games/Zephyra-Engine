// Visual Script panel: Blueprint-style node graph editor.
#include "editor.h"
#include "value_widget.h"
#include "graph_preview.h"
#include "asset_properties.h"
#include "zephyra/data_type.h"
#include "content_search.h"

#include <algorithm>
#include <map>
#include <filesystem>
#include <chrono>
#include <fstream>
#include "zephyra/runtime_settings.h"
bool actor_editor_graph_dirty(const char *path);

namespace {

const float kNodeW = 224, kTitleH = 24, kRowH = 24, kParamH = 30, kPinR = 5.5f;

struct LinkDrag {bool active=false;int node=0,pin=0;bool from_output=true;};
struct GraphUI : GraphPreview {
    double check_after = 0;
    LinkDrag link,pending;ImVec2 pan{40,40},context{};int drag=-1;bool pan_moved=false,open_context=false,show_code=false;char search[48]{};};
GraphUI default_ui;GraphUI*ui=&default_ui;
std::map<std::string,GraphUI> graph_ui;
struct GraphSession {GraphUI*previous;GraphSession(bool embedded){previous=ui;ui=&graph_ui[std::string(embedded?"Actor:":"Graph:")+ed.graph.path];}~GraphSession(){ui=previous;}};
#define g_link ui->link
#define g_pending ui->pending
#define g_pan ui->pan
#define g_drag_node ui->drag
#define g_pan_moved ui->pan_moved
#define g_ctx_canvas_pos ui->context
#define g_open_ctx ui->open_context
#define g_show_code ui->show_code
#define g_search ui->search

ImU32 pin_color(ZPinType t) {
    switch (t) {
    case Z_PIN_EXEC: return IM_COL32(240, 240, 245, 255);
    case Z_PIN_STRING:return IM_COL32(230,100,200,255);
    case Z_PIN_ENTITY:return IM_COL32(100,160,255,255);
    case Z_PIN_ARRAY:return IM_COL32(210,140,70,255);
    case Z_PIN_VEC3:return IM_COL32(230,210,70,255);
    case Z_PIN_INT: return IM_COL32(90,190,230,255);
    case Z_PIN_FLOAT: return IM_COL32(130, 220, 100, 255);
    default: return IM_COL32(230, 80, 80, 255);
    }
}

ImU32 category_color(const char *c) {
    if (!strcmp(c, "Events")) return IM_COL32(170, 50, 50, 255);
    if (!strcmp(c, "Flow")) return IM_COL32(90, 90, 100, 255);
    if (!strcmp(c, "Variables")) return IM_COL32(40, 130, 130, 255);
    if (!strcmp(c, "Math")) return IM_COL32(60, 130, 60, 255);
    if (!strcmp(c, "Logic")) return IM_COL32(150, 60, 110, 255);
    if (!strcmp(c, "Input") || !strcmp(c, "Time")) return IM_COL32(150, 120, 40, 255);
    if (!strcmp(c, "Transform")) return IM_COL32(50, 90, 170, 255);
    if (!strcmp(c, "Physics")) return IM_COL32(110, 70, 170, 255);
    if (!strcmp(c, "Sprite")) return IM_COL32(40, 130, 90, 255);
    if (!strcmp(c, "Audio")) return IM_COL32(40, 140, 110, 255);
    if (!strcmp(c, "Animation")) return IM_COL32(150, 70, 150, 255);
    if (!strcmp(c, "UI")) return IM_COL32(60, 120, 170, 255);
    if (!strcmp(c, "Prefab")) return IM_COL32(70, 100, 190, 255);
    if (!strcmp(c, "Game")) return IM_COL32(170, 90, 60, 255);
    if (!strcmp(c, "Particles")) return IM_COL32(190, 120, 40, 255);
    if (!strcmp(c, "Tilemap")) return IM_COL32(120, 110, 60, 255);
    if (!strcmp(c, "Timeline")) return IM_COL32(170, 130, 50, 255);
    if (!strcmp(c, "Camera")) return IM_COL32(60, 130, 160, 255);
    if (!strcmp(c, "Save")) return IM_COL32(120, 90, 160, 255);
    if (!strcmp(c, "Light")) return IM_COL32(190, 170, 60, 255);
    return IM_COL32(90, 90, 100, 255);
}

struct NodeBox { ImVec2 min, max; float param_h; };

NodeBox node_box(const ImVec2 &origin, const ZGraphNode &n) {
    const ZNodeDef *d = z_node_def(n.type);
    float ph = d->params ? kParamH : 0;
    int rows = std::max(1, std::max(z_graph_pin_count(&ed.graph,&n,false), z_graph_pin_count(&ed.graph,&n,true)));
    ImVec2 mn(origin.x + g_pan.x + n.x, origin.y + g_pan.y + n.y);
    float width=std::max(kNodeW,ImGui::CalcTextSize(ed_text(d->title)).x+24);
    for(int i=0;i<rows;i++){float a=i<z_graph_pin_count(&ed.graph,&n,false)?ImGui::CalcTextSize(ed_text(z_graph_pin_name(&ed.graph,&n,false,i))).x:0;float b=i<z_graph_pin_count(&ed.graph,&n,true)?ImGui::CalcTextSize(ed_text(z_graph_pin_name(&ed.graph,&n,true,i))).x:0;width=std::max(width,a+b+112);}
    return {mn, ImVec2(mn.x + width, mn.y + kTitleH + ph + rows * kRowH + 6), ph};
}

ImVec2 pin_pos(const NodeBox &b, bool output, int idx) {
    return ImVec2(output ? b.max.x : b.min.x, b.min.y + kTitleH + b.param_h + kRowH * (idx + 0.5f));
}

void draw_link(ImDrawList *dl, ImVec2 a, ImVec2 b, ImU32 col, float th) {
    float d = std::max(40.0f, fabsf(b.x - a.x) * 0.5f);
    dl->AddBezierCubic(a, ImVec2(a.x + d, a.y), ImVec2(b.x - d, b.y), b, col, th);
}

bool near_bezier(ImVec2 a, ImVec2 b, ImVec2 m, float tol) {
    float d = std::max(40.0f, fabsf(b.x - a.x) * 0.5f);
    ImVec2 c1(a.x + d, a.y), c2(b.x - d, b.y);
    for (int i = 0; i <= 24; i++) {
        float t = i / 24.0f, u = 1 - t;
        float x = u * u * u * a.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * b.x;
        float y = u * u * u * a.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * b.y;
        if (hypotf(x - m.x, y - m.y) < tol) return true;
    }
    return false;
}

void mark() { ed.graph_dirty = true; ui->stale = true; }

// Adds a node of `type` at canvas position and wires it to the pending link (if any).
void create_node(ZNodeType type, ImVec2 canvas_pos) {
    ZGraph &g = ed.graph;
    int id = z_graph_add_node(&g, type, canvas_pos.x, canvas_pos.y);
    if (id < 0) { Z_WARN("Graph is full (%d nodes)", Z_GRAPH_MAX_NODES); return; }
    ed.graph_selected = id;
    mark();
    if (g_pending.active) {
        const ZGraphNode *created=z_graph_find_node(&g,id);
        const ZGraphNode *from = z_graph_find_node(&g, g_pending.node);
        if (from) {

            if (g_pending.from_output) {
                ZPinType t = z_graph_pin_type(&g,from,true,g_pending.pin);
                for (int i = 0; i < z_graph_pin_count(&g,created,false); i++)
                    if ((t == Z_PIN_EXEC) == (z_graph_pin_type(&g,created,false,i) == Z_PIN_EXEC)) { z_graph_connect(&g, g_pending.node, g_pending.pin, id, i); break; }
            } else {
                ZPinType t = z_graph_pin_type(&g,from,false,g_pending.pin);
                for (int i = 0; i < z_graph_pin_count(&g,created,true); i++)
                    if ((t == Z_PIN_EXEC) == (z_graph_pin_type(&g,created,true,i) == Z_PIN_EXEC)) { z_graph_connect(&g, id, i, g_pending.node, g_pending.pin); break; }
            }
        }
        g_pending.active = false;
    }
}

bool matches(const char *title, const char *filter) {
    if (!filter[0]) return true;
    if(content_search_contains(ed_text(title),filter))return true;
    std::string a = title, b = filter;
    for (auto &c : a) c = (char)tolower((unsigned char)c);
    for (auto &c : b) c = (char)tolower((unsigned char)c);
    return a.find(b) != std::string::npos;
}

void draw_add_menu() {
    if (ImGui::IsWindowAppearing()) { g_search[0] = 0; ImGui::SetKeyboardFocusHere(); }
    ImGui::SetNextItemWidth(220);
    ImGui::InputTextWithHint("##search", ed_text("Search nodes..."), g_search, sizeof g_search);
    ImGui::Separator();
    static const char *cats[] = {"Events", "Flow", "Variables", "Math", "Logic", "Input", "Time", "Transform", "Physics", "Sprite", "Audio", "Animation", "UI", "Prefab", "Particles", "Tilemap", "Timeline", "Camera", "Light", "Save", "Game", "Debug", "Objects", "Data", "Scene", "Graphics", "Files"};
    if (g_search[0]) {
        for (int t = 0; t < ZN_COUNT; t++) {
            const ZNodeDef *d = z_node_def((ZNodeType)t);
            if (matches(d->title, g_search) && ImGui::MenuItem(ed_label(d->title), ed_text(d->category))) { create_node((ZNodeType)t, g_ctx_canvas_pos); ImGui::CloseCurrentPopup(); }
        }
        return;
    }
    for (const char *cat : cats) {
        if (!ImGui::BeginMenu(ed_label(cat))) continue;
        for (int t = 0; t < ZN_COUNT; t++) {
            const ZNodeDef *d = z_node_def((ZNodeType)t);
            if (strcmp(d->category, cat) == 0 && ImGui::MenuItem(ed_label(d->title))) create_node((ZNodeType)t, g_ctx_canvas_pos);
        }
        ImGui::EndMenu();
    }
}

void draw_node_widgets(ZGraph &g, ZGraphNode &n, const NodeBox &b, const ZNodeDef *d) {
    ImGui::PushID(n.id);
    // parameter row
    if (d->params) {
        float x = b.min.x + 8, y = b.min.y + kTitleH + 3, w = b.max.x-b.min.x - 16;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        if (d->params & ZP_VAR) {
            ImGui::SetNextItemWidth(w);
            const char *cur = g.var_count ? g.vars[(unsigned)n.ivalue % g.var_count].name : "(no variables)";
            if (ImGui::BeginCombo("##var", cur)) {
                for (int i = 0; i < g.var_count; i++)
                    if (ImGui::Selectable(g.vars[i].name, i == n.ivalue)) { n.ivalue = i; mark(); }
                ImGui::EndCombo();
            }
        } else if (d->params & ZP_KEY) {
            bool two = (d->params & ZP_KEY2) != 0;
            float cw = two ? (w - 6) / 2 : w;
            ImGui::SetNextItemWidth(cw);
            if (ImGui::BeginCombo("##key", z_graph_key_name(z_graph_key_index(n.ivalue)))) {
                for (int i = 0; i < z_graph_key_count(); i++)
                    if (ImGui::Selectable(z_graph_key_name(i), z_graph_key_code(i) == n.ivalue)) { n.ivalue = z_graph_key_code(i); mark(); }
                ImGui::EndCombo();
            }
            if (two) {
                ImGui::SameLine(0, 6);
                ImGui::SetNextItemWidth(cw);
                if (ImGui::BeginCombo("##key2", z_graph_key_name(z_graph_key_index(n.ivalue2)))) {
                    for (int i = 0; i < z_graph_key_count(); i++)
                        if (ImGui::Selectable(z_graph_key_name(i), z_graph_key_code(i) == n.ivalue2)) { n.ivalue2 = z_graph_key_code(i); mark(); }
                    ImGui::EndCombo();
                }
            }
        } else if (d->params & (ZP_AUDIO | ZP_ANIM | ZP_PREFAB | ZP_SCENE)) {
            const std::vector<std::string> &list = (d->params & ZP_AUDIO) ? ed.audio_assets : (d->params & ZP_PREFAB) ? ed.prefab_assets : (d->params & ZP_SCENE) ? ed.scene_assets : ed.anim_assets;
            ImGui::SetNextItemWidth(w);
            const char *cur = n.text[0] ? n.text : ((d->params & ZP_AUDIO) ? "(choose sound)" : (d->params & ZP_PREFAB) ? "(choose prefab)" : (d->params & ZP_SCENE) ? "(choose scene)" : "(choose animation)");
            if (ImGui::BeginCombo("##asset", cur)) {
                for (auto &a : list)
                    if (ImGui::Selectable(a.c_str(), a == n.text)) { snprintf(n.text, sizeof n.text, "%s", a.c_str()); mark(); }
                if (list.empty()) ImGui::TextDisabled(ed_text("%s"),ed_text("No assets found in Assets/"));
                ImGui::EndCombo();
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload *pl = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    Icon want = (d->params & ZP_AUDIO) ? Icon::Audio : (d->params & ZP_PREFAB) ? Icon::Prefab : (d->params & ZP_SCENE) ? Icon::Scene : Icon::Animation;
                    if (icon_for_path((const char *)pl->Data, false) == want) { snprintf(n.text, sizeof n.text, "%s", (const char *)pl->Data); mark(); }
                }
                ImGui::EndDragDropTarget();
            }
        } else if(n.type==ZN_SCENE_OBJECT) {
            ImGui::SetNextItemWidth(w);
            if(ImGui::BeginCombo("##scene_object",n.text[0]?n.text:"Choose scene object")) {
                for(int i=0;i<ed.scene.count;i++) {
                    auto &object=ed.scene.slots[i];if(!object.alive||object.scene_instance)continue;
                    char id[32];snprintf(id,sizeof id,"%llu",(unsigned long long)object.persistent_id);
                    ImGui::PushID(i);
                    if(ImGui::Selectable(object.name,!strcmp(n.text,id))) {snprintf(n.text,sizeof n.text,"%s",id);mark();}
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::SetNextItemWidth(w);
            if(ImGui::InputTextWithHint("##persistent", ed_text("Source persistent ID"),n.text,sizeof n.text))mark();
        } else if(n.type==ZN_RENDER_SET||n.type==ZN_RENDER_GET) {
            ImGui::SetNextItemWidth(w);
            if(ImGui::BeginCombo("##renderkey",n.text[0]?n.text:"Graphics setting")) {
                for(int i=0;i<z_runtime_render_key_count();++i){const char *key=z_runtime_render_key(i);
                    if(ImGui::Selectable(key,!strcmp(key,n.text))){snprintf(n.text,sizeof n.text,"%s",key);mark();}}
                ImGui::EndCombo();
            }
        } else if(n.type==ZN_STRUCT_GET||n.type==ZN_STRUCT_WITH) {
            const ZGraphLink *link=z_graph_link_into(&g,n.id,0);const ZGraphNode *source=link?z_graph_find_node(&g,link->from_node):nullptr;
            auto type=std::make_unique<ZDataType>();ZValue schema{};bool loaded=source&&z_graph_value_schema(&g,source,link->from_pin,&schema)&&z_data_type_load(type.get(),schema.schema);
            ImGui::SetNextItemWidth(w);
            const char *current=n.text;if(loaded&&n.ivalue>0)for(int i=0;i<type->count;i++)if(type->members[i].id==(uint32_t)n.ivalue)current=type->members[i].name;
            if(loaded&&ImGui::BeginCombo("##member",current)) {for(int i=0;i<type->count;i++)if(ImGui::Selectable(type->members[i].name,(uint32_t)n.ivalue==type->members[i].id)){n.ivalue=(int)type->members[i].id;snprintf(n.text,sizeof n.text,"%s",type->members[i].name);mark();}ImGui::EndCombo();}
            if(!loaded&&ImGui::InputTextWithHint("##member",ed_text("Member name or #ID"),n.text,sizeof n.text)){n.ivalue=0;mark();}
        } else if(n.type==ZN_CALL_FUNCTION||n.type==ZN_PURE_CALL) {
            ImGui::SetNextItemWidth(w);
            if(ImGui::BeginCombo("##function",n.text[0]?n.text:ed_text("Select function"))) {
                ZGraph methods;z_graph_init(&methods,"");if(z_graph_resolve(&g,&methods))for(int i=0;i<methods.node_count;i++)if(methods.nodes[i].type==ZN_FUNCTION&&methods.nodes[i].text[0]!='@'&&(n.type!=ZN_PURE_CALL||methods.nodes[i].ivalue2)) {
                    if(ImGui::Selectable(methods.nodes[i].text,!strcmp(n.text,methods.nodes[i].text))){snprintf(n.text,sizeof n.text,"%s",methods.nodes[i].text);ZGraphVar defaults[4];int count=z_graph_parameters(&g,n.text,Z_VAR_INPUT,defaults,4);for(int k=0;k<count;k++)n.defaults[k+(n.type==ZN_CALL_FUNCTION?1:0)]=(float)defaults[k].value.number[0];mark();}
                }z_graph_free(&methods);ImGui::EndCombo();
            }
        } else if(n.type==ZN_FUNCTION) {
            char old[128];snprintf(old,sizeof old,"%s",n.text);ImGui::SetNextItemWidth(w);
            if(ImGui::InputText("##function",n.text,sizeof n.text)){for(int i=0;i<g.var_count;i++)if(!strcmp(g.vars[i].owner,old))snprintf(g.vars[i].owner,sizeof g.vars[i].owner,"%.63s",n.text);for(int i=0;i<g.node_count;i++)if((g.nodes[i].type==ZN_CALL_FUNCTION||g.nodes[i].type==ZN_PURE_CALL)&&!strcmp(g.nodes[i].text,old))snprintf(g.nodes[i].text,sizeof g.nodes[i].text,"%s",n.text);mark();}
        } else if (d->params & ZP_TEXT) {
            bool two = (d->params & ZP_TEXT2) != 0;
            float cw = two ? (w - 6) / 2 : w;
            ImGui::SetNextItemWidth(cw);
            const char *hint = n.type == ZN_OTHER_NAME_IS ? "entity name" : n.type == ZN_SET_UI_TEXT ? "UI element name" : n.type == ZN_SET_ACTIVE_BY_NAME ? "entity name" : (d->category[0] == 'P' || d->category[0] == 'T') && ((n.type >= ZN_PLAY_PARTICLES && n.type <= ZN_GET_TILE) || n.type == ZN_PLAY_TIMELINE || n.type == ZN_STOP_TIMELINE || n.type == ZN_SET_LIGHT_INTENSITY) ? "target name (empty = self)" : n.type == ZN_SET_CAMERA_TARGET ? "entity to follow" : (n.type == ZN_SET_SAVED || n.type == ZN_GET_SAVED || n.type == ZN_HAS_SAVED) ? "save key" : "label";
            if (ImGui::InputTextWithHint("##text", hint, n.text, sizeof n.text)) mark();
            if (two) {
                ImGui::SameLine(0, 6);
                ImGui::SetNextItemWidth(cw);
                if (ImGui::InputTextWithHint("##text2", ed_text("text prefix"), n.text2, sizeof n.text2)) mark();
            }
        }
    }
    // inline constants for unconnected data inputs
    for (int i = 0; i < z_graph_pin_count(&g,&n,false); i++) {
        if (z_graph_pin_type(&g,&n,false,i) == Z_PIN_EXEC || z_graph_link_into(&g, n.id, i)) continue;
        ImVec2 p = pin_pos(b, false, i);
        if(z_graph_pin_type(&g,&n,false,i)>=Z_PIN_STRING&&z_graph_pin_type(&g,&n,false,i)!=Z_PIN_CHAR){ImGui::SetCursorScreenPos(ImVec2(p.x+16,p.y+8));ImGui::TextDisabled(ed_text("%s"),ed_text(n.type==ZN_CALL_FUNCTION||n.type==ZN_PURE_CALL?"Declared default":"Connect typed value"));continue;}
        float lw = ImGui::CalcTextSize(ed_text(z_graph_pin_name(&g,&n,false,i))).x;
        ImGui::SetCursorScreenPos(ImVec2(p.x + 16 + lw + 6, p.y - ImGui::GetFrameHeight() * 0.5f + 1));
        ImGui::PushID(i);
        if (z_graph_pin_type(&g,&n,false,i) == Z_PIN_BOOL) {
            bool v = n.defaults[i] != 0;
            if (ImGui::Checkbox("##b", &v)) { n.defaults[i] = v ? 1.0f : 0.0f; mark(); }
        } else {
            ImGui::SetNextItemWidth(66);
            if (ImGui::DragFloat("##f", &n.defaults[i], 0.05f, 0, 0, "%.2f")) mark();
        }
        ImGui::PopID();
    }
    ImGui::PopID();
}

}  // namespace

static void compile_preview(ZGraph &graph) {
    bool ok=ui->compile(graph,[](const std::string &path){return actor_editor_graph_dirty(path.c_str())||asset_properties_dirty(path);});
    if(ok)Z_INFO("[Graph] Generated C11 for %s",graph.path);
    else Z_ERROR("[Graph] %s: %s",graph.path,ed_text(ui->issue.c_str()));
}

bool ed_compile_open_graph() {
    if(!ed.graph_open || ed.play!=PlayState::Edit)return false;
    GraphSession session(false);
    compile_preview(ed.graph);
    ed.show_graph=true;
    return ui->issue.empty()&&!ui->stale;
}

void panel_graph(bool embedded) {
    GraphSession session(embedded);
    if (!ed.show_graph) return;
    if (ed.focus_graph_tab) { ImGui::SetNextWindowFocus(); ed.focus_graph_tab = false; }
    if (!embedded && !ImGui::Begin(ed_label("Visual Script"), &ed.show_graph, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) { ImGui::End(); return; }
    if (!ed.graph_open) {
        ImGui::TextDisabled(ed_text("%s"),ed_text("No graph open. Double-click a .zgraph in the Content Browser"));
        ImGui::TextDisabled(ed_text("%s"),ed_text("(+ Add > Visual Script), or press Edit on a Script component."));
        if(!embedded)ImGui::End();
        return;
    }
    ZGraph &g = ed.graph;

    if (ImGui::CollapsingHeader(ed_label("Graph / Inheritance"), ImGuiTreeNodeFlags_DefaultOpen)) {
    if(ImGui::InputText(ed_label("Parent graph"),g.parent,sizeof g.parent))mark();
    if(g.parent[0] && ImGui::TreeNode(ed_label("Inherited members (read only)"))){
        ZGraph merged;z_graph_init(&merged,"");
        if(z_graph_resolve(&g,&merged)){
            for(int i=0;i<merged.var_count;i++){
                ImGui::Text(ed_text("%s (%s)"),merged.vars[i].name,z_value_type_name(merged.vars[i].value.type));ImGui::SameLine();ImGui::PushID(i);
                if(ImGui::SmallButton(ed_label("Override default"))){int v=z_graph_add_var(&g,merged.vars[i].name,merged.vars[i].def);if(v>=0)g.vars[v].value=merged.vars[i].value;mark();}ImGui::PopID();
            }
            for(int i=0;i<merged.node_count;i++)if(merged.nodes[i].type==ZN_FUNCTION)ImGui::Text(ed_text("Function: %s"),merged.nodes[i].text);
            ImGui::TextWrapped(ed_text("%s"),ed_text("Local events override matching parent events. Call Parent uses on_start, on_update, on_key_pressed_<key code>, or a function name."));
        }else ImGui::TextUnformatted(ed_text("Invalid parent / cycle / capacity exceeded"));
        z_graph_free(&merged);ImGui::TreePop();
    }
    }
    // Toolbar
    ImGui::Text(ed_text("%s"), g.path);
    if (ed.graph_dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "*"); }
    if (!embedded) {
        ImGui::SameLine();
        if (ImGui::Button(ed_label("Save"))) ed_save_graph();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(ed.play != PlayState::Edit);
    if (ImGui::Button(ed_label("Compile"))) compile_preview(g);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(ed_label("View C Code"))) {
        if (ed.play == PlayState::Edit) compile_preview(g);
        g_show_code = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(ed_label("Add Node"))) { g_ctx_canvas_pos = ImVec2(100 - g_pan.x, 100 - g_pan.y); g_open_ctx = true; g_pending.active = false; }
    ImGui::Separator();

    if (!ui->stale && z_time_now() >= ui->check_after) {
        ui->check_after = z_time_now() + 0.5;
        ui->refresh(g,[](const std::string &path){return actor_editor_graph_dirty(path.c_str())||asset_properties_dirty(path);});
    }
    if (ui->stale) ImGui::TextDisabled(ed_text("%s"), ed_text("Compile to validate current graph"));
    if (!ui->issue.empty()) {
        ImGui::TextColored(ImVec4(1,.4f,.4f,1), "%s", ed_text(ui->issue.c_str()));
        if (auto *n = z_graph_find_node(&g, ui->problem)) {
            ImGui::SameLine();
            if (ImGui::SmallButton(ed_label("Go to node"))) {
                ed.graph_selected = n->id;
                g_pan = ImVec2(48-n->x, 48-n->y);
            }
        }
    } else if(!ui->stale) ImGui::TextColored(ImVec4(.42f,.9f,.62f,1), "%s",ed_text("Validated and generated C11"));

    // Variables sidebar
    ImGui::BeginChild("##vars", ImVec2(220, 0), ImGuiChildFlags_Borders);
    if (ImGui::CollapsingHeader(ed_label("Variables"), ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::TextDisabled(ed_text("%s"),ed_text("VARIABLES (per entity)"));
    for (int i = 0; i < g.var_count; i++) {
        ImGui::PushID(i);
        auto before=std::make_unique<ZGraph>(g);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##n", g.vars[i].name, sizeof g.vars[i].name)) mark();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if(ed_combo("Scope",&g.vars[i].role,"Global\0Input\0Output\0Local\0")){if(!g.vars[i].role)g.vars[i].owner[0]=0;mark();}
        if(g.vars[i].role&&ImGui::InputText(ed_label("Function"),g.vars[i].owner,sizeof g.vars[i].owner))mark();
        if(value_widget(g.vars[i].value)){g.vars[i].def=(float)g.vars[i].value.number[0];mark();}
        z_graph_rebind_parameters(&g,before.get());
        ImGui::PopID();
    }
    if (g.var_count < Z_GRAPH_MAX_VARS && ImGui::Button(ed_label("+ Variable"), ImVec2(-FLT_MIN, 0))) {
        char nm[32];
        snprintf(nm, sizeof nm, "var%d", g.var_count);
        z_graph_add_var(&g, nm, 0);
        mark();
    }
    }
    ImGui::Spacing();
    if(ImGui::CollapsingHeader(ed_label("Functions")))for(int i=0;i<g.node_count;i++)if(g.nodes[i].type==ZN_FUNCTION) {
        ImGui::PushID(g.nodes[i].id);ImGui::TextUnformatted(g.nodes[i].text);bool pure=g.nodes[i].ivalue2!=0;
        if(ImGui::Checkbox(ed_label("Pure function"),&pure)){g.nodes[i].ivalue2=pure;mark();}ImGui::PopID();
    }
    if (ImGui::CollapsingHeader(ed_label("Graph controls")))
    ImGui::TextWrapped(ed_text("%s"),ed_text("Right-click: add node. Middle-drag: pan. Drag a pin to link; drop on empty space to create a connected node. Right-click a link to remove it. Del removes the selected node."));
    ImGui::EndChild();
    ImGui::SameLine();

    // Canvas
    ImGui::BeginChild("##canvas", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos(), csize = ImGui::GetContentRegionAvail();
    ImGuiIO &io = ImGui::GetIO();
    bool hovered = ImGui::IsWindowHovered();
    ImVec2 mouse = io.MousePos;
    dl->AddRectFilled(origin, ImVec2(origin.x + csize.x, origin.y + csize.y), IM_COL32(24, 25, 28, 255));
    for (float x = fmodf(g_pan.x, 32.0f); x < csize.x; x += 32.0f) dl->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, origin.y + csize.y), IM_COL32(255, 255, 255, 10));
    for (float y = fmodf(g_pan.y, 32.0f); y < csize.y; y += 32.0f) dl->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(origin.x + csize.x, origin.y + y), IM_COL32(255, 255, 255, 10));
    dl->PushClipRect(origin, ImVec2(origin.x + csize.x, origin.y + csize.y), true);

    // Panning: middle drag, or right drag (a right click without movement opens the menu).
    bool over_widget = ImGui::IsAnyItemHovered();
    if (hovered && (ImGui::IsMouseDragging(2, 0) || (ImGui::IsMouseDragging(1, 4) && g_link.active == false))) {
        g_pan.x += io.MouseDelta.x; g_pan.y += io.MouseDelta.y;
        g_pan_moved = true;
    }
    if (hovered && ImGui::IsMouseClicked(1)) g_pan_moved = false;

    // Hit-testing (topmost node first).
    int hover_node = -1, hover_pin = -1; bool hover_pin_out = false, hover_title = false;
    if (hovered) {
        for (int i = g.node_count - 1; i >= 0 && hover_node < 0; i--) {
            const ZGraphNode &n = g.nodes[i];
            NodeBox b = node_box(origin, n);
            for (int k = 0; k < z_graph_pin_count(&g,&n,false) && hover_pin < 0; k++) {
                ImVec2 p = pin_pos(b, false, k);
                if (hypotf(mouse.x - p.x, mouse.y - p.y) < 9) { hover_node = n.id; hover_pin = k; hover_pin_out = false; }
            }
            for (int k = 0; k < z_graph_pin_count(&g,&n,true) && hover_pin < 0; k++) {
                ImVec2 p = pin_pos(b, true, k);
                if (hypotf(mouse.x - p.x, mouse.y - p.y) < 9) { hover_node = n.id; hover_pin = k; hover_pin_out = true; }
            }
            if (hover_node < 0 && mouse.x >= b.min.x && mouse.x <= b.max.x && mouse.y >= b.min.y && mouse.y <= b.max.y) {
                hover_node = n.id;
                hover_title = mouse.y < b.min.y + kTitleH;
            }
        }
    }

    // Links (drawn under the nodes)
    int hover_link = -1;
    for (int i = 0; i < g.link_count; i++) {
        const ZGraphLink &l = g.links[i];
        const ZGraphNode *a = z_graph_find_node(&g, l.from_node), *bn = z_graph_find_node(&g, l.to_node);
        if (!a || !bn || l.from_pin<0 || l.to_pin<0 || l.from_pin>=z_graph_pin_count(&g,a,true) || l.to_pin>=z_graph_pin_count(&g,bn,false)) continue;
        ImVec2 pa = pin_pos(node_box(origin, *a), true, l.from_pin), pb = pin_pos(node_box(origin, *bn), false, l.to_pin);
        ZPinType t = z_graph_pin_type(&g,a,true,l.from_pin);
        bool over = hovered && hover_node < 0 && near_bezier(pa, pb, mouse, 6);
        if (over) hover_link = i;
        draw_link(dl, pa, pb, over ? IM_COL32(255, 220, 70, 255) : pin_color(t), t == Z_PIN_EXEC ? 3.0f : 2.0f);
    }

    // Nodes
    for (int i = 0; i < g.node_count; i++) {
        ZGraphNode &n = g.nodes[i];
        const ZNodeDef *d = z_node_def(n.type);
        NodeBox b = node_box(origin, n);
        if (b.max.x < origin.x || b.min.x > origin.x + csize.x || b.max.y < origin.y || b.min.y > origin.y + csize.y) continue;
        bool sel = n.id == ed.graph_selected;
        dl->AddRectFilled(ImVec2(b.min.x + 3, b.min.y + 4), ImVec2(b.max.x + 3, b.max.y + 4), IM_COL32(0, 0, 0, 70), 7);
        dl->AddRectFilled(b.min, b.max, IM_COL32(36, 38, 43, 245), 6);
        dl->AddRectFilled(b.min, ImVec2(b.max.x, b.min.y + kTitleH), category_color(d->category), 6, ImDrawFlags_RoundTop);
        dl->AddRect(b.min, b.max, sel ? IM_COL32(255, 220, 70, 255) : IM_COL32(70, 73, 80, 255), 6.0f, sel ? 2.0f : 1.0f);
        dl->AddText(ImVec2(b.min.x + 10, b.min.y + 4), IM_COL32(245, 245, 248, 255), ed_text(d->title));
        if (ed.rt_active) {   // debugger: glow for nodes that just ran
            double ago = ed_node_last_run(g.path, n.id);
            if (ago < 0.6) dl->AddRect(ImVec2(b.min.x - 2, b.min.y - 2), ImVec2(b.max.x + 2, b.max.y + 2), IM_COL32(80, 255, 140, (int)(255 * (1.0 - ago / 0.6))), 7.0f, 3.0f);
        }
        if (ed_has_breakpoint(g.path, n.id)) dl->AddCircleFilled(ImVec2(b.min.x - 8, b.min.y + kTitleH * 0.5f), 5.5f, IM_COL32(235, 60, 60, 255));

        for (int k = 0; k < z_graph_pin_count(&g,&n,false); k++) {
            ImVec2 p = pin_pos(b, false, k);
            bool conn = z_graph_link_into(&g, n.id, k) != nullptr;
            ImU32 col = pin_color(z_graph_pin_type(&g,&n,false,k));
            bool hot = hover_node == n.id && hover_pin == k && !hover_pin_out;
            if (z_graph_pin_type(&g,&n,false,k) == Z_PIN_EXEC) {
                ImVec2 tri[3] = {ImVec2(p.x - 5, p.y - 6), ImVec2(p.x + 6, p.y), ImVec2(p.x - 5, p.y + 6)};
                if (conn || hot) dl->AddTriangleFilled(tri[0], tri[1], tri[2], hot ? IM_COL32(255, 220, 70, 255) : col);
                else dl->AddTriangle(tri[0], tri[1], tri[2], col, 1.5f);
            } else if (conn || hot) dl->AddCircleFilled(p, kPinR, hot ? IM_COL32(255, 220, 70, 255) : col);
            else dl->AddCircle(p, kPinR, col, 0, 1.5f);
            if (ed_text(z_graph_pin_name(&g,&n,false,k))[0]) dl->AddText(ImVec2(p.x + 14, p.y - ImGui::GetFontSize() * 0.5f), IM_COL32(215, 217, 222, 255), ed_text(z_graph_pin_name(&g,&n,false,k)));
        }
        for (int k = 0; k < z_graph_pin_count(&g,&n,true); k++) {
            ImVec2 p = pin_pos(b, true, k);
            bool conn = z_graph_link_from(&g, n.id, k) != nullptr;
            ImU32 col = pin_color(z_graph_pin_type(&g,&n,true,k));
            bool hot = hover_node == n.id && hover_pin == k && hover_pin_out;
            if (z_graph_pin_type(&g,&n,true,k) == Z_PIN_EXEC) {
                ImVec2 tri[3] = {ImVec2(p.x - 5, p.y - 6), ImVec2(p.x + 6, p.y), ImVec2(p.x - 5, p.y + 6)};
                if (conn || hot) dl->AddTriangleFilled(tri[0], tri[1], tri[2], hot ? IM_COL32(255, 220, 70, 255) : col);
                else dl->AddTriangle(tri[0], tri[1], tri[2], col, 1.5f);
            } else if (conn || hot) dl->AddCircleFilled(p, kPinR, hot ? IM_COL32(255, 220, 70, 255) : col);
            else dl->AddCircle(p, kPinR, col, 0, 1.5f);
            if (ed_text(z_graph_pin_name(&g,&n,true,k))[0]) {
                ImVec2 ts = ImGui::CalcTextSize(ed_text(z_graph_pin_name(&g,&n,true,k)));
                dl->AddText(ImVec2(p.x - 14 - ts.x, p.y - ts.y * 0.5f), IM_COL32(215, 217, 222, 255), ed_text(z_graph_pin_name(&g,&n,true,k)));
            }
        }
        draw_node_widgets(g, n, b, d);
    }

    // Interaction (after widgets so IsAnyItemHovered is current)
    over_widget = ImGui::IsAnyItemHovered();
    if (hovered && !over_widget && ImGui::IsMouseClicked(0)) {
        if (hover_pin >= 0) {
            ZGraphNode *hn = z_graph_find_node(&g, hover_node);
            const ZNodeDef *hd = z_node_def(hn->type);
            if (hover_pin_out) {
                g_link = {true, hover_node, hover_pin, true};
            } else {
                const ZGraphLink *existing = z_graph_link_into(&g, hover_node, hover_pin);
                if (existing) {   // pick the connection up and re-route it
                    g_link = {true, existing->from_node, existing->from_pin, true};
                    z_graph_disconnect(&g, hover_node, hover_pin);
                    mark();
                } else {
                    g_link = {true, hover_node, hover_pin, false};
                }
            }
            (void)hd;
        } else if (hover_node >= 0) {
            ed.graph_selected = hover_node;
            if (hover_title || true) g_drag_node = hover_node;
            // bring to front
            for (int i = 0; i < g.node_count; i++)
                if (g.nodes[i].id == hover_node && i != g.node_count - 1) { std::swap(g.nodes[i], g.nodes[g.node_count - 1]); break; }
        } else {
            ed.graph_selected = -1;
        }
    }
    if (g_drag_node >= 0) {
        if (ImGui::IsMouseDown(0)) {
            ZGraphNode *n = z_graph_find_node(&g, g_drag_node);
            if (n && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) { n->x += io.MouseDelta.x; n->y += io.MouseDelta.y; mark(); }
        } else g_drag_node = -1;
    }
    if (g_link.active) {
        const ZGraphNode *src = z_graph_find_node(&g, g_link.node);
        if (src) {
            ImVec2 p = pin_pos(node_box(origin, *src), g_link.from_output, g_link.pin);
            ZPinType t = g_link.from_output ? z_node_def(src->type)->out[g_link.pin].type : z_node_def(src->type)->in[g_link.pin].type;
            if (g_link.from_output) draw_link(dl, p, mouse, pin_color(t), 2.5f); else draw_link(dl, mouse, p, pin_color(t), 2.5f);
        }
        if (!ImGui::IsMouseDown(0)) {
            if (hover_node >= 0 && hover_pin >= 0 && hover_node != g_link.node && hover_pin_out != g_link.from_output) {
                bool ok = g_link.from_output ? z_graph_connect(&g, g_link.node, g_link.pin, hover_node, hover_pin)
                                             : z_graph_connect(&g, hover_node, hover_pin, g_link.node, g_link.pin);
                if (ok) mark(); else Z_WARN("Cannot connect those pins (exec and data pins are not compatible)");
            } else if (hover_node < 0) {   // dropped on empty space: offer a node to create
                g_pending = g_link;
                g_ctx_canvas_pos = ImVec2(mouse.x - origin.x - g_pan.x, mouse.y - origin.y - g_pan.y);
                g_open_ctx = true;
            }
            g_link.active = false;
        }
    }

    // Context menu / link deletion on right click release
    if (hovered && ImGui::IsMouseReleased(1) && !g_pan_moved) {
        if (hover_link >= 0) { z_graph_remove_link_at(&g, hover_link); mark(); }
        else {
            g_pending.active = false;
            g_ctx_canvas_pos = ImVec2(mouse.x - origin.x - g_pan.x, mouse.y - origin.y - g_pan.y);
            g_open_ctx = true;
        }
    }
    if (hovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F9, false) && ed.graph_selected >= 0) ed_toggle_breakpoint(g.path, ed.graph_selected);
    if (hovered && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete) && ed.graph_selected >= 0) {
        z_graph_remove_node(&g, ed.graph_selected);
        ed.graph_selected = -1;
        mark();
    }
    dl->PopClipRect();

    if (g_open_ctx) { ImGui::OpenPopup("##addnode"); g_open_ctx = false; }
    if (ImGui::BeginPopup("##addnode")) {
        draw_add_menu();
        ImGui::EndPopup();
    } else if (g_pending.active && !ImGui::IsPopupOpen("##addnode")) {
        g_pending.active = false;
    }
    ImGui::EndChild();
    if(!embedded)ImGui::End();

    if (g_show_code) {
        ImGui::SetNextWindowSize(ImVec2(720, 520), ImGuiCond_Appearing);
        if (ImGui::Begin(ed_label("Generated C"), &g_show_code)) {
            if (ui->generated.empty()) ImGui::TextWrapped(ed_text("%s"),ed_text("No successful compilation yet."));
            else {
                if (ImGui::Button(ed_label("Copy"))) ImGui::SetClipboardText(ui->generated.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled(ed_text("%s"),ed_text(ui->stale || !ui->issue.empty() ? "Last successful output (out of date)" : "Generated C11"));
                ImGui::InputTextMultiline("##code", ui->generated.data(), ui->generated.size()+1,
                                          ImVec2(-FLT_MIN,-FLT_MIN), ImGuiInputTextFlags_ReadOnly);
            }
        }
        ImGui::End();
    }
}
