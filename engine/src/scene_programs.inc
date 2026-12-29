/* Included by script.c after the shared interpreter/compiled dispatch. No entity is
 * allocated for a scene program. Actor and scene scripts use the same VM/API. */
typedef struct ZSceneProgram {
    uint64_t instance;
    ZScript *state;
} ZSceneProgram;
struct ZScenePrograms {
    ZSceneProgram programs[64];
    ZSceneSet *streams;
    uint64_t stream_mounts[4097];
    uint64_t unloads[64];
    int unload_count;
};
static struct ZScenePrograms *scene_programs_get(ZRuntime *rt) {
    if(!rt->scene_programs)rt->scene_programs=z_alloc(sizeof(struct ZScenePrograms));
    return rt->scene_programs;
}
static void scene_program_event(ZRuntime *rt,ZSceneProgram *p,Event event,int timer) {
    if(!p||!p->state||!p->state->started)return;
    ZGraphCtx ctx={rt,rt->scene,0,0,p->state,rt->dt,rt->time,0};
    const ZScriptVTable *vt=find_compiled(p->state->graph);
    if(vt) {
        if(event==EV_START && vt->on_start)vt->on_start(&ctx);
        else if(event==EV_UPDATE && vt->on_update)vt->on_update(&ctx);
        else if(event==EV_SCENE_END && vt->on_scene_end)vt->on_scene_end(&ctx);
        else if(event==EV_TIMER && vt->on_timer)vt->on_timer(&ctx,timer);
    } else {
        const ZGraph *g=find_graph(p->state->graph);
        if(g) { if(event==EV_TIMER)interpret_timer(g,&ctx,timer); else interpret(g,&ctx,event,0); }
    }
}
static void scene_program_end(ZRuntime *rt,ZSceneProgram *p) {
    if(!p->state)return;
    bool closing=rt->scene_closing;rt->scene_closing=true;
    scene_program_event(rt,p,EV_SCENE_END,0);
    rt->scene_closing=closing;
    int count=0;
    for(int i=0;i<rt->timer_count;i++)
        if(rt->timers[i].e || rt->timers[i].scene_instance!=p->instance)rt->timers[count++]=rt->timers[i];
    rt->timer_count=count;
    z_free(p->state);p->state=NULL;
}
static const char *scene_program_path(ZScene *world,uint64_t instance) {
    if(!instance)return world->scene_script;
    for(int i=0;i<world->mount_count;i++)if(world->mounts[i].instance==instance)return world->mounts[i].graph;
    return "";
}
static void scene_stream_event(ZSceneInstance request,ZScene *source,bool activating,void *user) {
    ZRuntime *rt=user;
    struct ZScenePrograms *ps=rt->scene_programs;
    if(!ps || request>4096)return;
    if(activating) {
        if(!rt->scene_closing)ps->stream_mounts[request]=z_scene_mount(rt->scene,source);
        if(!ps->stream_mounts[request]) {
            Z_WARN("[Scene] Additive activation rejected (layer capacity or nested mount)");
            z_scene_set_unload(ps->streams,request);
        }
    } else if(ps->stream_mounts[request]) {
        uint64_t instance=ps->stream_mounts[request];ps->stream_mounts[request]=0;
        z_runtime_scene_unmount(rt,instance);
    }
}
uint64_t z_runtime_scene_request(ZRuntime *rt,const char *path) {
    if(!rt||rt->scene_closing||!path||!path[0])return 0;
    struct ZScenePrograms *ps=scene_programs_get(rt);
    if(!ps->streams)ps->streams=z_scene_set_create(256u*1024*1024,scene_stream_event,rt);
    if(z_scene_set_count(ps->streams)>=4096)return 0;
    return z_scene_set_request(ps->streams,path,0,0);
}
uint64_t z_runtime_scene_instance(ZRuntime *rt,uint64_t request) {
    return rt&&rt->scene_programs&&request>0&&request<=4096?rt->scene_programs->stream_mounts[request]:0;
}
uint64_t z_sapi_scene_instance(ZGraphCtx *ctx) {
    if(!ctx||!ctx->rt)return 0;
    const ZEntityData *d=z_entity_get_const(ctx->scene,ctx->self);
    if(d)return d->scene_instance;
    struct ZScenePrograms *ps=ctx->rt->scene_programs;
    if(ps)for(int i=0;i<64;i++)if(ps->programs[i].state==ctx->script)return ps->programs[i].instance;
    return 0;
}
extern float z_script_actor_token(ZGraphCtx *,ZEntity);
float z_sapi_scene_object(ZGraphCtx *ctx,const char *id) {
    if(!ctx||!id||!*id)return -1;
    uint64_t value=0;
    for(const char *p=id;*p;p++) {
        if(*p<'0'||*p>'9'||value>(UINT64_MAX-(unsigned)(*p-'0'))/10)return -1;
        value=value*10+(unsigned)(*p-'0');
    }
    ZEntity e=z_scene_resolve_object(ctx->scene,z_sapi_scene_instance(ctx),value);
    return e?z_script_actor_token(ctx,e):-1;
}
void z_sapi_scene_additive(ZGraphCtx *ctx,const char *path) {
    if(!z_runtime_scene_request(ctx->rt,path))Z_WARN("[Scene] Cannot queue additive scene: %s",path);
}
void z_sapi_scene_unload(ZGraphCtx *ctx,float value) {
    if(!ctx||ctx->rt->scene_closing||!isfinite(value))return;
    uint64_t instance=value<0?z_sapi_scene_instance(ctx):(value>=1&&value<=16777215&&floorf(value)==value?(uint64_t)value:0);
    if(!instance)return;
    struct ZScenePrograms *ps=scene_programs_get(ctx->rt);
    if(ps->unload_count<64)ps->unloads[ps->unload_count++]=instance;
}
bool z_runtime_scene_unmount(ZRuntime *rt,uint64_t instance) {
    if(!rt||!instance)return false;
    struct ZScenePrograms *ps=rt->scene_programs;
    if(ps)for(int i=1;i<=4096;i++)if(ps->stream_mounts[i]==instance) {
        /* The stream callback clears its mapping before reentering here. */
        return z_scene_set_unload(ps->streams,(uint64_t)i);
    }
    bool closing=rt->scene_closing;rt->scene_closing=true;
    if(ps)for(int i=0;i<64;i++)if(ps->programs[i].state&&ps->programs[i].instance==instance)scene_program_end(rt,&ps->programs[i]);
    int timers=0,spawns=0;
    for(int i=0;i<rt->timer_count;i++) {
        const ZEntityData *d=z_entity_get_const(rt->scene,rt->timers[i].e);
        if((rt->timers[i].e && (!d||d->scene_instance!=instance)) || (!rt->timers[i].e && rt->timers[i].scene_instance!=instance))rt->timers[timers++]=rt->timers[i];
    }
    rt->timer_count=timers;
    for(int i=0;i<rt->spawn_count;i++)if(rt->spawn_list[i].scene_instance!=instance)rt->spawn_list[spawns++]=rt->spawn_list[i];
    rt->spawn_count=spawns;
    bool result=z_scene_unmount(rt->scene,instance);
    rt->scene_closing=closing;
    return result;
}
static void scene_programs_unloads(ZRuntime *rt) {
    struct ZScenePrograms *ps=rt->scene_programs;if(!ps)return;
    int count=ps->unload_count;ps->unload_count=0;
    for(int i=0;i<count;i++) {
        uint64_t instance=ps->unloads[i];bool streamed=false;
        for(int j=1;j<=4096;j++)if(ps->stream_mounts[j]==instance) { z_scene_set_unload(ps->streams,(uint64_t)j);streamed=true;break; }
        if(!streamed)z_runtime_scene_unmount(rt,instance);
    }
}
static void scene_programs_sync(ZRuntime *rt) {
    struct ZScenePrograms *ps=rt->scene_programs;
    if(!ps&&!rt->scene->scene_script[0]&&!rt->scene->mount_count)return;
    ps=scene_programs_get(rt);
    if(ps->streams)z_scene_set_update(ps->streams,1);
    for(int i=0;i<64;i++)if(ps->programs[i].state) {
        const char *path=scene_program_path(rt->scene,ps->programs[i].instance);
        if(strcmp(path,ps->programs[i].state->graph))scene_program_end(rt,&ps->programs[i]);
    }
    for(int i=-1;i<rt->scene->mount_count;i++) {
        uint64_t instance=i<0?0:rt->scene->mounts[i].instance;
        const char *path=scene_program_path(rt->scene,instance);
        if(!path[0])continue;
        int slot=-1;bool found=false;
        for(int j=0;j<64;j++) {
            if(ps->programs[j].state&&ps->programs[j].instance==instance)found=true;
            if(!ps->programs[j].state&&slot<0)slot=j;
        }
        if(found||slot<0)continue;
        ZSceneProgram *p=&ps->programs[slot];p->instance=instance;p->state=z_alloc(sizeof(ZScript));
        snprintf(p->state->graph,sizeof p->state->graph,"%s",path);
        init_state(rt,p->state);p->state->initialized=true;
    }
}
static void scene_programs_begin(ZRuntime *rt) {
    if(rt->scene_programs)for(int i=0;i<64;i++) {
        ZSceneProgram *p=&rt->scene_programs->programs[i];
        if(p->state&&!p->state->started) { p->state->started=true;scene_program_event(rt,p,EV_START,0); }
    }
}
static void scene_programs_update(ZRuntime *rt) {
    if(rt->scene_programs)for(int i=0;i<64;i++)scene_program_event(rt,&rt->scene_programs->programs[i],EV_UPDATE,0);
}
static void scene_programs_timer(ZRuntime *rt,uint64_t instance,int id) {
    if(rt->scene_programs)for(int i=0;i<64;i++)if(rt->scene_programs->programs[i].instance==instance)
        scene_program_event(rt,&rt->scene_programs->programs[i],EV_TIMER,id);
}
static void scene_programs_spawn_scope(ZScene *world,ZEntity root,uint64_t instance) {
    ZEntityData *d=z_entity_get(world,root);if(!d)return;d->scene_instance=instance;
    for(ZEntity child=d->first_child;child;child=z_entity_get(world,child)->next_sibling)scene_programs_spawn_scope(world,child,instance);
}
void z_runtime_scene_will_change(ZRuntime *rt) {
    if(!rt)return;
    rt->scene_closing=true;
    struct ZScenePrograms *ps=rt->scene_programs;
    if(ps) {
        for(int i=0;i<64;i++)scene_program_end(rt,&ps->programs[i]);
        z_scene_set_destroy(ps->streams);ps->streams=NULL;
        z_free(ps);rt->scene_programs=NULL;
    }
}
static void scene_programs_dispose(ZRuntime *rt) {
    /* Hosts must use will_change before replacing the scene. Avoid dispatching
     * old end events against a new scene if an older host omitted that call. */
    struct ZScenePrograms *ps=rt->scene_programs;
    if(ps) { for(int i=0;i<64;i++) { z_free(ps->programs[i].state); ps->programs[i].state=NULL; } memset(ps->stream_mounts,0,sizeof ps->stream_mounts); z_scene_set_destroy(ps->streams);z_free(ps);rt->scene_programs=NULL; }
}
