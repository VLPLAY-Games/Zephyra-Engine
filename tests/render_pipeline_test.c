#include "zephyra/zephyra.h"
#include <stdio.h>
static int failures, sequence[32], calls;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while (0)
static void record(void *ctx) { sequence[calls++] = *(int *)ctx; }
int main(void) {
    ZRenderGraph g; int ids[4] = {0,1,2,3};
    z_rg_init(&g);
    int a = z_rg_resource(&g,"HDR",false), b = z_rg_resource(&g,"output",true);
    z_rg_pass(&g,"clear",0,Z_RG_BIT(a),record,&ids[0]);
    z_rg_pass(&g,"read",Z_RG_BIT(a),Z_RG_BIT(b),record,&ids[1]);
    z_rg_pass(&g,"overwrite",0,Z_RG_BIT(a),record,&ids[2]);
    z_rg_pass(&g,"present",Z_RG_BIT(a)|Z_RG_BIT(b),0,record,&ids[3]);
    CHECK(z_rg_execute(&g)); CHECK(calls == 4);
    for (int i=0;i<4;i++) CHECK(sequence[i] == i);
    CHECK(g.resources[a].first_use == 0 && g.resources[a].last_use == 3);
    CHECK(z_rg_depend(&g,0,2)); calls=0;
    CHECK(!z_rg_execute(&g)); CHECK(calls==0); /* WAR/WAW cycle */
    z_rg_init(&g); z_rg_resource(&g,"uninitialized",false);
    z_rg_pass(&g,"bad read",1,0,record,ids); CHECK(!z_rg_execute(&g)); CHECK(calls==0);
    z_rg_init(&g); z_rg_pass(&g,"bad resource",2,0,record,ids); CHECK(!z_rg_compile(&g));
    z_rg_init(&g);
    for (int i=0;i<32;i++) CHECK(z_rg_resource(&g,"resource",true)==i);
    z_rg_pass(&g,"bit31",Z_RG_BIT(31),0,record,ids); CHECK(z_rg_compile(&g));
    CHECK(z_rg_resource(&g,"overflow",true)==-1); CHECK(!z_rg_compile(&g));
    z_rg_init(&g); calls=0;
    for(int i=0;i<32;i++) CHECK(z_rg_pass(&g,"pass",0,0,record,ids)==i);
    CHECK(z_rg_execute(&g)); CHECK(calls==32); CHECK(z_rg_pass(&g,"overflow",0,0,record,ids)==-1);
    ZForwardTiles t={0}; ZMat4 vp=z_mat4_identity();
    ZForwardLight lights[Z_FORWARD_MAX_LIGHTS]={0};
    lights[0]=(ZForwardLight){z_v3(-0.75f,-0.75f,0),0.05f,false};
    lights[1]=(ZForwardLight){z_v3(0,0,0),1,true};
    lights[2]=(ZForwardLight){z_v3(0,0,3),0.1f,false};
    CHECK(z_forward_tiles_build(&t,vp,64,64,lights,3));
    CHECK(t.columns==2 && t.rows==2 && t.index_count==5 && t.max_lights==2);
    CHECK(t.data[1]==2 && t.data[3]==1 && t.data[5]==1 && t.data[7]==1);
    CHECK(t.data[t.data[0]]==0 && t.data[t.data[0]+1]==1);
    /* Near-plane crossing remains visible; behind-camera and distant lights cull. */
    vp=z_mat4_perspective(90*Z_DEG2RAD,1,0.1f,100);
    lights[0]=(ZForwardLight){z_v3(0,0,-0.1f),0.2f,false};
    lights[1]=(ZForwardLight){z_v3(0,0,5),0.1f,false};
    lights[2]=(ZForwardLight){z_v3(100,0,-5),0.1f,false};
    CHECK(z_forward_tiles_build(&t,vp,65,33,lights,3));
    CHECK(t.columns==3 && t.rows==2 && t.index_count==6);
    for(int i=0;i<6;i++) CHECK(t.data[i*2+1]==1 && t.data[t.data[i*2]]==0);
    for(int i=0;i<Z_FORWARD_MAX_LIGHTS;i++) lights[i]=(ZForwardLight){z_v3(0,0,0),0,true};
    CHECK(z_forward_tiles_build(&t,vp,64,64,lights,Z_FORWARD_MAX_LIGHTS));
    CHECK(t.max_lights==256 && t.index_count==1024);
    CHECK(!z_forward_tiles_build(&t,vp,0,32,lights,1));
    CHECK(!z_forward_tiles_build(&t,vp,32,32,lights,257));
    CHECK(z_forward_tiles_build(&t,vp,1,1,NULL,0)); CHECK(t.data[1]==0);
    z_forward_tiles_free(&t); CHECK(!t.data && !t.capacity);
    printf("Render pipeline CPU tests: %d failures\n",failures); return failures?1:0;
}
