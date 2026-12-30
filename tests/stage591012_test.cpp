#include "zephyra/zephyra.h"
#include "zephyra/package_protection.h"
#include "../editor/src/graph_preview.h"
#include "../editor/src/package_key_policy.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <thread>
#include <mutex>
#include <set>
#ifndef _WIN32
#include <sys/stat.h>
#endif
namespace fs=std::filesystem;
extern "C" FILE *z_asset_fopen_section(const char *,uint64_t *);
static std::mutex records_mutex;
static std::set<uint64_t> records;
static int invalid_graph_errors;
static void invalid_graph_log(ZLogLevel level,const char *message,void *) {
    if(level==Z_LOG_ERROR&&strstr(message,"invalid-play.zgraph"))++invalid_graph_errors;
}
static void log_record(const ZLogRecord *record,void *) {
    assert(record->level==Z_LOG_INFO && !strcmp(record->origin,"game")&&!strcmp(record->subsystem,"quest")&&!strcmp(record->context,"Actor 42"));
    assert(record->time>0&&!strcmp(record->message,"event"));
    std::lock_guard<std::mutex> lock(records_mutex);assert(records.insert(record->sequence).second);
}
static void read_package(const fs::path &folder) {
    assert(z_pak_mount((folder/"game.zpak").string().c_str()));
    size_t size=0;char *text=z_read_file("Assets/scene.zscene",&size);
    assert(text&&size==140000);for(size_t i=0;i<size;++i)assert((unsigned char)text[i]==i%251);z_free(text);
    uint64_t length=0;FILE *stream=z_asset_fopen_section("Assets/scene.zscene",&length);
    assert(stream&&length==140000);unsigned char bytes[256];assert(fread(bytes,1,sizeof bytes,stream)==sizeof bytes);
    for(size_t i=0;i<sizeof bytes;++i)assert(bytes[i]==i%251);fclose(stream);
    text=z_read_file("Assets/game.zgraph",&size);assert(text&&!strcmp(text,"compiled graph asset"));z_free(text);
    text=z_read_file("Assets/menu.zloc",&size);assert(text&&!strcmp(text,"localization table"));z_free(text);
    z_pak_unmount_all();
}
static void make_project(const fs::path &folder,const fs::path &source) {
    fs::create_directories(folder/"Assets/Scenes");fs::create_directories(folder/"Assets/Fonts");
    fs::copy_file(source/"editor/assets/fonts/Roboto-Medium.ttf",folder/"Assets/Fonts/default.ttf",fs::copy_options::overwrite_existing);
    fs::copy_file(source/"editor/assets/fonts/Roboto-LICENSE.txt",folder/"Assets/Fonts/Roboto-LICENSE.txt",fs::copy_options::overwrite_existing);
    ZScene scene;z_scene_init(&scene,"Packaged graphics menu");
    auto camera=z_entity_create(&scene,"Camera",0);auto *d=z_entity_get(&scene,camera);d->mask|=Z_COMP_CAMERA;z_camera_defaults(&d->camera);
    d->camera.perspective=true;d->camera.far_clip=100;d->transform.z=3;
    auto cube=z_entity_create(&scene,"Cube",0);z_entity_add_mesh(z_entity_get(&scene,cube),"primitive:cube");
    auto sun=z_entity_create(&scene,"Sun",0);d=z_entity_get(&scene,sun);z_entity_add_light(d,Z_LIGHT_DIRECTIONAL);d->light.shadows=true;
    scene.lighting3d.shadow_resolution=256;scene.render_settings.post.aa=Z_AA_NONE;
    auto button=z_entity_create(&scene,"Graphics quality menu",0);d=z_entity_get(&scene,button);z_entity_add_ui(d,Z_UI_BUTTON);
    d->ui.anchor=Z_ANCHOR_TOP_LEFT;d->ui.pivot=z_v2(0,0);d->ui.offset=z_v2(8,8);d->ui.size=z_v2(180,40);strcpy(d->ui.text,"Apply graphics quality");
    d->mask|=Z_COMP_SCRIPT;strcpy(d->script.graph,"Assets/Quality.zgraph");
    assert(z_scene_save(&scene,(folder/"Assets/Scenes/Main.zscene").string().c_str()));z_scene_free(&scene);
    ZGraph graph;z_graph_init(&graph,"Graphics quality");int previous=z_graph_add_node(&graph,ZN_ON_UI_CLICK,0,0);
    const char *keys[]={"aa","exposure","shadow_resolution","draw_distance"};float values[]={Z_AA_FXAA,1.5f,512,300};
    for(int i=0;i<4;++i){int node=z_graph_add_node(&graph,ZN_RENDER_SET,300.0f*(i+1),0);strcpy(z_graph_find_node(&graph,node)->text,keys[i]);z_graph_find_node(&graph,node)->defaults[1]=values[i];assert(z_graph_connect(&graph,previous,0,node,0));previous=node;}
    assert(z_graph_save(&graph,(folder/"Assets/Quality.zgraph").string().c_str()));z_graph_free(&graph);
    ZProjectSettings project;z_project_settings_default(&project);strcpy(project.name,"GraphicsMenu");strcpy(project.product,"GraphicsMenu");strcpy(project.start_scene,"Assets/Scenes/Main.zscene");
    project.width=320;project.height=240;project.pack_assets=project.encrypt_package=project.ship_package_key=true;project.vsync=false;
    assert(z_project_settings_save(&project,(folder/"game.zproject").string().c_str()));
    uint8_t key[32];assert(z_package_key_generate(key)&&z_package_key_save(key,(folder/".zephyra-package.key").string().c_str()));z_package_key_clear(key);
    assert(ensure_package_key_ignore(folder));
}
int main(int argc,char **argv) {
    if(argc==3&&!strcmp(argv[1],"--read")){read_package(fs::u8path(argv[2]));return 0;}
    if(argc==4&&!strcmp(argv[1],"--project")){make_project(fs::u8path(argv[2]),fs::u8path(argv[3]));return 0;}
    fs::path original=fs::current_path(),folder=original/"stage591012-fixture";
    fs::remove_all(folder);fs::create_directory(folder);fs::current_path(folder);
    std::ofstream(".gitignore")<<"# Existing project rules\n*.scratch\n";
    assert(ensure_package_key_ignore(folder));auto ignore_size=fs::file_size(".gitignore");
    assert(ensure_package_key_ignore(folder)&&fs::file_size(".gitignore")==ignore_size);
    fs::remove(".gitignore");fs::create_directory(".gitignore");assert(!ensure_package_key_ignore(folder));fs::remove(".gitignore");assert(ensure_package_key_ignore(folder));
    uint8_t key[32]={0},wrong[32]={0};assert(z_package_key_generate(key));assert(z_package_key_generate(wrong));
    assert(z_package_key_save(key,"game.zpak.key"));
#ifndef _WIN32
    struct stat permissions{};assert(!stat("game.zpak.key",&permissions));assert((permissions.st_mode&077)==0);
#endif
    uint8_t loaded[32];assert(z_package_key_load(loaded,"game.zpak.key")&&!memcmp(key,loaded,32));
    assert(!z_package_key_parse(loaded,"not a key")&&!memcmp(key,loaded,32));
    assert(!z_pak_mount_key("missing.zpak",key));
    auto *writer=z_pak_begin_encrypted("game.zpak",key);assert(writer);
    std::string content(140000,' ');for(size_t i=0;i<content.size();++i)content[i]=(char)(i%251);
    assert(z_pak_add(writer,"Assets/scene.zscene",content.data(),content.size()));
    assert(z_pak_add(writer,"Assets/game.zgraph","compiled graph asset",20));
    assert(!z_pak_add(writer,"Assets/game.zgraph","duplicate",9));
    assert(z_pak_add(writer,"Assets/menu.zloc","localization table",18));assert(z_pak_end(writer));
    assert(!z_pak_mount_key("game.zpak",wrong)&&!z_pak_mounted_count());
    assert(!z_pak_mount_key("game.zpak",nullptr)&&!z_pak_mounted_count());
    read_package(".");
    size_t size;char *encrypted=z_read_file("game.zpak",&size);assert(encrypted&&!memcmp(encrypted,"ZPKE",4));
    assert(std::string(encrypted,size).find("compiled graph asset")==std::string::npos);
    assert(z_write_file("truncated.zpak",encrypted,size-1)&&!z_pak_mount_key("truncated.zpak",key));
    encrypted[size-1]^=1;assert(z_write_file("damaged.zpak",encrypted,size)&&!z_pak_mount_key("damaged.zpak",key));
    encrypted[4]=99;assert(z_write_file("future.zpak",encrypted,size)&&!z_pak_mount_key("future.zpak",key));z_free(encrypted);
    char temp[1024];assert(!z_package_open("damaged.zpak",key,temp,sizeof temp)&&!temp[0]);
    writer=z_pak_begin_encrypted("aborted.zpak",key);assert(writer);z_pak_abort(writer);assert(!fs::exists("aborted.zpak"));
    ZProjectSettings settings;z_project_settings_default(&settings);settings.encrypt_package=settings.ship_package_key=true;
    assert(z_project_settings_save(&settings,"game.zproject"));ZProjectSettings reopened;assert(z_project_settings_load(&reopened,"game.zproject")&&reopened.encrypt_package&&reopened.ship_package_key);
    char *project=z_read_file("game.zproject",&size);assert(project&&!strstr(project,".key"));z_free(project);
    ZGraph parent,child;z_graph_init(&parent,"Parent");z_graph_init(&child,"Scene Script");
    z_graph_add_node(&parent,ZN_ON_START,0,0);assert(z_graph_save(&parent,"parent.zgraph"));
    strcpy(child.parent,"parent.zgraph");z_graph_add_node(&child,ZN_ON_UPDATE,0,0);assert(z_graph_save(&child,"child.zgraph"));
    GraphPreview preview;assert(preview.compile(child)&&!preview.refresh(child));std::string last=preview.generated;
    z_graph_add_var(&child,"speed",2);assert(preview.refresh(child));assert(preview.compile(child));last=preview.generated;
    auto stamp=fs::last_write_time("parent.zgraph");z_graph_add_var(&parent,"health",10);assert(z_graph_save(&parent,"parent.zgraph"));fs::last_write_time("parent.zgraph",stamp);
    assert(preview.refresh(child)&&preview.compile(child));last=preview.generated;
    assert(!preview.compile(child,[](const std::string &){return true;})&&preview.generated==last);
    assert(preview.compile(child));fs::remove("parent.zgraph");assert(preview.refresh(child));assert(!preview.compile(child)&&preview.generated==last);
    assert(z_graph_save(&parent,"parent.zgraph"));assert(preview.refresh(child)&&preview.compile(child));
    z_graph_free(&parent);z_graph_free(&child);
    ZScene scene;z_scene_init(&scene,"Graphics menu");auto camera=z_entity_create(&scene,"Camera",0);auto *view=z_entity_get(&scene,camera);view->mask|=Z_COMP_CAMERA;view->camera.near_clip=.05f;view->camera.far_clip=2000;
    assert(z_runtime_render_set(&scene,"shadow_resolution",512));assert(!z_runtime_render_set(&scene,"shadow_resolution",513));
    assert(z_runtime_render_set(&scene,"environment_intensity",2));assert(z_runtime_render_set(&scene,"draw_distance",400));
    assert(z_runtime_render_set(&scene,"ssr_strength",.5f));assert(z_runtime_render_set(&scene,"shutter",.5f));
    assert(z_runtime_render_save(&scene,"quality.zquality"));
    assert(z_runtime_render_set(&scene,"shadow_resolution",1024));assert(z_runtime_render_set(&scene,"draw_distance",800));
    assert(z_runtime_render_load(&scene,"quality.zquality"));assert(z_runtime_render_get(&scene,"shadow_resolution",0)==512&&z_runtime_render_get(&scene,"draw_distance",0)==400);
    float exposure=scene.render_settings.exposure;std::ofstream("bad.zquality")<<"ZQUALITY 1\nexposure 9\nshadow_resolution 123\n";
    assert(!z_runtime_render_load(&scene,"bad.zquality")&&scene.render_settings.exposure==exposure);
    ZCommandContext command{&scene,nullptr,false,0,false,false,false};char output[4096];
    assert(z_command_execute(&command,"RENDER.SET SHADOW_RESOLUTION 2048",output,sizeof output));
    assert(!z_command_execute(&command,"render.get missing",output,sizeof output));
    assert(z_command_execute(&command,"render.keys",output,sizeof output)&&strstr(output,"draw_distance"));
    assert(!z_command_execute(&command,"help extra",output,sizeof output));z_scene_free(&scene);
    ZGraph invalid;z_graph_init(&invalid,"Invalid Play graph");int begin=z_graph_add_node(&invalid,ZN_ON_START,0,0),call=z_graph_add_node(&invalid,ZN_CALL_PARENT,0,0);
    assert(z_graph_connect(&invalid,begin,0,call,0)&&z_graph_save(&invalid,"invalid-play.zgraph"));z_graph_free(&invalid);
    z_scene_init(&scene,"Invalid graph isolation");auto actor=z_entity_create(&scene,"Invalid Actor",0);auto *script=z_entity_get(&scene,actor);script->mask|=Z_COMP_SCRIPT;strcpy(script->script.graph,"invalid-play.zgraph");
    z_log_set_callback(invalid_graph_log,nullptr);ZRuntime runtime;z_runtime_init(&runtime,&scene,nullptr);z_runtime_update(&runtime,0);z_runtime_update(&runtime,0);
    z_runtime_free(&runtime);z_scene_free(&scene);z_script_cache_clear();z_log_set_callback(nullptr,nullptr);assert(invalid_graph_errors==1);
    z_log_set_record_callback(log_record,nullptr);std::thread workers[4];
    for(auto &worker:workers)worker=std::thread([]{for(int i=0;i<20;++i)z_log_at(Z_LOG_INFO,"game","quest","Actor 42","event");});
    for(auto &worker:workers)worker.join();z_log_set_record_callback(nullptr,nullptr);assert(records.size()==80);
    z_package_key_clear(key);z_package_key_clear(wrong);z_package_key_clear(loaded);
    fs::current_path(original);
    /* Retain the encrypted fixture for cross-platform reader verification. */
    puts("Stage 5.9/5.10/5.12: graphics, logs, graph invalidation and encrypted packages passed");
}
