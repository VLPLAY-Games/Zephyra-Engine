#include "zephyra/terrain.h"

#include <stdio.h>

typedef struct HeightData { char key[300]; int res; float *h; uint32_t version; bool failed; } HeightData;
typedef struct RenderData { uint64_t key; ZMesh *mesh; ZTexture tex; } RenderData;

static HeightData *g_hd;
static int g_hd_count, g_hd_cap;
static RenderData g_rd[16];
static int g_rd_count, g_rd_next;

/* ------------------------------------------------------------------ noise */

static uint32_t hash2(int x, int y, int seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float value_noise(float x, float y, int seed) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - (float)xi, fy = y - (float)yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = (float)(hash2(xi, yi, seed) & 0xFFFF) / 65535.0f, b = (float)(hash2(xi + 1, yi, seed) & 0xFFFF) / 65535.0f;
    float c = (float)(hash2(xi, yi + 1, seed) & 0xFFFF) / 65535.0f, d = (float)(hash2(xi + 1, yi + 1, seed) & 0xFFFF) / 65535.0f;
    return z_lerp(z_lerp(a, b, fx), z_lerp(c, d, fx), fy);
}

static void generate(const ZTerrain3D *t, int res, float *out) {
    float lo = 1e30f, hi = -1e30f;
    for (int z = 0; z < res; z++)
        for (int x = 0; x < res; x++) {
            float amp = 1, freq = t->noise_scale, sum = 0, norm = 0;
            for (int o = 0; o < (t->octaves < 1 ? 1 : t->octaves > 8 ? 8 : t->octaves); o++) {
                sum += value_noise((float)x / (float)(res - 1) * freq, (float)z / (float)(res - 1) * freq, t->seed + o * 131) * amp;
                norm += amp; amp *= t->persistence > 0.05f ? t->persistence : 0.5f; freq *= 2;
            }
            float v = sum / norm;
            out[z * res + x] = v;
            lo = fminf(lo, v); hi = fmaxf(hi, v);
        }
    for (int i = 0; i < res * res; i++) { float v = hi > lo ? (out[i] - lo) / (hi - lo) : 0; out[i] = v * v * (3 - 2 * v); }
}

/* --------------------------------------------------------------- heights */

static void make_key(const ZTerrain3D *t, char *key, size_t cap) {
    if (t->heightmap[0]) snprintf(key, cap, "file:%s", t->heightmap);
    else snprintf(key, cap, "gen:%d:%d:%d:%g:%g", t->seed, t->res, t->octaves, t->noise_scale, t->persistence);
}

static bool load_heights(const char *path, int *res, float **out) {
    size_t n;
    unsigned char *d = (unsigned char *)z_read_file(path, &n);
    if (!d) return false;
    bool ok = false;
    if (n >= 4 && !memcmp(d, "ZHGT", 4)) {
        uint32_t r = 0;
        size_t offset = 8;
        if (n >= 8) memcpy(&r, d + 4, 4);
        /* Zero is not a valid legacy resolution. It introduces a versioned header. */
        if (!r && n >= 16) {
            uint32_t version;
            memcpy(&version, d + 8, 4);
            if (version == 1) memcpy(&r, d + 12, 4);
            offset = 16;
        }
        if (r >= 2 && r <= 2049 && n == offset + sizeof(float) * r * r) {
            float *grid = z_alloc(n - offset);
            memcpy(grid, d + offset, n - offset);
            ok = true;
            for (size_t i = 0; i < (size_t)r * r; ++i)
                if (!isfinite(grid[i])) { ok = false; break; }
            if (ok) { *out = grid; *res = (int)r; }
            else z_free(grid);
        }
    } else {   /* any image: luminance of the red channel, square-resampled to its own size */
        int w, h;
        unsigned char *px = z_image_load_rgba(path, &w, &h);
        if (px) {
            int r = w < h ? w : h;
            *out = z_alloc(sizeof(float) * (size_t)r * (size_t)r);
            for (int y = 0; y < r; y++) for (int x = 0; x < r; x++) (*out)[y * r + x] = (float)px[((size_t)y * (size_t)w + (size_t)x) * 4] / 255.0f;
            *res = r;
            z_image_free(px);
            ok = true;
        }
    }
    z_free(d);
    return ok;
}

static HeightData *hd_get(const ZTerrain3D *t) {
    char key[300];
    make_key(t, key, sizeof key);
    for (int i = 0; i < g_hd_count; i++) if (!strcmp(g_hd[i].key, key)) return &g_hd[i];
    HeightData hd;
    memset(&hd, 0, sizeof hd);
    snprintf(hd.key, sizeof hd.key, "%s", key);
    if (t->heightmap[0]) {
        if (!load_heights(t->heightmap, &hd.res, &hd.h)) { Z_ERROR("Heightmap '%s' cannot be loaded", t->heightmap); hd.res = 0; hd.failed = true; }
    }
    if (!hd.h) {
        hd.res = t->res < 17 ? 17 : t->res > 513 ? 513 : t->res;
        hd.h = z_alloc(sizeof(float) * (size_t)hd.res * (size_t)hd.res);
        generate(t, hd.res, hd.h);
    }
    if (g_hd_count == g_hd_cap) { g_hd_cap = g_hd_cap ? g_hd_cap * 2 : 8; g_hd = z_realloc(g_hd, sizeof(HeightData) * (size_t)g_hd_cap); }
    g_hd[g_hd_count] = hd;
    return &g_hd[g_hd_count++];
}

float *z_terrain_heights(const ZTerrain3D *t) { return hd_get(t)->h; }
int z_terrain_resolution(const ZTerrain3D *t) { return hd_get(t)->res; }
void z_terrain_mark_dirty(const ZTerrain3D *t) { hd_get(t)->version++; }

bool z_terrain_save_heights(const ZTerrain3D *t, const char *path) {
    HeightData *hd = hd_get(t);
    if (hd->failed || hd->res < 2 || hd->res > 2049) return false;
    size_t count = (size_t)hd->res * (size_t)hd->res;
    for (size_t i = 0; i < count; ++i) if (!isfinite(hd->h[i])) return false;
    size_t bytes = 16 + sizeof(float) * count;
    unsigned char *buf = z_alloc(bytes);
    memcpy(buf, "ZHGT", 4);
    const uint32_t fields[] = {0, 1, (uint32_t)hd->res};
    memcpy(buf + 4, fields, sizeof fields);
    memcpy(buf + 16, hd->h, bytes - 16);
    bool ok = z_write_file(path, buf, bytes);
    z_free(buf);
    return ok;
}

void z_terrain_cache_clear(void) {
    for (int i = 0; i < g_hd_count; i++) z_free(g_hd[i].h);
    z_free(g_hd);
    g_hd = NULL; g_hd_count = g_hd_cap = 0;
    for (int i = 0; i < 16; i++) { z_mesh_free(g_rd[i].mesh); z_texture_destroy(&g_rd[i].tex); }
    memset(g_rd, 0, sizeof g_rd);
    g_rd_count = g_rd_next = 0;
}

/* -------------------------------------------------------------- queries */

static float raw_h(const HeightData *hd, int x, int z) {
    x = x < 0 ? 0 : x >= hd->res ? hd->res - 1 : x;
    z = z < 0 ? 0 : z >= hd->res ? hd->res - 1 : z;
    return hd->h[z * hd->res + x];
}

static float bilinear(const HeightData *hd, float u, float v) {   /* u, v in grid units */
    int x = (int)floorf(u), z = (int)floorf(v);
    float fx = u - (float)x, fz = v - (float)z;
    return z_lerp(z_lerp(raw_h(hd, x, z), raw_h(hd, x + 1, z), fx), z_lerp(raw_h(hd, x, z + 1), raw_h(hd, x + 1, z + 1), fx), fz);
}

bool z_terrain_height_local(const ZTerrain3D *t, float lx, float lz, float *h, ZVec3 *normal) {
    const HeightData *hd = hd_get(t);
    if (!hd->h || hd->res < 2 || t->size.x <= 0 || t->size.y <= 0) return false;
    float u = (lx / t->size.x + 0.5f) * (float)(hd->res - 1), v = (lz / t->size.y + 0.5f) * (float)(hd->res - 1);
    if (u < 0 || v < 0 || u > (float)(hd->res - 1) || v > (float)(hd->res - 1)) return false;
    if (h) *h = bilinear(hd, u, v) * t->height;
    if (normal) {
        float dhx = (bilinear(hd, u + 1, v) - bilinear(hd, u - 1, v)) * t->height / (2.0f * t->size.x / (float)(hd->res - 1));
        float dhz = (bilinear(hd, u, v + 1) - bilinear(hd, u, v - 1)) * t->height / (2.0f * t->size.y / (float)(hd->res - 1));
        *normal = z_v3_norm(z_v3(-dhx, 1, -dhz));
    }
    return true;
}

bool z_terrain_sample(const ZTerrain3D *t, ZMat4 world, ZMat4 inv, ZVec3 p, float *height, ZVec3 *normal) {
    ZVec3 l = z_mat4_point3(inv, p);
    float h;
    ZVec3 n;
    if (!z_terrain_height_local(t, l.x, l.z, &h, &n)) return false;
    if (height) *height = z_mat4_point3(world, z_v3(l.x, h, l.z)).y;
    if (normal) *normal = z_v3_norm(z_mat4_dir3(world, n));
    return true;
}

bool z_terrain_raycast(const ZTerrain3D *t, ZMat4 world, ZMat4 inv, ZVec3 o, ZVec3 d, float max_dist, float *dist, ZVec3 *normal) {
    if (!t || !isfinite(t->size.x) || !isfinite(t->size.y) || t->size.x<.001f || t->size.y<.001f || !isfinite(max_dist) || max_dist<=0 || !isfinite(d.x) || !isfinite(d.y) || !isfinite(d.z) || z_v3_len(d)<1e-8f) return false;
    const HeightData *hd = hd_get(t);
    if (!hd->h) return false;
    ZVec3 lo = z_mat4_point3(inv, o), ld = z_mat4_dir3(inv, d);
    float cell = fminf(t->size.x, t->size.y) / (float)(hd->res - 1), step = cell * 0.5f / fmaxf(z_v3_len(ld), 1e-6f);
    float prev_t = 0, prev_s = 0;
    bool have = false;
    for (float tt = 0; tt <= max_dist + step; tt += step) {
        float tc = fminf(tt, max_dist);
        ZVec3 p = z_v3_add(lo, z_v3_mul(ld, tc));
        float h;
        if (z_terrain_height_local(t, p.x, p.z, &h, NULL)) {
            float s = p.y - h;
            if (have && prev_s > 0 && s <= 0) {   /* crossed: bisect between prev_t and tc */
                float a = prev_t, b = tc;
                for (int i = 0; i < 10; i++) {
                    float m = 0.5f * (a + b);
                    ZVec3 pm = z_v3_add(lo, z_v3_mul(ld, m));
                    float hm;
                    z_terrain_height_local(t, pm.x, pm.z, &hm, NULL);
                    if (pm.y - hm > 0) a = m; else b = m;
                }
                ZVec3 ph = z_v3_add(lo, z_v3_mul(ld, b)), n;
                z_terrain_height_local(t, ph.x, ph.z, NULL, &n);
                if (dist) *dist = b;
                if (normal) *normal = z_v3_norm(z_mat4_dir3(world, n));
                return true;
            }
            if (!have && s <= 0) { if (dist) *dist = 0; if (normal) *normal = z_v3(0, 1, 0); return true; }
            prev_t = tc; prev_s = s; have = true;
        } else have = false;
        if (tc >= max_dist) break;
    }
    return false;
}

bool z_terrain_sculpt(const ZTerrain3D *t, float lx, float lz, float radius, float strength, int mode, float target) {
    if (!t || !isfinite(lx) || !isfinite(lz) || !isfinite(radius) || radius<=0 || radius>1e6f || fabsf(lx)>1e8f || fabsf(lz)>1e8f || !isfinite(strength) || !isfinite(target) ||
        mode<0 || mode>2 || !isfinite(t->size.x) || !isfinite(t->size.y) || !isfinite(t->height) || t->size.x<.001f || t->size.y<.001f || t->height<.001f) return false;
    HeightData *hd=hd_get(t); int r=hd->res; bool changed=false;
    float *copy=NULL;
    if (mode==1) { copy=z_alloc(sizeof(float)*(size_t)r*(size_t)r); memcpy(copy,hd->h,sizeof(float)*(size_t)r*(size_t)r); }
    float cx=(lx/t->size.x+.5f)*(r-1), cz=(lz/t->size.y+.5f)*(r-1);
    float rx=radius/t->size.x*(r-1), rz=radius/t->size.y*(r-1);
    int x0=(int)z_clamp(floorf(cx-rx),0,r), x1=(int)z_clamp(ceilf(cx+rx),-1,r-1);
    int z0=(int)z_clamp(floorf(cz-rz),0,r), z1=(int)z_clamp(ceilf(cz+rz),-1,r-1);
    for (int z=z0;z<=z1;z++) for (int x=x0;x<=x1;x++) {
        float d=hypotf((x-cx)/rx,(z-cz)/rz); if(d>=1)continue;
        float falloff=(1-d*d)*(1-d*d), old=hd->h[z*r+x], value=old;
        if(mode==0)value+=strength*falloff/t->height;
        else {
            float goal=target/t->height;
            if(mode==1){ goal=0;int count=0;for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++) {
                int xx=x+a,zz=z+b;if(xx>=0&&zz>=0&&xx<r&&zz<r){goal+=copy[zz*r+xx];count++;}
            } goal/=count; }
            value=z_lerp(old,goal,z_clamp(fabsf(strength)*falloff,0,1));
        }
        value=z_clamp(value,0,1);if(value!=old){hd->h[z*r+x]=value;changed=true;}
    }
    z_free(copy);if(changed)hd->version++;return changed;
}
void z_terrain_brush(const ZTerrain3D *t,float x,float z,float radius,float strength) { z_terrain_sculpt(t,x,z,radius,strength,0,0); }
bool z_terrain_paint_weights(unsigned char *rgba,int r,ZVec2 size,float lx,float lz,float radius,float opacity,int layer) {
    if(!rgba||r<2||r>2049||!isfinite(size.x)||!isfinite(size.y)||size.x<=0||size.y<=0||!isfinite(lx)||!isfinite(lz)||!isfinite(radius)||radius<=0||!isfinite(opacity)||opacity<=0||layer<0||layer>3)return false;
    bool changed=false;
    for(int y=0;y<r;y++)for(int x=0;x<r;x++){
        float dx=((float)x/(r-1)-.5f)*size.x-lx,dz=((float)y/(r-1)-.5f)*size.y-lz,d=hypotf(dx,dz)/radius;if(d>=1)continue;
        float a=z_clamp(opacity*(1-d*d)*(1-d*d),0,1);unsigned char *p=rgba+4*((size_t)y*r+x);float sum=p[0]+p[1]+p[2]+p[3];
        float weights[4];int total=0;for(int k=0;k<4;k++){weights[k]=(sum>0?p[k]/sum:(k==0?1.f:0.f))*(1-a)+(k==layer?a:0);p[k]=(unsigned char)(weights[k]*255);total+=p[k];}
        p[layer]+=(unsigned char)(255-total);changed=true;
    }return changed;
}

/* ------------------------------------------------------------ render data */

static uint64_t appearance_hash(const ZTerrain3D *t, uint32_t version) {
    uint64_t h = 1469598103934665603ull;
    const unsigned char *p = (const unsigned char *)t;
    for (size_t i = 0; i < offsetof(ZTerrain3D, lightmap); i++) { h ^= p[i]; h *= 1099511628211ull; }
    h ^= version; h *= 1099511628211ull;
    return h;
}

ZMesh *z_terrain_build_mesh(const ZTerrain3D *t) {
    const HeightData *hd = hd_get(t); if (!hd->h) return NULL;
    int res = hd->res;
    size_t vc = (size_t)res * (size_t)res;
    float *pos = z_alloc(sizeof(float) * 3 * vc), *nrm = z_alloc(sizeof(float) * 3 * vc), *uv = z_alloc(sizeof(float) * 2 * vc);
    uint32_t *idx = z_alloc(sizeof(uint32_t) * 6 * (size_t)(res - 1) * (size_t)(res - 1));
    for (int z = 0; z < res; z++)
        for (int x = 0; x < res; x++) {
            size_t i = (size_t)z * (size_t)res + (size_t)x;
            float lx = ((float)x / (float)(res - 1) - 0.5f) * t->size.x, lz = ((float)z / (float)(res - 1) - 0.5f) * t->size.y, h;
            ZVec3 n;
            z_terrain_height_local(t, lx, lz, &h, &n);
            pos[i * 3] = lx; pos[i * 3 + 1] = h; pos[i * 3 + 2] = lz;
            nrm[i * 3] = n.x; nrm[i * 3 + 1] = n.y; nrm[i * 3 + 2] = n.z;
            uv[i * 2] = (float)x / (float)(res - 1); uv[i * 2 + 1] = (float)z / (float)(res - 1);
        }
    size_t k = 0;
    for (int z = 0; z < res - 1; z++)
        for (int x = 0; x < res - 1; x++) {
            uint32_t a = (uint32_t)(z * res + x), b = a + 1, c = a + (uint32_t)res, d = c + 1;
            idx[k++] = a; idx[k++] = c; idx[k++] = b;
            idx[k++] = b; idx[k++] = c; idx[k++] = d;
        }
    ZMesh *mesh = z_mesh_create(pos, nrm, uv, (int)vc, idx, (int)k);
    z_free(pos); z_free(nrm); z_free(uv); z_free(idx);

    return mesh;
}

static void bake(const ZTerrain3D *t, const HeightData *hd, RenderData *rd) {
    int res = hd->res; rd->mesh = z_terrain_build_mesh(t);
    const int T = 512;
    unsigned char *px = z_alloc((size_t)T * (size_t)T * 4);
    int dw = 0, dh = 0;
    unsigned char *detail = t->texture[0] ? z_image_load_rgba(t->texture, &dw, &dh) : NULL;
    unsigned char *layers[4]={0}; int lw[4]={0},lh[4]={0};
    int ww=0,wh=0;unsigned char *weights=t->layer_weights[0]?z_image_load_rgba(t->layer_weights,&ww,&wh):NULL;
    for(int k=0;k<4;k++)if(t->layer_textures[k][0])layers[k]=z_image_load_rgba(t->layer_textures[k],&lw[k],&lh[k]);
    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            float u = (float)x / (float)(T - 1), v = (float)y / (float)(T - 1);
            float hn = bilinear(hd, u * (float)(res - 1), v * (float)(res - 1));
            float dhx = (bilinear(hd, u * (float)(res - 1) + 1, v * (float)(res - 1)) - bilinear(hd, u * (float)(res - 1) - 1, v * (float)(res - 1))) * t->height / (2.0f * t->size.x / (float)(res - 1));
            float dhz = (bilinear(hd, u * (float)(res - 1), v * (float)(res - 1) + 1) - bilinear(hd, u * (float)(res - 1), v * (float)(res - 1) - 1)) * t->height / (2.0f * t->size.y / (float)(res - 1));
            ZVec3 n = z_v3_norm(z_v3(-dhx, 1, -dhz));
            float slope = 1.0f - n.y;
            float wn = value_noise(u * 90.0f, v * 90.0f, t->seed + 77) * 0.12f - 0.06f;   /* grain so the colours are not flat */
            ZColor base = t->color_grass;
            float sand = z_clamp((t->sand_level - hn) / 0.04f + 0.5f, 0, 1), snow = z_clamp((hn - t->snow_level) / 0.06f + 0.5f, 0, 1);
            float rock = z_clamp((slope - t->rock_slope) / 0.1f + 0.5f, 0, 1);
            float r = base.r, g = base.g, b = base.b;
            r = z_lerp(r, t->color_sand.r, sand); g = z_lerp(g, t->color_sand.g, sand); b = z_lerp(b, t->color_sand.b, sand);
            r = z_lerp(r, t->color_snow.r, snow); g = z_lerp(g, t->color_snow.g, snow); b = z_lerp(b, t->color_snow.b, snow);
            r = z_lerp(r, t->color_rock.r, rock); g = z_lerp(g, t->color_rock.g, rock); b = z_lerp(b, t->color_rock.b, rock);
            if(weights&&ww>0&&wh>0){
                int wx=(int)(u*(ww-1)),wy=(int)(v*(wh-1));unsigned char *w=weights+4*((size_t)wy*ww+wx);
                float sum=w[0]+w[1]+w[2]+w[3];
                if(sum>0){float color[3]={0};ZColor fallback[4]={t->color_sand,t->color_grass,t->color_rock,t->color_snow};
                    for(int k=0;k<4;k++){float c[3]={fallback[k].r,fallback[k].g,fallback[k].b};
                        if(layers[k]&&lw[k]>0&&lh[k]>0){float tiling=t->layer_tiling[k]>0?t->layer_tiling[k]:1;
                            int tx=(int)(fmodf(u*tiling,1.f)*lw[k]),ty=(int)(fmodf(v*tiling,1.f)*lh[k]);
                            unsigned char *q=layers[k]+4*((size_t)ty*lw[k]+tx);for(int j=0;j<3;j++)c[j]=q[j]/255.f;
                        }for(int j=0;j<3;j++)color[j]+=c[j]*w[k]/sum;
                    }r=color[0];g=color[1];b=color[2];
                }
            }
            float dr = 1, dg = 1, db = 1;
            if (detail && dw > 0) {
                int tx = (int)(u * t->tiling * (float)dw) % dw, ty = (int)(v * t->tiling * (float)dh) % dh;
                const unsigned char *q = &detail[((size_t)ty * (size_t)dw + (size_t)tx) * 4];
                dr = (float)q[0] / 200.0f; dg = (float)q[1] / 200.0f; db = (float)q[2] / 200.0f;
            }
            unsigned char *o = &px[((size_t)y * (size_t)T + (size_t)x) * 4];
            o[0] = (unsigned char)(z_clamp((r + wn) * dr, 0, 1) * 255); o[1] = (unsigned char)(z_clamp((g + wn) * dg, 0, 1) * 255);
            o[2] = (unsigned char)(z_clamp((b + wn) * db, 0, 1) * 255); o[3] = 255;
        }
    if (detail) z_image_free(detail);
    z_image_free(weights); for(int k=0;k<4;k++)z_image_free(layers[k]);
    rd->tex = z_texture_create_ex(px, T, T, (ZTextureImport){true, false, true});
    z_free(px);
}

static RenderData *rd_get(const ZTerrain3D *t) {
    HeightData *hd = hd_get(t);
    if (!hd->h) return NULL;
    uint64_t key = appearance_hash(t, hd->version);
    for (int i = 0; i < g_rd_count; i++) if (g_rd[i].key == key && g_rd[i].mesh) return &g_rd[i];
    RenderData *slot = g_rd_count < 16 ? &g_rd[g_rd_count++] : &g_rd[g_rd_next++ % 16];
    z_mesh_free(slot->mesh);
    z_texture_destroy(&slot->tex);
    memset(slot, 0, sizeof *slot);
    slot->key = key;
    bake(t, hd, slot);
    return slot;
}

const ZMesh *z_terrain_mesh(const ZTerrain3D *t) { RenderData *r = rd_get(t); return r ? r->mesh : NULL; }
const ZTexture *z_terrain_color_texture(const ZTerrain3D *t) { RenderData *r = rd_get(t); return r ? &r->tex : NULL; }
