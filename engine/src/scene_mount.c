#include "zephyra/scene.h"
#include <stdio.h>
static void capture(ZScene *world,const ZScene *source,ZEntity from,ZEntity to,ZSceneMount *mount) {
    const ZEntityData *a=z_entity_get_const(source,from);
    ZEntityData *b=z_entity_get(world,to);
    if(!a||!b)return;
    b->scene_instance=mount->instance;
    b->script.initialized=b->script.started=false;
    b->audio.started=false;
    mount->references[mount->count++]=(ZSceneEntityReference){a->persistent_id,to};
    ZEntity ac=a->first_child,bc=b->first_child;
    while(ac&&bc) {
        ZEntity an=z_entity_get_const(source,ac)->next_sibling,bn=z_entity_get_const(world,bc)->next_sibling;
        capture(world,source,ac,bc,mount);ac=an;bc=bn;
    }
}
uint64_t z_scene_mount(ZScene *world,const ZScene *source) {
    if(!world||!source||world==source||source->mount_count||world->mount_count>=63||world->next_instance==UINT64_MAX)return 0;
    ZSceneMount mount={0};mount.instance=++world->next_instance;
    snprintf(mount.graph,sizeof mount.graph,"%s",source->scene_script);
    mount.references=z_alloc(sizeof(ZSceneEntityReference)*(size_t)(source->count?source->count:1));
    for(ZEntity e=source->root_first;e;e=z_entity_get_const(source,e)->next_sibling) {
        ZEntity copy=z_entity_copy_tree(world,source,e,0);
        capture(world,source,e,copy,&mount);
    }
    world->mounts=z_realloc(world->mounts,sizeof(ZSceneMount)*(size_t)(world->mount_count+1));
    world->mounts[world->mount_count++]=mount;
    return mount.instance;
}
bool z_scene_unmount(ZScene *world,uint64_t instance) {
    if(!world||!instance)return false;
    int slot=-1;
    for(int i=0;i<world->mount_count;i++)if(world->mounts[i].instance==instance)slot=i;
    if(slot<0)return false;
    /* Objects from another layer survive temporary parenting to this layer. */
    for(int i=0;i<world->count;i++) {
        ZEntityData *d=&world->slots[i];
        const ZEntityData *parent=z_entity_get_const(world,d->parent);
        if(d->alive&&d->scene_instance!=instance&&parent&&parent->scene_instance==instance)
            z_entity_set_parent(world,z_entity_handle(d,i),0,0,true);
    }
    for(int i=0;i<world->count;i++)if(world->slots[i].alive&&world->slots[i].scene_instance==instance)
        z_entity_destroy(world,z_entity_handle(&world->slots[i],i));
    z_free(world->mounts[slot].references);
    memmove(&world->mounts[slot],&world->mounts[slot+1],sizeof(ZSceneMount)*(size_t)(world->mount_count-slot-1));
    --world->mount_count;
    return true;
}
ZEntity z_scene_resolve_object(const ZScene *world,uint64_t instance,uint64_t id) {
    if(!world||!id)return 0;
    if(!instance) {
        ZEntity e=z_scene_find_id(world,id);
        const ZEntityData *d=z_entity_get_const(world,e);
        return d&&!d->scene_instance?e:0;
    }
    for(int i=0;i<world->mount_count;i++)if(world->mounts[i].instance==instance)
        for(int j=0;j<world->mounts[i].count;j++)if(world->mounts[i].references[j].source_id==id) {
            ZEntity e=world->mounts[i].references[j].entity;
            return z_entity_valid(world,e)?e:0;
        }
    return 0;
}
