/* Private renderer integration. All texture reads and writes use distinct targets.
 * Motion RGBA: current-minus-previous UV, expected previous linear depth, metallic.
 * History RGBA: linear HDR RGB, linear view depth (zero for sky). Linear depth
 * avoids the severe distant-depth precision loss of raw depth in RGBA16F. */
static bool post3d_enabled(const ZPost3D *p) { return p->aa==Z_AA_TAA||p->motion_blur||p->dof||p->ssr||p->fog; }
static void post3d_texture(GLuint *texture,int w,int h) {
    if(!*texture) glGenTextures(1,texture);
    glBindTexture(GL_TEXTURE_2D,*texture); glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,NULL);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
}
static float post3d_halton(unsigned i,unsigned base) { float f=1,r=0; while(i) {f/=base;r+=f*(i%base);i/=base;} return r; }
static bool post3d_prepare(Frame3D *f) {
    RenderSurface *s=f->surface; const ZPost3D *p=&f->pipeline.settings.post;
    bool geometry=p->ssr||p->aa==Z_AA_TAA||p->motion_blur; f->gbuffer=geometry;
    bool geometry_changed=s->gbuffer!=geometry; s->gbuffer=geometry;
    bool resized=s->width!=f->w||s->height!=f->h;
    if(geometry&&(resized||geometry_changed||!s->normal)) {
        post3d_texture(&s->normal,f->w,f->h); post3d_texture(&s->motion,f->w,f->h);
        s->history_valid=false;
    }
    if(resized) s->history_valid=false;
    s->width=f->w; s->height=f->h;
    glBindFramebuffer(GL_FRAMEBUFFER,s->hdr.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,geometry?s->normal:0,0);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT2,GL_TEXTURE_2D,geometry?s->motion:0,0);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) return false;
    int samples=0;
    if(p->aa==Z_AA_MSAA) { GLint maximum=0; glGetIntegerv(GL_MAX_SAMPLES,&maximum); GLint color_max=0,depth_max=0; glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES,&color_max); glGetIntegerv(GL_MAX_DEPTH_TEXTURE_SAMPLES,&depth_max); if(color_max<maximum) maximum=color_max; if(depth_max<maximum) maximum=depth_max; samples=p->msaa_samples?p->msaa_samples:4; while(samples>maximum&&samples>1) samples/=2; if(samples<2) samples=0; }
    if(samples&&(resized||s->ms_samples!=samples||geometry_changed||!s->ms_fbo)) {
        if(!s->ms_fbo) glGenFramebuffers(1,&s->ms_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER,s->ms_fbo);
        if(!s->ms_color[0]) glGenTextures(3,s->ms_color);
        for(int i=0;i<(geometry?3:1);i++) { glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,s->ms_color[i]); glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE,samples,GL_RGBA16F,f->w,f->h,GL_TRUE); glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0+i,GL_TEXTURE_2D_MULTISAMPLE,s->ms_color[i],0); }
        if(!geometry) { glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D_MULTISAMPLE,0,0); glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT2,GL_TEXTURE_2D_MULTISAMPLE,0,0); }
        if(!s->ms_depth) glGenTextures(1,&s->ms_depth);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,s->ms_depth); glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE,samples,GL_DEPTH_COMPONENT24,f->w,f->h,GL_TRUE);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D_MULTISAMPLE,s->ms_depth,0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) { Z_ERROR("MSAA framebuffer incomplete"); return false; }
    }
    s->ms_samples=samples;
    f->temporal_valid=s->history_valid&&f->v->history_id&&!f->v->reset_history;
    if(memcmp(&s->previous_settings,p,sizeof *p)||memcmp(&s->previous_projection,&f->v->proj,sizeof(ZMat4))||z_v3_len(z_v3_sub(f->v->eye,s->previous_eye))>10||f->v->time<s->previous_time||f->v->time-s->previous_time>.5f) f->temporal_valid=false;
    ZVec3 current_back=z_v3(f->v->view.m[2],f->v->view.m[6],f->v->view.m[10]),previous_back=z_v3(s->previous_view.m[2],s->previous_view.m[6],s->previous_view.m[10]);
    if(z_v3_dot(current_back,previous_back)<.75f) f->temporal_valid=false;
    f->original_projection=f->v->proj; f->view=*f->v;
    if(p->aa==Z_AA_TAA&&f->v->history_id) {
        if(!f->temporal_valid) s->temporal_frame=0;
        unsigned i=(s->temporal_frame++%8)+1;
        float x=(post3d_halton(i,2)-.5f)*2/f->w,y=(post3d_halton(i,3)-.5f)*2/f->h;
        /* General projection jitter works for perspective and orthographic views. */
        for(int c=0;c<4;c++) { f->view.proj.m[c*4]+=x*f->v->proj.m[c*4+3]; f->view.proj.m[c*4+1]+=y*f->v->proj.m[c*4+3]; }
    }
    f->v=&f->view;
    R3.stats.msaa_samples=samples; R3.stats.temporal_history_used=f->temporal_valid;
    if(post3d_enabled(p)||p->aa==Z_AA_FXAA) {
        if(!hdr_target(&s->effects,f->w,f->h,false)) return false;
    }
    if(p->aa==Z_AA_TAA&&!hdr_target(&s->history,f->w,f->h,false)) return false;

    if(strcmp(p->lut,R3.lut_path)) {
        snprintf(R3.lut_path,sizeof R3.lut_path,"%s",p->lut); z_color_lut_free(&R3.lut);
        glDeleteTextures(1,&R3.lut_texture); R3.lut_texture=0;
        if(p->lut[0]) {
            if(z_color_lut_load(&R3.lut,p->lut)) {
                glGenTextures(1,&R3.lut_texture); glBindTexture(GL_TEXTURE_3D,R3.lut_texture);
                glTexImage3D(GL_TEXTURE_3D,0,GL_RGB16F,R3.lut.size,R3.lut.size,R3.lut.size,0,GL_RGB,GL_FLOAT,R3.lut.rgb);
                glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
            } else Z_ERROR("Invalid color LUT '%s'; grading disabled",p->lut);
        }
    }
    return true;
}
static void post3d_resolve(void *ctx) {
    Frame3D *f=ctx; RenderSurface *s=f->surface;
    glBindFramebuffer(GL_READ_FRAMEBUFFER,s->ms_fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,s->hdr.fbo);
    for(int i=0;i<(f->gbuffer?3:1);i++) {
        glReadBuffer(GL_COLOR_ATTACHMENT0+i); glDrawBuffer(GL_COLOR_ATTACHMENT0+i);
        glBlitFramebuffer(0,0,f->w,f->h,0,0,f->w,f->h,GL_COLOR_BUFFER_BIT|(i==0?GL_DEPTH_BUFFER_BIT:0),GL_NEAREST);
    }
    glReadBuffer(GL_COLOR_ATTACHMENT0); glDrawBuffer(GL_COLOR_ATTACHMENT0);
}
static void post3d_bind_texture(GLuint program,const char *name,int unit,GLuint texture) {
    glUniform1i(U(program,name),unit); glActiveTexture(GL_TEXTURE0+unit); glBindTexture(GL_TEXTURE_2D,texture);
}
static void post3d_draw(Frame3D *f,int mode,GLuint source,ZRenderTarget *target) {
    const ZPost3D *p=&f->pipeline.settings.post; GLuint P=R3.effects_prog;
    glBindFramebuffer(GL_FRAMEBUFFER,target->fbo); glViewport(0,0,f->w,f->h);
    glDrawBuffer(GL_COLOR_ATTACHMENT0); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE);
    glUseProgram(P); glUniform1i(U(P,"uMode"),mode); glUniform2f(U(P,"uPixel"),1.0f/f->w,1.0f/f->h);
    post3d_bind_texture(P,"uSource",0,source); post3d_bind_texture(P,"uDepth",1,f->surface->hdr.depth);
    post3d_bind_texture(P,"uNormal",2,f->surface->normal); post3d_bind_texture(P,"uMotion",3,f->surface->motion); post3d_bind_texture(P,"uHistory",4,f->surface->history.color.id);
    set_mat(P,"uInvProjection",z_mat4_inverse(f->v->proj)); set_mat(P,"uProjection",f->v->proj);
    set_mat(P,"uView",f->v->view); set_mat(P,"uInvView",z_mat4_inverse(f->v->view));
    set_mat(P,"uPreviousVP",f->surface->previous_vp);
    glUniform1i(U(P,"uHistoryValid"),f->temporal_valid);
    glUniform4f(U(P,"uDOF"),p->focus_distance,p->focus_range,p->aperture,0);
    glUniform4f(U(P,"uSSR"),p->ssr_strength,p->ssr_distance,p->ssr_thickness,0);
    glUniform4f(U(P,"uTemporal"),p->taa_weight,p->shutter,p->max_blur_pixels,0);
    glUniform3f(U(P,"uEye"),f->v->eye.x,f->v->eye.y,f->v->eye.z);
    glUniform4f(U(P,"uFog"),p->fog_density,p->fog_height,p->fog_falloff,0);
    glUniform3fv(U(P,"uFogColor"),1,p->fog_color); glUniform1f(U(P,"uFogDistance"),p->fog_distance); glUniform1f(U(P,"uFogAnisotropy"),p->fog_anisotropy);
    glUniform3f(U(P,"uAmbient"),.15f+f->lights.ambient.x,.15f+f->lights.ambient.y,.15f+f->lights.ambient.z);
    glUniform3f(U(P,"uFogLightDirection"),0,1,0); glUniform3f(U(P,"uFogLightColor"),0,0,0); glUniform1i(U(P,"uFogShadowBase"),-1);
    glUniform1i(U(P,"uShadows"),5); glActiveTexture(GL_TEXTURE0+5); glBindTexture(GL_TEXTURE_2D_ARRAY,R3.shadow_array);
    for(int i=0;i<f->lights.count;i++) if(f->lights.pos[i][3]>1.5f) {
        glUniform3fv(U(P,"uFogLightDirection"),1,f->lights.pos[i]); glUniform3fv(U(P,"uFogLightColor"),1,f->lights.col[i]);
        if(f->lights.shadow_maps[i]==4) { glUniform1i(U(P,"uFogShadowBase"),f->lights.shadow_base[i]); glUniform4fv(U(P,"uFogSplits"),1,f->lights.splits[i]); glUniformMatrix4fv(U(P,"uFogShadowVP"),4,GL_FALSE,f->lights.matrices[f->lights.shadow_base[i]].m); } break;
    }
    glBindVertexArray(R3.vao); glDrawArrays(GL_TRIANGLES,0,3);
}
static void post3d_copy(Frame3D *f,GLuint source,GLuint destination) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,source); glReadBuffer(GL_COLOR_ATTACHMENT0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,destination); glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glBlitFramebuffer(0,0,f->w,f->h,0,0,f->w,f->h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
}
static void post3d_effect(Frame3D *f,int mode) {
    R3.stats.post_passes++;
    ZRenderTarget *target=&f->surface->effects;
    post3d_draw(f,mode,f->surface->hdr.color.id,target);
    if(mode==2) post3d_copy(f,target->fbo,f->surface->history.fbo);
    post3d_copy(f,target->fbo,f->surface->hdr.fbo);
}
static void post3d_ssr(void *f) { post3d_effect(f,0); }
static void post3d_fog(void *f) { post3d_effect(f,1); }
static void post3d_taa(void *f) { post3d_effect(f,2); }
static void post3d_motion_blur(void *f) { post3d_effect(f,3); }
static void post3d_dof(void *f) { post3d_effect(f,4); }
static void post3d_remember(Frame3D *f) {
    RenderSurface *s=f->surface; s->previous_vp=z_mat4_mul(f->v->proj,f->v->view);
    /* Store the unjittered projection for cut detection and depth linearization. */
    s->previous_projection=f->original_projection; s->previous_view=f->v->view;
    s->previous_eye=f->v->eye; s->previous_settings=f->pipeline.settings.post; s->previous_time=f->v->time;
    s->history_valid=f->v->history_id&&(f->pipeline.settings.post.aa==Z_AA_TAA||f->pipeline.settings.post.motion_blur);
    for(int i=0;i<s->previous_count;i++) z_free(s->previous_items[i].bones);
    s->previous_count=0;
    if(!s->history_valid) return;
    s->previous_items=z_realloc(s->previous_items,sizeof(PreviousItem)*(size_t)(f->n+1)); s->previous_count=f->n;
    for(int i=0;i<f->n;i++) {
        Item *item=&f->items[i]; PreviousItem *old=&s->previous_items[i];
        *old=(PreviousItem){item->e,item->mesh,item->model,NULL,item->nbones,item->instance};
        if(item->bones&&item->nbones) {old->bones=z_alloc(sizeof(ZMat4)*(size_t)item->nbones);memcpy(old->bones,item->bones,sizeof(ZMat4)*(size_t)item->nbones);}
    }
    qsort(s->previous_items,(size_t)s->previous_count,sizeof(PreviousItem),previous_order);
}

/* Extension passes work with resolved single-sample textures. Replicate their
 * edited color/depth to every sample before continuing multisample geometry. */
static void post3d_sync(Frame3D *f) {
    glBindFramebuffer(GL_FRAMEBUFFER,f->surface->ms_fbo); glDrawBuffer(GL_COLOR_ATTACHMENT0); glViewport(0,0,f->w,f->h);
    glUseProgram(R3.copy_prog); post3d_bind_texture(R3.copy_prog,"uSource",0,f->surface->hdr.color.id); post3d_bind_texture(R3.copy_prog,"uDepth",1,f->surface->hdr.depth);
    glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(GL_TRUE);
    glBindVertexArray(R3.vao); glDrawArrays(GL_TRIANGLES,0,3); glDepthFunc(GL_LEQUAL);
}
