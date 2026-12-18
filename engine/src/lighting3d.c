#include "zephyra/lighting3d.h"

void z_lighting3d_defaults(ZLighting3D *s) {
    memset(s, 0, sizeof *s);
    s->environment_intensity = 1; s->environment_sky = true;
    s->ssao = true; s->ssao_radius = 0.6f; s->ssao_bias = 0.025f; s->ssao_strength = 1;
    s->shadow_resolution = 1024; s->shadow_distance = 80; s->cascade_lambda = 0.65f;
    s->shadow_bias = 0.0007f; s->shadow_normal_bias = 0.002f;
}
void z_entity_add_light_probe(ZEntityData *d) {
    d->mask |= Z_COMP_LIGHT_PROBE; memset(&d->light_probe, 0, sizeof d->light_probe);
    d->light_probe.radius = 5; d->light_probe.intensity = 1;
}
void z_sh_basis(ZVec3 d, float b[9]) {
    d = z_v3_norm(d);
    b[0]=0.282094792f; b[1]=0.488602512f*d.y; b[2]=0.488602512f*d.z; b[3]=0.488602512f*d.x;
    b[4]=1.092548431f*d.x*d.y; b[5]=1.092548431f*d.y*d.z;
    b[6]=0.315391565f*(3*d.z*d.z-1); b[7]=1.092548431f*d.x*d.z; b[8]=0.546274215f*(d.x*d.x-d.y*d.y);
}
ZVec3 z_sh_irradiance(const ZVec3 sh[9], ZVec3 n) {
    float b[9]; z_sh_basis(n,b); ZVec3 c={0};
    for(int i=0;i<9;i++) c=z_v3_add(c,z_v3_mul(sh[i],b[i]*(i==0?Z_PI:i<4?2*Z_PI/3:Z_PI/4)));
    return z_v3(fmaxf(0,c.x),fmaxf(0,c.y),fmaxf(0,c.z));
}
static ZVec3 unproject(ZMat4 inverse, float x, float y, float z) {
    float w=inverse.m[3]*x+inverse.m[7]*y+inverse.m[11]*z+inverse.m[15];
    return z_v3((inverse.m[0]*x+inverse.m[4]*y+inverse.m[8]*z+inverse.m[12])/w,
                (inverse.m[1]*x+inverse.m[5]*y+inverse.m[9]*z+inverse.m[13])/w,
                (inverse.m[2]*x+inverse.m[6]*y+inverse.m[10]*z+inverse.m[14])/w);
}
bool z_csm_build(ZMat4 view,ZMat4 projection,ZVec3 direction,float distance,float lambda,int resolution,
                 ZVec3 caster_min,ZVec3 caster_max,ZMat4 matrices[4],float splits[4]) {
    if(resolution<1 || distance<=0 || z_v3_len(direction)<1e-6f) return false;
    ZMat4 ip=z_mat4_inverse(projection), ivp=z_mat4_inverse(z_mat4_mul(projection,view));
    float nearz=-unproject(ip,0,0,-1).z, farz=-unproject(ip,0,0,1).z;
    if(!isfinite(nearz)||!isfinite(farz)||nearz<=0||farz<=nearz) return false;
    float end=fminf(distance,farz); if(end<=nearz) return false;
    lambda=z_clamp(lambda,0,1); direction=z_v3_norm(direction);
    ZVec3 up=fabsf(direction.y)>0.95f?z_v3(0,0,1):z_v3(0,1,0);
    /* Fixed world origin gives stable light-space axes; moving a camera does not rotate them. */
    ZMat4 light=z_mat4_look_at(z_v3(0,0,0),direction,up);
    ZVec3 corners[8];
    for(int i=0;i<8;i++) corners[i]=unproject(ivp,(i&1)?1:-1,(i&2)?1:-1,(i&4)?1:-1);
    float previous=nearz;
    for(int c=0;c<4;c++) {
        float t=(float)(c+1)/4;
        splits[c]=lambda*nearz*powf(end/nearz,t)+(1-lambda)*(nearz+(end-nearz)*t);
        ZVec3 points[8], center={0};
        for(int i=0;i<8;i++) {
            float depth=(i&4)?splits[c]:previous;
            points[i]=z_v3_add(corners[i&3],z_v3_mul(z_v3_sub(corners[(i&3)+4],corners[i&3]),(depth-nearz)/(farz-nearz)));
            center=z_v3_add(center,z_v3_mul(points[i],0.125f));
        }
        float radius=0;
        for(int i=0;i<8;i++) radius=fmaxf(radius,z_v3_len(z_v3_sub(points[i],center)));
        radius=ceilf(radius*16)/16; radius*=1+2.0f/resolution;
        ZVec3 lc=z_mat4_point3(light,center); float texel=2*radius/resolution;
        lc.x=floorf(lc.x/texel+0.5f)*texel; lc.y=floorf(lc.y/texel+0.5f)*texel;
        float zmin=lc.z-radius,zmax=lc.z+radius;
        if(caster_min.x<=caster_max.x) for(int i=0;i<8;i++) {
            ZVec3 p=z_mat4_point3(light,z_v3((i&1)?caster_max.x:caster_min.x,(i&2)?caster_max.y:caster_min.y,(i&4)?caster_max.z:caster_min.z));
            zmin=fminf(zmin,p.z); zmax=fmaxf(zmax,p.z);
        }
        ZMat4 ortho=z_mat4_ortho(lc.x-radius,lc.x+radius,lc.y-radius,lc.y+radius,-zmax-1,-zmin+1);
        matrices[c]=z_mat4_mul(ortho,light); previous=splits[c];
    }
    return true;
}
static float radical(uint32_t bits) {
    bits=(bits<<16)|(bits>>16); bits=((bits&0x55555555u)<<1)|((bits&0xAAAAAAAAu)>>1);
    bits=((bits&0x33333333u)<<2)|((bits&0xCCCCCCCCu)>>2); bits=((bits&0x0F0F0F0Fu)<<4)|((bits&0xF0F0F0F0u)>>4);
    bits=((bits&0x00FF00FFu)<<8)|((bits&0xFF00FF00u)>>8); return (float)bits*2.3283064365386963e-10f;
}
static ZVec3 tangent_direction(ZVec3 n,ZVec3 h) {
    ZVec3 up=fabsf(n.z)<0.999f?z_v3(0,0,1):z_v3(1,0,0), t=z_v3_norm(z_v3_cross(up,n)), b=z_v3_cross(n,t);
    return z_v3_add(z_v3_add(z_v3_mul(t,h.x),z_v3_mul(b,h.y)),z_v3_mul(n,h.z));
}
static ZVec3 ggx(int i,int samples,float rough,ZVec3 n) {
    float phi=2*Z_PI*(float)i/samples,a=rough*rough, y=radical((uint32_t)i);
    float ct=sqrtf((1-y)/(1+(a*a-1)*y)), st=sqrtf(fmaxf(0,1-ct*ct));
    return tangent_direction(n,z_v3(cosf(phi)*st,sinf(phi)*st,ct));
}
ZVec3 z_environment_sample(const ZEnvironment3D *e,ZVec3 d) {
    if(!e || !e->rgb || e->width<1 || e->height<1) return z_v3(0,0,0);
    d=z_v3_norm(d); float u=atan2f(d.z,d.x)/(2*Z_PI)+0.5f, v=acosf(z_clamp(d.y,-1,1))/Z_PI;
    float x=u*e->width-0.5f,y=z_clamp(v*e->height-0.5f,0,(float)e->height-1);
    int x0=(int)floorf(x),y0=(int)floorf(y); float fx=x-floorf(x),fy=y-y0; ZVec3 c={0};
    for(int j=0;j<2;j++) for(int i=0;i<2;i++) {
        int px=((x0+i)%e->width+e->width)%e->width,py=y0+j<e->height?y0+j:e->height-1;
        const float *p=e->rgb+((size_t)py*e->width+px)*3;
        c=z_v3_add(c,z_v3_mul(z_v3(p[0],p[1],p[2]),(i?fx:1-fx)*(j?fy:1-fy)));
    }
    return c;
}
static void project_environment(ZEnvironment3D *e) {
    /* Integrate panorama pixels with their exact solid angle, preserving HDR radiance. */
    for(int y=0;y<e->height;y++) {
        float theta=Z_PI*(y+0.5f)/e->height, weight=(cosf(Z_PI*y/e->height)-cosf(Z_PI*(y+1)/e->height))*2*Z_PI/e->width;
        for(int x=0;x<e->width;x++) {
            float phi=2*Z_PI*((x+0.5f)/e->width-0.5f),basis[9];
            z_sh_basis(z_v3(sinf(theta)*cosf(phi),cosf(theta),sinf(theta)*sinf(phi)),basis);
            const float *p=e->rgb+((size_t)y*e->width+x)*3;
            for(int i=0;i<9;i++) e->sh[i]=z_v3_add(e->sh[i],z_v3_mul(z_v3(p[0],p[1],p[2]),weight*basis[i]));
        }
    }
}
void z_environment_sky(ZEnvironment3D *e, ZColor sky) {
    ZEnvironment3D fresh = {0}; fresh.width = 32; fresh.height = 16;
    fresh.rgb = z_alloc(sizeof(float) * 32 * 16 * 3);
    for (int y = 0; y < 16; y++) {
        float t = cosf(Z_PI * (y + 0.5f) / 16), k = powf(fabsf(t), t >= 0 ? 0.6f : 0.5f);
        ZVec3 c = t >= 0 ? z_v3(sky.r * (1 - 0.55f*k), sky.g * (1 - 0.38f*k), sky.b) : z_v3(sky.r*(1-0.65f*k),sky.g*(1-0.65f*k),sky.b*(1-0.65f*k));
        for (int x = 0; x < 32; x++) { float *p = fresh.rgb + (y*32+x)*3; p[0]=c.x; p[1]=c.y; p[2]=c.z; }
    }
    project_environment(&fresh); z_environment_free(e); *e = fresh;
}
bool z_environment_load(ZEnvironment3D *e,const char *path) {
    ZEnvironment3D fresh={0}; float *pixels=z_image_load_rgbf(path,&fresh.width,&fresh.height);
    if(!pixels) { Z_ERROR("Cannot load environment '%s'",path); return false; }
    if(fresh.width<1||fresh.height<1||fresh.width>16384||fresh.height>8192) { z_image_free((unsigned char *)pixels); return false; }
    size_t count=(size_t)fresh.width*fresh.height*3; fresh.rgb=z_alloc(count*sizeof(float));
    for(size_t i=0;i<count;i++) fresh.rgb[i]=isfinite(pixels[i])?fmaxf(0,pixels[i]):0;
    z_image_free((unsigned char *)pixels);
    project_environment(&fresh);
    z_environment_free(e); *e=fresh; return true;
}
void z_environment_free(ZEnvironment3D *e) { z_free(e->rgb); memset(e,0,sizeof *e); }
ZVec3 z_environment_prefilter(const ZEnvironment3D *e,ZVec3 n,float rough,int samples) {
    n=z_v3_norm(n); if(rough<0.001f) return z_environment_sample(e,n);
    samples=samples<1?1:samples; ZVec3 sum={0}; float weight=0;
    for(int i=0;i<samples;i++) {
        ZVec3 h=ggx(i,samples,rough,n),l=z_v3_sub(z_v3_mul(h,2*z_v3_dot(n,h)),n); float nl=fmaxf(0,z_v3_dot(n,l));
        if(nl>0) { sum=z_v3_add(sum,z_v3_mul(z_environment_sample(e,l),nl)); weight+=nl; }
    }
    return z_v3_mul(sum,1/fmaxf(weight,1e-5f));
}
ZVec2 z_environment_brdf(float nv,float rough,int samples) {
    nv=z_clamp(nv,0.001f,1); rough=z_clamp(rough,0.001f,1); samples=samples<1?1:samples;
    ZVec3 v=z_v3(sqrtf(1-nv*nv),0,nv); ZVec2 result={0};
    for(int i=0;i<samples;i++) {
        ZVec3 h=ggx(i,samples,rough,z_v3(0,0,1)),l=z_v3_sub(z_v3_mul(h,2*z_v3_dot(v,h)),v);
        float nl=fmaxf(l.z,0),nh=fmaxf(h.z,0),vh=fmaxf(z_v3_dot(v,h),0);
        if(nl>0) {
            float k=rough*rough/2, g=(nv/(nv*(1-k)+k))*(nl/(nl*(1-k)+k));
            float vis=g*vh/fmaxf(nh*nv,1e-5f),f=powf(1-vh,5);
            result.x+=(1-f)*vis/samples; result.y+=f*vis/samples;
        }
    }
    return result;
}
