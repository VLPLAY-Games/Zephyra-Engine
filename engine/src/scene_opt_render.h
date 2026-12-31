/* Private, included after Frame3D and material helpers. Shadows keep their own
 * light frusta and never inherit camera occlusion / distance visibility. */
static void select_detail(Frame3D *f) {
    R3.stats.scene_items=f->n;
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i];const ZSceneOptimization *o=&it->d->mesh.optimization;
        if(it->instance)R3.stats.vegetation_items++;
        if(!(it->d->mask&Z_COMP_MESH)||it->bones||z_model_is_path(it->d->mesh.mesh))continue;
        if(o->impostor[0]&&isfinite(o->impostor_distance)&&o->impostor_distance>0&&it->dist>=o->impostor_distance) {
            ZVec3 lo,hi;z_bounds_transform(it->model,it->mesh->bounds_min,it->mesh->bounds_max,0,&lo,&hi);
            float sx=z_v3_len(z_v3(it->model.m[0],it->model.m[1],it->model.m[2]));
            float sy=z_v3_len(z_v3(it->model.m[4],it->model.m[5],it->model.m[6]));
            float width=isfinite(o->impostor_width)&&o->impostor_width>0?o->impostor_width*sx:fmaxf(hi.x-lo.x,hi.z-lo.z);
            float height=isfinite(o->impostor_height)&&o->impostor_height>0?o->impostor_height*sy:hi.y-lo.y;
            width=fmaxf(width,.001f);height=fmaxf(height,.001f);
            ZVec3 centre=z_v3((lo.x+hi.x)*.5f,lo.y+height*.5f,(lo.z+hi.z)*.5f);
            ZVec3 to=z_v3_sub(f->v->eye,centre);float yaw=atan2f(to.x,to.z)*Z_RAD2DEG;
            it->model=z_mat4_trs3(centre,z_v3(0,yaw,0),z_v3(width,height,1));
            it->mesh=R3.impostor_quad;it->tex=it->ntex=NULL;it->mr.material[0]=it->mr.normal_map[0]=it->mr.lightmap[0]=0;
            snprintf(it->mr.texture,256,"%s",o->impostor);it->mr.color=Z_COLOR_WHITE;it->mr.emissive=(ZColor){0};it->mr.metallic=0;it->mr.roughness=1;it->mr.unlit=true;it->mr.double_sided=true;it->mr.cast_shadow=false;it->mr.static_batch=false;it->mr.uv_scale=z_v2(1,1);
            it->impostor=true;R3.stats.impostors++;
        } else {
            ZSceneOptimization imported;
            const ZSceneOptimization *lods=o;
            if(!o->lod_mesh[0][0]&&!o->lod_mesh[1][0]&&!o->lod_mesh[2][0]&&z_asset_lods(it->d->mesh.mesh,&imported))lods=&imported;
            int level=z_scene_lod(lods,it->dist);
            if(level>=0) {const ZMesh *mesh=z_mesh_get(lods->lod_mesh[level]);if(mesh){it->mesh=mesh;it->mr.lightmap[0]=0;R3.stats.lod_items++;}}
        }
    }
}
static void prepare_visibility(Frame3D *f) {
    ZFrustum frustum=z_frustum_from_matrix(z_mat4_mul(f->v->proj,f->v->view));
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i];const ZSceneOptimization *o=&it->d->mesh.optimization;
        ShaderGPU *shader=it->material?it->material->shader:NULL;
        float padding=it->material?it->material->asset.bounds_padding:0;
        it->conservative_bounds=!it->bones&&!(shader&&shader->source.deforms_vertices&&padding<=0);
        z_bounds_transform(it->model,it->mesh->bounds_min,it->mesh->bounds_max,padding,&it->bounds_min,&it->bounds_max);
        it->visible=true;
        if(isfinite(o->max_distance)&&o->max_distance>0&&it->dist>o->max_distance){it->visible=false;R3.stats.distance_culled++;}
        else if(!o->disable_frustum&&it->conservative_bounds&&!z_frustum_aabb(&frustum,it->bounds_min,it->bounds_max)){it->visible=false;R3.stats.frustum_culled++;}
    }
}
static const ZTexture *item_texture(const Item *it,const char *path,Frame3D *f) {
    if(!it->mr.optimization.stream_textures)return get_tex(path);
    /* Approximate projected world diameter. Highest demand in a view wins. */
    ZVec3 size=z_v3_sub(it->mesh->bounds_max,it->mesh->bounds_min);
    float scale=0;for(int c=0;c<3;c++)scale=fmaxf(scale,z_v3_len(z_v3(it->model.m[c*4],it->model.m[c*4+1],it->model.m[c*4+2])));
    float diameter=z_v3_len(size)*scale;
    float pixels=fabsf(f->v->proj.m[5])*f->h*diameter;
    if(fabsf(f->v->proj.m[15])<.5f)pixels/=fmaxf(it->dist,.01f);
    int request=isfinite(pixels)?(int)fminf(2048,fmaxf(128,pixels)):2048;
    return z_texture_stream_request(path,request);
}
static void issue_occlusion(Frame3D *f) {
    if(!f->pipeline.settings.depth_prepass||f->v->wireframe||!R3.occlusion_program)return;
    for(int i=0;i<f->pipeline.pass_count;i++) {
        const ZRenderPipelinePass *p=&f->pipeline.passes[i];
        if(p->stage>=Z_RENDER_AFTER_DEPTH&&p->stage<=Z_RENDER_BEFORE_OPAQUE&&(p->writes&Z_RENDER_DEPTH))return;
    }
    const ZMesh *cube=z_mesh_get("primitive:cube");int used=0;
    ZMat4 vp=z_mat4_mul(f->v->proj,f->v->view);
    glDepthMask(GL_FALSE);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);glDisable(GL_CULL_FACE);glDepthFunc(GL_LEQUAL);
    glUseProgram(R3.occlusion_program);set_mat(R3.occlusion_program,"uVP",vp);
    for(int i=0;i<f->n&&used<4096;i++) {
        Item *it=&f->items[i];if(!it->visible||it->transparent||!it->conservative_bounds||!it->d->mesh.optimization.occlusion)continue;
        ZVec3 lo=z_v3_sub(it->bounds_min,z_v3(.002f,.002f,.002f)),hi=z_v3_add(it->bounds_max,z_v3(.002f,.002f,.002f));
        /* Near-plane intersections and inside-camera cases cannot safely query
         * a clipped closed proxy. Render them conservatively. */
        bool crosses=false;
        for(int c=0;c<8;c++){
            ZVec3 p=z_v3((c&1)?hi.x:lo.x,(c&2)?hi.y:lo.y,(c&4)?hi.z:lo.z);
            float z=vp.m[2]*p.x+vp.m[6]*p.y+vp.m[10]*p.z+vp.m[14];
            float w=vp.m[3]*p.x+vp.m[7]*p.y+vp.m[11]*p.z+vp.m[15];if(z<=-w||w<=0)crosses=true;
        }
        if(crosses)continue;
        RenderSurface *surface=f->surface;
        if(used==surface->occlusion_capacity){int count=surface->occlusion_capacity?surface->occlusion_capacity*2:32;
            surface->occlusion_queries=z_realloc(surface->occlusion_queries,(size_t)count*sizeof(GLuint));
            glGenQueries(count-surface->occlusion_capacity,surface->occlusion_queries+surface->occlusion_capacity);surface->occlusion_capacity=count;}
        it->query=surface->occlusion_queries[used++];
        ZVec3 centre=z_v3_mul(z_v3_add(lo,hi),.5f),size=z_v3_sub(hi,lo);
        set_mat(R3.occlusion_program,"uModel",z_mat4_trs3(centre,z_v3(0,0,0),size));
        glBeginQuery(GL_ANY_SAMPLES_PASSED,it->query);z_mesh_draw(cube);glEndQuery(GL_ANY_SAMPLES_PASSED);
    }
    R3.stats.occlusion_queries=used;if(used)glFlush();
    glDepthMask(GL_TRUE);
}
