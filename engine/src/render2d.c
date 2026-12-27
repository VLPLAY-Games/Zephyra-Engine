/* Sprite, tile and particle rendering and picking live in the optional 2D renderer. */
#include "zephyra/scene.h"
#include "zephyra/animation.h"
#include "zephyra/tilemap.h"
#include "zephyra/particles.h"

/* ---------------------------------------------------------------- rendering */

static const char *sprite_normal(const ZSprite *sp) {
    if(sp->advanced.skeleton[0]){const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);return sk?sk->normal_map:"";}
    if(sp->normal_map[0])return sp->normal_map;
    const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);return a?a->normal_map:"";
}
static const char *entity_sprite_normal(const ZEntityData *d){
    if(!d->sprite.normal_map[0]&&!d->sprite.advanced.skeleton[0]&&(d->mask&Z_COMP_ANIMATOR)) {
        const ZAnimClip *c=z_anim_clip_get(d->animator.clip);
        const ZSpriteAtlas *a=c?z_sprite_atlas_get(c->atlas):NULL;if(a&&a->normal_map[0])return a->normal_map;
    }
    return sprite_normal(&d->sprite);
}
ZVec2 z_sprite_size(const ZSprite *sp) {
    if(sp->advanced.skeleton[0]){ZRect bounds;const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);if(z_skeleton2d_bounds(sk,&sp->advanced,&bounds))return z_v2(bounds.w,bounds.h);return z_v2(1,1);}
    if (sp->size.x > 0 && sp->size.y > 0) return sp->size;
    float ppu = sp->pixels_per_unit > 0 ? sp->pixels_per_unit : 100.0f;
    const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);const ZAtlasRegion *r=z_sprite_atlas_region(a,sp->advanced.region);
    if(r)return z_v2(r->pixels.w/ppu,r->pixels.h/ppu);
    const ZTexture *t = z_texture_cache_get(sp->texture);
    return t ? z_v2((float)t->width / ppu, (float)t->height / ppu) : z_v2(1, 1);
}

/* What actually gets drawn: the sprite texture, or the current frame of the animator's clip. */
typedef struct SpriteView { const ZTexture *tex; ZRect uv; ZVec2 size; } SpriteView;

static SpriteView sprite_view(const ZEntityData *d) {
    const ZSprite *sp = &d->sprite;
    SpriteView v = {NULL, {0, 0, 1, 1}, {1, 1}};
    const ZAnimClip *clip = (d->mask & Z_COMP_ANIMATOR) ? z_anim_clip_get(d->animator.clip) : NULL;
    if (clip) {
        v.tex = z_texture_cache_get(z_anim_clip_texture(clip)[0] ? z_anim_clip_texture(clip) : sp->texture);
        v.uv = z_anim_cell_uv(clip, z_anim_sheet_cell_at(clip, d->animator.time));
    } else {
        const ZSpriteAtlas *a=z_sprite_atlas_get(sp->advanced.atlas);
        const ZAtlasRegion *r=z_sprite_atlas_region(a,sp->advanced.region);
        if(a&&r){v.tex=z_texture_cache_get(a->texture);v.uv=z_sprite_atlas_uv(a,r);
            if(v.tex&&(v.tex->width!=a->width||v.tex->height!=a->height))v.tex=NULL;
        }else v.tex = z_texture_cache_get(sp->texture);
    }
    if(sp->advanced.skeleton[0]){v.size=z_sprite_size(sp);return v;}
    float ppu = sp->pixels_per_unit > 0 ? sp->pixels_per_unit : 100.0f;
    if (sp->size.x > 0 && sp->size.y > 0) v.size = sp->size;
    else if (v.tex) v.size = z_v2((float)v.tex->width * v.uv.w / ppu, (float)v.tex->height * v.uv.h / ppu);
    return v;
}

ZVec2 z_entity_sprite_size(const ZScene *s, ZEntity e) {
    const ZEntityData *d = z_entity_get_const(s, e);
    return d ? sprite_view(d).size : z_v2(1, 1);
}

bool z_entity_sprite_bounds(const ZScene *s,ZEntity e,ZRect *bounds){
    const ZEntityData *d=z_entity_get_const(s,e);if(!d||!(d->mask&Z_COMP_SPRITE)||!bounds)return false;
    const ZSprite *sp=&d->sprite;const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
    if(sk&&z_skeleton2d_bounds(sk,&sp->advanced,bounds)){
        if(sp->flip_x)bounds->x=-bounds->x-bounds->w;
        if(sp->flip_y)bounds->y=-bounds->y-bounds->h;
        return true;
    }
    ZVec2 size=z_entity_sprite_size(s,e);*bounds=(ZRect){-size.x*.5f,-size.y*.5f,size.x,size.y};return true;
}

typedef enum DrawKind { DRAW_TILEMAP, DRAW_SPRITE, DRAW_PARTICLES } DrawKind;
typedef struct DrawItem { ZEntity e; int layer; int order; DrawKind kind; } DrawItem;

static int cmp_items(const void *a, const void *b) {
    const DrawItem *x = a, *y = b;
    if (x->layer != y->layer) return x->layer - y->layer;
    return x->order - y->order;
}

static DrawItem *gather(const ZScene *s, int *out_n, bool sprites_only) {
    DrawItem *items = z_alloc(sizeof(DrawItem) * (size_t)(s->count ? s->count * 3 : 1));
    int n = 0;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_SPRITE | Z_COMP_TILEMAP | Z_COMP_PARTICLES))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (d->mask & Z_COMP_TILEMAP) items[n++] = (DrawItem){e, d->tilemap.layer, i, DRAW_TILEMAP};
        if (d->mask & Z_COMP_SPRITE) items[n++] = (DrawItem){e, d->sprite.layer, i, DRAW_SPRITE};
        if ((d->mask & Z_COMP_PARTICLES) && !sprites_only) items[n++] = (DrawItem){e, d->particles.layer, i, DRAW_PARTICLES};
    }
    qsort(items, (size_t)n, sizeof *items, cmp_items);
    *out_n = n;
    return items;
}

void z_scene_render(const ZScene *s) { z_scene_render_pass(s, Z_PASS_ALL); }

bool z_scene_has_normal_maps(const ZScene *s) {
    for (int i = 0; i < s->count; i++)
        if (s->slots[i].alive && (s->slots[i].mask & Z_COMP_SPRITE) && entity_sprite_normal(&s->slots[i])[0] && !s->slots[i].sprite.unlit) return true;
    return false;
}

void z_scene_render_pass(const ZScene *s, int pass) {
    int n;
    DrawItem *items = gather(s, &n, false);
    ZRect view;
    bool cull = z_renderer_view_bounds(&view);
    for (int i = 0; i < n; i++) {
        const ZEntityData *d = z_entity_get_const(s, items[i].e);
        bool unlit = items[i].kind == DRAW_SPRITE ? d->sprite.unlit : items[i].kind == DRAW_PARTICLES ? d->particles.unlit : false;
        if ((pass == Z_PASS_LIT && unlit) || (pass == Z_PASS_UNLIT && !unlit)) continue;
        if (pass == Z_PASS_NORMALS && (items[i].kind != DRAW_SPRITE || unlit || !entity_sprite_normal(d)[0])) continue;
        if (items[i].kind == DRAW_TILEMAP) { z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1}); z_tilemap_render(s, items[i].e); continue; }
        if (items[i].kind == DRAW_PARTICLES) { z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1}); z_particles_render(s, items[i].e); continue; }
        const ZSprite *sp=&d->sprite;
        SpriteView v = sprite_view(d);
        ZMat4 model = z_entity_world_matrix(s, items[i].e);
        const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
        if(sk){
            ZRect bounds;if(z_skeleton2d_bounds(sk,&sp->advanced,&bounds)&&cull){
                ZVec2 center=z_v2(bounds.x+bounds.w*.5f,bounds.y+bounds.h*.5f);
                if(sp->flip_x)center.x=-center.x;
                if(sp->flip_y)center.y=-center.y;
                center=z_mat4_point(model,center);
                float r=.5f*(bounds.w*hypotf(model.m[0],model.m[1])+bounds.h*hypotf(model.m[4],model.m[5]));
                if(center.x+r<view.x||center.x-r>view.x+view.w||center.y+r<view.y||center.y-r>view.y+view.h)continue;
            }
            z_draw_set_sprite_effect(&sp->advanced.effect,(ZRect){0,0,1,1});
            z_draw_skeleton2d(sk,&sp->advanced,model,sp->color,pass==Z_PASS_NORMALS,sp->flip_x,sp->flip_y);
            continue;
        }
        if (cull) {   /* sum of transformed half-axis lengths also covers sheared parents */
            float r = 0.5f * (v.size.x * hypotf(model.m[0], model.m[1])+v.size.y * hypotf(model.m[4], model.m[5]));
            if (model.m[12] + r < view.x || model.m[12] - r > view.x + view.w || model.m[13] + r < view.y || model.m[13] - r > view.y + view.h) continue;
        }
        const ZTexture *albedo=v.tex;
        if(pass==Z_PASS_NORMALS){v.tex=z_texture_cache_get(entity_sprite_normal(d));if(!v.tex)continue;z_draw_set_sprite_normal_source(albedo);}
        z_draw_set_sprite_effect(&sp->advanced.effect,v.uv);
        ZSliceBorders borders=sp->advanced.slice;
        if(borders.left>0||borders.right>0||borders.top>0||borders.bottom>0)
            z_draw_nine_slice(v.tex,model,v.size,sp->color,v.uv,borders,sp->pixels_per_unit>0?sp->pixels_per_unit:100,sp->flip_x,sp->flip_y);
        else z_draw_sprite(v.tex,model,v.size,sp->color,v.uv,sp->flip_x,sp->flip_y);
        z_draw_set_sprite_normal_source(NULL);
    }
    z_draw_set_sprite_effect(NULL,(ZRect){0,0,1,1});
    z_free(items);
}

ZEntity z_scene_pick(const ZScene *s, ZVec2 p) {
    int n;
    DrawItem *items = gather(s, &n, true);
    ZEntity hit = Z_NULL_ENTITY;
    for (int i = n - 1; i >= 0 && !hit; i--) {
        if (items[i].kind == DRAW_TILEMAP) {   /* only painted cells are pickable */
            int cx, cy;
            const ZTilemap *t = &z_entity_get_const(s, items[i].e)->tilemap;
            if (z_tilemap_cell_at(s, items[i].e, p, &cx, &cy) && z_tilemap_get(t, cx, cy) >= 0) hit = items[i].e;
            continue;
        }
        ZVec2 local = z_mat4_point(z_mat4_inverse_affine(z_entity_world_matrix(s, items[i].e)), p);
        const ZSprite *sp=&z_entity_get_const(s,items[i].e)->sprite;
        const ZSkeleton2D *sk=z_skeleton2d_get(sp->advanced.skeleton);
        if(sk){if(sp->flip_x)local.x=-local.x;if(sp->flip_y)local.y=-local.y;if(z_skeleton2d_hit(sk,&sp->advanced,local))hit=items[i].e;continue;}
        ZVec2 half = z_v2_mul(z_entity_sprite_size(s, items[i].e), 0.5f);
        if (fabsf(local.x) <= half.x && fabsf(local.y) <= half.y) hit = items[i].e;
    }
    z_free(items);
    return hit;
}
