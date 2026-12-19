#include "zephyra/render_pipeline.h"
#include <stdio.h>
void z_render_pipeline_defaults(ZRenderPipelineSettings *s) { *s=(ZRenderPipelineSettings){true,true,true,true,true,true,true,true,1024,Z_TONEMAP_ACES,1,{0}}; z_post3d_defaults(&s->post); }
void z_render_pipeline_init(ZRenderPipeline *p) { memset(p,0,sizeof *p); z_render_pipeline_defaults(&p->settings); }
bool z_render_pipeline_validate(const ZRenderPipelineSettings *s) { return s&&s->batch_limit>=2&&s->batch_limit<=4096&&s->tone_mapping>=0&&s->tone_mapping<=Z_TONEMAP_LINEAR&&isfinite(s->exposure)&&s->exposure>0&&s->exposure<=1000&&z_post3d_validate(&s->post); }
bool z_render_pipeline_load(ZRenderPipelineSettings *out,const char *path) {
    size_t bytes; char *text=z_read_file(path,&bytes); if(!text) return false;
    int flags[8],tone,limit; float exposure; int version=0; bool ok=bytes<4096 && sscanf(text,"ZPIPELINE %d\nfeatures %d %d %d %d %d %d %d %d\noutput %d %f %d",&version,&flags[0],&flags[1],&flags[2],&flags[3],&flags[4],&flags[5],&flags[6],&flags[7],&tone,&exposure,&limit)==12 && (version==1||version==2);
    if(ok) {
        ZRenderPipelineSettings s={flags[0]!=0,flags[1]!=0,flags[2]!=0,flags[3]!=0,flags[4]!=0,flags[5]!=0,flags[6]!=0,flags[7]!=0,limit,(ZToneMapping)tone,exposure,{0}};
        z_post3d_defaults(&s.post);
        if(version==2) { const char *post=strstr(text,"post3d "); if(!post||!z_post3d_decode(&s.post,post+7)) { z_free(text); return false; } }
        ok=z_render_pipeline_validate(&s); if(ok) *out=s;
    }
    z_free(text); return ok;
}
bool z_render_pipeline_save(const ZRenderPipelineSettings *s,const char *path) {
    if(!z_render_pipeline_validate(s)||!path||strlen(path)>480) return false;
    char temporary[512]; snprintf(temporary,sizeof temporary,"%s.tmp",path); FILE *f=fopen(temporary,"wb"); if(!f) return false;
    fprintf(f,"ZPIPELINE 2\nfeatures %d %d %d %d %d %d %d %d\noutput %d %.9g %d\n",s->shadows,s->depth_prepass,s->ssao,s->sky,s->transparent,s->bloom,s->instancing,s->static_batching,s->tone_mapping,s->exposure,s->batch_limit);
    char post[1024]; z_post3d_encode(&s->post,post,sizeof post); fprintf(f,"post3d %s\n",post);
    bool ok=!ferror(f); if(fclose(f)) ok=false; if(ok) ok=z_replace_file(temporary,path); if(!ok) remove(temporary); return ok;
}
bool z_render_pipeline_add(ZRenderPipeline *pipeline,const ZRenderPipelinePass *pass) {
    if(!pipeline||!pass||!pass->execute||pipeline->pass_count<0||pipeline->pass_count>=8||pass->stage<0||pass->stage>=Z_RENDER_STAGE_COUNT||((pass->reads|pass->writes)&~63u)) return false;
    pipeline->passes[pipeline->pass_count++]=*pass; return true;
}
