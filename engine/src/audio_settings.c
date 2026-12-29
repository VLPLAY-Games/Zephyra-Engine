#include "zephyra/audio.h"
#include "zephyra/assets.h"
#include <stdio.h>
void z_audio_asset_defaults(ZAudioAssetSettings *s) { *s=(ZAudioAssetSettings){1,1,0,false,false,Z_BUS_SFX,0}; }
bool z_audio_asset_settings_valid(const ZAudioAssetSettings *s) {
    return s&&isfinite(s->volume)&&s->volume>=0&&s->volume<=16&&isfinite(s->pitch)&&s->pitch>=.01f&&s->pitch<=16&&isfinite(s->pan)&&s->pan>=-1&&s->pan<=1&&s->bus>=0&&s->bus<Z_BUS_EDITOR&&s->priority>=-10000&&s->priority<=10000&&(!s->streaming||s->pitch==1);
}
bool z_audio_asset_settings_decode(ZAudioAssetSettings *out,const char *text) {
    if(!out||!text||strlen(text)>4096)return false;
    ZAudioAssetSettings s;z_audio_asset_defaults(&s);
    char copy[4097];snprintf(copy,sizeof copy,"%s",text);char *save=NULL;bool header=false;unsigned seen=0;
    for(char *l=strtok_r(copy,"\r\n",&save);l;l=strtok_r(NULL,"\r\n",&save)) {
        while(*l==' '||*l=='\t')l++;
        if(!*l||*l=='#')continue;
        if(!header) { if(strcmp(l,"ZAUDIO 1"))return false;header=true;continue; }
        char key[32],extra;float v;
        if(sscanf(l,"%31s %f %c",key,&v,&extra)!=2||!isfinite(v))return false;
        unsigned bit=0;
        if(!strcmp(key,"volume")){s.volume=v;bit=1;}
        else if(!strcmp(key,"pitch")){s.pitch=v;bit=2;}
        else if(!strcmp(key,"pan")){s.pan=v;bit=4;}
        else if(!strcmp(key,"loop")&&(v==0||v==1)){s.loop=v!=0;bit=8;}
        else if(!strcmp(key,"streaming")&&(v==0||v==1)){s.streaming=v!=0;bit=16;}
        else if(!strcmp(key,"bus")&&v>=0&&v<Z_BUS_EDITOR&&floorf(v)==v){s.bus=(int)v;bit=32;}
        else if(!strcmp(key,"priority")&&v>=-10000&&v<=10000&&floorf(v)==v){s.priority=(int)v;bit=64;}
        else return false;
        if(seen&bit)return false;
        seen|=bit;
    }
    if(!header||!z_audio_asset_settings_valid(&s))return false;
    *out=s;return true;
}
bool z_audio_asset_settings_encode(const ZAudioAssetSettings *s,char *out,size_t size) {
    if(!z_audio_asset_settings_valid(s)||!out||!size)return false;
    int n=snprintf(out,size,"ZAUDIO 1\nvolume %.9g\npitch %.9g\npan %.9g\nloop %d\nstreaming %d\nbus %d\npriority %d\n",s->volume,s->pitch,s->pan,s->loop,s->streaming,s->bus,s->priority);
    return n>0&&(size_t)n<size;
}
bool z_audio_asset_settings_load(ZAudioAssetSettings *out,const char *clip) {
    if(!out||!clip||strlen(clip)>255)return false;
    const char *path=z_asset_resolve(clip,NULL);if(!path)return false;
    char side[512];snprintf(side,sizeof side,"%s.zaudio",path);
    size_t bytes=0;char *text=z_read_file(side,&bytes);
    if(!text) { z_audio_asset_defaults(out);return true; }
    bool ok=bytes<=4096&&bytes==strlen(text)&&z_audio_asset_settings_decode(out,text);z_free(text);return ok;
}
int z_audio_play_asset(const char *path,float gain,int bus) {
    if(!path||!isfinite(gain)||gain<0)return 0;
    ZAudioAssetSettings settings;
    if(!z_audio_asset_settings_load(&settings,path)) { Z_WARN("[Audio] Invalid asset defaults: %s",path);return 0; }
    ZAudioPlay p={settings.volume*gain,settings.pitch,settings.pan,settings.loop,bus>=0?bus:settings.bus};
    int voice=z_audio_play_ex(z_audio_clip_get(path),p);
    if(voice)z_audio_voice_priority(voice,settings.priority);
    return voice;
}
