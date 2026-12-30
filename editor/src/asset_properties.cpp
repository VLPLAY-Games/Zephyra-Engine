#include "editor.h"
#include "asset_properties.h"
#include "asset_document.h"
#include "zephyra/data_type.h"
#include "value_widget.h"
#include "content_search.h"
#include "asset_import.h"
#include "content_browser.h"
#include "content_preview.h"
#include "editor_history.h"
#include "misc/cpp/imgui_stdlib.h"
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>
#include <sstream>
#include <iomanip>
#include <atomic>
bool auxiliary_workspace_can_edit();
void auxiliary_focus_workspace();
namespace fs=std::filesystem;
namespace {
struct Doc {
    AssetDocument file;
    std::unique_ptr<ZDataType> data_type;
    std::unique_ptr<ZInputMap> input;
    std::unique_ptr<ZRenderPipelineSettings> pipeline;
    ZAudioAssetSettings audio{};
    bool is_audio=false,visible=true,focus=true,structured_dirty=false,invalid=false,close_requested=false;
    std::string destination,message;
};
std::vector<std::shared_ptr<Doc>> docs;
bool import_pending=false;
bool is_audio(const std::string &path) {
    auto e=content_search_fold(fs::path(path).extension().u8string());
    return e==".wav"||e==".ogg"||e==".mp3"||e==".flac";
}
static std::string read_text(const fs::path &path) {std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void models(Doc &doc) {
    doc.data_type.reset();doc.input.reset();doc.pipeline.reset();doc.invalid=false;doc.structured_dirty=false;
    doc.is_audio=is_audio(doc.file.asset);
    auto ext=content_search_fold(fs::path(doc.file.asset).extension().u8string());
    if(ext==".zstruct"||ext==".zenum") {doc.data_type=std::make_unique<ZDataType>();if(!z_data_type_load(doc.data_type.get(),doc.file.asset.c_str())){doc.data_type.reset();doc.invalid=true;}}
    else if(doc.is_audio) {
        doc.invalid=!z_audio_asset_settings_decode(&doc.audio,doc.file.text.c_str());
        if(doc.invalid)z_audio_asset_defaults(&doc.audio);
    } else if(content_search_fold(fs::path(doc.file.asset).extension().u8string())==".zinput") {
        doc.input=std::make_unique<ZInputMap>();z_input_map_init(doc.input.get(),nullptr);
        if(!z_input_map_load(doc.input.get(),doc.file.asset.c_str())) {doc.input.reset();doc.invalid=true;}
    } else if(content_search_fold(fs::path(doc.file.asset).extension().u8string())==".zpipeline") {
        doc.pipeline=std::make_unique<ZRenderPipelineSettings>();
        if(!z_render_pipeline_load(doc.pipeline.get(),doc.file.asset.c_str())){doc.pipeline.reset();doc.invalid=true;}
    }
}
bool serialize(Doc &doc) {
    if(doc.data_type) {
        auto temp=fs::path(doc.file.asset+".properties-tmp");
        if(fs::exists(temp)||!z_data_type_save(doc.data_type.get(),temp.u8string().c_str())){doc.invalid=true;doc.message="Invalid type: check names/IDs, enum values, referenced schemas, nonrecursive defaults and composite budgets.";return false;}
        doc.file.text=read_text(temp);std::error_code ec;fs::remove(temp,ec);
    }
    else if(doc.is_audio) {char text[512];if(!z_audio_asset_settings_encode(&doc.audio,text,sizeof text)) {doc.message="Invalid audio defaults. Volume 0..16, pitch .01..16 (streaming requires 1), pan -1..1.";doc.invalid=true;return false;} doc.file.text=text;}
    else if(doc.pipeline) {
        fs::path temp=fs::path(doc.file.asset).parent_path()/".pipeline-properties.tmp.zpipeline";
        if(fs::exists(temp)||!z_render_pipeline_save(doc.pipeline.get(),temp.u8string().c_str())){doc.invalid=true;doc.message="Invalid pipeline settings.";return false;}
        doc.file.text=read_text(temp);std::error_code ec;fs::remove(temp,ec);
    }
    else if(doc.input) {
        static unsigned serial=0;
        fs::path temp=fs::path(doc.file.asset).parent_path()/(".input-property-"+std::to_string(++serial)+".zinput");
        if(fs::exists(temp)||!z_input_map_save(doc.input.get(),temp.u8string().c_str())) {doc.invalid=true;doc.message="Invalid input map: check unique names, contexts, binding codes, thresholds and dead zone.";return false;}
        doc.file.text=read_text(temp);std::error_code ec;fs::remove(temp,ec);
    }
    doc.invalid=false;return true;
}
bool dirty(const Doc &d) {return d.file.dirty()||d.structured_dirty;}
bool save(const std::shared_ptr<Doc> &d) {
    if(ed.play!=PlayState::Edit||ed.build_running||asset_import_busy()||content_browser_working()) {d->message="Stop Play/build/import before saving.";return false;}
    if(d->file.asset=="Assets/input.zinput"&&ed.actions_dirty) {d->message="Project Settings has unsaved Input Actions. Save or revert that document first, then reload these properties.";return false;}
    if((d->structured_dirty&&!serialize(*d))||!d->file.save()) {if(!d->file.error.empty())d->message=d->file.error;return false;}
    d->structured_dirty=false;d->message="Saved";
    if(d->is_audio)z_audio_clip_invalidate(d->file.asset.c_str());
    if(d->file.asset=="Assets/input.zinput")z_input_map_load(&ed.actions,d->file.asset.c_str());
    models(*d);
    import_pending=true;content_browser_reindex();return true;
}
struct Snapshot {
    std::string text;
    ZAudioAssetSettings audio;
    std::shared_ptr<ZInputMap> input;
    bool structured_dirty,invalid,is_audio;
    std::shared_ptr<ZDataType> data_type;
    std::shared_ptr<ZRenderPipelineSettings> pipeline;
    explicit Snapshot(const Doc &d):text(d.file.text),audio(d.audio),input(d.input?std::make_shared<ZInputMap>(*d.input):nullptr),structured_dirty(d.structured_dirty),invalid(d.invalid),is_audio(d.is_audio),pipeline(d.pipeline?std::make_shared<ZRenderPipelineSettings>(*d.pipeline):nullptr){if(d.data_type)data_type=std::make_shared<ZDataType>(*d.data_type); }
    void apply(Doc &d) const {d.data_type=data_type?std::make_unique<ZDataType>(*data_type):nullptr;d.file.text=text;d.audio=audio;d.input=input?std::make_unique<ZInputMap>(*input):nullptr;d.structured_dirty=structured_dirty;d.invalid=invalid;d.is_audio=is_audio;d.pipeline=pipeline?std::make_unique<ZRenderPipelineSettings>(*pipeline):nullptr;}
};
void record(const std::shared_ptr<Doc> &d,const Snapshot &before) {
    auto after=std::make_shared<Snapshot>(*d),previous=std::make_shared<Snapshot>(before);std::weak_ptr<Doc> weak=d;
    ed_history_record("Edit asset properties",before.text.size()+after->text.size()+(d->input?2*sizeof(ZInputMap):0),[weak,previous,after](bool forward) {
        auto doc=weak.lock();if(!doc)return false;(forward?after:previous)->apply(*doc);doc->visible=true;doc->focus=true;auxiliary_focus_workspace();return true;
    });
}
bool open_dedicated(const std::string &path) {
    auto e=content_search_fold(fs::path(path).extension().u8string());
    if(e==".zactor"||e==".zanim3d"||e==".zskel2d")panel_authoring_open(path);
    else if(e==".zgraph")ed_open_graph(path);
    else if(e==".zscene"){ed_stop();ed_open_scene(path);}
    else if(e==".zmat"||e==".zshadergraph")ed_open_material(path);
    else if(e==".zanim")ed_open_clip(path);
    else if(e==".zctrl")ed_open_ctrl(path);
    else if(e==".ztimeline")ed_open_timeline(path);
    else if(e==".zscenes")ed.show_scenes=true;
    else if(e==".png"||e==".jpg"||e==".jpeg"||e==".ico"||e==".ttf"||e==".otf"||e==".zfont")content_preview_open(path);
    else {asset_import_select(path);return false;}
    return true;
}
bool audio_fields(Doc &d) {
    bool changed=false;
    changed|=ImGui::DragFloat(ed_label("Default volume"),&d.audio.volume,.01f,0,16);
    changed|=ImGui::Checkbox(ed_label("Loop by default"),&d.audio.loop);
    changed|=ImGui::Checkbox(ed_label("Prefer streaming for Audio Sources"),&d.audio.streaming);
    ImGui::BeginDisabled(d.audio.streaming);
    changed|=ImGui::DragFloat(ed_label("Default pitch"),&d.audio.pitch,.01f,.01f,16);
    ImGui::EndDisabled();
    if(d.audio.streaming&&d.audio.pitch!=1) {d.audio.pitch=1;changed=true;}
    changed|=ImGui::SliderFloat(ed_label("Default pan"),&d.audio.pan,-1,1);
    changed|=ed_combo("Default bus",&d.audio.bus,"SFX\0Music\0UI\0Voice\0");
    changed|=ImGui::InputInt(ed_label("Voice priority"),&d.audio.priority);
    ImGui::TextWrapped(ed_text("%s"),ed_text("Audio Source 'Inherit clip defaults' applies these settings; disabling it uses explicit instance settings. Script Play Sound applies volume as a gain multiplier. Low-level mixer and Audio Event layer parameters are explicit overrides. Streaming uses pitch 1."));
    if(ImGui::Button(ed_label(content_audio_playing(d.file.asset)?"Stop preview":"Preview draft settings"))) {
        if(content_audio_playing(d.file.asset))content_audio_toggle(d.file.asset);
        else if(z_audio_asset_settings_valid(&d.audio))content_audio_preview(d.file.asset,{d.audio.volume,d.audio.pitch,d.audio.pan,d.audio.loop,Z_BUS_EDITOR});
        else d.message="Correct invalid audio settings before preview.";
    }
    return changed;
}
bool input_fields(Doc &d) {
    if(!d.input) {ImGui::TextWrapped(ed_text("%s"),ed_text("Cannot parse this input asset. Correct the source and validate it before using structured properties."));return false;}
    auto &m=*d.input;bool changed=false;
    changed|=ImGui::SliderFloat(ed_label("Stick dead zone"),&m.deadzone,0,.95f);
    if(ImGui::CollapsingHeader(ed_label("Contexts"),ImGuiTreeNodeFlags_DefaultOpen)) {
        for(int i=0;i<m.context_count;i++) {auto &c=m.contexts[i];ImGui::PushID(i);changed|=ImGui::InputText(ed_label("Name"),c.name,sizeof c.name);changed|=ImGui::InputInt(ed_label("Priority"),&c.priority);changed|=ImGui::Checkbox(ed_label("Enabled"),&c.enabled);changed|=ImGui::Checkbox(ed_label("Consume"),&c.consume);ImGui::PopID();}
        if(ImGui::Button(ed_label("Add context"))&&m.context_count<Z_INPUT_CONTEXTS) {std::string name="Context"+std::to_string(m.context_count);if(z_input_context_add(&m,name.c_str(),0,false)>=0)changed=true;}
    }
    for(int i=0;i<m.count;i++) {
        auto &a=m.actions[i];ImGui::PushID(i);
        if(ImGui::CollapsingHeader(a.name,ImGuiTreeNodeFlags_DefaultOpen)) {
            changed|=ImGui::InputText(ed_label("Action name"),a.name,sizeof a.name);
            changed|=ed_combo("Type",&a.type,"Button\0Value\0Vector2\0");
            changed|=ImGui::InputInt(ed_label("Context index"),&a.context);
            changed|=ImGui::InputFloat(ed_label("Threshold"),&a.threshold);
            int erase=-1;
            for(int j=0;j<a.binding_count;j++) {
                ImGui::PushID(j);
                changed|=ed_combo("Binding type",&a.bindings[j].type,"Keyboard\0Mouse button\0Gamepad button\0Positive axis\0Negative axis\0Mouse delta X\0Mouse delta Y\0Mouse wheel X\0Mouse wheel Y\0");
                changed|=ImGui::InputInt(ed_label("Code"),&a.bindings[j].code);
                changed|=ImGui::InputFloat2("Scale XY",&a.scales[j].x);
                if(ImGui::Button(ed_label("Remove binding")))erase=j;
                ImGui::PopID();
            }
            if(erase>=0) {for(int j=erase;j+1<a.binding_count;j++){a.bindings[j]=a.bindings[j+1];a.scales[j]=a.scales[j+1];}--a.binding_count;changed=true;}
            if(ImGui::Button(ed_label("Add keyboard binding"))&&a.binding_count<Z_ACTION_MAX_BINDINGS) {int j=a.binding_count++;a.bindings[j]={Z_BIND_KEY,Z_KEY_SPACE};a.scales[j]=z_v2(1,0);changed=true;}
            if(ImGui::Button(ed_label("Delete action"))){for(int j=i;j+1<m.count;j++)m.actions[j]=m.actions[j+1];--m.count;changed=true;ImGui::PopID();break;}
        }
        ImGui::PopID();
    }
    if(ImGui::Button(ed_label("Add action"))&&m.count<Z_ACTION_MAX) {
        std::string name;for(int i=1;i<10000;i++){name="NewAction"+std::to_string(i);if(!z_input_action_find(&m,name.c_str()))break;}
        if(z_input_action_add(&m,name.c_str()))changed=true;
    }
    ImGui::TextWrapped(ed_text("%s"),ed_text("Binding codes use Zephyra key/button/axis IDs. Validation rejects invalid codes and duplicate names. This edits this asset, not a different global Input Actions map."));
    return changed;
}
}
void asset_properties_open(const std::string &path) {
    for(auto &d:docs)if(d->file.asset==path){if(!dirty(*d)){d->file.open(path);models(*d);}d->visible=d->focus=true;auxiliary_focus_workspace();return;}
    auto d=std::make_shared<Doc>();d->file.open(path);models(*d);d->destination=path;
    docs.push_back(d);auxiliary_focus_workspace();
}
bool asset_properties_visible(){for(auto &d:docs)if(d->visible)return true;return false;}
bool asset_properties_dirty(const std::string &path){for(auto &d:docs)if(d->file.asset==path&&dirty(*d))return true;return false;}
bool asset_properties_clean(){for(auto &d:docs)if(dirty(*d))return false;return true;}
void asset_properties_hide(){for(auto &d:docs)d->visible=false;}
void asset_properties_shutdown(){docs.clear();import_pending=false;}
void asset_properties_poll(){if(import_pending&&!save_review_active()&&!asset_import_busy()&&!ed.build_running&&!content_browser_working()){import_pending=false;asset_import_request();}}
void append_asset_property_saves(std::vector<PendingSave> &rows){for(auto &d:docs)if(dirty(*d))rows.push_back({d->file.path,[d]{return save(d);}});}
void asset_properties_content_changed(const std::string &from,const std::string &to) {
    for(auto &d:docs)if(d->file.asset==from||d->file.asset.rfind(from+"/",0)==0) {
        if(to.empty()){d->visible=false;continue;}
        auto next=to+d->file.asset.substr(from.size());d->file.open(next);models(*d);d->destination=next;
    }
}
void asset_properties_draw(ImGuiID dock) {
    for(auto &d:docs) {
        if(!d->visible)continue;
        std::string title=fs::path(d->file.asset).filename().u8string()+" Properties###assetprops:"+d->file.asset;
        bool open=true;
        ImGui::SetNextWindowDockID(dock,ImGuiCond_Always);
        if(d->focus){ImGui::SetNextWindowFocus();d->focus=false;}
        bool visible=ImGui::Begin(title.c_str(),&open,dirty(*d)?ImGuiWindowFlags_UnsavedDocument:0);
        if(!open){if(dirty(*d)){d->close_requested=true;ImGui::OpenPopup(ed_label("Unsaved asset"));}else d->visible=false;}
        if(ImGui::BeginPopupModal(ed_label("Unsaved asset"),nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped(ed_text("Save changes to %s?"),d->file.path.c_str());
            if(ImGui::Button(ed_label("Save"))&&save(d)){d->visible=false;d->close_requested=false;ImGui::CloseCurrentPopup();}
            ImGui::SameLine();if(ImGui::Button(ed_label("Discard"))){d->file.open(d->file.asset);models(*d);d->visible=false;d->close_requested=false;ImGui::CloseCurrentPopup();}
            ImGui::SameLine();if(ImGui::Button(ed_label("Cancel"))){d->close_requested=false;ImGui::CloseCurrentPopup();}
            ImGui::EndPopup();
        }
        if(!visible){ImGui::End();continue;}
        auto &cap=asset_capability(d->file.asset);
        ImGui::TextWrapped(ed_text("%s\n%s\n%s"),d->file.asset.c_str(),cap.name,cap.editor);
        if(!d->file.error.empty())ImGui::TextWrapped(ed_text("%s"),ed_text(d->file.error.c_str()));
        if(!d->message.empty())ImGui::TextWrapped(ed_text("%s"),ed_text(d->message.c_str()));
        ImGui::BeginDisabled(!auxiliary_workspace_can_edit()||ed.play!=PlayState::Edit);
        ImGui::BeginDisabled(!d->file.editable);
        if(ImGui::Button(ed_label("Save asset")))save(d);
        ImGui::EndDisabled();ImGui::SameLine();
        if(ImGui::Button(ed_label("Reload from disk"))&&!dirty(*d)){d->file.open(d->file.asset);models(*d);d->message.clear();}
        if(dirty(*d))ImGui::TextDisabled(ed_text("%s"),ed_text("Reload is blocked while this document has unsaved edits; use Undo or the close review."));
        if(ImGui::BeginTabBar(ed_label("Asset details"))) {
            if(ImGui::BeginTabItem(ed_label("Properties"))) {
                Snapshot before(*d);bool changed=false;
                if(d->data_type) {
                    auto &type=*d->data_type;changed|=ImGui::InputText(ed_label("Type name"),type.name,sizeof type.name);
                    ImGui::Text(ed_text("Stable identity: %s"),type.identity);
                    for(int i=0;i<type.count;i++) {auto &member=type.members[i];ImGui::PushID(i);
                        ImGui::Separator();ImGui::Text(ed_text("Member ID: %u"),member.id);changed|=ImGui::InputText(ed_label("Name"),member.name,sizeof member.name);
                        if(type.enumeration)changed|=ImGui::InputScalar(ed_label("Value"),ImGuiDataType_S64,&member.enum_value);
                        else changed|=value_widget(member.value);
                        if(type.count>1&&ImGui::Button(ed_label("Remove member"))){for(int j=i;j+1<type.count;j++)type.members[j]=type.members[j+1];type.count--;changed=true;ImGui::PopID();break;}
                        ImGui::PopID();
                    }
                    if(type.count<Z_DATA_MEMBERS&&ImGui::Button(ed_label("Add member"))) {
                        uint32_t id=type.next_id;
                        if(id<UINT32_MAX){type.next_id++;auto &m=type.members[type.count++];m={};m.id=id;m.enum_value=id-1;snprintf(m.name,sizeof m.name,"Member%u",id);changed=true;}
                    }
                    ImGui::TextWrapped(ed_text("%s"),ed_text("Keep member IDs stable when renaming. Type changes require explicit migration; recursive fields are not supported."));
                }
                else if(d->is_audio)changed=audio_fields(*d);
                else if(d->input)changed=input_fields(*d);
                else if(d->pipeline) {
                    auto &p=*d->pipeline;
                    changed|=ImGui::Checkbox(ed_label("Shadows"),&p.shadows);changed|=ImGui::Checkbox(ed_label("Depth prepass"),&p.depth_prepass);changed|=ImGui::Checkbox(ed_label("SSAO"),&p.ssao);changed|=ImGui::Checkbox(ed_label("Sky"),&p.sky);changed|=ImGui::Checkbox(ed_label("Transparent"),&p.transparent);changed|=ImGui::Checkbox(ed_label("Bloom"),&p.bloom);changed|=ImGui::Checkbox(ed_label("Instancing"),&p.instancing);changed|=ImGui::Checkbox(ed_label("Static batching"),&p.static_batching);changed|=ImGui::InputInt(ed_label("Batch limit"),&p.batch_limit);changed|=ImGui::DragFloat(ed_label("Exposure"),&p.exposure,.01f,.001f,64);
                    ImGui::TextWrapped(ed_text("%s"),ed_text("Post-processing and tone-mapping fields remain editable in validated Source."));
                }
                else {
                    std::error_code ec;auto bytes=fs::file_size(fs::u8path(d->file.asset),ec);
                    if(!ec)ImGui::Text(ed_text("Source size: %llu bytes"),(unsigned long long)bytes);
                    ImGui::TextWrapped(ed_text("%s"),cap.source_editable?"Edit the serialized fields in Source. Native format validation runs before replacement.":"Properties are read-only here. Use the dedicated editor/import settings below; unsupported binary fields are not exposed as editable placeholders.");
                    if(ImGui::Button(ed_label("Open dedicated editor / preview")))open_dedicated(d->file.asset);
                    if(ImGui::Button(ed_label("Import settings")))asset_import_select(d->file.asset);
                }
                if(changed){d->structured_dirty=true;serialize(*d);record(d,before);}
                ImGui::SeparatorText(ed_text("Source path and references"));
                ImGui::InputText(ed_label("Move source to"),&d->destination);
                ImGui::BeginDisabled(dirty(*d)||!d->file.error.empty());
                if(ImGui::Button(ed_label("Move source and update references")))content_browser_request_move(d->file.asset,d->destination);
                ImGui::EndDisabled();
                ImGui::TextWrapped(ed_text("%s"),ed_text("Save this document first. Move/Rename uses the Content Browser reference-aware transaction, including sidecars and Undo."));
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(ed_label("Source"))) {
                Snapshot before(*d);
                ImGui::BeginDisabled(!d->file.editable||(d->invalid&&d->structured_dirty));
                bool changed=false;
                if(d->file.text.find('\0')!=std::string::npos)ImGui::TextWrapped(ed_text("%s"),ed_text("Binary data: use the dedicated editor or import settings. Raw binary fields are not exposed as text."));
                else changed=ImGui::InputTextMultiline("##source",&d->file.text,ImVec2(-1,ImGui::GetContentRegionAvail().y-40));
                ImGui::EndDisabled();
                if(changed) {
                    d->structured_dirty=false;d->invalid=false;d->data_type.reset();d->input.reset();d->pipeline.reset();d->is_audio=false;
                    record(d,before);
                }
                ImGui::TextDisabled(ed_text("%s"),ed_text("Source edits are validated on Save; reload after saving to regenerate structured controls."));
                ImGui::EndTabItem();
            }
            if(ImGui::BeginTabItem(ed_label("Dependencies"))) {
                std::ifstream index("Library/content-index.txt");std::string line;bool found=false;
                while(std::getline(index,line)) {
                    std::istringstream row(line);std::string path,type,id,tags;size_t n=0;
                    if(!(row>>std::quoted(path)>>std::quoted(type)>>std::quoted(id)>>std::quoted(tags)>>n)||n>16384||path!=d->file.asset)continue;
                    found=true;ImGui::TextWrapped(ed_text("Type: %s\nStable ID: %s\nTags: %s"),type.c_str(),id.c_str(),tags.c_str());
                    for(size_t i=0;i<n;i++){std::string dep;if(row>>std::quoted(dep))ImGui::BulletText(ed_text("%s"),dep.c_str());}
                    break;
                }
                if(!found)ImGui::TextWrapped(ed_text("%s"),ed_text("Asset index is pending. Refresh Content Browser to inspect registered dependencies."));
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::EndDisabled();ImGui::End();
    }
}
void asset_properties_smoke(int step) {
    static bool passed=true;
    auto check=[](bool value,const char *what){if(!value){passed=false;Z_ERROR("[Properties smoke] %s",what);}};
    if(step==0) {
        fs::create_directories("Assets/PropertySmoke");
        short silence[64]={};check(z_audio_write_wav("Assets/PropertySmoke/Preview.wav",silence,64,48000),"create audio");
        fs::remove("Assets/PropertySmoke/Preview.wav.zaudio");
        asset_properties_open("Assets/PropertySmoke/Preview.wav");
        auto map=std::make_unique<ZInputMap>();z_input_map_init(map.get(),nullptr);
        z_input_action_add(map.get(),"PropertyAction");check(z_input_map_save(map.get(),"Assets/PropertySmoke/Custom.zinput"),"create input");
        asset_properties_open("Assets/PropertySmoke/Custom.zinput");
    } else if(step==1) {
        check(docs.size()>=2,"two property documents");if(docs.size()<2)return;
        auto d=docs[docs.size()-2];Snapshot before(*d);d->audio.volume=.375f;d->audio.loop=true;d->structured_dirty=true;check(serialize(*d),"serialize draft");record(d,before);
        check(dirty(*d),"dirty draft");ed_history_undo();
    } else if(step==2) {
        if(docs.size()<2)return;
        auto d=docs[docs.size()-2];
        check(d->audio.volume==1&&!dirty(*d),"undo property");ed_history_redo();
    } else if(step==3) {
        if(docs.size()<2)return;
        auto d=docs[docs.size()-2];
        check(d->audio.volume==.375f&&dirty(*d),"redo property");
        auto input=docs.back();check(input->input!=nullptr,"input model");if(input->input){Snapshot prior(*input);input->input->deadzone=.3f;input->structured_dirty=true;check(serialize(*input),"serialize input");record(input,prior);}
        std::vector<PendingSave> rows;append_asset_property_saves(rows);check(rows.size()==2,"Save All includes both documents");for(auto &row:rows)check(row.save(),"Save All property callback");
        check(asset_properties_clean(),"clean after Save All");
        ZAudioAssetSettings settings;check(z_audio_asset_settings_load(&settings,d->file.asset.c_str())&&settings.volume==.375f&&settings.loop,"persisted clip defaults");
        auto again=std::make_unique<ZInputMap>();z_input_map_init(again.get(),nullptr);check(z_input_map_load(again.get(),input->file.asset.c_str())&&again->deadzone==.3f,"persisted custom input");
    } else if(step==4) {
        asset_properties_open("Assets/PropertySmoke/Preview.wav");check(docs.size()==2,"reopen reuses tab");
    } else if(step==5) {
        const char *report=getenv("ZEPHYRA_PROPERTY_REPORT");if(report){std::ofstream out(report);out<<(passed?"PASS":"FAIL")<<" properties: native tabs, undo/redo, Save All, defaults and independent input\n";}
    }
}
