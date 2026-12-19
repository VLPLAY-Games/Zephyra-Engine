#include "zephyra/texture_stream.h"
#include "stb_image.h"
#include <limits.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef CRITICAL_SECTION Mutex;
static void lock(Mutex *m){EnterCriticalSection(m);} static void unlock(Mutex *m){LeaveCriticalSection(m);}
#else
#include <pthread.h>
typedef pthread_mutex_t Mutex;
static void lock(Mutex *m){pthread_mutex_lock(m);} static void unlock(Mutex *m){pthread_mutex_unlock(m);}
#endif
#define STREAM_SLOTS 256
#define MIB ((size_t)1024*1024)
typedef struct StreamEntry { char path[256]; ZTexture tex; int desired,loaded; bool failed,busy; uint64_t touched; size_t bytes; } StreamEntry;
static struct {
    bool initialized,running,stop; Mutex mutex;
#ifdef _WIN32
    HANDLE thread; CONDITION_VARIABLE wake;
#else
    pthread_t thread; pthread_cond_t wake;
#endif
    StreamEntry entries[STREAM_SLOTS]; uint64_t frame; size_t budget,bytes;
    unsigned char *result; int result_index,result_size,result_w,result_h;
    bool result_ready; int uploads,evictions;
} S;
static size_t configured_budget=256*MIB;
static void signal_worker(void){
#ifdef _WIN32
 WakeConditionVariable(&S.wake);
#else
 pthread_cond_signal(&S.wake);
#endif
}
static void wait_worker(void){
#ifdef _WIN32
 SleepConditionVariableCS(&S.wake,&S.mutex,INFINITE);
#else
 pthread_cond_wait(&S.wake,&S.mutex);
#endif
}
/* Downsample the decoded image before handing ownership to the render thread.
 * Full image CPU memory exists only during one worker job. */
static unsigned char *decode(const char *path,int size,int *w,int *h) {
    FILE *file=fopen(path,"rb");if(!file)return NULL;
    if(fseek(file,0,SEEK_END)!=0){fclose(file);return NULL;}long length=ftell(file);
    if(length<=0||(size_t)length>256*MIB||fseek(file,0,SEEK_SET)!=0){fclose(file);return NULL;}
    size_t bytes=(size_t)length;char *data=z_alloc(bytes);int channels;
    if(fread(data,1,bytes,file)!=bytes){fclose(file);z_free(data);return NULL;}fclose(file);
    if(bytes>256*MIB || bytes>INT_MAX || !stbi_info_from_memory((const unsigned char *)data,(int)bytes,w,h,&channels) || *w<=0 || *h<=0 || *w>8192 || *h>8192) { z_free(data);return NULL; }
    unsigned char *pixels=stbi_load_from_memory((const unsigned char *)data,(int)bytes,w,h,&channels,4);z_free(data);
    if(!pixels) return NULL;
    while(*w>size||*h>size) {
        int nw=(*w+1)/2,nh=(*h+1)/2;unsigned char *next=z_alloc((size_t)nw*nh*4);
        for(int y=0;y<nh;y++)for(int x=0;x<nw;x++)for(int c=0;c<4;c++) {
            unsigned sum=0,count=0;
            for(int dy=0;dy<2;dy++)for(int dx=0;dx<2;dx++)if(x*2+dx<*w&&y*2+dy<*h){sum+=pixels[((size_t)(y*2+dy)*(*w)+x*2+dx)*4+c];count++;}
            next[((size_t)y*nw+x)*4+c]=(unsigned char)((sum+count/2)/count);
        }
        stbi_image_free(pixels);pixels=next;*w=nw;*h=nh;
    }
    return pixels;
}
#ifdef _WIN32
static DWORD WINAPI worker(LPVOID unused) {
#else
static void *worker(void *unused) {
#endif
    lock(&S.mutex);
    while(!S.stop) {
        int index=-1;
        if(!S.result_ready) for(int i=0;i<STREAM_SLOTS;i++) {
            StreamEntry *e=&S.entries[i];
            if(e->path[0]&&!e->failed&&!e->busy&&e->desired>0&&e->desired!=e->loaded&&S.frame-e->touched<=2 && (index<0||e->touched>S.entries[index].touched)) index=i;
        }
        if(index<0) {wait_worker();continue;}
        StreamEntry *e=&S.entries[index];e->busy=true;int size=e->desired;char path[256];memcpy(path,e->path,256);
        unlock(&S.mutex);int w=0,h=0;unsigned char *pixels=decode(path,size,&w,&h);lock(&S.mutex);
        e->busy=false;
        if(S.stop){stbi_image_free(pixels);break;}
        if(!pixels){e->failed=true;continue;}
        S.result=pixels;S.result_index=index;S.result_size=size;S.result_w=w;S.result_h=h;S.result_ready=true;
    }
    unlock(&S.mutex);
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}
static void initialize(void) {
    if(S.initialized)return;
    memset(&S,0,sizeof S);S.budget=configured_budget;
#ifdef _WIN32
    InitializeCriticalSection(&S.mutex);InitializeConditionVariable(&S.wake);
#else
    pthread_mutex_init(&S.mutex,NULL);pthread_cond_init(&S.wake,NULL);
#endif
    S.initialized=true;
#ifdef _WIN32
    S.thread=CreateThread(NULL,0,worker,NULL,0,NULL);S.running=S.thread!=NULL;
#else
    S.running=pthread_create(&S.thread,NULL,worker,NULL)==0;
#endif
    if(!S.running)Z_WARN("Texture streaming worker could not start");
}
static size_t texture_bytes(int w,int h) {
    size_t bytes=0;for(;;){bytes+=(size_t)w*h*4;if(w==1&&h==1)break;w=w>1?w/2:1;h=h>1?h/2:1;}return bytes;
}
static void evict(int i){StreamEntry *e=&S.entries[i];S.bytes-=e->bytes;e->bytes=0;e->loaded=0;z_texture_destroy(&e->tex);S.evictions++;}
void z_texture_stream_budget(size_t bytes){configured_budget=bytes<32*MIB?32*MIB:bytes;if(S.initialized){lock(&S.mutex);S.budget=configured_budget;unlock(&S.mutex);}}
void z_texture_stream_begin(void) {
    initialize();lock(&S.mutex);S.frame++;S.uploads=S.evictions=0;
    size_t incoming=S.result_ready?texture_bytes(S.result_w,S.result_h):0;
    int replacement=S.result_ready?S.result_index:-1;
    size_t replaced=replacement>=0?S.entries[replacement].bytes:0;
    while(S.bytes-replaced+incoming>S.budget) {
        int oldest=-1;for(int i=0;i<STREAM_SLOTS;i++)if(i!=replacement&&S.entries[i].tex.id&&(oldest<0||S.entries[i].touched<S.entries[oldest].touched))oldest=i;
        if(oldest<0)break;
        evict(oldest);
    }
    if(S.result_ready) {
        StreamEntry *e=&S.entries[replacement];S.bytes-=e->bytes;z_texture_destroy(&e->tex);
        e->tex=z_texture_create_ex(S.result,S.result_w,S.result_h,(ZTextureImport){true,true,true});
        e->bytes=incoming;e->loaded=S.result_size;S.bytes+=incoming;S.uploads++;
        stbi_image_free(S.result);S.result=NULL;S.result_ready=false;
    }
    signal_worker();unlock(&S.mutex);
}
const ZTexture *z_texture_stream_request(const char *path,int pixels) {
    if(!path||!path[0]||strlen(path)>=256)return NULL;
    initialize();lock(&S.mutex);
    int size=128;while(size<pixels&&size<2048)size*=2;
    int slot=-1;for(int i=0;i<STREAM_SLOTS;i++)if(!strcmp(S.entries[i].path,path)){slot=i;break;}
    if(slot<0)for(int i=0;i<STREAM_SLOTS;i++)if(!S.entries[i].path[0]){slot=i;snprintf(S.entries[i].path,256,"%s",path);break;}
    /* Recycle only unused metadata; resident texture IDs survive the entire frame. */
    if(slot<0)for(int i=0;i<STREAM_SLOTS;i++)if(!S.entries[i].tex.id&&!S.entries[i].busy&&(!S.result_ready||S.result_index!=i)&&S.frame-S.entries[i].touched>120){slot=i;memset(&S.entries[i],0,sizeof S.entries[i]);snprintf(S.entries[i].path,256,"%s",path);break;}
    const ZTexture *result=NULL;
    if(slot>=0) {StreamEntry *e=&S.entries[slot];int old=e->desired;
        if(e->touched!=S.frame)e->desired=size;else if(size>e->desired)e->desired=size;
        /* Hysteresis: avoid oscillating one mip level at a threshold. */
        if(e->loaded&&e->desired<e->loaded&&e->desired*4>e->loaded)e->desired=e->loaded;
        e->touched=S.frame;if(e->tex.id)result=&e->tex;
        if(!S.running)e->failed=true;
        if(old!=e->desired||!e->loaded)signal_worker();
    }
    unlock(&S.mutex);return result;
}
ZTextureStreamStats z_texture_stream_stats(void) {
    ZTextureStreamStats stats={0};if(!S.initialized){stats.budget_bytes=configured_budget;return stats;}
    lock(&S.mutex);stats.budget_bytes=S.budget;stats.resident_bytes=S.bytes;stats.uploads=S.uploads;stats.evictions=S.evictions;
    for(int i=0;i<STREAM_SLOTS;i++){StreamEntry *e=&S.entries[i];stats.resident+=e->tex.id!=0;stats.failed+=e->failed;stats.pending+=e->path[0]&&!e->failed&&e->desired!=e->loaded&&S.frame-e->touched<=2;}
    unlock(&S.mutex);return stats;
}
void z_texture_stream_clear(void) {
    if(!S.initialized)return;
    lock(&S.mutex);S.stop=true;signal_worker();unlock(&S.mutex);
#ifdef _WIN32
    if(S.running){WaitForSingleObject(S.thread,INFINITE);CloseHandle(S.thread);}
#else
    if(S.running)pthread_join(S.thread,NULL);
#endif
    stbi_image_free(S.result);for(int i=0;i<STREAM_SLOTS;i++)z_texture_destroy(&S.entries[i].tex);
#ifdef _WIN32
    DeleteCriticalSection(&S.mutex);
#else
    pthread_mutex_destroy(&S.mutex);pthread_cond_destroy(&S.wake);
#endif
    memset(&S,0,sizeof S);
}
