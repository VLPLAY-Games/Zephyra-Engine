#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "zephyra/package_protection.h"
#include "../../third_party/monocypher/monocypher.h"
#include <stdio.h>
#include <errno.h>
#include <limits.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif
#ifdef __SWITCH__
#include <switch.h>
#endif

#define CHUNK 65536u
#define HEADER 40u
static void put64(uint8_t *p,uint64_t v){for(int i=0;i<8;++i)p[i]=(uint8_t)(v>>(i*8));}
static uint64_t get64(const uint8_t *p){uint64_t v=0;for(int i=7;i>=0;--i)v=(v<<8)|p[i];return v;}
static bool random_bytes(uint8_t *out,size_t n) {
#ifdef _WIN32
    HMODULE lib=LoadLibraryExW(L"advapi32.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!lib)return false;
    BOOLEAN (WINAPI *random_fn)(PVOID,ULONG)=NULL;
    FARPROC symbol=GetProcAddress(lib,"SystemFunction036");
    memcpy(&random_fn,&symbol,sizeof random_fn);
    bool ok=random_fn && n<=ULONG_MAX && random_fn(out,(ULONG)n);
    FreeLibrary(lib);return ok;
#elif defined(__SWITCH__)
    randomGet(out,n);return true;
#else
    FILE *f=fopen("/dev/urandom","rb");
    if(!f)return false;
    bool ok=fread(out,1,n,f)==n;fclose(f);return ok;
#endif
}
void z_package_key_clear(uint8_t key[32]){if(key)crypto_wipe(key,32);}
bool z_package_key_generate(uint8_t key[32]){if(!key)return false;if(random_bytes(key,32))return true;z_package_key_clear(key);return false;}
static int hex_digit(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
bool z_package_key_parse(uint8_t key[32],const char *hex){
    uint8_t parsed[32];
    if(!key||!hex||strlen(hex)!=64)return false;
    for(int i=0;i<32;++i){int a=hex_digit(hex[i*2]),b=hex_digit(hex[i*2+1]);if(a<0||b<0){crypto_wipe(parsed,32);return false;}parsed[i]=(uint8_t)((a<<4)|b);}
    memcpy(key,parsed,32);crypto_wipe(parsed,32);return true;
}
bool z_package_key_load(uint8_t key[32],const char *path){
    FILE *f=path?fopen(path,"rb"):NULL;if(!f)return false;
    char hex[68]={0};size_t n=fread(hex,1,sizeof hex-1,f);bool ok=!ferror(f)&&feof(f);fclose(f);
    while(n&&(hex[n-1]=='\n'||hex[n-1]=='\r'))hex[--n]=0;
    ok=ok&&n==64&&z_package_key_parse(key,hex);crypto_wipe(hex,sizeof hex);return ok;
}
static FILE *private_file(const char *path) {
#ifdef _WIN32
    wchar_t wide[1024];if(!MultiByteToWideChar(CP_UTF8,0,path,-1,wide,1024))return NULL;
    HANDLE handle=CreateFileW(wide,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if(handle==INVALID_HANDLE_VALUE)return NULL;
    int fd=_open_osfhandle((intptr_t)handle,_O_BINARY|_O_WRONLY);
    if(fd<0){CloseHandle(handle);remove(path);return NULL;}
    FILE *f=_fdopen(fd,"wb");if(!f){_close(fd);remove(path);}return f;
#else
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0)return NULL;
    FILE *f=fdopen(fd,"wb");if(!f){close(fd);remove(path);}return f;
#endif
}
bool z_package_temporary(char *path,size_t cap){
    if(!path||cap<512||cap>INT_MAX)return false;
#ifdef _WIN32
    wchar_t dir[MAX_PATH],name[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    if(!n||n>=MAX_PATH||!GetTempFileNameW(dir,L"zpk",0,name))return false;
    if(!WideCharToMultiByte(CP_UTF8,0,name,-1,path,(int)cap,NULL,NULL)){DeleteFileW(name);return false;}
    return true;
#elif defined(__SWITCH__)
    mkdir("sdmc:/switch",0700);mkdir("sdmc:/switch/zephyra",0700);
    uint8_t random[16];if(!random_bytes(random,sizeof random))return false;
    char hex[33];for(int i=0;i<16;++i)snprintf(hex+i*2,3,"%02x",random[i]);
    snprintf(path,cap,"sdmc:/switch/zephyra/.package-%s.tmp",hex);
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0600);if(fd<0)return false;close(fd);return true;
#else
    snprintf(path,cap,"/tmp/zephyra-package-XXXXXX");
    int fd=mkstemp(path);if(fd<0)return false;close(fd);return true;
#endif
}
bool z_package_key_save(const uint8_t key[32],const char *path){
    if(!key||!path||strlen(path)>470)return false;
    char temp[512];snprintf(temp,sizeof temp,"%s.new",path);
    FILE *f=private_file(temp);if(!f)return false;
    char hex[65];for(int i=0;i<32;++i)snprintf(hex+i*2,3,"%02x",key[i]);
    bool ok=fwrite(hex,1,64,f)==64;if(fclose(f))ok=false;crypto_wipe(hex,sizeof hex);
    if(ok)ok=z_replace_file(temp,path);
    if(!ok)remove(temp);
    return ok;
}
static bool transform(FILE *in,FILE *out,const uint8_t key[32],bool writing){
    uint8_t header[HEADER]={'Z','P','K','E',1,0,0,0};
    uint64_t total;
    if(writing){
        if(fseek(in,0,SEEK_END))return false;
        long size=ftell(in);if(size<0||fseek(in,0,SEEK_SET))return false;
        total=(uint64_t)size;put64(header+8,total);
        if(!random_bytes(header+16,24)||fwrite(header,1,HEADER,out)!=HEADER)return false;
    }else{
        if(fread(header,1,HEADER,in)!=HEADER||memcmp(header,"ZPKE\1\0\0\0",8))return false;
        total=get64(header+8);
        if(total>(uint64_t)LONG_MAX)return false;
    }
    crypto_aead_ctx context;crypto_aead_init_x(&context,key,header+16);
    uint8_t *plain=z_alloc(CHUNK),*cipher=z_alloc(CHUNK),ad[HEADER+8],tag[16];
    memcpy(ad,header,HEADER);bool ok=true;uint64_t at=0;
    /* Include one authenticated chunk even for an empty input. */
    do {
        size_t n=(size_t)(total-at>CHUNK?CHUNK:total-at);put64(ad+HEADER,at);
        if(writing){
            if(fread(plain,1,n,in)!=n){ok=false;break;}
            crypto_aead_write(&context,cipher,tag,ad,sizeof ad,plain,n);
            if(fwrite(tag,1,16,out)!=16||fwrite(cipher,1,n,out)!=n){ok=false;break;}
        }else{
            if(fread(tag,1,16,in)!=16||fread(cipher,1,n,in)!=n||crypto_aead_read(&context,plain,tag,ad,sizeof ad,cipher,n)) {ok=false;break;}
            if(fwrite(plain,1,n,out)!=n){ok=false;break;}
        }
        at+=n;
    }while(at<total);
    if(fgetc(in)!=EOF||ferror(in)||ferror(out))ok=false;
    crypto_wipe(plain,CHUNK);crypto_wipe(cipher,CHUNK);crypto_wipe(&context,sizeof context);z_free(plain);z_free(cipher);
    return ok;
}
bool z_package_seal(const char *plain,const char *sealed,const uint8_t key[32]){
    if(!plain||!sealed||!key||strlen(sealed)>470)return false;
    uint8_t random[8];if(!random_bytes(random,sizeof random))return false;
    char suffix[17];for(int i=0;i<8;++i)snprintf(suffix+i*2,3,"%02x",random[i]);
    char temp[512];snprintf(temp,sizeof temp,"%s.new-%s",sealed,suffix);
    FILE *in=fopen(plain,"rb"),*out=private_file(temp);
    if(!in||!out){if(in)fclose(in);if(out){fclose(out);remove(temp);}return false;}
    bool ok=transform(in,out,key,true);fclose(in);if(fclose(out))ok=false;
    if(ok)ok=z_replace_file(temp,sealed);
    if(!ok)remove(temp);
    return ok;
}
bool z_package_open(const char *sealed,const uint8_t key[32],char *temp,size_t cap){
    if(!sealed||!key)return false;
    if(!z_package_temporary(temp,cap)){Z_ERROR("[Package] Cannot create private temporary storage. Check temp/SD permissions and free disk space.");return false;}
    FILE *in=fopen(sealed,"rb"),*out=fopen(temp,"wb");
    bool ok=in&&out&&transform(in,out,key,false);
    if(in)fclose(in);
    if(out&&fclose(out))ok=false;
    if(!ok){remove(temp);temp[0]=0;Z_ERROR("[Package] Missing/wrong key, damaged encrypted package, unsupported envelope or unavailable temporary storage.");}
    return ok;
}
