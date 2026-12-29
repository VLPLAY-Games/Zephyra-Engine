#include "../editor/src/asset_document.h"
#include "zephyra/audio.h"
#include "zephyra/input.h"
#include "zephyra/script.h"
#include "zephyra/localization.h"
#include <filesystem>
#include <fstream>
#include <memory>
#include <cassert>
#include <cstring>
namespace fs=std::filesystem;
static void write(const char *p,const char *s){std::ofstream(p,std::ios::binary)<<s;}
int main() {
    fs::create_directories("property-test/Assets");auto old=fs::current_path();fs::current_path("property-test");
    short samples[8]={1000,0,0,0,0,0,0,0};assert(z_audio_write_wav("Assets/clip.wav",samples,8,48000));
    AssetDocument doc;assert(doc.open("Assets/clip.wav")&&doc.editable&&!doc.dirty());
    assert(!fs::exists("Assets/clip.wav.zaudio"));
    ZAudioAssetSettings settings;assert(z_audio_asset_settings_decode(&settings,doc.text.c_str()));
    assert(settings.volume==1&&!settings.loop);settings.volume=.25f;settings.loop=true;settings.pan=.5f;
    char text[512];assert(z_audio_asset_settings_encode(&settings,text,sizeof text));doc.text=text;
    assert(doc.dirty()&&doc.save()&&!doc.dirty());
    ZAudioAssetSettings loaded;assert(z_audio_asset_settings_load(&loaded,"Assets/clip.wav"));assert(loaded.volume==.25f&&loaded.loop);
    auto saved=doc.text;doc.text="ZAUDIO 1\nvolume nan\n";assert(!doc.save());doc.text=saved;
    assert(!z_audio_asset_settings_decode(&settings,"ZAUDIO 1\nvolume 1\nvolume 2\n"));
    assert(!z_audio_asset_settings_decode(&settings,"ZAUDIO 1\nstreaming 1\npitch 2\n"));
    write("Assets/clip.wav.zaudio","ZAUDIO 1\nvolume .5\n");assert(!doc.save()); // External conflict preserved.
    assert(doc.open("Assets/clip.wav"));assert(z_audio_asset_settings_decode(&settings,doc.text.c_str())&&settings.volume==.5f);
    auto map=std::make_unique<ZInputMap>();z_input_map_init(map.get(),nullptr);assert(z_input_action_add(map.get(),"Jump"));assert(z_input_map_save(map.get(),"Assets/custom.zinput"));
    assert(doc.open("Assets/custom.zinput"));doc.text="ZINPUT 999\n";assert(!doc.save());assert(z_input_map_load(map.get(),"Assets/custom.zinput"));
    assert(doc.open("Assets/custom.zinput"));doc.text=doc.saved+"\n";assert(doc.save());
    write("Assets/binary.znav","Z\001\000binary");assert(doc.open("Assets/binary.znav")&&!doc.editable);assert(!doc.save());
    write("Assets/loc.zloc","ZLOC 1\nlanguages en ru\n\"hello\" \"Hello\" \"Privet\"\n");
    assert(z_loc_load("Assets/loc.zloc"));assert(z_loc_set_language("ru"));auto revision=z_loc_revision();std::string error;
    assert(asset_validate_document("Assets/loc.zloc",error));assert(z_loc_revision()==revision&&!strcmp(z_loc_language(),"ru"));
    write("Assets/data.json","{\"value\":1}");assert(doc.open("Assets/data.json"));doc.text="{";assert(!doc.save());
    assert(asset_capability("Assets/INPUT.ZINPUT").source_editable);
    assert(!asset_capability("Assets/unknown.xxyz").source_editable);
    assert(!doc.open("../outside.txt"));
    ZScene scene{};z_scene_init(&scene,"Audio");auto e=z_entity_create(&scene,"Source",0);auto *d=z_entity_get(&scene,e);z_entity_add_audio(d);
    assert(d->audio.use_asset_defaults);assert(z_scene_save(&scene,"Assets/audio.zscene"));ZScene restored{};assert(z_scene_load(&restored,"Assets/audio.zscene"));assert(z_entity_get(&restored,restored.root_first)->audio.use_asset_defaults);
    // Offline pull mixer verifies inherited defaults and explicit instance overrides.
    z_audio_init_offline(48000);settings.volume=.25f;settings.loop=true;settings.streaming=false;settings.pitch=1;
    assert(z_audio_asset_settings_encode(&settings,text,sizeof text));write("Assets/clip.wav.zaudio",text);
    auto *source=z_entity_get(&restored,restored.root_first);strcpy(source->audio.clip,"Assets/clip.wav");
    ZRuntime runtime{};z_runtime_init(&runtime,&restored,nullptr);z_runtime_update(&runtime,.001f);
    float buffer[256]={};z_audio_mix(buffer,128);assert(source->audio.voice&&z_audio_voice_playing(source->audio.voice));assert(source->audio.asset_gain==.25f);
    z_runtime_free(&runtime);source->audio.use_asset_defaults=false;source->audio.loop=false;source->audio.started=false;
    z_runtime_init(&runtime,&restored,nullptr);z_runtime_update(&runtime,.001f);z_audio_mix(buffer,128);assert(!z_audio_voice_playing(source->audio.voice));
    z_runtime_free(&runtime);z_audio_shutdown();
    settings.volume=.75f;assert(z_audio_asset_settings_encode(&settings,text,sizeof text));
    auto *pak=z_pak_begin("audio.zpak");assert(pak&&z_pak_add(pak,"Assets/clip.wav.zaudio",text,strlen(text))&&z_pak_end(pak));
    assert(z_pak_mount("audio.zpak"));assert(z_audio_asset_settings_load(&loaded,"Assets/clip.wav")&&loaded.volume==.75f);z_pak_unmount_all();
    z_scene_free(&scene);z_scene_free(&restored);z_input_map_free(map.get());z_loc_clear();
    fs::current_path(old);fs::remove_all("property-test");
    puts("Audio defaults, atomic/validated asset properties, conflicts and read-only capabilities passed");
}
