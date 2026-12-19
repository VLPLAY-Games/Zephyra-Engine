#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures;
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);failures++;}}while(0)
int main(void){
 ZRenderPipelineSettings p,q;z_render_pipeline_defaults(&p);CHECK(z_render_pipeline_validate(&p));
 p.post.aa=Z_AA_TAA;p.post.motion_blur=p.post.fog=p.post.ssr=p.post.dof=true; p.post.focus_distance=7;
 snprintf(p.post.lut,sizeof p.post.lut,"Assets/Film Look.cube");
 CHECK(z_render_pipeline_save(&p,"post3d-test.zpipeline"));CHECK(z_render_pipeline_load(&q,"post3d-test.zpipeline"));
 CHECK(!memcmp(&p.post,&q.post,sizeof p.post));remove("post3d-test.zpipeline");
 char text[1024];CHECK(z_post3d_encode(&p.post,text,sizeof text));ZPost3D fx={0};CHECK(z_post3d_decode(&fx,text));
 CHECK(!z_post3d_decode(&fx,"-1"));CHECK(fx.aa==Z_AA_TAA);CHECK(!z_post3d_encode(&fx,text,3));
 fx.taa_weight=NAN;CHECK(!z_post3d_validate(&fx));fx=p.post;fx.msaa_samples=3;CHECK(!z_post3d_validate(&fx));
 FILE *f=fopen("post3d-test.cube","wb");fprintf(f,"TITLE \"identity\"\nLUT_3D_SIZE\t2 # lattice\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 2 2 2\n");
 for(int b=0;b<2;b++)for(int g=0;g<2;g++)for(int r=0;r<2;r++)fprintf(f,"%d %d %d\n",r,g,b);fclose(f);
 ZColorLUT l={0};CHECK(z_color_lut_load(&l,"post3d-test.cube"));float in[3]={.5f,1,3},out[3];z_color_lut_sample(&l,in,out);CHECK(fabsf(out[0]-.25f)<1e-6f&&fabsf(out[1]-.5f)<1e-6f&&out[2]==1);
 f=fopen("post3d-test.cube","wb");fprintf(f,"LUT_3D_SIZE 2\n0 0 0\n");fclose(f);CHECK(!z_color_lut_load(&l,"post3d-test.cube"));CHECK(l.size==2&&l.rgb);z_color_lut_free(&l);remove("post3d-test.cube");
 f=fopen("post3d-test.zpipeline","wb");fprintf(f,"ZPIPELINE 1\nfeatures 1 1 1 1 1 1 1 1\noutput 0 1 1024\n");fclose(f);CHECK(z_render_pipeline_load(&q,"post3d-test.zpipeline"));CHECK(q.post.aa==Z_AA_NONE&&q.post.focus_distance==10);remove("post3d-test.zpipeline");
 ZScene s,t;z_scene_init(&s,"post");z_scene_init(&t,"loaded");s.render_settings=p;
 CHECK(z_scene_save(&s,"post3d-test.zscene"));CHECK(z_scene_load(&t,"post3d-test.zscene"));CHECK(t.render_settings.post.fog&&t.render_settings.post.aa==Z_AA_TAA);CHECK(!strcmp(t.render_settings.post.lut,p.post.lut));remove("post3d-test.zscene");z_scene_free(&s);z_scene_free(&t);
 printf("Post3D CPU: %d failures\n",failures);return failures?1:0;
}
