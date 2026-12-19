#include "zephyra/render_pipeline.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
void z_post3d_defaults(ZPost3D *p) {
    *p=(ZPost3D){0}; p->msaa_samples=4; p->taa_weight=.9f; p->shutter=.5f; p->max_blur_pixels=32;
    p->focus_distance=10; p->focus_range=5; p->aperture=8;
    p->ssr_strength=.5f; p->ssr_distance=30; p->ssr_thickness=.2f;
    p->fog_density=.02f; p->fog_falloff=.1f; p->fog_distance=100; p->fog_anisotropy=.2f;
    p->fog_color[0]=.5f; p->fog_color[1]=.6f; p->fog_color[2]=.7f; p->lut_strength=1;
}
#define RANGE(v,a,b) (isfinite(v)&&(v)>=(a)&&(v)<=(b))
bool z_post3d_validate(const ZPost3D *p) {
    if(!p || p->aa<0 || p->aa>Z_AA_MSAA) return false;
    /* A zero-initialized appended block remains compatible with existing clients. */
    if(p->msaa_samples!=0&&p->msaa_samples!=2&&p->msaa_samples!=4&&p->msaa_samples!=8) return false;
    return RANGE(p->taa_weight,0,.98f)&&RANGE(p->shutter,0,2)&&RANGE(p->max_blur_pixels,0,128)&&
        RANGE(p->focus_distance,0,100000)&&RANGE(p->focus_range,0,100000)&&RANGE(p->aperture,0,32)&&
        RANGE(p->ssr_strength,0,1)&&RANGE(p->ssr_distance,0,1000)&&RANGE(p->ssr_thickness,0,10)&&
        RANGE(p->fog_density,0,10)&&RANGE(p->fog_height,-100000,100000)&&RANGE(p->fog_falloff,0,10)&&
        RANGE(p->fog_distance,0,100000)&&RANGE(p->fog_anisotropy,-.9f,.9f)&&RANGE(p->lut_strength,0,1)&&
        RANGE(p->fog_color[0],0,100)&&RANGE(p->fog_color[1],0,100)&&RANGE(p->fog_color[2],0,100)&&
        memchr(p->lut,0,sizeof p->lut)&&!strpbrk(p->lut,"\"\r\n");
}
bool z_post3d_encode(const ZPost3D *p,char *s,size_t n) {
    if(!s||!n||!z_post3d_validate(p)) return false;
    int count=snprintf(s,n,"%d %d %d %d %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g \"%s\"",p->aa,p->msaa_samples,p->motion_blur,p->dof,p->ssr,p->fog,p->taa_weight,p->shutter,p->max_blur_pixels,p->focus_distance,p->focus_range,p->aperture,p->ssr_strength,p->ssr_distance,p->ssr_thickness,p->fog_density,p->fog_height,p->fog_falloff,p->fog_distance,p->fog_anisotropy,p->fog_color[0],p->fog_color[1],p->fog_color[2],p->lut_strength,p->lut);
    return count>=0&&(size_t)count<n;
}
bool z_post3d_decode(ZPost3D *out,const char *s) {
    if(!out||!s) return false;
    ZPost3D p={0}; int aa,mb,dof,ssr,fog,n=0;
    if(sscanf(s,"%d %d %d %d %d %d %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %n",&aa,&p.msaa_samples,&mb,&dof,&ssr,&fog,&p.taa_weight,&p.shutter,&p.max_blur_pixels,&p.focus_distance,&p.focus_range,&p.aperture,&p.ssr_strength,&p.ssr_distance,&p.ssr_thickness,&p.fog_density,&p.fog_height,&p.fog_falloff,&p.fog_distance,&p.fog_anisotropy,&p.fog_color[0],&p.fog_color[1],&p.fog_color[2],&p.lut_strength,&n)!=24||!n||s[n]!='"') return false;
    const char *end=strchr(s+n+1,'"'); if(!end||(size_t)(end-(s+n+1))>=sizeof p.lut) return false;
    for(const char *t=end+1;*t;t++) if(!isspace((unsigned char)*t)) return false;
    memcpy(p.lut,s+n+1,(size_t)(end-(s+n+1))); p.aa=(ZAntiAliasing)aa; p.motion_blur=mb!=0; p.dof=dof!=0; p.ssr=ssr!=0; p.fog=fog!=0;
    if(!z_post3d_validate(&p)) return false;
    *out=p; return true;
}
void z_color_lut_free(ZColorLUT *l) { if(l) { z_free(l->rgb); memset(l,0,sizeof *l); } }
static bool lut_tail(const char *p) { while(isspace((unsigned char)*p)) p++;return !*p||*p=='#'; }
static bool lut_triple(const char *p,float out[3]) {
    for(int k=0;k<3;k++) {
        char *end;errno=0;out[k]=strtof(p,&end);
        if(end==p||errno==ERANGE||!isfinite(out[k])) return false;
        if(k<2&&!isspace((unsigned char)*end)) return false;
        p=end;
    }
    return lut_tail(p);
}
bool z_color_lut_load(ZColorLUT *out,const char *path) {
    if(!out||!path) return false;
    FILE *f=fopen(path,"rb"); if(!f) return false;
    ZColorLUT l={0}; l.domain_max[0]=l.domain_max[1]=l.domain_max[2]=1;
    char line[1024]; size_t count=0; bool ok=true;
    while(fgets(line,sizeof line,f)) {
        if(!strchr(line,'\n')&&!feof(f)) { ok=false; break; }
        char *t=line; while(isspace((unsigned char)*t)) t++;
        if(!*t||*t=='#') continue;
        char key[32];int key_end=0;if(sscanf(t,"%31s%n",key,&key_end)!=1) continue;
        if(!strcmp(key,"TITLE")) continue;
        if(!strcmp(key,"LUT_3D_SIZE")) {
            char *end;errno=0;long size=strtol(t+key_end,&end,10);
            if(l.size||end==t+key_end||errno==ERANGE||size<2||size>64||!lut_tail(end)) {ok=false;break;}
            l.size=(int)size;l.rgb=z_alloc((size_t)l.size*l.size*l.size*3*sizeof(float));continue;
        }
        float *domain=NULL;
        if(!strcmp(key,"DOMAIN_MIN")) domain=l.domain_min;
        if(!strcmp(key,"DOMAIN_MAX")) domain=l.domain_max;
        if(domain) { if(count||!lut_triple(t+key_end,domain)) {ok=false;break;} continue; }
        if(!l.size||count>=(size_t)l.size*l.size*l.size||!lut_triple(t,l.rgb+count*3)) {ok=false;break;}
        for(int k=0;k<3;k++) if(fabsf(l.rgb[count*3+k])>65504) ok=false;
        if(!ok) break;
        count++;
    }
    if(ferror(f)) ok=false;
    fclose(f);
    for(int k=0;k<3;k++) if(!isfinite(l.domain_min[k])||!isfinite(l.domain_max[k])||l.domain_max[k]<=l.domain_min[k]||!isfinite(l.domain_max[k]-l.domain_min[k])) ok=false;
    if(!ok||!l.size||count!=(size_t)l.size*l.size*l.size) {z_color_lut_free(&l);return false;}
    z_color_lut_free(out); *out=l; return true;
}
void z_color_lut_sample(const ZColorLUT *l,const float rgb[3],float out[3]) {
    if(!rgb||!out) return;
    if(!l||!l->rgb||l->size<2) { memmove(out,rgb,sizeof(float)*3);return; }
    int lo[3],hi[3]; float w[3];
    for(int k=0;k<3;k++) { float p=z_clamp(((isfinite(rgb[k])?rgb[k]:0)-l->domain_min[k])/(l->domain_max[k]-l->domain_min[k]),0,1)*(l->size-1); lo[k]=(int)p; hi[k]=lo[k]+1<l->size?lo[k]+1:lo[k]; w[k]=p-lo[k]; }
    float result[3]={0};
    for(int c=0;c<8;c++) { int r=c&1?hi[0]:lo[0],g=c&2?hi[1]:lo[1],b=c&4?hi[2]:lo[2]; float weight=(c&1?w[0]:1-w[0])*(c&2?w[1]:1-w[1])*(c&4?w[2]:1-w[2]); for(int k=0;k<3;k++) result[k]+=weight*l->rgb[((b*l->size+g)*l->size+r)*3+k]; }
    memcpy(out,result,sizeof result);
}
