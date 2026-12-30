#include "zephyra/core.h"
#include "zephyra/assets.h"
#include "zephyra/diagnostics.h"
#include "zephyra/package_protection.h"

#include <stdarg.h>
#include <stdio.h>
#include <limits.h>
#include <time.h>
#include <stdatomic.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static ZLogCallback g_log_cb;
static void *g_log_user;
static ZLogRecordCallback g_record_cb;
static void *g_record_user;
static atomic_uint_fast64_t g_log_sequence;
void z_log_set_record_callback(ZLogRecordCallback cb, void *user) { g_record_cb=cb; g_record_user=user; }
static bool log_tag(const char *text,const char *tag) {
    if(!text)return false;
    for(const char *p=text;*p;++p) {
        size_t i=0;
        while(tag[i]&&p[i]){char c=p[i];if(c>='A'&&c<='Z')c+='a'-'A';if(c!=tag[i])break;++i;}
        if(!tag[i])return true;
    }
    return false;
}
ZLogLevel z_log_effective_level(ZLogLevel level,const char *text) {
    if(level<Z_LOG_TRACE||level>Z_LOG_ERROR||level==Z_LOG_ERROR||log_tag(text,"[error]"))return Z_LOG_ERROR;
    if(level==Z_LOG_WARN||log_tag(text,"[warn]")||log_tag(text,"[warning]"))return Z_LOG_WARN;
    if(level==Z_LOG_TRACE||log_tag(text,"[trace]")||log_tag(text,"[debug]"))return Z_LOG_TRACE;
    return Z_LOG_INFO;
}

void z_log_set_callback(ZLogCallback cb, void *user) {
    g_log_cb = cb;
    g_log_user = user;
}

static void log_record(ZLogLevel level, const char *origin, const char *subsystem, const char *context, const char *fmt, va_list ap) {
    static const char *names[] = {"TRACE", "INFO", "WARN", "ERROR"};
    char msg[1024];
    if (level < Z_LOG_TRACE || level > Z_LOG_ERROR || !fmt) return;
    vsnprintf(msg, sizeof msg, fmt, ap);
    level=z_log_effective_level(level,msg);
    const char *base=subsystem ? subsystem : "core";
    for (const char *p=base; *p; ++p) if (*p=='/' || *p=='\\') base=p+1;
    ZLogRecord record={level,atomic_fetch_add(&g_log_sequence,1)+1,z_time_now(),origin?origin:"engine",base,context?context:"",msg};
    char formatted[1408];
    snprintf(formatted,sizeof formatted,"[%s][%s][%s]%s%s%s %s",names[level],record.origin,base,*record.context?"[":"",record.context,*record.context?"]":"",msg);
    fprintf(level >= Z_LOG_WARN ? stderr : stdout, "%s\n", formatted);
    if (g_record_cb) g_record_cb(&record,g_record_user);
    if (g_log_cb) g_log_cb(level, formatted, g_log_user);
}
void z_log_at(ZLogLevel level,const char *origin,const char *subsystem,const char *context,const char *fmt,...) {
    va_list ap; va_start(ap,fmt); log_record(level,origin,subsystem,context,fmt,ap); va_end(ap);
}
void z_log(ZLogLevel level,const char *fmt,...) {
    va_list ap; va_start(ap,fmt); log_record(level,"engine","core","",fmt,ap); va_end(ap);
}

void *z_alloc(size_t size) {
    void *p = calloc(1, size ? size : 1);
    if (!p) { fprintf(stderr, "Out of memory (%zu bytes)\n", size); abort(); }
    #ifndef NDEBUG
    z_memory_allocated(p,size);
    #endif
    return p;
}

void *z_realloc(void *p, size_t size) {
    #ifndef NDEBUG
    z_memory_freed(p);
    #endif
    p = realloc(p, size ? size : 1);
    if (!p) { fprintf(stderr, "Out of memory (%zu bytes)\n", size); abort(); }
    #ifndef NDEBUG
    z_memory_allocated(p,size);
    #endif
    return p;
}

void z_free(void *p) {
#ifndef NDEBUG
 z_memory_freed(p);
#endif
 free(p); }

/* ------------------------------------------------------------- asset archives */

typedef struct PakEntry { char *name; uint64_t offset, size; } PakEntry;
typedef struct Pak { char path[1024]; FILE *f; PakEntry *entries; uint32_t seed, count; bool temporary; } Pak;
static Pak g_paks[4];
static int g_pak_count;
static bool g_pak_cleanup_registered;

static void put_u32(unsigned char *b, uint32_t v) { for (int i = 0; i < 4; i++) b[i] = (unsigned char)(v >> (8 * i)); }
static void put_u64(unsigned char *b, uint64_t v) { for (int i = 0; i < 8; i++) b[i] = (unsigned char)(v >> (8 * i)); }
static uint32_t get_u32(const unsigned char *b) { uint32_t v = 0; for (int i = 3; i >= 0; i--) v = (v << 8) | b[i]; return v; }
static uint64_t get_u64(const unsigned char *b) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = (v << 8) | b[i]; return v; }

#define PAK_HEADER 20   /* "ZPAK", version u32, index offset u64, entry count u32 */

static const char *pak_name(const char *path, char *buf, size_t cap) {
    while (path[0] == '.' && (path[1] == '/' || path[1] == '\\')) path += 2;
    size_t n = strlen(path);
    if (n >= cap) return NULL;
    for (size_t i = 0; i <= n; i++) buf[i] = path[i] == '\\' ? '/' : path[i];
    return buf;
}

/* A reversible byte mask. The seed travels with the archive. FILE-backed
 * audio and scene streams need direct random access to their original bytes. */
static bool direct_stream(const char *name) {
    const char *ext = strrchr(name, '.');
    if (!ext || strlen(ext) > 8) return false;
    char lower[9] = {0};
    for (int i = 0; ext[i]; ++i)
        lower[i] = ext[i] >= 'A' && ext[i] <= 'Z' ? ext[i] + 32 : ext[i];
    return !strcmp(lower, ".wav") || !strcmp(lower, ".ogg") || !strcmp(lower, ".mp3") ||
           !strcmp(lower, ".flac") || !strcmp(lower, ".zscene");
}
static void mask_bytes(unsigned char *data, size_t size, uint32_t seed, uint64_t offset) {
    if (!seed) return;
    for (size_t i = 0; i < size; ++i) {
        uint32_t x = seed * 2246822519u + (uint32_t)(offset + i) * 2654435761u;
        data[i] ^= (unsigned char)((x >> 24) | 1u);
    }
}

static bool pak_mount_plain(const char *pak_path) {
    if (g_pak_count >= (int)Z_ARRAY_LEN(g_paks)) return false;
    FILE *f = fopen(pak_path, "rb");
    if (!f) return false;
    unsigned char h[PAK_HEADER];
    if (fread(h, 1, PAK_HEADER, f) != PAK_HEADER || memcmp(h, "ZPAK", 4) != 0) { fclose(f); return false; }
    uint32_t version = get_u32(h + 4), seed = 0;
    if (version == 2) {
        unsigned char key[4];
        if (fread(key, 1, 4, f) != 4 || !(seed = get_u32(key))) { fclose(f); return false; }
    } else if (version != 1) { fclose(f); return false; }
    uint64_t index_at = get_u64(h + 8);
    uint32_t count = get_u32(h + 16);
    Pak *p = &g_paks[g_pak_count];
    uint64_t start = PAK_HEADER + (seed ? 4 : 0);
    if (index_at < start || index_at > LONG_MAX || fseek(f, 0, SEEK_END)) { fclose(f); return false; }
    long end = ftell(f);
    if (end < 0 || index_at > (uint64_t)end || count > ((uint64_t)end - index_at) / 19 ||
        fseek(f, (long)index_at, SEEK_SET)) { fclose(f); return false; }
    p->seed = seed;
    p->entries = z_alloc(sizeof(PakEntry) * ((size_t)count + 1));
    for (uint32_t i = 0; i < count; i++) {
        unsigned char e[2];
        if (fread(e, 1, 2, f) != 2) goto bad;
        size_t len = (size_t)e[0] | ((size_t)e[1] << 8);
        if (!len || len >= 512) goto bad;
        p->entries[i].name = z_alloc(len + 1);
        unsigned char t[16];
        if (fread(p->entries[i].name, 1, len, f) != len || fread(t, 1, 16, f) != 16) { z_free(p->entries[i].name); goto bad; }
        p->entries[i].offset = get_u64(t);
        p->entries[i].size = get_u64(t + 8);
        p->count = i + 1;
        mask_bytes((unsigned char *)p->entries[i].name, len, seed, i);
        if (memchr(p->entries[i].name, 0, len) || p->entries[i].offset < start ||
            p->entries[i].offset > index_at || p->entries[i].size > index_at - p->entries[i].offset) goto bad;
    }
    snprintf(p->path, sizeof p->path, "%s", pak_path);
    p->f = f;
    g_pak_count++;
    return true;
bad:
    for (uint32_t i = 0; i < p->count; i++) z_free(p->entries[i].name);
    z_free(p->entries);
    memset(p, 0, sizeof *p);
    fclose(f);
    return false;
}

bool z_pak_mount_key(const char *path,const uint8_t key[32]) {
    if(!path)return false;
    FILE *f=fopen(path,"rb");if(!f)return false;
    char magic[4];bool encrypted=fread(magic,1,4,f)==4&&!memcmp(magic,"ZPKE",4);fclose(f);
    if(!encrypted)return pak_mount_plain(path);
    if(!key){Z_ERROR("[Package] Encrypted archive needs a 256-bit package key.");return false;}
    if(g_pak_count>=(int)Z_ARRAY_LEN(g_paks))return false;
    char temp[1024];
    if(!z_package_open(path,key,temp,sizeof temp))return false;
    if(!pak_mount_plain(temp)){remove(temp);return false;}
    if(!g_pak_cleanup_registered){atexit(z_pak_unmount_all);g_pak_cleanup_registered=true;}
    g_paks[g_pak_count-1].temporary=true;return true;
}
bool z_pak_mount(const char *path) {
    if(!path)return false;
    FILE *f=fopen(path,"rb");if(!f)return false;
    char magic[4];bool encrypted=fread(magic,1,4,f)==4&&!memcmp(magic,"ZPKE",4);fclose(f);
    if(!encrypted)return pak_mount_plain(path);
    uint8_t key[32]={0};
    const char *env=getenv("ZEPHYRA_PACKAGE_KEY");
    char sidecar[1100];snprintf(sidecar,sizeof sidecar,"%s.key",path);
    bool loaded=env?z_package_key_parse(key,env):z_package_key_load(key,sidecar);
    if(!loaded){z_package_key_clear(key);Z_ERROR("[Package] Missing/invalid package key; supply ZEPHYRA_PACKAGE_KEY or the archive .key sidecar.");return false;}
    bool ok=z_pak_mount_key(path,key);z_package_key_clear(key);return ok;
}

void z_pak_unmount_all(void) {
    for (int i = 0; i < g_pak_count; i++) {
        for (uint32_t k = 0; k < g_paks[i].count; k++) z_free(g_paks[i].entries[k].name);
        z_free(g_paks[i].entries);
        if (g_paks[i].f) fclose(g_paks[i].f);
        if (g_paks[i].temporary) remove(g_paks[i].path);
    }
    memset(g_paks, 0, sizeof g_paks);
    g_pak_count = 0;
}

int z_pak_mounted_count(void) { return g_pak_count; }

static const PakEntry *pak_find(const char *path, Pak **owner) {
    if (!g_pak_count) return NULL;
    char norm[512];
    const char *n = pak_name(path, norm, sizeof norm);
    if (!n) return NULL;
    for (int i = 0; i < g_pak_count; i++)
        for (uint32_t k = 0; k < g_paks[i].count; k++)
            if (!strcmp(g_paks[i].entries[k].name, n)) { *owner = &g_paks[i]; return &g_paks[i].entries[k]; }
    return NULL;
}

/* Independent file cursor for decoder workers. Mount/unmount only on control thread.
 * Reopening avoids sharing stdio position with z_read_file or another decoder. */
FILE *z_asset_fopen_section(const char *path, uint64_t *length) {
    path=z_asset_resolve(path,NULL);
    if(!path)return NULL;
    if (!path || !length) return NULL;
    Pak *owner = NULL;
    const PakEntry *pe = pak_find(path, &owner);
    FILE *f = fopen(pe ? owner->path : path, "rb");
    if (!f) return NULL;
    if (pe) {
        if (pe->offset > LONG_MAX || fseek(f, (long)pe->offset, SEEK_SET)) { fclose(f); return NULL; }
        *length = pe->size;
    } else {
        if (fseek(f, 0, SEEK_END)) { fclose(f); return NULL; }
        long len = ftell(f);
        if (len < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
        *length = (uint64_t)len;
    }
    return f;
}

struct ZPakWriter { FILE *f; PakEntry *entries; uint32_t count, cap, seed; uint64_t pos; char plain[1024],destination[1024]; uint8_t key[32]; bool encrypted; };

ZPakWriter *z_pak_begin_encrypted(const char *path,const uint8_t key[32]) {
    if(!path||!key||strlen(path)>=1024)return NULL;
    char temp[1024];if(!z_package_temporary(temp,sizeof temp))return NULL;
    ZPakWriter *w=z_pak_begin(temp);
    if(!w){remove(temp);return NULL;}
    w->encrypted=true;memcpy(w->key,key,32);
    snprintf(w->plain,sizeof w->plain,"%s",temp);snprintf(w->destination,sizeof w->destination,"%s",path);return w;
}

ZPakWriter *z_pak_begin(const char *out_path) {
    return z_pak_begin_masked(out_path, 0);
}

ZPakWriter *z_pak_begin_masked(const char *out_path, uint32_t seed) {
    FILE *f = fopen(out_path, "wb");
    if (!f) return NULL;
    unsigned char h[PAK_HEADER] = {0};
    unsigned char key[4];
    put_u32(key, seed);
    if (fwrite(h, 1, PAK_HEADER, f) != PAK_HEADER ||
        (seed && fwrite(key, 1, 4, f) != 4)) { fclose(f); return NULL; }
    ZPakWriter *w = z_alloc(sizeof *w);
    w->f = f;
    w->seed = seed;
    w->pos = PAK_HEADER + (seed ? 4 : 0);
    return w;
}

bool z_pak_add(ZPakWriter *w, const char *name, const void *data, size_t size) {
    if(!w||!name)return false;
    char norm[512];
    const char *n = pak_name(name, norm, sizeof norm);
    if (!n || !*n || (size && !data)) return false;
    for(uint32_t i=0;i<w->count;++i)if(!strcmp(w->entries[i].name,n))return false;
    if (w->count == w->cap) { w->cap = w->cap ? w->cap * 2 : 64; w->entries = z_realloc(w->entries, sizeof(PakEntry) * w->cap); }
    PakEntry *e = &w->entries[w->count++];
    e->name = z_alloc(strlen(n) + 1);
    memcpy(e->name, n, strlen(n));
    e->offset = w->pos;
    e->size = size;
    if (w->seed && !direct_stream(n)) {
        unsigned char block[4096];
        for (size_t at = 0; at < size;) {
            size_t len = size - at < sizeof block ? size - at : sizeof block;
            memcpy(block, (const unsigned char *)data + at, len);
            mask_bytes(block, len, w->seed, w->pos + at);
            if (fwrite(block, 1, len, w->f) != len) return false;
            at += len;
        }
    } else if (size && fwrite(data, 1, size, w->f) != size) return false;
    w->pos += size;
    return true;
}

bool z_pak_end(ZPakWriter *w) {
    if(!w)return false;
    bool ok = true;
    uint64_t index_at = w->pos;
    for (uint32_t i = 0; i < w->count; i++) {
        size_t len = strlen(w->entries[i].name);
        unsigned char e[2] = {(unsigned char)len, (unsigned char)(len >> 8)}, t[16];
        put_u64(t, w->entries[i].offset);
        put_u64(t + 8, w->entries[i].size);
        mask_bytes((unsigned char *)w->entries[i].name, len, w->seed, i);
        ok &= fwrite(e, 1, 2, w->f) == 2 && fwrite(w->entries[i].name, 1, len, w->f) == len && fwrite(t, 1, 16, w->f) == 16;
        z_free(w->entries[i].name);
    }
    unsigned char h[PAK_HEADER] = {'Z', 'P', 'A', 'K'};
    put_u32(h + 4, w->seed ? 2 : 1);
    put_u64(h + 8, index_at);
    put_u32(h + 16, w->count);
    fseek(w->f, 0, SEEK_SET);
    ok &= fwrite(h, 1, PAK_HEADER, w->f) == PAK_HEADER;
    ok &= fclose(w->f) == 0;
    if(w->encrypted){
        if(ok)ok=z_package_seal(w->plain,w->destination,w->key);
        remove(w->plain);z_package_key_clear(w->key);
    }
    z_free(w->entries);
    z_free(w);
    return ok;
}
void z_pak_abort(ZPakWriter *w) {
    if(!w)return;
    if(w->f)fclose(w->f);
    for(uint32_t i=0;i<w->count;++i)z_free(w->entries[i].name);
    if(w->encrypted){remove(w->plain);z_package_key_clear(w->key);}
    z_free(w->entries);z_free(w);
}

char *z_read_file(const char *path, size_t *out_size) {
    path=z_asset_resolve(path,NULL);
    if(!path){if(out_size)*out_size=0;return NULL;}
    Pak *owner = NULL;
    const PakEntry *pe = pak_find(path, &owner);
    if (pe) {
        char *buf = z_alloc((size_t)pe->size + 1);
        FILE *section=fopen(owner->path,"rb");
        if(!section||fseek(section,(long)pe->offset,SEEK_SET)!=0){if(section)fclose(section);z_free(buf);return NULL;}
        size_t got = fread(buf, 1, (size_t)pe->size, section);
        fclose(section);
        if (got != pe->size) { z_free(buf); return NULL; }
        if (!direct_stream(pe->name)) mask_bytes((unsigned char *)buf, got, owner->seed, pe->offset);
        buf[got] = 0;
        if (out_size) *out_size = got;
        return buf;
    }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = z_alloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    if (out_size) *out_size = got;
    return buf;
}

bool z_write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    size_t put = fwrite(data, 1, size, f);
    fclose(f);
    return put == size;
}

bool z_replace_file(const char *temporary, const char *destination) {
#ifdef _WIN32
    return MoveFileExA(temporary, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return rename(temporary, destination) == 0;
#endif
}

bool z_file_exists(const char *path) {
    path=z_asset_resolve(path,NULL);
    if(!path)return false;
    Pak *owner = NULL;
    if (pak_find(path, &owner)) return true;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

double z_time_now(void) {
#ifdef _WIN32
    static atomic_uint_fast64_t frequency;
    uint64_t freq=atomic_load_explicit(&frequency,memory_order_relaxed);
    LARGE_INTEGER t;
    if(!freq){LARGE_INTEGER value;if(!QueryPerformanceFrequency(&value)||value.QuadPart<=0)return 0;freq=(uint64_t)value.QuadPart;atomic_store_explicit(&frequency,freq,memory_order_relaxed);}
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)freq;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

void z_sleep_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
#endif
}

/* --------------------------------------------------------------------- math */

ZMat4 z_mat4_identity(void) {
    ZMat4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}

ZMat4 z_mat4_mul(ZMat4 a, ZMat4 b) {
    ZMat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

ZMat4 z_mat4_ortho(float l, float r, float b, float t, float n, float f) {
    ZMat4 m = z_mat4_identity();
    m.m[0] = 2.0f / (r - l);
    m.m[5] = 2.0f / (t - b);
    m.m[10] = -2.0f / (f - n);
    m.m[12] = -(r + l) / (r - l);
    m.m[13] = -(t + b) / (t - b);
    m.m[14] = -(f + n) / (f - n);
    return m;
}

ZMat4 z_mat4_trs(ZVec2 pos, float rot, ZVec2 scale) {
    float c = cosf(rot), s = sinf(rot);
    ZMat4 m = z_mat4_identity();
    m.m[0] = c * scale.x;  m.m[1] = s * scale.x;
    m.m[4] = -s * scale.y; m.m[5] = c * scale.y;
    m.m[12] = pos.x;       m.m[13] = pos.y;
    return m;
}

ZMat4 z_mat4_inverse_affine(ZMat4 m) {
    /* inverse of the 3x3 part (cofactors) plus translation; identical to the 2D formula for 2D matrices */
    float a = m.m[0], b = m.m[4], c = m.m[8], d = m.m[1], e = m.m[5], f = m.m[9], g = m.m[2], h = m.m[6], i = m.m[10];
    float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    float det = a * A + b * B + c * C;
    float id = det != 0.0f ? 1.0f / det : 0.0f;
    ZMat4 r = z_mat4_identity();
    r.m[0] = A * id;                    r.m[4] = -(b * i - c * h) * id;   r.m[8] = (b * f - c * e) * id;
    r.m[1] = B * id;                    r.m[5] = (a * i - c * g) * id;    r.m[9] = -(a * f - c * d) * id;
    r.m[2] = C * id;                    r.m[6] = -(a * h - b * g) * id;   r.m[10] = (a * e - b * d) * id;
    r.m[12] = -(r.m[0] * m.m[12] + r.m[4] * m.m[13] + r.m[8] * m.m[14]);
    r.m[13] = -(r.m[1] * m.m[12] + r.m[5] * m.m[13] + r.m[9] * m.m[14]);
    r.m[14] = -(r.m[2] * m.m[12] + r.m[6] * m.m[13] + r.m[10] * m.m[14]);
    return r;
}

ZMat4 z_mat4_trs3(ZVec3 p, ZVec3 eul, ZVec3 s) {
    float cx = cosf(eul.x * Z_DEG2RAD), sx = sinf(eul.x * Z_DEG2RAD), cy = cosf(eul.y * Z_DEG2RAD), sy = sinf(eul.y * Z_DEG2RAD);
    float cz = cosf(eul.z * Z_DEG2RAD), sz = sinf(eul.z * Z_DEG2RAD);
    ZMat4 m = z_mat4_identity();
    m.m[0] = cz * cy * s.x;                m.m[1] = sz * cy * s.x;                m.m[2] = -sy * s.x;
    m.m[4] = (cz * sy * sx - sz * cx) * s.y; m.m[5] = (sz * sy * sx + cz * cx) * s.y; m.m[6] = cy * sx * s.y;
    m.m[8] = (cz * sy * cx + sz * sx) * s.z; m.m[9] = (sz * sy * cx - cz * sx) * s.z; m.m[10] = cy * cx * s.z;
    m.m[12] = p.x; m.m[13] = p.y; m.m[14] = p.z;
    return m;
}

void z_mat4_decompose(ZMat4 m, ZVec3 *pos, ZVec3 *eul, ZVec3 *scale) {
    ZVec3 c0 = {m.m[0], m.m[1], m.m[2]}, c1 = {m.m[4], m.m[5], m.m[6]}, c2 = {m.m[8], m.m[9], m.m[10]};
    ZVec3 s = {z_v3_len(c0), z_v3_len(c1), z_v3_len(c2)};
    if (pos) *pos = (ZVec3){m.m[12], m.m[13], m.m[14]};
    if (scale) *scale = s;
    if (!eul) return;
    float r00 = s.x > 1e-9f ? c0.x / s.x : 1, r10 = s.x > 1e-9f ? c0.y / s.x : 0, r20 = s.x > 1e-9f ? c0.z / s.x : 0;
    float r11 = s.y > 1e-9f ? c1.y / s.y : 1, r12 = s.z > 1e-9f ? c2.y / s.z : 0, r21 = s.y > 1e-9f ? c1.z / s.y : 0, r22 = s.z > 1e-9f ? c2.z / s.z : 1;
    float ry = -asinf(z_clamp(r20, -1, 1)), rx, rz;
    if (fabsf(r20) < 0.99999f) { rx = atan2f(r21, r22); rz = atan2f(r10, r00); }
    else { rx = atan2f(-r12, r11); rz = 0; }
    *eul = (ZVec3){rx * Z_RAD2DEG, ry * Z_RAD2DEG, rz * Z_RAD2DEG};
}

ZMat4 z_mat4_perspective(float fov, float aspect, float n, float f) {
    float t = tanf(fov * 0.5f);
    ZMat4 m = {{0}};
    m.m[0] = 1.0f / (aspect * t);
    m.m[5] = 1.0f / t;
    m.m[10] = -(f + n) / (f - n);
    m.m[11] = -1.0f;
    m.m[14] = -2.0f * f * n / (f - n);
    return m;
}

ZMat4 z_mat4_look_at(ZVec3 eye, ZVec3 target, ZVec3 up) {
    ZVec3 f = z_v3_norm(z_v3_sub(target, eye)), s = z_v3_norm(z_v3_cross(f, up)), u = z_v3_cross(s, f);
    ZMat4 m = z_mat4_identity();
    m.m[0] = s.x; m.m[4] = s.y; m.m[8] = s.z;
    m.m[1] = u.x; m.m[5] = u.y; m.m[9] = u.z;
    m.m[2] = -f.x; m.m[6] = -f.y; m.m[10] = -f.z;
    m.m[12] = -z_v3_dot(s, eye); m.m[13] = -z_v3_dot(u, eye); m.m[14] = z_v3_dot(f, eye);
    return m;
}

ZMat4 z_mat4_inverse(ZMat4 mm) {
    const float *m = mm.m;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-20f) return z_mat4_identity();
    ZMat4 r;
    for (int i = 0; i < 16; i++) r.m[i] = inv[i] / det;
    return r;
}

ZVec3 z_mat4_point3(ZMat4 m, ZVec3 p) {
    return (ZVec3){m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12], m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
                   m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14]};
}

ZVec3 z_mat4_dir3(ZMat4 m, ZVec3 d) {
    return (ZVec3){m.m[0] * d.x + m.m[4] * d.y + m.m[8] * d.z, m.m[1] * d.x + m.m[5] * d.y + m.m[9] * d.z, m.m[2] * d.x + m.m[6] * d.y + m.m[10] * d.z};
}

ZVec2 z_mat4_point(ZMat4 m, ZVec2 p) {
    return (ZVec2){m.m[0] * p.x + m.m[4] * p.y + m.m[12], m.m[1] * p.x + m.m[5] * p.y + m.m[13]};
}
