#include "zephyra/nav_poly.h"
#include "zephyra/mesh.h"
#include "zephyra/terrain.h"
#include "zephyra/model.h"
#include "Recast.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshBuilder.h"
#include "DetourNavMeshQuery.h"
#include "DetourCrowd.h"
#include <vector>
#include <memory>
#include <cmath>
#include <climits>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstddef>
struct alignas(std::max_align_t) NavAllocation {
    size_t bytes;
};
static std::atomic<size_t> nav_bytes{0};
static void *nav_alloc(size_t bytes, dtAllocHint) {
    if (bytes > SIZE_MAX - sizeof(NavAllocation))
        return nullptr;
    auto h = (NavAllocation *)std::malloc(sizeof(NavAllocation) + bytes);
    if (!h)
        return nullptr;
    h->bytes = bytes;
    nav_bytes.fetch_add(bytes, std::memory_order_relaxed);
    return h + 1;
}
static void nav_free(void *ptr) {
    if (!ptr)
        return;
    auto h = (NavAllocation *)ptr - 1;
    nav_bytes.fetch_sub(h->bytes, std::memory_order_relaxed);
    std::free(h);
}
size_t z_poly_nav_allocated_bytes(void) { return nav_bytes.load(std::memory_order_relaxed); }
static void nav_allocator_init() {
    static bool installed = false;
    if (!installed) {
        dtAllocSetCustom(nav_alloc, nav_free);
        installed = true;
    }
}
struct ZPolyNav {
    dtNavMesh *mesh;
    dtNavMeshQuery *query;
    ZNavBuild build{};
    ZVec3 bounds_min{}, bounds_max{};
    int columns=0, rows=0, rebuilt=0;
    bool scene_bake=false;
};
struct ZNavCrowd {
    dtCrowd *crowd;
    ZPolyNav *nav;
    std::vector<unsigned> links;
};
static const float *ptr(const ZVec3 &v) { return &v.x; }
static bool finite3(ZVec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
static bool filter_of(const ZNavFilter *f, dtQueryFilter &q) {
    q.setExcludeFlags(0x8000);
    if (!f)
        return true;
    q.setIncludeFlags(f->include);
    q.setExcludeFlags(f->exclude | 0x8000);
    for (int i = 0; i < 64; i++) {
        if (!std::isfinite(f->costs[i]) || f->costs[i] < 1)
            return false;
        q.setAreaCost(i, f->costs[i]);
    }
    return true;
}
ZNavBuild z_poly_nav_defaults(void) { return {0.2f, 0.1f, 0.3f, 1.8f, 0.4f, 45, 64}; }
ZNavFilter z_poly_nav_filter(void) {
    ZNavFilter f = {};
    f.include = 0x7fff;
    f.exclude = 0x8000;
    for (float &c : f.costs)
        c = 1;
    return f;
}
void z_poly_nav_free(ZPolyNav *n) {
    if (n) {
        dtFreeNavMeshQuery(n->query);
        dtFreeNavMesh(n->mesh);
        delete n;
    }
}
static ZPolyNav *create_nav() {
    nav_allocator_init();
    auto n = new ZPolyNav{dtAllocNavMesh(), dtAllocNavMeshQuery()};
    if (!n->mesh || !n->query) {
        z_poly_nav_free(n);
        return nullptr;
    }
    return n;
}
static ZPolyNav *build_nav(const ZVec3 *v, int nv, const int *tri, int nt, const unsigned char *areas,
                           const ZNavLink *links, int nl, ZNavBuild p, const ZPolyNav *previous, const ZVec3 *dirty_min, const ZVec3 *dirty_max) {
    if (!v || !tri || nv < 3 || nt < 1 || nv > 4000000 || nt > 4000000 || nl < 0 || nl > 65535 || (nl && !links))
        return nullptr;
    if (!std::isfinite(p.cell) || p.cell < 0.02f || p.cell > 100 || !std::isfinite(p.cell_height) ||
        p.cell_height < 0.01f || p.cell_height > 100 || !std::isfinite(p.radius) || p.radius < 0 || p.radius > 100 ||
        !std::isfinite(p.height) || p.height <= 0 || p.height > 100 || !std::isfinite(p.climb) || p.climb < 0 ||
        p.climb > 100 || !std::isfinite(p.slope) || p.slope < 0 || p.slope >= 90)
        return nullptr;
    for (int i = 0; i < nv; i++)
        if (!finite3(v[i]))
            return nullptr;
    for (int i = 0; i < nt * 3; i++)
        if (tri[i] < 0 || tri[i] >= nv)
            return nullptr;
    for (int i = 0; i < nt; i++)
        if (areas && areas[i] > 63)
            return nullptr;
    for (int i = 0; i < nl; i++) {
        if (!links[i].id || !links[i].flags || (links[i].flags & 0x8000) || links[i].area > 63 ||
            !finite3(links[i].start) || !finite3(links[i].end) || !std::isfinite(links[i].radius) ||
            links[i].radius <= 0)
            return nullptr;
        for (int j = 0; j < i; j++)
            if (links[i].id == links[j].id)
                return nullptr;
    }
    if(previous && (!previous->columns || !dirty_min || !dirty_max || !finite3(*dirty_min) || !finite3(*dirty_max) ||
        dirty_min->x>dirty_max->x || dirty_min->y>dirty_max->y || dirty_min->z>dirty_max->z ||
        previous->build.cell!=p.cell || previous->build.cell_height!=p.cell_height || previous->build.radius!=p.radius ||
        previous->build.height!=p.height || previous->build.climb!=p.climb || previous->build.slope!=p.slope || previous->build.tile_cells!=p.tile_cells))return nullptr;
    rcContext ctx;
    rcConfig c = {};
    c.cs = p.cell;
    c.ch = p.cell_height;
    c.walkableSlopeAngle = p.slope;
    c.walkableHeight = (int)ceilf(p.height / c.ch);
    c.walkableClimb = (int)floorf(p.climb / c.ch);
    c.walkableRadius = (int)ceilf(p.radius / c.cs);
    c.maxEdgeLen = (int)(12 / c.cs);
    c.maxSimplificationError = 1.3f;
    c.minRegionArea = 8;
    c.mergeRegionArea = 64;
    c.maxVertsPerPoly = 6;
    c.detailSampleDist = 6 * c.cs;
    c.detailSampleMaxError = c.ch;
    c.tileSize = p.tile_cells ? p.tile_cells : 64;
    if (c.tileSize < 16 || c.tileSize > 256)
        return nullptr;
    if (c.walkableRadius > 256)
        return nullptr;
    c.borderSize = c.walkableRadius + 3;
    c.width = c.height = c.tileSize + c.borderSize * 2;
    float bmin[3], bmax[3];
    rcCalcBounds(ptr(v[0]), nv, bmin, bmax);
    if(previous){
        // The tile grid and vertical range are immutable for regional bakes.
        for(int i=0;i<3;i++)if(bmin[i]<ptr(previous->bounds_min)[i]-.001f || bmax[i]>ptr(previous->bounds_max)[i]+.001f)return nullptr;
        memcpy(bmin,ptr(previous->bounds_min),12);memcpy(bmax,ptr(previous->bounds_max),12);
    }
    if ((double)bmax[1] - bmin[1] > 8190.0 * c.ch)
        return nullptr;
    double gw = ceil((bmax[0] - bmin[0]) / c.cs), gh = ceil((bmax[2] - bmin[2]) / c.cs);
    if (gw <= 0 || gh <= 0 || gw > 100000 || gh > 100000)
        return nullptr;
    int tw = ((int)gw + c.tileSize - 1) / c.tileSize, th = ((int)gh + c.tileSize - 1) / c.tileSize;
    if ((long long)tw * th > 4096)
        return nullptr;
    auto n = create_nav();
    if (!n)
        return nullptr;
    dtNavMeshParams np = {};
    memcpy(np.orig, bmin, 12);
    np.tileWidth = np.tileHeight = c.tileSize * c.cs;
    int tiles = 1;
    while (tiles < tw * th)
        tiles *= 2;
    np.maxTiles = tiles;
    int tile_bits = 0;
    for (int t = tiles; t > 1; t >>= 1)
        tile_bits++;
    np.maxPolys = 1 << std::min(14, 22 - tile_bits);
    if (dtStatusFailed(n->mesh->init(&np))) {
        z_poly_nav_free(n);
        return nullptr;
    }
    n->build=p;n->bounds_min={bmin[0],bmin[1],bmin[2]};n->bounds_max={bmax[0],bmax[1],bmax[2]};n->columns=tw;n->rows=th;
    std::vector<float> lv((size_t)nl * 6), lr(nl);
    std::vector<unsigned short> lf(nl);
    std::vector<unsigned char> la(nl), ld(nl);
    std::vector<unsigned> li(nl);
    for (int i = 0; i < nl; i++) {
        memcpy(&lv[i * 6], ptr(links[i].start), 12);
        memcpy(&lv[i * 6 + 3], ptr(links[i].end), 12);
        lr[i] = links[i].radius;
        lf[i] = links[i].flags;
        la[i] = links[i].area;
        ld[i] = links[i].bidirectional ? DT_OFFMESH_CON_BIDIR : 0;
        li[i] = links[i].id;
    }
    bool ok = true;
    for (int ty = 0; ty < th && ok; ty++)
        for (int tx = 0; tx < tw && ok; tx++) {
            memcpy(c.bmin, bmin, 12);
            memcpy(c.bmax, bmax, 12);
            c.bmin[0] = bmin[0] + tx * np.tileWidth - c.borderSize * c.cs;
            c.bmin[2] = bmin[2] + ty * np.tileHeight - c.borderSize * c.cs;
            c.bmax[0] = bmin[0] + (tx + 1) * np.tileWidth + c.borderSize * c.cs;
            c.bmax[2] = bmin[2] + (ty + 1) * np.tileHeight + c.borderSize * c.cs;
            c.bmin[1] -= c.ch;
            c.bmax[1] += p.height;
            if(previous && (c.bmax[0]<dirty_min->x || c.bmin[0]>dirty_max->x || c.bmax[2]<dirty_min->z || c.bmin[2]>dirty_max->z)){
                auto *old=previous->mesh->getTileAt(tx,ty,0);
                if(old&&old->header){auto *copy=(unsigned char*)dtAlloc(old->dataSize,DT_ALLOC_PERM);if(!copy){ok=false;break;}
                    memcpy(copy,old->data,old->dataSize);
                    if(dtStatusFailed(n->mesh->addTile(copy,old->dataSize,DT_TILE_FREE_DATA,0,nullptr))){dtFree(copy);ok=false;break;}}
                continue;
            }
            n->rebuilt++;
            std::unique_ptr<rcHeightfield, decltype(&rcFreeHeightField)> hf(rcAllocHeightfield(), rcFreeHeightField);
            std::unique_ptr<rcCompactHeightfield, decltype(&rcFreeCompactHeightfield)> ch(rcAllocCompactHeightfield(),
                                                                                          rcFreeCompactHeightfield);
            std::unique_ptr<rcContourSet, decltype(&rcFreeContourSet)> contours(rcAllocContourSet(), rcFreeContourSet);
            std::unique_ptr<rcPolyMesh, decltype(&rcFreePolyMesh)> pm(rcAllocPolyMesh(), rcFreePolyMesh);
            std::unique_ptr<rcPolyMeshDetail, decltype(&rcFreePolyMeshDetail)> dm(rcAllocPolyMeshDetail(),
                                                                                  rcFreePolyMeshDetail);
            std::vector<unsigned char> walk(nt, 0);
            rcMarkWalkableTriangles(&ctx, c.walkableSlopeAngle, ptr(v[0]), nv, tri, nt, walk.data());
            for (int i = 0; i < nt; i++)
                if (walk[i])
                    walk[i] = areas ? areas[i] : 1;
            ok = hf && ch && contours && pm && dm &&
                 rcCreateHeightfield(&ctx, *hf, c.width, c.height, c.bmin, c.bmax, c.cs, c.ch) &&
                 rcRasterizeTriangles(&ctx, ptr(v[0]), nv, tri, walk.data(), nt, *hf, c.walkableClimb);
            if (!ok)
                break;
            rcFilterLowHangingWalkableObstacles(&ctx, c.walkableClimb, *hf);
            rcFilterLedgeSpans(&ctx, c.walkableHeight, c.walkableClimb, *hf);
            rcFilterWalkableLowHeightSpans(&ctx, c.walkableHeight, *hf);
            ok = rcBuildCompactHeightfield(&ctx, c.walkableHeight, c.walkableClimb, *hf, *ch) &&
                 rcErodeWalkableArea(&ctx, c.walkableRadius, *ch) && rcBuildDistanceField(&ctx, *ch) &&
                 rcBuildRegions(&ctx, *ch, c.borderSize, c.minRegionArea, c.mergeRegionArea) &&
                 rcBuildContours(&ctx, *ch, c.maxSimplificationError, c.maxEdgeLen, *contours) &&
                 rcBuildPolyMesh(&ctx, *contours, c.maxVertsPerPoly, *pm);
            if (!ok)
                break;
            if (!pm->npolys)
                continue;
            ok = rcBuildPolyMeshDetail(&ctx, *pm, *ch, c.detailSampleDist, c.detailSampleMaxError, *dm);
            if (!ok)
                break;
            for (int i = 0; i < pm->npolys; i++)
                pm->flags[i] = 1;
            dtNavMeshCreateParams d = {};
            d.verts = pm->verts;
            d.vertCount = pm->nverts;
            d.polys = pm->polys;
            d.polyAreas = pm->areas;
            d.polyFlags = pm->flags;
            d.polyCount = pm->npolys;
            d.nvp = pm->nvp;
            d.detailMeshes = dm->meshes;
            d.detailVerts = dm->verts;
            d.detailVertsCount = dm->nverts;
            d.detailTris = dm->tris;
            d.detailTriCount = dm->ntris;
            d.walkableHeight = p.height;
            d.walkableRadius = p.radius;
            d.walkableClimb = p.climb;
            d.offMeshConVerts = lv.data();
            d.offMeshConRad = lr.data();
            d.offMeshConFlags = lf.data();
            d.offMeshConAreas = la.data();
            d.offMeshConDir = ld.data();
            d.offMeshConUserID = li.data();
            d.offMeshConCount = nl;
            memcpy(d.bmin, pm->bmin, 12);
            memcpy(d.bmax, pm->bmax, 12);
            d.cs = c.cs;
            d.ch = c.ch;
            d.tileX = tx;
            d.tileY = ty;
            d.buildBvTree = true;
            unsigned char *data = nullptr;
            int size = 0;
            ok = dtCreateNavMeshData(&d, &data, &size);
            if (ok && dtStatusFailed(n->mesh->addTile(data, size, DT_TILE_FREE_DATA, 0, nullptr))) {
                dtFree(data);
                ok = false;
            }
        }
    if (!ok || !z_poly_nav_tiles(n) || dtStatusFailed(n->query->init(n->mesh, 8192))) {
        z_poly_nav_free(n);
        return nullptr;
    }
    return n;
}
ZPolyNav *z_poly_nav_build(const ZVec3 *v,int nv,const int *tri,int nt,const unsigned char *areas,const ZNavLink *links,int nl,ZNavBuild p) {
    return build_nav(v,nv,tri,nt,areas,links,nl,p,nullptr,nullptr,nullptr);
}
static ZPolyNav *build_scene(const ZScene *s,ZNavBuild p,const ZPolyNav *previous,const ZVec3 *lo,const ZVec3 *hi) {
    if (!s)
        return nullptr;
    std::vector<ZVec3> verts;
    std::vector<int> tri;
    auto append = [&](const ZMesh *m, ZMat4 w) {
        if (!m || m->skin_weights)
            return;
        int base = (int)verts.size();
        for (int k = 0; k < m->vertex_count; k++) {
            const auto &v = m->verts[k];
            verts.push_back(z_mat4_point3(w, z_v3(v.pos[0], v.pos[1], v.pos[2])));
        }
        ZVec3 x = z_mat4_dir3(w, z_v3(1, 0, 0)), y = z_mat4_dir3(w, z_v3(0, 1, 0)), z = z_mat4_dir3(w, z_v3(0, 0, 1));
        bool mirror = z_v3_dot(z_v3_cross(x, y), z) < 0;
        for (int k = 0; k + 2 < m->index_count; k += 3) {
            tri.push_back(base + (int)m->indices[k]);
            tri.push_back(base + (int)m->indices[k + (mirror ? 2 : 1)]);
            tri.push_back(base + (int)m->indices[k + (mirror ? 1 : 2)]);
        }
    };
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN)) || (d->mask & Z_COMP_AI))
            continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e))
            continue;
        if ((d->mask & Z_COMP_BODY3D) && d->body3d.type != Z_BODY_STATIC)
            continue;
        ZMat4 w = z_entity_world_matrix(s, e);
        if (d->mask & Z_COMP_TERRAIN) {
            ZMesh *mesh = z_terrain_build_mesh(&d->terrain);
            append(mesh, w);
            z_mesh_free(mesh);
        }
        if (!(d->mask & Z_COMP_MESH))
            continue;
        if (z_model_is_path(d->mesh.mesh)) {
            ZModel *m = z_model_load_cpu(d->mesh.mesh);
            if (!m)
                continue;
            std::vector<ZMat4> pose(m->node_count);
            z_model_pose(m, -1, 0, false, pose.data());
            for (int j = 0; j < m->part_count; j++) {
                const auto &part = m->parts[j];
                if (part.skin < 0 && part.node >= 0 && part.node < m->node_count)
                    append(part.mesh, z_mat4_mul(w, pose[part.node]));
            }
            z_model_free(m);
        } else
            append(z_mesh_get(d->mesh.mesh), w);
    }
    return build_nav(verts.data(), (int)verts.size(), tri.data(), (int)tri.size() / 3, nullptr, nullptr, 0, p, previous,lo,hi);
}
ZPolyNav *z_poly_nav_build_scene(const ZScene *s,ZNavBuild p){auto *n=build_scene(s,p,nullptr,nullptr,nullptr);if(n)n->scene_bake=true;return n;}
ZPolyNav *z_poly_nav_rebuild_region(const ZPolyNav *previous,const ZScene *s,ZVec3 lo,ZVec3 hi){
    if(!previous||!previous->columns||!previous->scene_bake)return nullptr;
    // Regional scene baking cannot preserve caller-authored off-mesh links/area masks.
    for(int i=0;i<previous->mesh->getMaxTiles();i++){auto *t=((const dtNavMesh*)previous->mesh)->getTile(i);if(t->header&&t->header->offMeshConCount)return nullptr;}
    auto *n=build_scene(s,previous->build,previous,&lo,&hi);if(n)n->scene_bake=true;return n;
}
int z_poly_nav_rebuilt_tiles(const ZPolyNav *n){return n?n->rebuilt:0;}
static bool nearest(ZPolyNav *n, ZVec3 p, ZVec3 ext, const dtQueryFilter &f, dtPolyRef &r, ZVec3 &out) {
    r = 0;
    if (!n || !finite3(p) || !finite3(ext) || ext.x <= 0 || ext.y <= 0 || ext.z <= 0)
        return false;
    return dtStatusSucceed(n->query->findNearestPoly(ptr(p), ptr(ext), &f, &r, &out.x)) && r;
}
bool z_poly_nav_nearest(ZPolyNav *n, ZVec3 p, ZVec3 e, const ZNavFilter *f, ZVec3 *out) {
    dtQueryFilter q;
    dtPolyRef r;
    return out && filter_of(f, q) && nearest(n, p, e, q, r, *out);
}
int z_poly_nav_path(ZPolyNav *n, ZVec3 a, ZVec3 b, ZVec3 ext, const ZNavFilter *f, ZNavPoint *out, int cap) {
    if (!out || cap < 2 || cap > 4096)
        return 0;
    dtQueryFilter q;
    dtPolyRef ar, br;
    ZVec3 ap, bp;
    if (!filter_of(f, q) || !nearest(n, a, ext, q, ar, ap) || !nearest(n, b, ext, q, br, bp))
        return 0;
    dtPolyRef corridor[2048];
    int count = 0;
    dtStatus st = n->query->findPath(ar, br, ptr(ap), ptr(bp), &q, corridor, &count, 2048);
    if (dtStatusFailed(st) || dtStatusDetail(st, DT_BUFFER_TOO_SMALL) || dtStatusDetail(st, DT_OUT_OF_NODES) ||
        !count || corridor[count - 1] != br)
        return 0;
    std::vector<float> points((size_t)cap * 3);
    std::vector<unsigned char> flags(cap);
    std::vector<dtPolyRef> refs(cap);
    int num = 0;
    st = n->query->findStraightPath(ptr(ap), ptr(bp), corridor, count, points.data(), flags.data(), refs.data(), &num,
                                    cap);
    if (dtStatusFailed(st) || dtStatusDetail(st, DT_BUFFER_TOO_SMALL))
        return 0;
    for (int i = 0; i < num; i++) {
        out[i] = {{points[i * 3], points[i * 3 + 1], points[i * 3 + 2]}, 0, (flags[i] & DT_STRAIGHTPATH_END) != 0};
        if (flags[i] & DT_STRAIGHTPATH_OFFMESH_CONNECTION) {
            const dtOffMeshConnection *c = n->mesh->getOffMeshConnectionByRef(refs[i]);
            if (c)
                out[i].link = c->userId;
        }
    }
    return num;
}
bool z_poly_nav_link_enabled(ZPolyNav *n, unsigned id, bool enabled) {
    if (!n || !id)
        return false;
    bool found = false;
    for (int t = 0; t < n->mesh->getMaxTiles(); t++) {
        const dtMeshTile *tile = ((const dtNavMesh *)n->mesh)->getTile(t);
        if (!tile || !tile->header)
            continue;
        for (int i = 0; i < tile->header->offMeshConCount; i++)
            if (tile->offMeshCons[i].userId == id) {
                dtPolyRef r = n->mesh->getPolyRefBase(tile) | tile->offMeshCons[i].poly;
                unsigned short flags = 0;
                n->mesh->getPolyFlags(r, &flags);
                n->mesh->setPolyFlags(r, enabled ? (flags & 0x7fff) : (flags | 0x8000));
                found = true;
            }
    }
    return found;
}
int z_poly_nav_tiles(const ZPolyNav *n) {
    if (!n)
        return 0;
    int count = 0;
    for (int i = 0; i < n->mesh->getMaxTiles(); i++)
        if (((const dtNavMesh *)n->mesh)->getTile(i)->header)
            count++;
    return count;
}
size_t z_poly_nav_bytes(const ZPolyNav *n) {
    if (!n)
        return 0;
    size_t bytes = 0;
    for (int i = 0; i < n->mesh->getMaxTiles(); i++)
        bytes += ((const dtNavMesh *)n->mesh)->getTile(i)->dataSize;
    return bytes;
}
struct DiskHeader {
    unsigned magic, version, endian, ref_size;
    dtNavMeshParams params;
    unsigned tiles;
};
bool z_poly_nav_save(const ZPolyNav *n, const char *path) {
    if (!n || !path)
        return false;
    DiskHeader h = {0x56414e5a, 1, 0x01020304, sizeof(dtPolyRef), *n->mesh->getParams(), (unsigned)z_poly_nav_tiles(n)};
    std::vector<unsigned char> bytes(sizeof h);
    memcpy(bytes.data(), &h, sizeof h);
    for (int i = 0; i < n->mesh->getMaxTiles(); i++) {
        const auto t = ((const dtNavMesh *)n->mesh)->getTile(i);
        if (!t->header)
            continue;
        unsigned len = t->dataSize;
        size_t off = bytes.size();
        bytes.resize(off + 4 + len);
        memcpy(bytes.data() + off, &len, 4);
        memcpy(bytes.data() + off + 4, t->data, len);
    }
    return z_write_file(path, bytes.data(), bytes.size());
}
ZPolyNav *z_poly_nav_load(const char *path) {
    size_t size = 0;
    auto data = (unsigned char *)z_read_file(path, &size);
    if (!data)
        return nullptr;
    if (size < sizeof(DiskHeader) || size > 256 * 1024 * 1024) {
        z_free(data);
        return nullptr;
    }
    DiskHeader h;
    memcpy(&h, data, sizeof h);
    if (h.magic != 0x56414e5a || h.version != 1 || h.endian != 0x01020304 || h.ref_size != sizeof(dtPolyRef) ||
        h.tiles < 1 || h.tiles > 4096 || h.params.maxTiles < 1 || h.params.maxTiles > 4096 || h.params.maxPolys < 1 ||
        h.params.maxPolys > 16384 || h.tiles > (unsigned)h.params.maxTiles ||
        !finite3({h.params.orig[0], h.params.orig[1], h.params.orig[2]}) || !std::isfinite(h.params.tileWidth) ||
        h.params.tileWidth <= 0 || !std::isfinite(h.params.tileHeight) || h.params.tileHeight <= 0) {
        z_free(data);
        return nullptr;
    }
    auto n = create_nav();
    bool ok = n && dtStatusSucceed(n->mesh->init(&h.params));
    size_t off = sizeof h;
    for (unsigned i = 0; i < h.tiles && ok; i++) {
        unsigned len = 0;
        if (off + 4 > size) {
            ok = false;
            break;
        }
        memcpy(&len, data + off, 4);
        off += 4;
        if (len < sizeof(dtMeshHeader) || len > size - off) {
            ok = false;
            break;
        }
        // Validate all layout sizes before Detour interprets its binary structures.
        dtMeshHeader mh;
        memcpy(&mh, data + off, sizeof mh);
        auto align4 = [](size_t x) { return (x + 3) & ~size_t(3); };
        int counts[] = {mh.vertCount,       mh.polyCount,      mh.maxLinkCount, mh.detailMeshCount,
                        mh.detailVertCount, mh.detailTriCount, mh.bvNodeCount,  mh.offMeshConCount};
        size_t sizes[] = {sizeof(float) * 3, sizeof(dtPoly),
                          sizeof(dtLink),    sizeof(dtPolyDetail),
                          sizeof(float) * 3, 4,
                          sizeof(dtBVNode),  sizeof(dtOffMeshConnection)};
        size_t need = align4(sizeof mh);
        for (int k = 0; k < 8; k++) {
            if (counts[k] < 0 || counts[k] > 1000000) {
                ok = false;
                break;
            }
            need += align4((size_t)counts[k] * sizes[k]);
        }
        if (!ok || need != len || mh.magic != DT_NAVMESH_MAGIC || mh.version != DT_NAVMESH_VERSION ||
            mh.polyCount > h.params.maxPolys) {
            ok = false;
            break;
        }
        auto tile = (unsigned char *)dtAlloc(len, DT_ALLOC_PERM);
        if (!tile) {
            ok = false;
            break;
        }
        memcpy(tile, data + off, len);
        off += len;
        if (dtStatusFailed(n->mesh->addTile(tile, (int)len, DT_TILE_FREE_DATA, 0, nullptr))) {
            dtFree(tile);
            ok = false;
        }
    }
    z_free(data);
    if (!ok || off != size || dtStatusFailed(n->query->init(n->mesh, 8192))) {
        z_poly_nav_free(n);
        return nullptr;
    }
    return n;
}
ZNavCrowd *z_nav_crowd_create(ZPolyNav *n, int cap, float r) {
    if (!n || cap < 1 || cap > 4096 || !std::isfinite(r) || r <= 0)
        return nullptr;
    auto c = new ZNavCrowd{dtAllocCrowd(), n, std::vector<unsigned>((size_t)cap)};
    if (!c->crowd || !c->crowd->init(cap, r, n->mesh)) {
        z_nav_crowd_free(c);
        return nullptr;
    }
    c->crowd->getEditableFilter(0)->setExcludeFlags(0x8000);
    return c;
}
void z_nav_crowd_free(ZNavCrowd *c) {
    if (c) {
        dtFreeCrowd(c->crowd);
        delete c;
    }
}
int z_nav_crowd_add(ZNavCrowd *c, ZVec3 p, ZCrowdParams a) {
    if (!c || !finite3(p) || !std::isfinite(a.radius) || a.radius <= 0 || !std::isfinite(a.height) || a.height <= 0 ||
        !std::isfinite(a.speed) || a.speed < 0 || !std::isfinite(a.acceleration) || a.acceleration <= 0 ||
        !std::isfinite(a.separation) || a.separation < 0)
        return -1;
    dtCrowdAgentParams d = {};
    d.radius = a.radius;
    d.height = a.height;
    d.maxSpeed = a.speed;
    d.maxAcceleration = a.acceleration;
    d.collisionQueryRange = a.radius * 12;
    d.pathOptimizationRange = a.radius * 30;
    d.separationWeight = a.separation;
    d.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION |
                    DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
    return c->crowd->addAgent(ptr(p), &d);
}
static bool valid(const ZNavCrowd *c, int a) {
    return c && a >= 0 && a < c->crowd->getAgentCount() && c->crowd->getAgent(a)->active;
}
void z_nav_crowd_remove(ZNavCrowd *c, int a) {
    if (valid(c, a))
        c->crowd->removeAgent(a);
}
bool z_nav_crowd_target(ZNavCrowd *c, int a, ZVec3 p) {
    if (!valid(c, a))
        return false;
    dtPolyRef r;
    ZVec3 q;
    dtQueryFilter f = *c->crowd->getFilter(0);
    return nearest(c->nav, p, {2, 4, 2}, f, r, q) && c->crowd->requestMoveTarget(a, r, ptr(q));
}
bool z_nav_crowd_filter(ZNavCrowd *c, const ZNavFilter *f) {
    return c && filter_of(f, *c->crowd->getEditableFilter(0));
}
void z_nav_crowd_stop(ZNavCrowd *c, int a) {
    if (valid(c, a))
        c->crowd->resetMoveTarget(a);
}
void z_nav_crowd_update(ZNavCrowd *c, float dt) {
    if (!c || !std::isfinite(dt) || dt <= 0 || dt > 1)
        return;
    while (dt > 0) {
        float step = std::min(dt, 1.0f / 30);
        for (int i = 0; i < c->crowd->getAgentCount(); i++) {
            const auto ag = c->crowd->getAgent(i);
            if (!ag->active || ag->state == DT_CROWDAGENT_STATE_OFFMESH)
                continue;
            c->links[i] = 0;
            for (int k = 0; k < ag->ncorners; k++)
                if (ag->cornerFlags[k] & DT_STRAIGHTPATH_OFFMESH_CONNECTION) {
                    const auto link = c->nav->mesh->getOffMeshConnectionByRef(ag->cornerPolys[k]);
                    if (link)
                        c->links[i] = link->userId;
                }
        }
        c->crowd->update(step, nullptr);
        dt -= step;
    }
}
bool z_nav_crowd_agent(const ZNavCrowd *c, int a, ZCrowdAgent *out) {
    if (!valid(c, a) || !out)
        return false;
    const auto d = c->crowd->getAgent(a);
    *out = {{d->npos[0], d->npos[1], d->npos[2]},
            {d->vel[0], d->vel[1], d->vel[2]},
            true,
            d->state == DT_CROWDAGENT_STATE_OFFMESH,
            0};
    if (out->traversing_link)
        out->link = c->links[a];
    return true;
}

bool z_nav_crowd_sync(ZNavCrowd *c, int a, ZVec3 p) {
    if (!valid(c, a) || !finite3(p))
        return false;
    auto ag = c->crowd->getEditableAgent(a);
    if (!ag->corridor.movePosition(ptr(p), c->nav->query, c->crowd->getFilter(0)))
        return false;
    memcpy(ag->npos, ag->corridor.getPos(), 12);
    return true;
}
