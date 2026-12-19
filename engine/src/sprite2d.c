#include "zephyra/sprite2d.h"
#include <stdio.h>

bool z_sprite_atlas_load(ZSpriteAtlas *out, const char *path) {
    size_t bytes=0; char *text=z_read_file(path,&bytes);
    if(!text) return false;
    ZSpriteAtlas *a=z_alloc(sizeof *a); bool ok=bytes<=1024*1024, header=false;
    char *save=NULL;
    for(char *l=strtok_r(text,"\r\n",&save);l&&ok;l=strtok_r(NULL,"\r\n",&save)) {
        while(*l==' '||*l=='\t') l++;
        if(!*l||*l=='#') continue;
        int n=0;
        if(!header) {
            int version=0;
            ok=sscanf(l,"zatlas %d %d %d %n",&version,&a->width,&a->height,&n)==3&&n&&l[n]==0&&version==1&&a->width>0&&a->width<=16384&&a->height>0&&a->height<=16384;
            header=true;
        } else if(strncmp(l,"texture ",8)==0) {
            ok=!a->texture[0]&&sscanf(l,"texture \"%255[^\"]\" %n",a->texture,&n)==1&&n&&l[n]==0;
        } else if(strncmp(l,"normal ",7)==0) {
            ok=!a->normal_map[0]&&sscanf(l,"normal \"%255[^\"]\" %n",a->normal_map,&n)==1&&n&&l[n]==0;
        } else if(strncmp(l,"region ",7)==0&&a->count<Z_ATLAS_REGIONS) {
            ZAtlasRegion *r=&a->regions[a->count];
            ok=sscanf(l,"region \"%63[^\"]\" %f %f %f %f %n",r->name,&r->pixels.x,&r->pixels.y,&r->pixels.w,&r->pixels.h,&n)==5&&n&&l[n]==0;
            ZRect p=r->pixels;
            ok=ok&&isfinite(p.x)&&isfinite(p.y)&&isfinite(p.w)&&isfinite(p.h)&&p.x>=0&&p.y>=0&&p.w>0&&p.h>0&&p.x+p.w<=a->width&&p.y+p.h<=a->height;
            for(int i=0;i<a->count;i++) if(!strcmp(a->regions[i].name,r->name)) ok=false;
            a->count++;
        } else ok=false;
    }
    ok=ok&&header&&a->texture[0]&&a->count;
    if(ok) *out=*a; else Z_WARN("Invalid sprite atlas: %s",path);
    z_free(a); z_free(text); return ok;
}
const ZAtlasRegion *z_sprite_atlas_region(const ZSpriteAtlas *a,const char *name) {
    if(a&&name) for(int i=0;i<a->count;i++) if(!strcmp(a->regions[i].name,name)) return &a->regions[i];
    return NULL;
}
ZRect z_sprite_atlas_uv(const ZSpriteAtlas *a,const ZAtlasRegion *r) {
    if(!a||!r||a->width<=0||a->height<=0) return (ZRect){0,0,1,1};
    return (ZRect){r->pixels.x/a->width,r->pixels.y/a->height,r->pixels.w/a->width,r->pixels.h/a->height};
}
typedef struct Asset { char path[256]; void *data; bool skeleton; } Asset;
static Asset cache[128]; static int cache_count;
static const void *get_asset(const char *path,bool skeleton) {
    if(!path||!path[0]||strlen(path)>=256) return NULL;
    for(int i=0;i<cache_count;i++) if(cache[i].skeleton==skeleton&&!strcmp(cache[i].path,path)) return cache[i].data;
    if(cache_count==128) { Z_WARN("2D asset cache full; clear unused assets"); return NULL; }
    Asset *a=&cache[cache_count++]; snprintf(a->path,sizeof a->path,"%s",path);a->skeleton=skeleton;
    a->data=z_alloc(skeleton?sizeof(ZSkeleton2D):sizeof(ZSpriteAtlas));
    if(!(skeleton?z_skeleton2d_load(a->data,path):z_sprite_atlas_load(a->data,path))) {z_free(a->data);a->data=NULL;}
    return a->data;
}
const ZSpriteAtlas *z_sprite_atlas_get(const char *p){return get_asset(p,false);}
const ZSkeleton2D *z_skeleton2d_get(const char *p){return get_asset(p,true);}
void z_sprite2d_cache_clear(void){for(int i=0;i<cache_count;i++)z_free(cache[i].data);memset(cache,0,sizeof cache);cache_count=0;}

static void fit(float *a,float *b,float size){float sum=*a+*b;if(sum>size&&sum>0){float f=size/sum;*a*=f;*b*=f;}}
int z_sprite_nine_slice(ZSpritePatch out[9],ZVec2 size,ZVec2 source,ZRect uv,ZSliceBorders b,float ppu){
    if(!out||!isfinite(size.x)||!isfinite(size.y)||!isfinite(source.x)||!isfinite(source.y)||size.x<=0||size.y<=0||source.x<=0||source.y<=0||!isfinite(ppu)||ppu<=0||
       !isfinite(b.left)||!isfinite(b.right)||!isfinite(b.top)||!isfinite(b.bottom)||b.left<0||b.right<0||b.top<0||b.bottom<0) return 0;
    fit(&b.left,&b.right,source.x);fit(&b.bottom,&b.top,source.y);
    float l=b.left/ppu,r=b.right/ppu,bot=b.bottom/ppu,t=b.top/ppu;fit(&l,&r,size.x);fit(&bot,&t,size.y);
    float x[4]={-size.x*.5f,-size.x*.5f+l,size.x*.5f-r,size.x*.5f};
    float y[4]={-size.y*.5f,-size.y*.5f+bot,size.y*.5f-t,size.y*.5f};
    float u[4]={uv.x,uv.x+uv.w*b.left/source.x,uv.x+uv.w*(1-b.right/source.x),uv.x+uv.w};
    float v[4]={uv.y+uv.h,uv.y+uv.h*(1-b.bottom/source.y),uv.y+uv.h*b.top/source.y,uv.y};
    int n=0;
    for(int j=0;j<3;j++) for(int i=0;i<3;i++) if(x[i+1]>x[i]&&y[j+1]>y[j]&&u[i+1]>u[i]&&v[j]>v[j+1])
        out[n++]=(ZSpritePatch){z_v2((x[i]+x[i+1])*.5f,(y[j]+y[j+1])*.5f),z_v2(x[i+1]-x[i],y[j+1]-y[j]),{u[i],v[j+1],u[i+1]-u[i],v[j]-v[j+1]}};
    return n;
}
void z_draw_nine_slice(const ZTexture *tex,ZMat4 model,ZVec2 size,ZColor c,ZRect uv,ZSliceBorders b,float ppu,bool fx,bool fy){
    ZSpritePatch p[9];ZVec2 source=tex?z_v2(tex->width*uv.w,tex->height*uv.h):z_v2(size.x*ppu,size.y*ppu);
    int n=z_sprite_nine_slice(p,size,source,uv,b,ppu);
    for(int i=0;i<n;i++) {
        ZVec2 center=p[i].center;if(fx)center.x=-center.x;if(fy)center.y=-center.y;
        ZMat4 m=z_mat4_mul(model,z_mat4_trs(center,0,z_v2(1,1)));
        z_draw_sprite(tex,m,p[i].size,c,p[i].uv,fx,fy);
    }
}
void z_sprite2d_play(ZSprite2D *a,const char *clip,float fade){
    if(!a||!clip)return;
    char name[64];snprintf(name,sizeof name,"%s",clip);
    snprintf(a->previous_clip,sizeof a->previous_clip,"%s",a->clip);a->previous_time=a->time;
    snprintf(a->clip,sizeof a->clip,"%s",name);a->time=0;a->fade_elapsed=0;a->fade_duration=isfinite(fade)?fmaxf(fade,0):0;a->paused=false;
}
void z_sprite2d_update(ZSprite2D *a,float dt){
    if(!a||a->paused||!isfinite(dt)||dt<0)return;
    a->effect.time+=dt;
    if(!a->skeleton[0])return;
    float speed=isfinite(a->speed)&&a->speed!=0?a->speed:1;
    a->time+=dt*speed;a->previous_time+=dt*speed;a->fade_elapsed=fminf(a->fade_elapsed+dt,a->fade_duration);
    const ZSkeleton2D *s=z_skeleton2d_get(a->skeleton);
    if(s){int clip=z_skeleton2d_clip(s,a->clip);if(clip>=0){const ZClip2D *c=&s->clips[clip];if(c->loop){a->time=fmodf(a->time,c->duration);if(a->time<0)a->time+=c->duration;}else a->time=fmaxf(0,fminf(a->time,c->duration));}}
}
