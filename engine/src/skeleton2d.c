#include "zephyra/sprite2d.h"
#include <stdio.h>

static bool finite_trs(ZVec2 p,float r,ZVec2 s){return isfinite(p.x)&&isfinite(p.y)&&isfinite(r)&&isfinite(s.x)&&isfinite(s.y)&&fabsf(s.x)>1e-6f&&fabsf(s.y)>1e-6f;}
bool z_skeleton2d_load(ZSkeleton2D *out,const char *path){
    size_t bytes=0;char *text=z_read_file(path,&bytes);if(!text)return false;
    ZSkeleton2D *s=z_alloc(sizeof *s);bool ok=bytes<=8*1024*1024,header=false;int mesh=-1;char *save=NULL;
    for(char *l=strtok_r(text,"\r\n",&save);l&&ok;l=strtok_r(NULL,"\r\n",&save)){
        while(*l==' '||*l=='\t')l++;
        if(!*l||*l=='#')continue;
        int n=0;
        if(!header){int v=0;ok=sscanf(l,"zskel2d %d %n",&v,&n)==1&&n&&l[n]==0&&v==1;header=true;}
        else if(!strncmp(l,"texture ",8)){ok=!s->texture[0]&&sscanf(l,"texture \"%255[^\"]\" %n",s->texture,&n)==1&&n&&l[n]==0;}
        else if(!strncmp(l,"normal ",7)){ok=!s->normal_map[0]&&sscanf(l,"normal \"%255[^\"]\" %n",s->normal_map,&n)==1&&n&&l[n]==0;}
        else if(!strncmp(l,"bone ",5)&&s->bone_count<Z_SKEL2D_BONES){
            ZBone2D *b=&s->bones[s->bone_count];
            ok=sscanf(l,"bone \"%63[^\"]\" %d %f %f %f %f %f %n",b->name,&b->parent,&b->position.x,&b->position.y,&b->rotation,&b->scale.x,&b->scale.y,&n)==7&&n&&l[n]==0;
            ok=ok&&b->parent>=-1&&b->parent<s->bone_count&&finite_trs(b->position,b->rotation,b->scale);
            for(int i=0;i<s->bone_count;i++)if(!strcmp(b->name,s->bones[i].name))ok=false;
            b->rotation*=Z_DEG2RAD;s->bone_count++;
        } else if(!strncmp(l,"mesh ",5)&&s->mesh_count<Z_SKEL2D_MESHES){
            mesh=s->mesh_count++;ZSkinMesh2D *m=&s->meshes[mesh];
            /* Use '-' for the default skin. Slots with named skins replace default slots. */
            ok=sscanf(l,"mesh \"%63[^\"]\" \"%63[^\"]\" %d %f %f %f %f %n",m->name,m->skin,&m->slot,&m->color.r,&m->color.g,&m->color.b,&m->color.a,&n)==7&&n&&l[n]==0;
            if(!strcmp(m->skin,"-"))m->skin[0]=0;
            ok=ok&&m->slot>=0&&m->slot<Z_SKEL2D_MESHES&&isfinite(m->color.r)&&isfinite(m->color.g)&&isfinite(m->color.b)&&isfinite(m->color.a);
            for(int i=0;i<mesh;i++)if(s->meshes[i].slot==m->slot&&!strcmp(s->meshes[i].skin,m->skin))ok=false;
            m->first_vertex=s->vertex_count;m->first_index=s->index_count;
        } else if(!strncmp(l,"v ",2)&&mesh>=0&&s->vertex_count<Z_SKEL2D_VERTICES){
            ZSkinVertex2D *v=&s->vertices[s->vertex_count];int b[4]={0};
            ok=sscanf(l,"v %f %f %f %f %d %f %d %f %d %f %d %f %n",&v->position.x,&v->position.y,&v->uv.x,&v->uv.y,&b[0],&v->weights[0],&b[1],&v->weights[1],&b[2],&v->weights[2],&b[3],&v->weights[3],&n)==12&&n&&l[n]==0;
            ok=ok&&isfinite(v->position.x)&&isfinite(v->position.y)&&isfinite(v->uv.x)&&isfinite(v->uv.y)&&v->uv.x>=0&&v->uv.x<=1&&v->uv.y>=0&&v->uv.y<=1;
            float sum=0;for(int j=0;j<4;j++){ok=ok&&b[j]>=0&&b[j]<s->bone_count&&isfinite(v->weights[j])&&v->weights[j]>=0;sum+=v->weights[j];v->bones[j]=(uint16_t)b[j];}
            ok=ok&&isfinite(sum)&&sum>1e-6f;if(ok)for(int j=0;j<4;j++)v->weights[j]/=sum;
            s->vertex_count++;s->meshes[mesh].vertex_count++;
        } else if(!strncmp(l,"tri ",4)&&mesh>=0&&s->index_count+3<=Z_SKEL2D_INDICES){
            int a,b,c;ok=sscanf(l,"tri %d %d %d %n",&a,&b,&c,&n)==3&&n&&l[n]==0;
            if(ok){int count=s->meshes[mesh].vertex_count;ok=a>=0&&a<count&&b>=0&&b<count&&c>=0&&c<count;
                s->indices[s->index_count++]=(uint16_t)a;s->indices[s->index_count++]=(uint16_t)b;s->indices[s->index_count++]=(uint16_t)c;s->meshes[mesh].index_count+=3;}
        } else if(!strncmp(l,"clip ",5)&&s->clip_count<Z_SKEL2D_CLIPS){
            ZClip2D *c=&s->clips[s->clip_count];int loop=0;
            ok=sscanf(l,"clip \"%63[^\"]\" %f %d %n",c->name,&c->duration,&loop,&n)==3&&n&&l[n]==0&&isfinite(c->duration)&&c->duration>0&&(loop==0||loop==1);c->loop=loop!=0;
            for(int i=0;i<s->clip_count;i++)if(!strcmp(s->clips[i].name,c->name))ok=false;
            s->clip_count++;
        } else if(!strncmp(l,"key ",4)&&s->key_count<Z_SKEL2D_KEYS){
            ZBoneKey2D *k=&s->keys[s->key_count];
            ok=sscanf(l,"key %d %d %f %f %f %f %f %f %n",&k->clip,&k->bone,&k->time,&k->position.x,&k->position.y,&k->rotation,&k->scale.x,&k->scale.y,&n)==8&&n&&l[n]==0;
            ok=ok&&k->clip>=0&&k->clip<s->clip_count&&k->bone>=0&&k->bone<s->bone_count&&isfinite(k->time)&&k->time>=0&&k->time<=s->clips[k->clip].duration&&finite_trs(k->position,k->rotation,k->scale);
            for(int i=0;i<s->key_count;i++)if(s->keys[i].clip==k->clip&&s->keys[i].bone==k->bone&&s->keys[i].time==k->time)ok=false;
            k->rotation*=Z_DEG2RAD;s->key_count++;
        } else ok=false;
    }
    ok=ok&&header&&s->texture[0]&&s->bone_count&&s->mesh_count;
    for(int i=0;i<s->mesh_count;i++)ok=ok&&s->meshes[i].vertex_count>0&&s->meshes[i].index_count>0;
    if(ok){
        ZMat4 world[Z_SKEL2D_BONES];
        for(int i=0;i<s->bone_count;i++){ZBone2D *b=&s->bones[i];world[i]=z_mat4_trs(b->position,b->rotation,b->scale);if(b->parent>=0)world[i]=z_mat4_mul(world[b->parent],world[i]);s->inverse_bind[i]=z_mat4_inverse_affine(world[i]);}
        for(int i=0;i<s->bone_count;i++)for(int j=0;j<16;j++)if(!isfinite(world[i].m[j])||!isfinite(s->inverse_bind[i].m[j]))ok=false;
        if(ok)*out=*s;
    }
    if(!ok) Z_WARN("Invalid 2D skeleton: %s",path);
    z_free(s);z_free(text);return ok;
}
int z_skeleton2d_clip(const ZSkeleton2D *s,const char *name){if(s&&name)for(int i=0;i<s->clip_count;i++)if(!strcmp(s->clips[i].name,name))return i;return -1;}
static float angle_mix(float a,float b,float t){return a+remainderf(b-a,2*Z_PI)*t;}
static ZBone2D sample(const ZSkeleton2D *s,int bone,int clip,float time){
    ZBone2D v=s->bones[bone];if(clip<0||clip>=s->clip_count||!isfinite(time))return v;
    const ZClip2D *c=&s->clips[clip];time=c->loop?fmodf(time,c->duration):fmaxf(0,fminf(time,c->duration));if(time<0)time+=c->duration;
    const ZBoneKey2D *lo=NULL,*hi=NULL,*first=NULL,*last=NULL;
    for(int i=0;i<s->key_count;i++){const ZBoneKey2D *k=&s->keys[i];if(k->bone!=bone||k->clip!=clip)continue;
        if(!first||k->time<first->time)first=k;
        if(!last||k->time>last->time)last=k;
        if(k->time<=time&&(!lo||k->time>lo->time))lo=k;
        if(k->time>=time&&(!hi||k->time<hi->time))hi=k;
    }
    if(!first)return v;
    float lt,ht;
    if(c->loop){if(!lo){lo=last;lt=lo->time-c->duration;}else lt=lo->time;if(!hi){hi=first;ht=hi->time+c->duration;}else ht=hi->time;}
    else {if(!lo)lo=first;if(!hi)hi=last;lt=lo->time;ht=hi->time;}
    float t=ht>lt?(time-lt)/(ht-lt):0;
    v.position=z_v2(lo->position.x+(hi->position.x-lo->position.x)*t,lo->position.y+(hi->position.y-lo->position.y)*t);
    v.scale=z_v2(lo->scale.x+(hi->scale.x-lo->scale.x)*t,lo->scale.y+(hi->scale.y-lo->scale.y)*t);v.rotation=angle_mix(lo->rotation,hi->rotation,t);return v;
}
void z_skeleton2d_pose(const ZSkeleton2D *s,int ca,float ta,int cb,float tb,float blend,ZMat4 *out){
    if(!s||!out)return;
    float t=isfinite(blend)?fmaxf(0,fminf(blend,1)):0;ZMat4 world[Z_SKEL2D_BONES];
    for(int i=0;i<s->bone_count;i++){ZBone2D a=sample(s,i,ca,ta),b=sample(s,i,cb,tb);
        ZVec2 p=z_v2(a.position.x+(b.position.x-a.position.x)*t,a.position.y+(b.position.y-a.position.y)*t);
        ZVec2 scale=z_v2(a.scale.x+(b.scale.x-a.scale.x)*t,a.scale.y+(b.scale.y-a.scale.y)*t);
        world[i]=z_mat4_trs(p,angle_mix(a.rotation,b.rotation,t),scale);if(a.parent>=0)world[i]=z_mat4_mul(world[a.parent],world[i]);out[i]=z_mat4_mul(world[i],s->inverse_bind[i]);
    }
}
void z_skeleton2d_skin(const ZSkeleton2D *s,const ZMat4 *matrices,ZVec2 *out){
    if(!s||!matrices||!out)return;
    for(int i=0;i<s->vertex_count;i++){const ZSkinVertex2D *v=&s->vertices[i];ZVec2 p={0};for(int j=0;j<4;j++)if(v->weights[j]>0){ZVec2 q=z_mat4_point(matrices[v->bones[j]],v->position);p.x+=q.x*v->weights[j];p.y+=q.y*v->weights[j];}out[i]=p;}
}
static void posed(const ZSkeleton2D *s,const ZSprite2D *a,ZVec2 *out){
    ZMat4 matrices[Z_SKEL2D_BONES];float t=a->fade_duration>0?fmaxf(0,fminf(a->fade_elapsed/a->fade_duration,1)):1;
    z_skeleton2d_pose(s,z_skeleton2d_clip(s,a->previous_clip),a->previous_time,z_skeleton2d_clip(s,a->clip),a->time,t,matrices);z_skeleton2d_skin(s,matrices,out);
}
static bool visible_mesh(const ZSkeleton2D *s,int index,const char *skin){
    const ZSkinMesh2D *m=&s->meshes[index];if(m->skin[0])return !strcmp(m->skin,skin);
    if(skin[0])for(int i=0;i<s->mesh_count;i++)if(s->meshes[i].slot==m->slot&&!strcmp(s->meshes[i].skin,skin))return false;
    return true;
}
bool z_skeleton2d_bounds(const ZSkeleton2D *s,const ZSprite2D *a,ZRect *bounds){
    if(!s||!a||!bounds)return false;
    ZVec2 p[Z_SKEL2D_VERTICES];posed(s,a,p);float lx=1e30f,ly=1e30f,hx=-1e30f,hy=-1e30f;
    for(int m=0;m<s->mesh_count;m++)if(visible_mesh(s,m,a->skin))for(int j=0;j<s->meshes[m].vertex_count;j++){ZVec2 v=p[s->meshes[m].first_vertex+j];lx=fminf(lx,v.x);ly=fminf(ly,v.y);hx=fmaxf(hx,v.x);hy=fmaxf(hy,v.y);}
    if(lx>hx)return false;
    *bounds=(ZRect){lx,ly,hx-lx,hy-ly};return true;
}
static float cross(ZVec2 a,ZVec2 b,ZVec2 p){return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);}
bool z_skeleton2d_hit(const ZSkeleton2D *s,const ZSprite2D *a,ZVec2 point){
    if(!s||!a)return false;
    ZVec2 p[Z_SKEL2D_VERTICES];posed(s,a,p);
    for(int m=0;m<s->mesh_count;m++)if(visible_mesh(s,m,a->skin)){const ZSkinMesh2D *v=&s->meshes[m];for(int j=0;j<v->index_count;j+=3){
        ZVec2 x=p[v->first_vertex+s->indices[v->first_index+j]],y=p[v->first_vertex+s->indices[v->first_index+j+1]],z=p[v->first_vertex+s->indices[v->first_index+j+2]];
        if(fabsf(cross(x,y,z))<1e-10f)continue;
        float d0=cross(x,y,point),d1=cross(y,z,point),d2=cross(z,x,point);if((d0>=0&&d1>=0&&d2>=0)||(d0<=0&&d1<=0&&d2<=0))return true;
    }}return false;
}
void z_draw_skeleton2d(const ZSkeleton2D *s,const ZSprite2D *a,ZMat4 model,ZColor tint,bool normals,bool fx,bool fy){
    if(!s||!a)return;
    const ZTexture *tex=z_texture_cache_get(normals?s->normal_map:s->texture);if(!tex)return;
    if(normals)z_draw_set_sprite_normal_source(z_texture_cache_get(s->texture));
    ZVec2 p[Z_SKEL2D_VERTICES],uv[Z_SKEL2D_VERTICES];posed(s,a,p);
    for(int i=0;i<s->vertex_count;i++){if(fx)p[i].x=-p[i].x;if(fy)p[i].y=-p[i].y;uv[i]=s->vertices[i].uv;}
    for(int slot=0;slot<Z_SKEL2D_MESHES;slot++)for(int i=0;i<s->mesh_count;i++){
        const ZSkinMesh2D *m=&s->meshes[i];if(m->slot!=slot||!visible_mesh(s,i,a->skin))continue;
        ZColor c=(ZColor){tint.r*m->color.r,tint.g*m->color.g,tint.b*m->color.b,tint.a*m->color.a};
        z_draw_sprite_mesh(tex,model,p+m->first_vertex,uv+m->first_vertex,m->vertex_count,s->indices+m->first_index,m->index_count,c);
    }
    if(normals)z_draw_set_sprite_normal_source(NULL);
}
