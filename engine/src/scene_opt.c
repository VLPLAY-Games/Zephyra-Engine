#include "zephyra/scene_opt.h"
#include <float.h>
ZFrustum z_frustum_from_matrix(ZMat4 m) {
    ZFrustum f;
    for(int p=0;p<6;p++) {
        int row=p/2; float sign=(p&1)?-1.f:1.f;
        float length=0;
        for(int j=0;j<4;j++) { f.plane[p][j]=m.m[j*4+3]+sign*m.m[j*4+row]; if(j<3) length+=f.plane[p][j]*f.plane[p][j]; }
        length=sqrtf(length); if(length>1e-20f) for(int j=0;j<4;j++) f.plane[p][j]/=length;
    }
    return f;
}
bool z_frustum_aabb(const ZFrustum *f,ZVec3 lo,ZVec3 hi) {
    for(int i=0;i<6;i++) {
        const float *p=f->plane[i];
        float d=p[0]*(p[0]>=0?hi.x:lo.x)+p[1]*(p[1]>=0?hi.y:lo.y)+p[2]*(p[2]>=0?hi.z:lo.z)+p[3];
        if(d < -1e-4f) return false;
    }
    return true;
}
void z_bounds_transform(ZMat4 m,ZVec3 lo,ZVec3 hi,float padding,ZVec3 *out_lo,ZVec3 *out_hi) {
    ZVec3 a=z_v3(FLT_MAX,FLT_MAX,FLT_MAX),b=z_v3(-FLT_MAX,-FLT_MAX,-FLT_MAX);
    for(int i=0;i<8;i++) {
        ZVec3 p=z_mat4_point3(m,z_v3((i&1)?hi.x:lo.x,(i&2)?hi.y:lo.y,(i&4)?hi.z:lo.z));
        a.x=fminf(a.x,p.x);a.y=fminf(a.y,p.y);a.z=fminf(a.z,p.z);
        b.x=fmaxf(b.x,p.x);b.y=fmaxf(b.y,p.y);b.z=fmaxf(b.z,p.z);
    }
    padding=isfinite(padding)?fmaxf(0,padding):0;
    *out_lo=z_v3_sub(a,z_v3(padding,padding,padding));*out_hi=z_v3_add(b,z_v3(padding,padding,padding));
}
int z_scene_lod(const ZSceneOptimization *s,float distance) {
    int level=-1;float threshold=-1;
    for(int i=0;i<Z_SCENE_LODS;i++) if(s->lod_mesh[i][0]&&isfinite(s->lod_distance[i])&&s->lod_distance[i]>0&&distance>=s->lod_distance[i]&&s->lod_distance[i]>threshold) { level=i;threshold=s->lod_distance[i]; }
    return level;
}
static float random01(uint32_t *state) { *state=*state*1664525u+1013904223u;return (float)(*state>>8)*(1.f/16777216.f); }
ZMat4 z_vegetation_transform(const ZSceneOptimization *s,int index) {
    uint32_t state=s->vegetation_seed ^ ((uint32_t)index*747796405u+2891336453u);
    float x=random01(&state)-.5f,z=random01(&state)-.5f,yaw=random01(&state)*360;
    float lo=isfinite(s->vegetation_scale_min)&&s->vegetation_scale_min>0?s->vegetation_scale_min:1;
    float hi=isfinite(s->vegetation_scale_max)&&s->vegetation_scale_max>=lo?s->vegetation_scale_max:lo;
    float scale=lo+(hi-lo)*random01(&state);
    float w=isfinite(s->vegetation_area.x)?fmaxf(0,s->vegetation_area.x):0;
    float h=isfinite(s->vegetation_area.y)?fmaxf(0,s->vegetation_area.y):0;
    return z_mat4_trs3(z_v3(x*w,0,z*h),z_v3(0,yaw,0),z_v3(scale,scale,scale));
}
