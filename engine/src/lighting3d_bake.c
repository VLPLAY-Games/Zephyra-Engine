#include "zephyra/lighting3d.h"
#include "zephyra/material.h"
#include "zephyra/model.h"
#include "zephyra/terrain.h"
#include <stdio.h>
#include <float.h>

typedef struct BakeTriangle {
    ZVec3 p[3], n[3], min, max, center, albedo, emission;
    bool occluder;
} BakeTriangle;
typedef struct BakeNode { ZVec3 min,max; int first,count,left,right; } BakeNode;
typedef struct BakeScene {
    const ZScene *scene; BakeTriangle *tri; int count,capacity;
    BakeNode *nodes; int node_count;
    ZEnvironment3D environment; ZLightingBakeOptions options;
} BakeScene;
static ZVec3 mul3(ZVec3 a,ZVec3 b) { return z_v3(a.x*b.x,a.y*b.y,a.z*b.z); }
static ZVec3 min3(ZVec3 a,ZVec3 b) { return z_v3(fminf(a.x,b.x),fminf(a.y,b.y),fminf(a.z,b.z)); }
static ZVec3 max3(ZVec3 a,ZVec3 b) { return z_v3(fmaxf(a.x,b.x),fmaxf(a.y,b.y),fmaxf(a.z,b.z)); }
void z_lighting_bake_defaults(ZLightingBakeOptions *o) { *o=(ZLightingBakeOptions){128,256,0.005f,100,true}; }
static bool bake_options(ZLightingBakeOptions *dst,const ZLightingBakeOptions *src) {
    if(src) *dst=*src; else z_lighting_bake_defaults(dst);
    return dst->samples>=16 && dst->samples<=4096 && dst->atlas_size>=32 && dst->atlas_size<=2048 && !(dst->atlas_size&(dst->atlas_size-1)) && dst->ray_bias>0 && dst->max_distance>dst->ray_bias;
}
static bool bake_material(ZMeshRenderer *m) {
    if(!m->material[0]) return m->color.a>=0.99f;
    ZMaterial asset; char error[Z_MATERIAL_ERROR];
    if(!z_material_load(&asset,m->material,error)) { Z_WARN("Bake skipped material '%s': %s",m->material,error); return false; }
    if(asset.shader_kind!=Z_MATERIAL_BUILTIN || asset.mode==Z_MATERIAL_MASKED) {
        Z_WARN("Bake skipped custom/cutout material '%s'; use a static opaque proxy",m->material); return false;
    }
    if(asset.mode==Z_MATERIAL_TRANSPARENT) return false;
    m->color.r*=asset.color.r; m->color.g*=asset.color.g; m->color.b*=asset.color.b; m->color.a=1;
    m->emissive.r=m->emissive.r*m->emissive.a+asset.emission.r*asset.emission.a;
    m->emissive.g=m->emissive.g*m->emissive.a+asset.emission.g*asset.emission.a;
    m->emissive.b=m->emissive.b*m->emissive.a+asset.emission.b*asset.emission.a; m->emissive.a=1;
    m->metallic=asset.metallic; m->roughness=asset.roughness; return true;
}
static void add_mesh(BakeScene *b,const ZMesh *mesh,ZMat4 world,const ZMeshRenderer *material) {
    ZMat4 inverse=z_mat4_inverse(world);
    for(int t=0;t+2<mesh->index_count;t+=3) {
        if(b->count==b->capacity) { b->capacity=b->capacity?b->capacity*2:1024; b->tri=z_realloc(b->tri,sizeof *b->tri*(size_t)b->capacity); }
        BakeTriangle *tri=&b->tri[b->count++]; memset(tri,0,sizeof *tri);
        tri->min=z_v3(FLT_MAX,FLT_MAX,FLT_MAX); tri->max=z_v3(-FLT_MAX,-FLT_MAX,-FLT_MAX);
        for(int k=0;k<3;k++) {
            const ZVertex3 *v=&mesh->verts[mesh->indices[t+k]];
            tri->p[k]=z_mat4_point3(world,z_v3(v->pos[0],v->pos[1],v->pos[2]));
            tri->n[k]=z_v3_norm(z_v3(inverse.m[0]*v->normal[0]+inverse.m[1]*v->normal[1]+inverse.m[2]*v->normal[2],
                inverse.m[4]*v->normal[0]+inverse.m[5]*v->normal[1]+inverse.m[6]*v->normal[2], inverse.m[8]*v->normal[0]+inverse.m[9]*v->normal[1]+inverse.m[10]*v->normal[2]));
            tri->min=min3(tri->min,tri->p[k]); tri->max=max3(tri->max,tri->p[k]);
        }
        tri->center=z_v3_mul(z_v3_add(tri->min,tri->max),0.5f);
        tri->albedo=z_v3_mul(z_v3(material->color.r,material->color.g,material->color.b),1-material->metallic);
        tri->emission=z_v3_mul(z_v3(material->emissive.r,material->emissive.g,material->emissive.b),material->emissive.a);
        tri->occluder=material->cast_shadow;
    }
}
static int build_node(BakeScene *b,int first,int count,int depth) {
    int id=b->node_count++; BakeNode *node=&b->nodes[id];
    node->first=first; node->count=count; node->min=z_v3(FLT_MAX,FLT_MAX,FLT_MAX); node->max=z_v3(-FLT_MAX,-FLT_MAX,-FLT_MAX);
    for(int i=first;i<first+count;i++) { node->min=min3(node->min,b->tri[i].min); node->max=max3(node->max,b->tri[i].max); }
    if(count<=8 || depth>=30) return id;
    ZVec3 extent=z_v3_sub(node->max,node->min); int axis=extent.y>extent.x?1:0; if(extent.z>(&extent.x)[axis]) axis=2;
    float split=((&node->min.x)[axis]+(&node->max.x)[axis])*0.5f; int mid=first;
    for(int i=first;i<first+count;i++) if((&b->tri[i].center.x)[axis]<split) { BakeTriangle tmp=b->tri[i]; b->tri[i]=b->tri[mid]; b->tri[mid++]=tmp; }
    if(mid==first || mid==first+count) mid=first+count/2;
    node->count=0; node->left=build_node(b,first,mid-first,depth+1); node->right=build_node(b,mid,first+count-mid,depth+1); return id;
}
static void bake_free(BakeScene *b) { z_environment_free(&b->environment); z_free(b->tri); z_free(b->nodes); }
static bool bake_scene(BakeScene *b,const ZScene *s,const ZLightingBakeOptions *options) {
    memset(b,0,sizeof *b); b->scene=s;
    if(!bake_options(&b->options,options)) return false;
    if(s->lighting3d.environment[0]) { if(!z_environment_load(&b->environment,s->lighting3d.environment)) return false; }
    else { ZEntity cam=z_scene_primary_camera(s); const ZEntityData *d=z_entity_get_const(s,cam); z_environment_sky(&b->environment,d?d->camera.clear_color:(ZColor){0.4f,0.5f,0.7f,1}); }
    for(int i=0;i<s->count;i++) {
        const ZEntityData *d=&s->slots[i]; ZEntity e=z_entity_handle(d,i);
        if(!d->alive || !z_entity_active_in_hierarchy(s,e) || ((d->mask&Z_COMP_BODY3D)&&d->body3d.type!=Z_BODY_STATIC)) continue;
        ZMat4 world=z_entity_world_matrix(s,e);
        if(d->mask&Z_COMP_TERRAIN) {
            ZMesh *mesh=z_terrain_build_mesh(&d->terrain); ZMeshRenderer m={0}; m.color=Z_COLOR_WHITE; m.cast_shadow=true;
            if(mesh) { add_mesh(b,mesh,world,&m); z_mesh_free(mesh); }
        } else if((d->mask&Z_COMP_MESH) && !d->mesh.anim_playing) {
            ZMeshRenderer entity_material=d->mesh; if(!bake_material(&entity_material)) continue;
            if(z_model_is_path(d->mesh.mesh)) {
                ZModel *model=z_model_load_cpu(d->mesh.mesh); if(!model) continue;
                ZMat4 *pose=z_alloc(sizeof(ZMat4)*(size_t)model->node_count); z_model_pose(model,-1,0,false,pose);
                for(int p=0;p<model->part_count;p++) if(model->parts[p].skin<0) {
                    ZMeshRenderer material=model->parts[p].mat;
                    material.color.r*=entity_material.color.r; material.color.g*=entity_material.color.g; material.color.b*=entity_material.color.b; material.cast_shadow=entity_material.cast_shadow;
                    if(entity_material.material[0]) material.metallic=entity_material.metallic;
                    material.emissive.r+=entity_material.emissive.r*entity_material.emissive.a; material.emissive.g+=entity_material.emissive.g*entity_material.emissive.a; material.emissive.b+=entity_material.emissive.b*entity_material.emissive.a; material.emissive.a=1;
                    if(material.color.a>=0.99f) add_mesh(b,model->parts[p].mesh,z_mat4_mul(world,pose[model->parts[p].node]),&material);
                }
                z_free(pose); z_model_free(model);
            } else { const ZMesh *mesh=z_mesh_get(d->mesh.mesh); if(mesh) add_mesh(b,mesh,world,&entity_material); }
        }
    }
    b->nodes=z_alloc(sizeof *b->nodes*(size_t)(b->count*2+1)); if(b->count) build_node(b,0,b->count,0);
    return true;
}
static bool ray_box(ZVec3 origin,ZVec3 dir,const BakeNode *node,float end) {
    float start=0;
    for(int k=0;k<3;k++) {
        float o=(&origin.x)[k],d=(&dir.x)[k];
        if(fabsf(d)<1e-10f) { if(o<(&node->min.x)[k]||o>(&node->max.x)[k]) return false; continue; }
        float a=((&node->min.x)[k]-o)/d,c=((&node->max.x)[k]-o)/d;
        if(a>c) { float tmp=a; a=c; c=tmp; } start=fmaxf(start,a); end=fminf(end,c); if(start>end) return false;
    }
    return true;
}
static int trace(const BakeScene *b,ZVec3 origin,ZVec3 dir,float *distance,ZVec3 *normal,bool shadow) {
    if(!b->count) return -1;
    int stack[64],count=1,best=-1; stack[0]=0;
    while(count) {
        const BakeNode *node=&b->nodes[stack[--count]]; if(!ray_box(origin,dir,node,*distance)) continue;
        if(!node->count) { stack[count++]=node->left; stack[count++]=node->right; continue; }
        for(int i=node->first;i<node->first+node->count;i++) {
            const BakeTriangle *t=&b->tri[i]; if(shadow&&!t->occluder) continue;
            ZVec3 e1=z_v3_sub(t->p[1],t->p[0]),e2=z_v3_sub(t->p[2],t->p[0]),p=z_v3_cross(dir,e2); float det=z_v3_dot(e1,p);
            if(fabsf(det)<1e-9f) continue;
            float inv=1/det; ZVec3 delta=z_v3_sub(origin,t->p[0]); float u=z_v3_dot(delta,p)*inv;
            if(u<0||u>1) continue;
            ZVec3 q=z_v3_cross(delta,e1); float v=z_v3_dot(dir,q)*inv,dist=z_v3_dot(e2,q)*inv;
            if(v<0||u+v>1||dist<=b->options.ray_bias*0.1f||dist>=*distance) continue;
            *distance=dist; best=i;
            if(normal) { *normal=z_v3_norm(z_v3_add(z_v3_mul(t->n[0],1-u-v),z_v3_add(z_v3_mul(t->n[1],u),z_v3_mul(t->n[2],v)))); if(z_v3_dot(*normal,dir)>0) *normal=z_v3_mul(*normal,-1); }
            if(shadow) return best;
        }
    }
    return best;
}
static ZVec3 environment(const BakeScene *b,ZVec3 d) {
    float angle=-b->scene->lighting3d.environment_rotation*Z_DEG2RAD;
    d=z_v3(cosf(angle)*d.x+sinf(angle)*d.z,d.y,-sinf(angle)*d.x+cosf(angle)*d.z);
    return z_v3_mul(z_environment_sample(&b->environment,d),fmaxf(0,b->scene->lighting3d.environment_intensity));
}
static ZVec3 direct(const BakeScene *b,ZVec3 p,ZVec3 n,bool only_baked) {
    ZVec3 sum={0}; const ZScene *s=b->scene;
    for(int i=0;i<s->count;i++) {
        const ZEntityData *d=&s->slots[i]; const ZLight *l=&d->light;
        if(!d->alive||!(d->mask&Z_COMP_LIGHT)||!z_entity_active_in_hierarchy(s,z_entity_handle(d,i))||(only_baked&&!l->bake_only)) continue;
        ZVec3 radiance=z_v3_mul(z_v3(l->color.r,l->color.g,l->color.b),l->intensity);
        if(l->type==Z_LIGHT_GLOBAL) { sum=z_v3_add(sum,z_v3_mul(radiance,Z_PI)); continue; }
        ZMat4 world=z_entity_world_matrix(s,z_entity_handle(d,i)); ZVec3 direction=z_v3_norm(z_mat4_dir3(world,z_v3(0,0,-1))),to; float range=b->options.max_distance,att=1;
        if(l->type==Z_LIGHT_DIRECTIONAL) to=z_v3_mul(direction,-1);
        else {
            to=z_v3_sub(z_v3(world.m[12],world.m[13],world.m[14]),p); range=z_v3_len(to); to=z_v3_mul(to,1/fmaxf(range,1e-6f));
            float radius=l->radius>0?l->radius:10,fall=z_clamp(1-powf(range/radius,4),0,1); att=fall*fall/(range*range+1);
            if(l->type==Z_LIGHT_SPOT) {
                float outer=cosf(l->cone*0.5f*Z_DEG2RAD),inner=cosf(fmaxf(0,l->cone*0.5f-l->cone_soft)*Z_DEG2RAD);
                float t=z_clamp((z_v3_dot(z_v3_mul(to,-1),direction)-outer)/fmaxf(inner-outer,1e-4f),0,1); att*=t*t*(3-2*t);
            }
        }
        float nl=fmaxf(0,z_v3_dot(n,to)); if(nl<=0||att<=0) continue;
        float dist=fmaxf(b->options.ray_bias,range-b->options.ray_bias*2);
        if(l->shadows&&trace(b,z_v3_add(p,z_v3_mul(n,b->options.ray_bias)),to,&dist,NULL,true)>=0) continue;
        sum=z_v3_add(sum,z_v3_mul(radiance,att*nl));
    }
    return sum;
}
static ZVec3 hemisphere(ZVec3 n,int index,int samples) {
    float u=((float)index+0.5f)/samples,phi=index*2.39996323f,r=sqrtf(u),z=sqrtf(1-u);
    ZVec3 t=z_v3_norm(z_v3_cross(fabsf(n.y)<0.99f?z_v3(0,1,0):z_v3(1,0,0),n)),bit=z_v3_cross(n,t);
    return z_v3_add(z_v3_add(z_v3_mul(t,r*cosf(phi)),z_v3_mul(bit,r*sinf(phi))),z_v3_mul(n,z));
}
static ZVec3 incoming(const BakeScene *b,ZVec3 origin,ZVec3 dir) {
    float distance=b->options.max_distance; ZVec3 n={0}; int hit=trace(b,origin,dir,&distance,&n,false);
    if(hit<0) return environment(b,dir);
    const BakeTriangle *tri=&b->tri[hit]; ZVec3 c=tri->emission;
    if(b->options.bounce) {
        ZVec3 p=z_v3_add(origin,z_v3_mul(dir,distance));
        /* One diffuse bounce: direct light and environment at the visible surface.
         * Environment visibility is sampled, rather than assuming an unoccluded sky. */
        ZVec3 indirect={0};
        for(int j=0;j<8;j++) {
            ZVec3 l=hemisphere(n,j,8); float end=b->options.max_distance;
            if(trace(b,z_v3_add(p,z_v3_mul(n,b->options.ray_bias)),l,&end,NULL,true)<0) indirect=z_v3_add(indirect,z_v3_mul(environment(b,l),Z_PI/8));
        }
        c=z_v3_add(c,z_v3_mul(mul3(tri->albedo,z_v3_add(direct(b,p,n,false),indirect)),1/Z_PI));
    }
    return c;
}
static ZVec3 irradiance(const BakeScene *b,ZVec3 p,ZVec3 n) {
    ZVec3 sum=direct(b,p,n,true),origin=z_v3_add(p,z_v3_mul(n,b->options.ray_bias));
    for(int i=0;i<b->options.samples;i++) sum=z_v3_add(sum,z_v3_mul(incoming(b,origin,hemisphere(n,i,b->options.samples)),Z_PI/b->options.samples));
    return sum;
}
bool z_lighting_bake_probes(ZScene *s,const ZLightingBakeOptions *options) {
    BakeScene b; if(!bake_scene(&b,s,options)) return false;
    for(int i=0;i<s->count;i++) {
        ZEntityData *d=&s->slots[i]; ZEntity e=z_entity_handle(d,i);
        if(!d->alive||!(d->mask&Z_COMP_LIGHT_PROBE)||!z_entity_active_in_hierarchy(s,e)) continue;
        ZVec3 sh[9]={{0}},p=z_entity_world_position3(s,e);
        for(int j=0;j<b.options.samples;j++) {
            float y=1-2*(j+0.5f)/b.options.samples,phi=j*2.39996323f,r=sqrtf(1-y*y),basis[9]; ZVec3 dir=z_v3(r*cosf(phi),y,r*sinf(phi));
            ZVec3 c=incoming(&b,p,dir); z_sh_basis(dir,basis);
            for(int k=0;k<9;k++) sh[k]=z_v3_add(sh[k],z_v3_mul(c,basis[k]*4*Z_PI/b.options.samples));
        }
        /* Bake-only direct lights add incident radiance; encode their irradiance
         * as directional SH so dynamic objects retain those static lights. */
        for(int j=0;j<64;j++) {
            float y=1-2*(j+0.5f)/64,phi=j*2.39996323f,r=sqrtf(1-y*y),basis[9]; ZVec3 n=z_v3(r*cosf(phi),y,r*sinf(phi));
            ZVec3 c=direct(&b,p,n,true); z_sh_basis(n,basis);
            for(int k=0;k<9;k++) sh[k]=z_v3_add(sh[k],z_v3_mul(c,basis[k]*4*Z_PI/64/(k==0?Z_PI:k<4?2*Z_PI/3:Z_PI/4)));
        }
        memcpy(d->light_probe.sh,sh,sizeof sh); d->light_probe.baked=true;
    }
    bake_free(&b); return true;
}
static uint64_t hash_bytes(uint64_t hash,const void *data,size_t bytes) {
    const unsigned char *p=data; for(size_t i=0;i<bytes;i++) { hash^=p[i]; hash*=UINT64_C(1099511628211); } return hash;
}
static uint64_t mesh_hash(const ZMesh *mesh) {
    uint64_t hash=UINT64_C(14695981039346656037);
    for(int i=0;i<mesh->vertex_count;i++) { hash=hash_bytes(hash,mesh->verts[i].pos,sizeof(float)*3); hash=hash_bytes(hash,mesh->verts[i].normal,sizeof(float)*3); }
    return hash_bytes(hash,mesh->indices,(size_t)mesh->index_count*sizeof(uint32_t));
}
/* Explicit versioned header, followed by UV2 triangle vertices and RGB32F atlas.
 * Counts are validated before allocation, and source geometry is reconstituted
 * from the current mesh; arbitrary vertex data is never trusted from an asset. */
typedef struct LightmapHeader { char magic[8]; uint32_t version,size,parts,corners; } LightmapHeader;
typedef struct LightmapPart { uint32_t corners,reserved; uint64_t hash; float world[16]; } LightmapPart;
typedef struct Receiver { const ZMesh *mesh; ZMat4 world; } Receiver;
bool z_lighting_bake_lightmap(ZScene *s,ZEntity entity,const char *path,const ZLightingBakeOptions *options) {
    ZEntityData *d=z_entity_get(s,entity);
    if(!d||!(d->mask&(Z_COMP_MESH|Z_COMP_TERRAIN))||((d->mask&Z_COMP_BODY3D)&&d->body3d.type!=Z_BODY_STATIC)||!path||!path[0]||strlen(path)>=256) return false;
    if((d->mask&Z_COMP_MESH)&&(d->mesh.anim_playing||d->mesh.anim[0]||d->mesh.color.a<0.99f)) return false;
    if((d->mask&Z_COMP_MESH)&&d->mesh.material[0]) {
        ZMaterial material; char error[Z_MATERIAL_ERROR];
        if(!z_material_load(&material,d->mesh.material,error)||material.shader_kind!=Z_MATERIAL_BUILTIN||material.mode!=Z_MATERIAL_OPAQUE) {
            Z_ERROR("CPU lightmap baking needs opaque built-in PBR or an undeformed proxy; it does not execute GLSL"); return false;
        }
    }
    Receiver *receivers=NULL; int receiver_count=0; ZModel *model=NULL; ZMesh *terrain_mesh=NULL; ZMat4 world=z_entity_world_matrix(s,entity);
    if((d->mask&Z_COMP_MESH)&&z_model_is_path(d->mesh.mesh)) {
        model=z_model_load_cpu(d->mesh.mesh); if(!model || model->part_count<1 || model->part_count>1024) { z_model_free(model); z_mesh_free(terrain_mesh); return false; }
        receivers=z_alloc(sizeof *receivers*(size_t)model->part_count);
        ZMat4 *pose=z_alloc(sizeof(ZMat4)*(size_t)model->node_count); z_model_pose(model,-1,0,false,pose);
        for(int i=0;i<model->part_count;i++) {
            if(model->parts[i].skin>=0||model->parts[i].mat.color.a<0.99f) { z_free(pose); z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); return false; }
            receivers[receiver_count++]=(Receiver){model->parts[i].mesh,z_mat4_mul(world,pose[model->parts[i].node])};
        }
        z_free(pose);
    } else {
        const ZMesh *mesh=(d->mask&Z_COMP_TERRAIN)?(terrain_mesh=z_terrain_build_mesh(&d->terrain)):z_mesh_get(d->mesh.mesh);
        if(!mesh||!mesh->index_count) { z_mesh_free(terrain_mesh); return false; }
        receivers=z_alloc(sizeof *receivers); receivers[receiver_count++]=(Receiver){mesh,world};
    }
    int corners=0;
    for(int i=0;i<receiver_count;i++) {
        if(receivers[i].mesh->index_count>3000000-corners) { z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); return false; }
        corners+=receivers[i].mesh->index_count;
    }
    if(corners<3) { z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); return false; }
    BakeScene b;
    if(!bake_scene(&b,s,options)) { z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); return false; }
    int size=b.options.atlas_size,triangles=corners/3,grid=(int)ceilf(sqrtf((float)triangles)),cell=size/grid;
    if(cell<8 && !(d->mask&Z_COMP_TERRAIN)) { Z_ERROR("Lightmap atlas too small: %d triangles need larger than %d",triangles,size); bake_free(&b); z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); return false; }
    ZVec2 *uv=z_alloc(sizeof *uv*(size_t)corners); float *rgb=z_alloc(sizeof(float)*(size_t)size*size*3);
    if(d->mask&Z_COMP_TERRAIN) {
        const ZMesh *mesh=receivers[0].mesh; ZMat4 inverse=z_mat4_inverse(world);
        for(int t=0;t<mesh->index_count;t+=3) {
            ZVec3 p[3],n[3]; ZVec2 tex[3];
            for(int k=0;k<3;k++) {
                const ZVertex3 *v=&mesh->verts[mesh->indices[t+k]]; tex[k]=(ZVec2){v->uv[0]*(size-1),v->uv[1]*(size-1)};
                uv[t+k]=(ZVec2){(tex[k].x+0.5f)/size,(tex[k].y+0.5f)/size};
                p[k]=z_mat4_point3(world,z_v3(v->pos[0],v->pos[1],v->pos[2]));
                n[k]=z_v3_norm(z_v3(inverse.m[0]*v->normal[0]+inverse.m[1]*v->normal[1]+inverse.m[2]*v->normal[2],inverse.m[4]*v->normal[0]+inverse.m[5]*v->normal[1]+inverse.m[6]*v->normal[2],inverse.m[8]*v->normal[0]+inverse.m[9]*v->normal[1]+inverse.m[10]*v->normal[2]));
            }
            float denominator=(tex[1].y-tex[2].y)*(tex[0].x-tex[2].x)+(tex[2].x-tex[1].x)*(tex[0].y-tex[2].y);
            if(fabsf(denominator)<1e-10f) continue;
            int xmin=(int)floorf(fminf(tex[0].x,fminf(tex[1].x,tex[2].x))),xmax=(int)ceilf(fmaxf(tex[0].x,fmaxf(tex[1].x,tex[2].x)));
            int ymin=(int)floorf(fminf(tex[0].y,fminf(tex[1].y,tex[2].y))),ymax=(int)ceilf(fmaxf(tex[0].y,fmaxf(tex[1].y,tex[2].y)));
            for(int y=ymin;y<=ymax && y<size;y++) for(int x=xmin;x<=xmax && x<size;x++) {
                if(x<0||y<0) continue;
                float a=((tex[1].y-tex[2].y)*(x-tex[2].x)+(tex[2].x-tex[1].x)*(y-tex[2].y))/denominator;
                float c=((tex[2].y-tex[0].y)*(x-tex[2].x)+(tex[0].x-tex[2].x)*(y-tex[2].y))/denominator, e=1-a-c;
                if(a< -1e-5f||c< -1e-5f||e< -1e-5f) continue;
                ZVec3 pos=z_v3_add(z_v3_mul(p[0],a),z_v3_add(z_v3_mul(p[1],c),z_v3_mul(p[2],e)));
                ZVec3 normal=z_v3_norm(z_v3_add(z_v3_mul(n[0],a),z_v3_add(z_v3_mul(n[1],c),z_v3_mul(n[2],e))));
                ZVec3 value=irradiance(&b,pos,normal); float *pixel=rgb+((size_t)y*size+x)*3; pixel[0]=value.x; pixel[1]=value.y; pixel[2]=value.z;
            }
        }
    }
    LightmapPart *parts=z_alloc(sizeof *parts*(size_t)receiver_count); int corner_base=0;
    for(int part=0;part<receiver_count;part++) {
        const ZMesh *mesh=receivers[part].mesh; ZMat4 world=receivers[part].world,inverse=z_mat4_inverse(world);
        parts[part].corners=(uint32_t)mesh->index_count; parts[part].hash=mesh_hash(mesh); memcpy(parts[part].world,world.m,sizeof world.m);
        if(d->mask&Z_COMP_TERRAIN) { corner_base+=mesh->index_count; continue; }
        for(int t=0;t<mesh->index_count/3;t++) {
        int chart=corner_base/3+t,x0=(chart%grid)*cell,y0=(chart/grid)*cell; float extent=(float)(cell-5);
        ZVec3 p[3],n[3];
        for(int k=0;k<3;k++) {
            const ZVertex3 *v=&mesh->verts[mesh->indices[t*3+k]]; p[k]=z_mat4_point3(world,z_v3(v->pos[0],v->pos[1],v->pos[2]));
            n[k]=z_v3_norm(z_v3(inverse.m[0]*v->normal[0]+inverse.m[1]*v->normal[1]+inverse.m[2]*v->normal[2],inverse.m[4]*v->normal[0]+inverse.m[5]*v->normal[1]+inverse.m[6]*v->normal[2],inverse.m[8]*v->normal[0]+inverse.m[9]*v->normal[1]+inverse.m[10]*v->normal[2]));
            uv[corner_base+t*3+k]=(ZVec2){(x0+2.5f+(k==1?extent:0))/size,(y0+2.5f+(k==2?extent:0))/size};
        }
        /* Fill the chart's complete cell using clamped barycentrics. The unused
         * triangle half and 2-pixel gutters are dilated analytically, preventing leaks. */
        for(int y=0;y<cell;y++) for(int x=0;x<cell;x++) {
            float u=z_clamp((x-2.0f)/extent,0,1),v=z_clamp((y-2.0f)/extent,0,1);
            if(u+v>1) { float sum=u+v; u/=sum; v/=sum; }
            ZVec3 pos=z_v3_add(z_v3_mul(p[0],1-u-v),z_v3_add(z_v3_mul(p[1],u),z_v3_mul(p[2],v)));
            ZVec3 normal=z_v3_norm(z_v3_add(z_v3_mul(n[0],1-u-v),z_v3_add(z_v3_mul(n[1],u),z_v3_mul(n[2],v))));
            ZVec3 c=irradiance(&b,pos,normal); float *pixel=rgb+((size_t)(y0+y)*size+x0+x)*3; pixel[0]=c.x; pixel[1]=c.y; pixel[2]=c.z;
        }
    }
        corner_base+=mesh->index_count;
    }
    LightmapHeader header={{'Z','L','M','A','P','3','D',0},2,(uint32_t)size,(uint32_t)receiver_count,(uint32_t)corners};
    char temporary[512]; snprintf(temporary,sizeof temporary,"%s.tmp",path); FILE *file=fopen(temporary,"wb"); bool ok=false;
    if(file) {
        ok=fwrite(&header,sizeof header,1,file)==1 && fwrite(parts,sizeof *parts,(size_t)receiver_count,file)==(size_t)receiver_count && fwrite(uv,sizeof *uv,(size_t)corners,file)==(size_t)corners && fwrite(rgb,sizeof(float),(size_t)size*size*3,file)==(size_t)size*size*3;
        if(fclose(file)!=0) ok=false;
        if(ok) ok=z_replace_file(temporary,path);
        if(!ok) remove(temporary);
    }
    if(ok) snprintf((d->mask&Z_COMP_TERRAIN)?d->terrain.lightmap:d->mesh.lightmap,256,"%s",path);
    z_free(uv); z_free(rgb); z_free(parts); z_free(receivers); z_model_free(model); z_mesh_free(terrain_mesh); bake_free(&b); return ok;
}
bool z_lightmap_load(ZLightmap3D *out,const char *path,const ZMesh *source,ZMat4 world) {
    if(!source) return false;
    FILE *f=fopen(path,"rb"); if(!f) return false;
    LightmapHeader h; bool ok=fread(&h,sizeof h,1,f)==1;
    if(!ok||memcmp(h.magic,"ZLMAP3D",8)||h.version!=2||h.size<32||h.size>2048||(h.size&(h.size-1))||h.parts<1||h.parts>1024||h.corners>3000000) { fclose(f); return false; }
    LightmapPart *parts=z_alloc(sizeof *parts*h.parts); ok=fread(parts,sizeof *parts,h.parts,f)==h.parts;
    uint32_t offset=0,selected_offset=0; int selected=-1; uint64_t hash=mesh_hash(source);
    for(uint32_t part=0;ok&&part<h.parts;part++) {
        LightmapPart *p=&parts[part]; bool match=p->hash==hash && p->corners==(uint32_t)source->index_count;
        if(p->corners>h.corners-offset || p->corners%3) { ok=false; break; }
        for(int k=0;k<16;k++) { if(!isfinite(p->world[k])) ok=false; if(fabsf(p->world[k]-world.m[k])>1e-4f) match=false; }
        if(match) { selected=(int)part; selected_offset=offset; } offset+=p->corners;
    }
    z_free(parts);
    if(!ok||selected<0||offset!=h.corners) { fclose(f); return false; }
    ZVec2 *uv=z_alloc(sizeof *uv*h.corners); ZLightmap3D fresh={0}; fresh.size=(int)h.size; fresh.geometry_hash=hash; fresh.world=world;
    size_t words=(size_t)h.size*h.size*3; fresh.rgb=z_alloc(words*sizeof(float));
    ok=fread(uv,sizeof *uv,h.corners,f)==h.corners && fread(fresh.rgb,sizeof(float),words,f)==words && fgetc(f)==EOF; fclose(f);
    for(uint32_t i=0;ok&&i<h.corners;i++) if(!isfinite(uv[i].x)||!isfinite(uv[i].y)||uv[i].x<0||uv[i].y<0||uv[i].x>1||uv[i].y>1) ok=false;
    for(size_t i=0;ok&&i<words;i++) if(!isfinite(fresh.rgb[i])||fresh.rgb[i]<0) ok=false;
    if(ok) {
        fresh.mesh=z_alloc(sizeof(ZMesh)); fresh.mesh->vertex_count=fresh.mesh->index_count=source->index_count;
        fresh.mesh->verts=z_alloc(sizeof(ZVertex3)*(size_t)source->index_count); fresh.mesh->indices=z_alloc(sizeof(uint32_t)*(size_t)source->index_count);
        fresh.mesh->bounds_min=source->bounds_min; fresh.mesh->bounds_max=source->bounds_max;
        for(uint32_t i=0;i<(uint32_t)source->index_count;i++) { fresh.mesh->verts[i]=source->verts[source->indices[i]]; fresh.mesh->verts[i].light_uv[0]=uv[selected_offset+i].x; fresh.mesh->verts[i].light_uv[1]=uv[selected_offset+i].y; fresh.mesh->indices[i]=i; }
        z_lightmap_free(out); *out=fresh;
    } else z_lightmap_free(&fresh);
    z_free(uv); return ok;
}
void z_lightmap_free(ZLightmap3D *m) { if(m->mesh) z_mesh_free(m->mesh); z_free(m->rgb); memset(m,0,sizeof *m); }
