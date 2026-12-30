#include "save_review.h"
// Shader DAG authoring, shared material properties and a live engine-rendered preview.
#include "editor.h"
#include "zephyra/gl.h"
#include <algorithm>
#include <filesystem>
#include <vector>

namespace {
ZMaterialGraph graph{};
ZMaterial material{};
ZMaterialSource source{};
bool initialized=false,dirty=false,animate=true;
char asset_path[256]="Assets/Materials/NewMaterial.zmat";
char graph_path[256]="Assets/Materials/NewShader.zshadergraph";
char glsl_path[256]="Assets/Materials/NewShader.glsl";
char glsl[65536]="void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){}\n";
std::string message;

int selected=-1,link_source=-1,drag_node=-1;
ImVec2 pan(30,40),popup_position; float zoom=1; bool fit_graph=true;
ZScene preview{}; ZRenderTarget target{}; ZEntity sphere=0;
uint64_t preview_source_hash=0,preview_material_hash=0;
void snapshot() { dirty=true; }
void unique_paths() {
    for(int i=1;i<10000;i++) {
        std::string base="Assets/Materials/Material_"+std::to_string(i);
        if(!std::filesystem::exists(base+".zmat")&&!std::filesystem::exists(base+".zshadergraph")) {
            snprintf(asset_path,256,"%s.zmat",base.c_str()); snprintf(graph_path,256,"%s.zshadergraph",base.c_str()); snprintf(glsl_path,256,"%s.glsl",base.c_str()); break;
        }
    }
}
void initialize() { if(initialized) return; initialized=true; z_material_defaults(&material); material.shader_kind=Z_MATERIAL_GRAPH; z_material_graph_init(&graph,"Shader"); unique_paths(); }
bool directory_for(const char *path) { std::error_code ec; auto parent=std::filesystem::path(path).parent_path(); if(!parent.empty()) std::filesystem::create_directories(parent,ec); return !ec; }
void load_glsl(const char *path) {
    size_t size=0; char *text=z_read_file(path,&size);
    if(!text) { message="Cannot read GLSL file."; return; }
    if(size>=sizeof glsl) message="GLSL file is too large for this editor (64 KiB); edit it externally.";
    else { memcpy(glsl,text,size); glsl[size]=0; }
    z_free(text);
}
bool save_all() {
    char error[Z_MATERIAL_ERROR]={0};
    if(material.shader_kind==Z_MATERIAL_GRAPH) {
        if(!z_material_graph_validate(&graph,error)) { message=error; return false; }
        if(!directory_for(graph_path)||!z_material_graph_save(&graph,graph_path)) { message="Cannot save shader graph."; return false; }
        snprintf(material.shader,256,"%s",graph_path);
    } else if(material.shader_kind==Z_MATERIAL_GLSL) {
        if(!directory_for(glsl_path)||!z_write_file(glsl_path,glsl,strlen(glsl))) { message="Cannot save GLSL hooks."; return false; }
        snprintf(material.shader,256,"%s",glsl_path);
    } else material.shader[0]=0;
    if(!directory_for(asset_path)||!z_material_save(&material,asset_path)) { message="Cannot save material. Check property ranges and the destination."; return false; }
    dirty=false; message="Saved material and shader."; z_render3d_reload_materials(); ed_rescan_assets(true); return true;
}
void undo() { ed_undo(); }
void redo() { ed_redo(); }
ImVec2 node_min(ImVec2 origin,const ZMaterialNode &n) { return ImVec2(origin.x+pan.x+n.x*zoom,origin.y+pan.y+n.y*zoom); }
float node_height(const ZMaterialNode &n) { return (42+std::max(1,z_material_node_def(n.type)->inputs)*24)*zoom; }
ImVec2 pin(ImVec2 origin,const ZMaterialNode &n,bool output,int input=0) { auto p=node_min(origin,n); return ImVec2(p.x+(output?190*zoom:0),p.y+(38+input*24)*zoom); }
void bezier(ImDrawList *draw,ImVec2 a,ImVec2 b,ImU32 color) { float d=std::max(45.0f,fabsf(b.x-a.x)*0.45f); draw->AddBezierCubic(a,ImVec2(a.x+d,a.y),ImVec2(b.x-d,b.y),b,color,2); }
void canvas() {
    ImGui::BeginChild("##materialcanvas",ImVec2(0,0),ImGuiChildFlags_Borders,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    ImVec2 origin=ImGui::GetCursorScreenPos(),size=ImGui::GetContentRegionAvail(),mouse=ImGui::GetIO().MousePos;
    if(fit_graph&&graph.count) {
        float left=graph.nodes[0].x,top=graph.nodes[0].y,right=left+190,bottom=top+66;
        for(int i=0;i<graph.count;i++) { auto &n=graph.nodes[i]; left=std::min(left,n.x); top=std::min(top,n.y); right=std::max(right,n.x+190); bottom=std::max(bottom,n.y+42+std::max(1,z_material_node_def(n.type)->inputs)*24); }
        zoom=std::clamp(std::min((size.x-50)/(right-left),(size.y-50)/(bottom-top)),0.35f,1.0f); pan=ImVec2(25-left*zoom,25-top*zoom); fit_graph=false;
    }
    ImGui::InvisibleButton("##matcanvas",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered=ImGui::IsItemHovered(); ImDrawList *draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(origin,ImVec2(origin.x+size.x,origin.y+size.y),true);
    if(hovered&&ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) { pan.x+=ImGui::GetIO().MouseDelta.x; pan.y+=ImGui::GetIO().MouseDelta.y; }
    if(hovered&&ImGui::GetIO().MouseWheel!=0) {
        float next=std::clamp(zoom+ImGui::GetIO().MouseWheel*0.1f,0.35f,1.5f);
        pan.x=(pan.x-(mouse.x-origin.x))*next/zoom+(mouse.x-origin.x); pan.y=(pan.y-(mouse.y-origin.y))*next/zoom+(mouse.y-origin.y); zoom=next;
    }
    float step=32*zoom;
    for(float x=fmodf(pan.x,step);x<size.x;x+=step) draw->AddLine(ImVec2(origin.x+x,origin.y),ImVec2(origin.x+x,origin.y+size.y),IM_COL32(255,255,255,12));
    for(float y=fmodf(pan.y,step);y<size.y;y+=step) draw->AddLine(ImVec2(origin.x,origin.y+y),ImVec2(origin.x+size.x,origin.y+y),IM_COL32(255,255,255,12));
    for(int i=0;i<graph.count;i++) for(int k=0;k<8;k++) if(graph.nodes[i].input[k]>=0) {
        auto *from=z_material_graph_node(&graph,graph.nodes[i].input[k]); if(from) bezier(draw,pin(origin,*from,true),pin(origin,graph.nodes[i],false,k),IM_COL32(105,195,255,220));
    }
    bool node_hit=false;
    for(int i=0;i<graph.count;i++) {
        auto &n=graph.nodes[i]; auto *definition=z_material_node_def(n.type); ImVec2 min=node_min(origin,n),max(min.x+190*zoom,min.y+node_height(n));
        draw->AddRectFilled(min,max,IM_COL32(35,39,47,255),5); draw->AddRectFilled(min,ImVec2(max.x,min.y+26*zoom),n.type==ZMN_OUTPUT?IM_COL32(125,75,38,255):IM_COL32(42,82,117,255),5);
        draw->AddText(ImGui::GetFont(),ImGui::GetFontSize()*zoom,ImVec2(min.x+9*zoom,min.y+5*zoom),IM_COL32_WHITE,definition->name);
        if(n.type==ZMN_CONSTANT||n.type==ZMN_PARAMETER) {
            char detail[128];
            if(n.type==ZMN_PARAMETER) snprintf(detail,sizeof detail,"%s [%d]",n.name[0]?n.name:"Parameter",n.slot);
            else snprintf(detail,sizeof detail,"%.2g  %.2g  %.2g  %.2g",n.value[0],n.value[1],n.value[2],n.value[3]);
            draw->AddText(ImGui::GetFont(),ImGui::GetFontSize()*zoom,ImVec2(min.x+9*zoom,min.y+36*zoom),IM_COL32(190,205,220,255),detail);
        }
        if(selected==n.id) draw->AddRect(min,max,IM_COL32(245,190,70,255),5.0f,2.0f,ImDrawFlags_None);
        bool over=hovered&&mouse.x>=min.x-9&&mouse.x<=max.x+9&&mouse.y>=min.y&&mouse.y<=max.y;
        if(over) node_hit=true;
        for(int k=0;k<definition->inputs;k++) {
            ImVec2 p=pin(origin,n,false,k); draw->AddCircleFilled(p,5*zoom,IM_COL32(120,210,255,255));
            draw->AddText(ImGui::GetFont(),ImGui::GetFontSize()*zoom,ImVec2(p.x+10*zoom,p.y-7*zoom),IM_COL32(205,215,225,255),definition->pins[k]);
            float dx=mouse.x-p.x,dy=mouse.y-p.y;
            if(hovered&&dx*dx+dy*dy<100) {
                if(ImGui::GetIO().KeyAlt&&ImGui::IsMouseClicked(0)) { snapshot(); n.input[k]=-1; }
                if(link_source>=0&&ImGui::IsMouseReleased(0)) {
                    snapshot(); char error[Z_MATERIAL_ERROR]={0}; if(!z_material_graph_connect(&graph,link_source,n.id,k,error)) message=error; else message.clear(); link_source=-1;
                }
            }
        }
        if(n.type!=ZMN_OUTPUT) {
            ImVec2 p=pin(origin,n,true); draw->AddCircleFilled(p,5*zoom,IM_COL32(120,210,255,255)); float dx=mouse.x-p.x,dy=mouse.y-p.y;
            if(hovered&&dx*dx+dy*dy<100&&ImGui::IsMouseClicked(0)) { link_source=n.id; selected=n.id; }
        }
        if(over&&ImGui::IsMouseClicked(0)&&mouse.x>min.x+10&&mouse.x<max.x-10) { selected=n.id; if(mouse.y<min.y+26*zoom) { snapshot(); drag_node=n.id; } }
    }
    if(link_source>=0) { auto *n=z_material_graph_node(&graph,link_source); if(n) bezier(draw,pin(origin,*n,true),mouse,IM_COL32(255,220,110,255)); }
    if(drag_node>=0&&ImGui::IsMouseDown(0)) {
        auto *n=z_material_graph_node(&graph,drag_node); if(n) { n->x+=ImGui::GetIO().MouseDelta.x/zoom; n->y+=ImGui::GetIO().MouseDelta.y/zoom; }
    }
    if(ImGui::IsMouseReleased(0)) { drag_node=-1; link_source=-1; }
    if(hovered&&!node_hit&&ImGui::IsMouseClicked(0)) selected=-1;
    if(hovered&&ImGui::IsMouseClicked(1)) { popup_position=ImVec2((mouse.x-origin.x-pan.x)/zoom,(mouse.y-origin.y-pan.y)/zoom); ImGui::OpenPopup("##addmaterialnode"); }
    draw->PopClipRect();
    if(ImGui::BeginPopup("##addmaterialnode")) {
        static char search[48]={0}; ImGui::InputText(ed_label("Search"),search,sizeof search);
        for(int i=0;i<ZMN_COUNT;i++) { auto *d=z_material_node_def((ZMaterialNodeType)i); if(search[0]&&!strstr(d->name,search)) continue;
            if(ImGui::Selectable(d->name)) { snapshot(); selected=z_material_graph_add(&graph,(ZMaterialNodeType)i,popup_position.x,popup_position.y); }
        }
        ImGui::EndPopup();
    }
    if(hovered&&selected>=0&&ImGui::IsKeyPressed(ImGuiKey_Delete)&&!ImGui::GetIO().WantTextInput) { snapshot(); z_material_graph_remove(&graph,selected); selected=-1; }
    ImGui::EndChild();
}
void node_properties() {
    ZMaterialNode *n=z_material_graph_node(&graph,selected); if(!n) { ImGui::TextWrapped(ed_text("%s"),ed_text("Drag an output pin to an input. Alt-click an input to disconnect. MMB pans; wheel zooms. Delete removes a node.")); return; }
    ImGui::SeparatorText(z_material_node_def(n->type)->name);  bool changed=false;
    if(n->type==ZMN_CONSTANT||n->type==ZMN_PARAMETER) changed|=ImGui::DragFloat4("RGBA",n->value,0.01f);
    if(n->type==ZMN_PARAMETER) { changed|=ImGui::InputText(ed_label("Label"),n->name,sizeof n->name); changed|=ImGui::SliderInt(ed_label("Slot"),&n->slot,0,15); }
    if(n->type==ZMN_TEXTURE) { changed|=ImGui::SliderInt(ed_label("Texture Slot"),&n->slot,0,3); changed|=ImGui::Checkbox(ed_label("Decode sRGB"),&n->srgb); }
    if(n->type==ZMN_CHANNEL) changed|=ImGui::SliderInt(ed_label("Channel (RGBA)"),&n->slot,0,3);
    auto *d=z_material_node_def(n->type);
    for(int k=0;k<d->inputs;k++) {
        const ZMaterialNode *from=z_material_graph_node(&graph,n->input[k]); std::string label=from?std::string(z_material_node_def(from->type)->name)+" #"+std::to_string(from->id):"Default";
        ImGui::PushID(k);
        if(ImGui::BeginCombo(d->pins[k],label.c_str())) {
            if(ImGui::Selectable(ed_label("Default"))) { snapshot(); n->input[k]=-1; }
            for(int i=0;i<graph.count;i++) if(graph.nodes[i].id!=n->id&&graph.nodes[i].type!=ZMN_OUTPUT) {
                std::string name=std::string(z_material_node_def(graph.nodes[i].type)->name)+" #"+std::to_string(graph.nodes[i].id);
                if(ImGui::Selectable(name.c_str())) { snapshot(); char error[Z_MATERIAL_ERROR]={0}; if(!z_material_graph_connect(&graph,graph.nodes[i].id,n->id,k,error)) message=error; }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    if(changed) { dirty=true; }
}
void properties() {
    bool changed=false; changed|=ImGui::InputText(ed_label("Name"),material.name,sizeof material.name);
    const char *kinds[]={"Built-in PBR","Shader Graph","GLSL Hooks"}; int kind=material.shader_kind;
    if(ed_combo("Shader",&kind,kinds,3)) { material.shader_kind=(ZMaterialShader)kind; changed=true; }
    const char *modes[]={"Opaque","Alpha Clip","Transparent"}; int mode=material.mode;
    if(ed_combo("Surface",&mode,modes,3)) { material.mode=(ZMaterialMode)mode; changed=true; }
    changed|=ImGui::ColorEdit4(ed_label("Base Color"),&material.color.r,ImGuiColorEditFlags_HDR|ImGuiColorEditFlags_Float);
    changed|=ImGui::ColorEdit3(ed_label("Emission"),&material.emission.r,ImGuiColorEditFlags_HDR|ImGuiColorEditFlags_Float);
    changed|=ImGui::DragFloat(ed_label("Emission Strength"),&material.emission.a,0.02f,0,100);
    changed|=ImGui::SliderFloat(ed_label("Metallic"),&material.metallic,0,1); changed|=ImGui::SliderFloat(ed_label("Roughness"),&material.roughness,0,1);
    if(material.mode==Z_MATERIAL_MASKED) changed|=ImGui::SliderFloat(ed_label("Alpha Cutoff"),&material.alpha_cutoff,0,1);
    changed|=ImGui::Checkbox(ed_label("Double Sided"),&material.double_sided); changed|=ImGui::Checkbox(ed_label("Unlit"),&material.unlit); changed|=ImGui::Checkbox(ed_label("GPU Instancing"),&material.instancing);
    changed|=ImGui::DragFloat(ed_label("Bounds Padding"),&material.bounds_padding,0.05f,0,10000);
    changed|=ImGui::InputText(ed_label("Albedo"),material.albedo,256); changed|=ImGui::InputText(ed_label("Normal Map"),material.normal_map,256);
    if(ImGui::CollapsingHeader(ed_label("Textures"))) for(int i=0;i<4;i++) {
        ImGui::PushID(i); changed|=ImGui::InputText(ed_label("Slot"),material.textures[i],256);
        if(ImGui::BeginDragDropTarget()) { if(const ImGuiPayload *pl=ImGui::AcceptDragDropPayload("ASSET_PATH")) { snprintf(material.textures[i],256,"%s",(const char *)pl->Data); changed=true; } ImGui::EndDragDropTarget(); } ImGui::PopID();
    }
    if(ImGui::CollapsingHeader(ed_label("Parameters"))) for(int i=0;i<16;i++) {
        ImGui::PushID(i); bool override=(material.parameter_overrides&(1u<<i))!=0;
        std::string label=source.names[i][0]?source.names[i]:"Parameter "+std::to_string(i);
        if(ImGui::Checkbox(label.c_str(),&override)) { if(override) { material.parameter_overrides|=1u<<i; memcpy(material.parameters[i],source.defaults[i],sizeof material.parameters[i]); } else material.parameter_overrides&=~(1u<<i); changed=true; }
        if(override) changed|=ImGui::DragFloat4("Value",material.parameters[i],0.01f); else ImGui::TextDisabled(ed_text("%.3g, %.3g, %.3g, %.3g"),source.defaults[i][0],source.defaults[i][1],source.defaults[i][2],source.defaults[i][3]);
        ImGui::PopID();
    }
    if(changed) dirty=true;
}
void preview_image() {
    char error[Z_MATERIAL_ERROR]={0}; bool ok=true;
    if(material.shader_kind==Z_MATERIAL_GRAPH) ok=z_material_graph_compile(&graph,&source,error);
    else if(material.shader_kind==Z_MATERIAL_GLSL) {
        uint64_t hash=z_material_hash(glsl,strlen(glsl));
        if(!source.glsl||source.hash!=hash) { z_material_source_free(&source); source.glsl=(char *)z_alloc(strlen(glsl)+1); strcpy(source.glsl,glsl); source.hash=hash; }
    } else { ZMaterial builtin; z_material_defaults(&builtin); ok=z_material_source_load(&builtin,&source,error); }
    if(!ok) ImGui::TextWrapped(ed_text("%s"),error);
    if(source.glsl) {
        std::error_code ec; std::filesystem::create_directories(".cache",ec);
        if(ec) { ImGui::TextWrapped(ed_text("Cannot create preview cache: %s"),ec.message().c_str()); return; }
        static uint64_t pending_hash=0; static double edited_at=0;
        if(pending_hash!=source.hash) { pending_hash=source.hash; edited_at=z_time_now(); }
        if(preview_source_hash!=source.hash && (preview_source_hash==0 || z_time_now()-edited_at>0.25)) { if(!z_write_file(".cache/material_preview.glsl",source.glsl,strlen(source.glsl))) return; preview_source_hash=source.hash; }
        ZMaterial copy=material; copy.shader_kind=Z_MATERIAL_GLSL; snprintf(copy.shader,256,".cache/material_preview.glsl");
        if(material.shader_kind==Z_MATERIAL_GRAPH) for(int i=0;i<16;i++) if(!(copy.parameter_overrides&(1u<<i))) { memcpy(copy.parameters[i],source.defaults[i],sizeof copy.parameters[i]); copy.parameter_overrides|=1u<<i; }
        uint64_t hash=z_material_hash(&copy,sizeof copy);
        if(preview_material_hash!=hash) { if(!z_material_save(&copy,".cache/material_preview.zmat")) return; preview_material_hash=hash; }
        if(!sphere) { z_scene_init(&preview,"Material Preview"); preview.lighting3d.ssao=false; sphere=z_entity_create(&preview,"Sphere",0); z_entity_add_mesh(z_entity_get(&preview,sphere),"primitive:sphere"); snprintf(z_entity_get(&preview,sphere)->mesh.material,256,".cache/material_preview.zmat"); }
        GLint fbo,viewport[4]; glGetIntegerv(GL_FRAMEBUFFER_BINDING,&fbo); glGetIntegerv(GL_VIEWPORT,viewport);
        z_rt_set_depth(&target,true); z_rt_resize(&target,256,256); z_rt_bind(&target,256,256);
        ZRenderView3D view={}; view.eye=z_v3(0,0,1.6f); view.view=z_mat4_look_at(view.eye,z_v3(0,0,0),z_v3(0,1,0)); view.proj=z_mat4_perspective(45*Z_DEG2RAD,1,0.05f,50); view.clear={0.3f,0.35f,0.45f,1}; view.sky=true; view.default_light=true;
        static double epoch=z_time_now(); view.time=animate?(float)(z_time_now()-epoch):0;
        z_render3d_scene(&preview,&view,256,256); glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)fbo); glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
        float size=std::min(256.0f,ImGui::GetContentRegionAvail().x); ImGui::Image(tex_id(target.color),ImVec2(size,size),ImVec2(0,1),ImVec2(1,0));
        const char *diagnostic=z_render3d_material_error(".cache/material_preview.zmat"); if(diagnostic[0]) ImGui::TextWrapped(ed_text("%s"),diagnostic);
    }
    ImGui::Checkbox(ed_label("Animate Time"),&animate);
    if(ImGui::Button(ed_label("Assign to Selected Mesh"))) {
        if(save_all()) { ZEntityData *d=z_entity_get(&ed.scene,ed.selected); if(d&&(d->mask&Z_COMP_MESH)) { snprintf(d->mesh.material,256,"%s",asset_path); ed_mark_edited(); } else message="Select an entity with a Mesh Renderer."; }
    }
    node_properties();
}
} // namespace

bool ed_open_material(const std::string &path) {
    initialize(); if(dirty&&!save_all()) return false; char error[Z_MATERIAL_ERROR]={0}; std::string extension=std::filesystem::path(path).extension().string();
    if(extension==".zshadergraph") {
        ZMaterialGraph fresh; if(!z_material_graph_load(&fresh,path.c_str(),error)) { message=error; return false; }
        graph=fresh; z_material_defaults(&material); material.shader_kind=Z_MATERIAL_GRAPH; snprintf(graph_path,256,"%s",path.c_str()); snprintf(material.shader,256,"%s",path.c_str());
        snprintf(asset_path,256,"%s",std::filesystem::path(path).replace_extension(".zmat").generic_string().c_str());
        if(std::filesystem::exists(asset_path)) {
            ZMaterial paired;
            if(z_material_load(&paired,asset_path,error)&&paired.shader_kind==Z_MATERIAL_GRAPH&&!strcmp(paired.shader,path.c_str())) material=paired;
            else { std::string base=std::filesystem::path(path).replace_extension("").generic_string()+"_Material"; for(int i=1;i<10000;i++) { std::string candidate=base+"_"+std::to_string(i)+".zmat"; if(!std::filesystem::exists(candidate)) { snprintf(asset_path,256,"%s",candidate.c_str()); break; } } }
        }
    } else {
        ZMaterial fresh; if(!z_material_load(&fresh,path.c_str(),error)) { message=error; return false; } material=fresh; snprintf(asset_path,256,"%s",path.c_str());
        if(material.shader_kind==Z_MATERIAL_GRAPH) { snprintf(graph_path,256,"%s",material.shader); if(!z_material_graph_load(&graph,graph_path,error)) message=error; }
        if(material.shader_kind==Z_MATERIAL_GLSL) { snprintf(glsl_path,256,"%s",material.shader); load_glsl(glsl_path); }
    }
    fit_graph=true;  dirty=false; selected=-1; ed.show_material=true; return true;
}
void panel_material() {
    if(!ed.show_material) return;
    initialize(); ImGui::SetNextWindowSize(ImVec2(1120,740),ImGuiCond_FirstUseEver);
    const char *smoke=getenv("ZEPHYRA_AUTOTEST");
    if(smoke&&!strcmp(smoke,"materials")) { ImGui::SetNextWindowPos(ImVec2(15,55),ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(1650,880),ImGuiCond_Always); }
    if(!ImGui::Begin(ed_label("Material / Shader Graph"),&ed.show_material,ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); return; }
    if(ImGui::Button(ed_label("New"))&&(!dirty||save_all())) { z_material_defaults(&material); material.shader_kind=Z_MATERIAL_GRAPH; z_material_graph_init(&graph,"Shader");  selected=-1; dirty=true; message.clear(); fit_graph=true;
        unique_paths(); }
    ImGui::SameLine(); if(ImGui::Button(ed_label("Save All"))) save_all(); ImGui::SameLine(); if(ImGui::Button(ed_label("Open Material"))) ed_open_material(asset_path);
    ImGui::SameLine(); if(ImGui::Button(ed_label("Open Graph"))) ed_open_material(graph_path); ImGui::SameLine(); if(ImGui::Button(ed_label("Undo"))) undo(); ImGui::SameLine(); if(ImGui::Button(ed_label("Redo"))) redo(); ImGui::SameLine(); if(ImGui::Button(ed_label("Frame All"))) fit_graph=true;
    if(ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)&&ImGui::GetIO().KeyCtrl&&!ImGui::GetIO().WantTextInput) { if(ImGui::IsKeyPressed(ImGuiKey_S)) save_all(); }
    if(dirty) { ImGui::SameLine(); ImGui::TextColored(ImVec4(1,0.8f,0.25f,1),"Unsaved"); }
    ImGui::InputText(ed_label("Material Asset"),asset_path,sizeof asset_path);
    if(material.shader_kind==Z_MATERIAL_GRAPH) ImGui::InputText(ed_label("Graph Asset"),graph_path,sizeof graph_path);
    if(material.shader_kind==Z_MATERIAL_GLSL) ImGui::InputText(ed_label("GLSL Asset"),glsl_path,sizeof glsl_path);
    if(!message.empty()) ImGui::TextWrapped(ed_text("%s"),message.c_str());
    if(ImGui::BeginTable("##materialcolumns",3,ImGuiTableFlags_Resizable|ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Properties",ImGuiTableColumnFlags_WidthFixed,245); ImGui::TableSetupColumn("Graph",ImGuiTableColumnFlags_WidthStretch); ImGui::TableSetupColumn("Preview",ImGuiTableColumnFlags_WidthFixed,265);
        ImGui::TableNextRow(); ImGui::TableSetColumnIndex(0); ImGui::BeginChild("##materialproperties"); properties(); ImGui::EndChild();
        ImGui::TableSetColumnIndex(1);
        if(material.shader_kind==Z_MATERIAL_GLSL) {
            if(ImGui::Button(ed_label("Load GLSL"))) load_glsl(glsl_path);
            ImGui::TextWrapped(ed_text("%s"),ed_text("Define zMaterialVertex and zMaterialSurface; omit #version. Inputs, parameters and four texture samplers are supplied by the engine."));
            if(ImGui::InputTextMultiline("##glsl",glsl,sizeof glsl,ImVec2(-FLT_MIN,-FLT_MIN),ImGuiInputTextFlags_AllowTabInput)) dirty=true;
        } else {
            if(ImGui::BeginTabBar("##shadergraphmode")) {
                if(ImGui::BeginTabItem(ed_label("Graph"))) { canvas(); ImGui::EndTabItem(); }
                if(ImGui::BeginTabItem(ed_label("Generated GLSL"))) { ImGui::BeginChild("##generated",ImVec2(0,0),0,ImGuiWindowFlags_HorizontalScrollbar); ImGui::TextUnformatted(source.glsl?source.glsl:"Compile a graph first."); ImGui::EndChild(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
        }
        ImGui::TableSetColumnIndex(2); ImGui::BeginChild("##materialpreview"); preview_image(); ImGui::EndChild(); ImGui::EndTable();
    }
    ImGui::End();
}
void panel_material_shutdown() { if(sphere) z_scene_free(&preview); sphere=0; z_rt_destroy(&target); z_material_source_free(&source); }

bool panel_material_dirty() { return dirty; }
void panel_material_close_document() {
    ed.show_material = false;
    dirty = false;
}

// Authoring-only snapshot used by the shared editor transaction history.
namespace {
struct MaterialDocument {
    ZMaterialGraph graph;
    ZMaterial material;
    bool initialized;
    char asset_path[256], graph_path[256], glsl_path[256], glsl[65536];
};
}
std::vector<unsigned char> panel_material_capture() {
    MaterialDocument d{};
    d.graph=graph; d.material=material; d.initialized=initialized;
    memcpy(d.asset_path,asset_path,sizeof asset_path); memcpy(d.graph_path,graph_path,sizeof graph_path);
    memcpy(d.glsl_path,glsl_path,sizeof glsl_path); memcpy(d.glsl,glsl,sizeof glsl);
    const auto *p=reinterpret_cast<const unsigned char *>(&d);
    return {p,p+sizeof d};
}
void panel_material_restore(const std::vector<unsigned char> &bytes) {
    if(bytes.size()!=sizeof(MaterialDocument)) return;
    MaterialDocument d; memcpy(&d,bytes.data(),sizeof d);
    graph=d.graph; material=d.material; initialized=d.initialized;
    memcpy(asset_path,d.asset_path,sizeof asset_path); memcpy(graph_path,d.graph_path,sizeof graph_path);
    memcpy(glsl_path,d.glsl_path,sizeof glsl_path); memcpy(glsl,d.glsl,sizeof glsl);
    dirty=initialized; selected=-1; ed.show_material=initialized;
}

void append_material_save(std::vector<PendingSave> &rows) {
    if (dirty) rows.push_back({asset_path, save_all, material.shader_kind == Z_MATERIAL_GRAPH ? graph_path :
                               material.shader_kind == Z_MATERIAL_GLSL ? glsl_path : ""});
}
