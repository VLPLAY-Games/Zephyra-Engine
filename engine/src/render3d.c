#include "zephyra/assets.h"
#include "zephyra/animation3d.h"
#include "zephyra/render3d.h"
#include "zephyra/render_graph.h"
#include "zephyra/forward_plus.h"
#include "zephyra/lighting3d.h"
#include "zephyra/material.h"
#include "zephyra/texture_stream.h"
#include "material_shader.h"
#include "lighting3d_shader.h"
#include "post3d_shader.h"

#include <stdio.h>

#include "zephyra/gl.h"
#include "zephyra/mesh.h"
#include "zephyra/terrain.h"
#include "zephyra/model.h"
#include "zephyra/particles.h"

#define MAX_LIGHTS Z_FORWARD_MAX_LIGHTS
#define IBL_SIZE 128
#define IBL_LEVELS 8


/* ------------------------------------------------------------------ shaders */

#define SKIN_IN "layout(location=4) in vec4 aJoints; layout(location=5) in vec4 aWeights; uniform int uSkinned; uniform mat4 uBones[64];\n"
#define SKIN_POS "  vec4 lp = vec4(aPos, 1.0); vec3 ln = aNormal; vec3 lt = aTan.xyz;\n" \
                 "  if (uSkinned == 1) { mat4 sk = aWeights.x * uBones[int(aJoints.x)] + aWeights.y * uBones[int(aJoints.y)] + aWeights.z * uBones[int(aJoints.z)] + aWeights.w * uBones[int(aJoints.w)];\n" \
                 "    lp = sk * lp; ln = mat3(sk) * ln; lt = mat3(sk) * lt; }\n"
static const char *VS_MESH =
    "#version 330 core\n#define ZM_VERTEX_STAGE 1\n"
    "invariant gl_Position;\n"
    "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNormal; layout(location=2) in vec2 aUV; layout(location=3) in vec4 aTan; layout(location=6) in vec2 aLightUV;\n"
    SKIN_IN
    "uniform mat4 uPreviousModel,uPreviousVP; out vec4 vPreviousClip,vCurrentClip; uniform mat4 uModel; uniform mat4 uVP; uniform vec4 uColor; uniform int uInstanced;\n"
    "layout(location=7) in mat4 aInstanceModel; layout(location=11) in vec4 aInstanceColor;\n"
    ZM_DECL
    "uniform float uZMCurrentTime,uZMPreviousTime; uniform int uMotionEnabled; uniform sampler2D uPreviousBones;\n"
    "float zmVertexTime;\n#define uZMTime zmVertexTime\n"
    ZM_DEFAULT_HOOKS
    "mat4 previousBone(int i){return mat4(texelFetch(uPreviousBones,ivec2(0,i),0),texelFetch(uPreviousBones,ivec2(1,i),0),texelFetch(uPreviousBones,ivec2(2,i),0),texelFetch(uPreviousBones,ivec2(3,i),0));}\n"
    "out vec3 vPos; out vec3 vN; out vec2 vUV; out vec3 vT; out float vS; out vec2 vLightUV; out vec4 vColor; out vec3 vLocalPosition;\n"
    "void main(){\n" SKIN_POS "  zmVertexTime=uZMCurrentTime; zMaterialVertex(lp.xyz,ln,aUV); mat4 model = uInstanced == 1 ? aInstanceModel : uModel;\n"
    "  vec4 w = model * lp; vLocalPosition=lp.xyz; vPos = w.xyz; mat3 nm = transpose(inverse(mat3(model))); vColor=uInstanced == 1 ? aInstanceColor : uColor;\n"
    "  vN = normalize(nm * ln); vT = normalize(mat3(model) * lt); vS = aTan.w * sign(determinant(mat3(model))); vUV = aUV; vLightUV = aLightUV; gl_Position = uVP * w; vCurrentClip=gl_Position; vPreviousClip=gl_Position;\n"
    "if(uMotionEnabled==1){ vec4 old=vec4(aPos,1);vec3 oldNormal=aNormal; if(uSkinned==1){mat4 sk=aWeights.x*previousBone(int(aJoints.x))+aWeights.y*previousBone(int(aJoints.y))+aWeights.z*previousBone(int(aJoints.z))+aWeights.w*previousBone(int(aJoints.w));old=sk*old;oldNormal=mat3(sk)*oldNormal;} zmVertexTime=uZMPreviousTime;zMaterialVertex(old.xyz,oldNormal,aUV); vPreviousClip=uPreviousVP*(uInstanced==1?model:uPreviousModel)*old;} }\n";

static const char *FS_MESH =
    "#version 330 core\n#define ZM_FRAGMENT_STAGE 1\n"
    "in vec3 vPos; in vec3 vN; in vec2 vUV; in vec3 vT; in float vS; in vec2 vLightUV; in vec4 vColor; in vec3 vLocalPosition; in vec4 vPreviousClip,vCurrentClip; layout(location=0) out vec4 oCol; layout(location=1) out vec4 oNormal; layout(location=2) out vec4 oMotion;\n"
    "uniform mat4 uPreviousInvProjection;\n"
    "uniform vec4 uColor; uniform vec3 uEmissive; uniform float uMetal; uniform float uRough; uniform vec2 uUVScale;\n"
    "uniform sampler2D uTex; uniform int uHasTex; uniform sampler2D uNormalTex; uniform int uHasNormal; uniform int uUnlit; uniform int uMeshTriangles;\n"
    "uniform vec3 uEye; uniform vec3 uAmbient; uniform vec3 uSky;\n"
    "uniform sampler2D uLights; uniform usampler2D uTiles; uniform int uTileColumns;\n"
    "uint tileWord(int i){ return texelFetch(uTiles, ivec2(i % 1024, i / 1024), 0).r; }\n"
    "uniform int uReceive;\n"
    LIGHTING3D_GLSL
    ZM_DECL ZM_DEFAULT_HOOKS
    "const float PI = 3.14159265;\n"
    "void main(){\n"
    "  vec4 tex = uHasTex == 1 ? texture(uTex, vUV * uUVScale) : vec4(1.0);\n"
    "  vec3 N = zmNormalize(vN); if (!gl_FrontFacing) N = -N;\n"
    "  vec3 T=zmNormalize(vT-N*dot(N,vT)), B=cross(N,T)*vS; mat3 tbn=mat3(T,B,N);\n"
    "  if (uHasNormal == 1) N=zmNormalize(tbn*(texture(uNormalTex,vUV*uUVScale).xyz*2.0-1.0));\n"
    "  ZMInput inputData; inputData.position=vPos; inputData.localPosition=vLocalPosition; inputData.normal=N; inputData.view=zmNormalize(uEye-vPos); inputData.uv=vUV*uUVScale; inputData.tangentToWorld=tbn;\n"
    "  ZMSurface surface; surface.color=vColor*vec4(pow(max(tex.rgb,vec3(0)),vec3(2.2)),tex.a); surface.emission=uEmissive; surface.metallic=uMetal; surface.roughness=uRough; surface.normal=N; surface.alphaClip=uZMAlphaCutoff;\n"
    "  zMaterialSurface(inputData,surface); if(surface.alphaClip>=0.0 && surface.color.a<surface.alphaClip) discard;\n"
    "#ifdef ZM_DEPTH_PASS\n  oCol=vec4(0); return;\n#endif\n"
    "  oNormal=vec4(zmNormalize(surface.normal)*.5+.5,clamp(surface.roughness,0.04,1.0));\n"
    "  vec2 current=vCurrentClip.xy/max(vCurrentClip.w,1e-5)*.5+.5,previous=vPreviousClip.xy/max(vPreviousClip.w,1e-5)*.5+.5; vec4 previousPosition=uPreviousInvProjection*vPreviousClip; oMotion=vec4(current-previous,-previousPosition.z/max(previousPosition.w,1e-5),clamp(surface.metallic,0.0,1.0));\n"
    "  if (uUnlit == 2) { oCol=vec4(oNormal.xyz,surface.color.a); return; }\n"
    "  if (uUnlit == 3) { vec3 heat=uMeshTriangles<1000?vec3(.03,.8,.3):(uMeshTriangles<10000?vec3(1,.55,.02):vec3(1,.04,.02)); oCol=vec4(heat,surface.color.a);return; }\n"
    "  if (uUnlit == 1) { oCol = vec4(surface.color.rgb + surface.emission,surface.color.a); return; }\n"
    "  vec3 albedo=max(surface.color.rgb,vec3(0)); float alpha=clamp(surface.color.a,0.0,1.0),metallic=clamp(surface.metallic,0.0,1.0); N=zmNormalize(surface.normal);\n"
    "  vec3 V = normalize(uEye - vPos); float rough = clamp(surface.roughness, 0.04, 1.0); float a = rough * rough; float a2 = a * a;\n"
    "  vec3 F0 = mix(vec3(0.04), albedo, metallic); float NV = max(dot(N, V), 1e-4); vec3 Lo = vec3(0.0);\n"
    "  ivec2 tile = ivec2(gl_FragCoord.xy) / 32; int header = (tile.y * uTileColumns + tile.x) * 2;\n"
    "  int offset = int(tileWord(header)), count = int(tileWord(header + 1));\n"
    "  for (int entry = 0; entry < count; entry++) { int i = int(tileWord(offset + entry));\n"
    "    vec4 lpos = texelFetch(uLights, ivec2(0, i), 0), ldir = texelFetch(uLights, ivec2(1, i), 0);\n"
    "    vec4 lcol = texelFetch(uLights, ivec2(2, i), 0), lspot = texelFetch(uLights, ivec2(3, i), 0);\n"
    "    vec3 L; float att = 1.0; float type = lpos.w;\n"
    "    if (type > 1.5) L = normalize(lpos.xyz);\n"
    "    else { vec3 d = lpos.xyz - vPos; float dist = length(d); L = d / max(dist, 1e-4); float r = lcol.w;\n"
    "      float f = clamp(1.0 - pow(dist / max(r, 1e-3), 4.0), 0.0, 1.0); att = f * f / (dist * dist + 1.0);\n"
    "      if (type > 0.5) att *= smoothstep(ldir.w, lspot.x, dot(-L, ldir.xyz)); }\n"
    "    float NL = max(dot(N, L), 0.0); if (NL <= 0.0 || att <= 0.0) continue;\n"
    "    float sh = 1.0; if (uReceive == 1) { sh = lightShadow(i, vPos, NL); }\n"
    "    vec3 H = normalize(V + L); float NH = max(dot(N, H), 0.0), VH = max(dot(V, H), 0.0);\n"
    "    float d = NH * NH * (a2 - 1.0) + 1.0; float D = a2 / (PI * d * d);\n"
    "    float k = (rough + 1.0) * (rough + 1.0) / 8.0; float G = (NL / (NL * (1.0 - k) + k)) * (NV / (NV * (1.0 - k) + k));\n"
    "    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VH, 5.0);\n"
    "    vec3 spec = D * G * F / max(4.0 * NV * NL, 1e-4); vec3 kd = (1.0 - F) * (1.0 - metallic);\n"
    "    Lo += (kd * albedo / PI + spec) * lcol.rgb * att * NL * sh; }\n"
    "  float hemi = 0.65 + 0.35 * (N.y * 0.5 + 0.5);\n"
    "  vec3 irradiance = uHasLightmap == 1 ? texture(uLightmap, vLightUV).rgb : diffuseEnvironment(N, vPos);\n"
    "  vec3 R = environmentDirection(reflect(-V, N));\n"
    "  vec2 brdf = texture(uBRDF, vec2(NV, rough)).rg;\n"
    "  vec3 specularEnvironment = textureLod(uEnvironment, R, rough * uEnvironmentLOD).rgb * uEnvironmentIntensity * (F0 * brdf.x + brdf.y);\n"
    "  vec3 Fa = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NV, 5.0);\n"
    "  vec3 ambient = (1.0 - Fa) * (1.0 - metallic) * albedo * irradiance / PI + specularEnvironment;\n"
    "  if (uHasLightmap == 0) ambient += uAmbient * hemi * albedo * (1.0 - metallic);\n"
    "  if (uUseAO == 1) ambient *= texture(uAO, gl_FragCoord.xy / uRenderSize).r;\n"
    "  vec3 c = Lo + ambient + surface.emission;\n"
    "  oCol = vec4(c, alpha); }\n";

static const char *VS_BILL =
    "#version 330 core\nlayout(location=0) in vec3 aPos; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aCol;\n"
    "uniform mat4 uVP; out vec2 vUV; out vec4 vCol;\nvoid main(){ vUV = aUV; vCol = aCol; gl_Position = uVP * vec4(aPos, 1.0); }\n";
static const char *FS_BILL =
    "#version 330 core\nin vec2 vUV; in vec4 vCol; uniform sampler2D uTex; uniform int uHasTex; out vec4 oCol;\n"
    "void main(){ float soft = 1.0 - smoothstep(0.35, 0.5, length(vUV - 0.5)); vec4 t = uHasTex == 1 ? texture(uTex, vUV) : vec4(1.0, 1.0, 1.0, soft);\n"
    "  oCol = t * vCol; if (oCol.a < 0.003) discard; }\n";

static const char *VS_SKY =
    "#version 330 core\nout vec2 vP;\n"
    "void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); vP = p * 2.0 - 1.0; gl_Position = vec4(vP, 1.0, 1.0); }\n";
static const char *FS_SKY =
    "#version 330 core\nin vec2 vP; out vec4 oCol; uniform mat4 uInvVP; uniform vec3 uEye;\n"
    "uniform sampler2D uEnvironmentSky; uniform float uIntensity, uRotation;\n"
    "void main(){ vec4 f = uInvVP * vec4(vP,1,1); vec3 d = normalize(f.xyz/f.w-uEye); float a=-uRotation;\n"
    "d=vec3(cos(a)*d.x+sin(a)*d.z,d.y,-sin(a)*d.x+cos(a)*d.z); vec2 uv=vec2(atan(d.z,d.x)/6.2831853+0.5,acos(clamp(d.y,-1.0,1.0))/3.14159265); oCol=vec4(texture(uEnvironmentSky,uv).rgb*uIntensity,1); }\n";

static const char *FS_POST =
    "#version 330 core\nin vec2 vP; out vec4 oCol; uniform sampler2D uHDR; uniform sampler2D uBloom; uniform float uBloomK; uniform float uExposure; uniform int uToneMapping; uniform sampler3D uLUT; uniform float uLUTSize,uLUTStrength; uniform vec3 uLUTMin,uLUTMax;\n"
    "void main(){ vec2 uv = vP * 0.5 + 0.5; vec3 c = max(texture(uHDR, uv).rgb + texture(uBloom, uv).rgb * uBloomK, vec3(0.0)) * uExposure;\n"
    "if(uToneMapping==0) c = (c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14); else if(uToneMapping==1) c=c/(vec3(1)+c); c=pow(clamp(c,0.0,1.0),vec3(1.0/2.2)); if(uLUTStrength>0.0){vec3 q=clamp((c-uLUTMin)/(uLUTMax-uLUTMin),0.0,1.0); q=q*((uLUTSize-1.0)/uLUTSize)+.5/uLUTSize;c=mix(c,texture(uLUT,q).rgb,uLUTStrength);} oCol=vec4(c,1); }\n";
static const char *FS_BLOOM =
    "#version 330 core\nin vec2 vP; out vec4 oCol; uniform sampler2D uHDR; uniform vec2 uStep; uniform float uThreshold;\n"
    "vec3 sampleAt(vec2 uv){ vec3 c = texture(uHDR, uv).rgb; float b = max(c.r, max(c.g,c.b)); return uThreshold < 0.0 ? c : c * max(b - uThreshold, 0.0) / max(b, 0.0001); }\n"
    "void main(){ vec2 uv = vP * 0.5 + 0.5; vec3 c = sampleAt(uv) * 0.227027;\n"
    "c += (sampleAt(uv + uStep * 1.384615) + sampleAt(uv - uStep * 1.384615)) * 0.316216;\n"
    "c += (sampleAt(uv + uStep * 3.230769) + sampleAt(uv - uStep * 3.230769)) * 0.070270; oCol = vec4(c,1); }\n";

static char *shader_depth_source(const char *fragment) {
    const char *newline = strchr(fragment, '\n'); if (!newline) return NULL;
    size_t prefix = (size_t)(newline - fragment + 1), size = strlen(fragment) + 32;
    char *result = z_alloc(size); memcpy(result, fragment, prefix);
    snprintf(result + prefix, size - prefix, "#define ZM_DEPTH_PASS 1\n%s", newline + 1); return result;
}
static char *shader_with_hooks(const char *source, const char *hooks) {
    const char *begin = strstr(source, "/*ZM_BEGIN*/"), *end = strstr(source, "/*ZM_END*/");
    if (!begin || !end || end < begin) return NULL;
    end += strlen("/*ZM_END*/"); size_t prefix=(size_t)(begin-source), size=prefix+strlen(hooks)+strlen(end)+3;
    char *result=z_alloc(size); memcpy(result,source,prefix); snprintf(result+prefix,size-prefix,"%s\n%s",hooks,end); return result;
}

static char shader_log[Z_MATERIAL_ERROR];
static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log); snprintf(shader_log,sizeof shader_log,"%s",log); Z_ERROR("3D shader: %s", log); glDeleteShader(s); return 0; }
    return s;
}

static GLuint program(const char *vs, const char *fs) {
    shader_log[0]=0;
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs), p = glCreateProgram();
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); glDeleteProgram(p); return 0; }
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]; glGetProgramInfoLog(p, sizeof log, NULL, log); snprintf(shader_log,sizeof shader_log,"%s",log); Z_ERROR("3D program: %s", log); glDeleteProgram(p); return 0; }
    return p;
}

#define MAX_RENDER_SURFACES 8
typedef struct PreviousItem { ZEntity entity; const ZMesh *mesh; ZMat4 model; ZMat4 *bones; int nbones; int instance; } PreviousItem;
typedef struct RenderSurface {
    ZRenderTarget hdr, bloom[2], ao[2],scratch;
    ZRenderTarget effects,history;
    GLuint normal,motion,ms_fbo,ms_color[3],ms_depth;
    int ms_samples,width,height; bool gbuffer;
    uint64_t history_id; const ZScene *owner; GLint output;
    ZMat4 previous_vp,previous_projection,previous_view; ZVec3 previous_eye;
    ZPost3D previous_settings;
    bool history_valid; unsigned temporal_frame;
    float previous_time;
    PreviousItem *previous_items; int previous_count;
    unsigned long last_use;
    GLuint *occlusion_queries;int occlusion_capacity;
} RenderSurface;

typedef struct EnvironmentGPU { char path[256]; ZColor sky; ZEnvironment3D cpu; GLuint cube, panorama; bool used; unsigned long stamp; } EnvironmentGPU;
typedef struct LightmapGPU { char path[256]; const ZMesh *source; ZLightmap3D cpu; GLuint texture; bool used; unsigned long stamp, frame_used; } LightmapGPU;

typedef struct ShaderGPU {
    bool used,attempted; ZMaterialShader kind; char path[256]; uint64_t attempted_hash; unsigned long checked_frame;
    ZMaterialSource source; GLuint color,depth; char error[Z_MATERIAL_ERROR];
} ShaderGPU;
typedef struct MaterialGPU {
    bool used,valid,attempted; char path[256]; ZMaterial asset; ShaderGPU *shader,*requested_shader;
    uint64_t attempted_hash; unsigned long checked_frame; char error[Z_MATERIAL_ERROR];
} MaterialGPU;
typedef struct StaticBatch { uint64_t hash; ZMesh *mesh; unsigned long frame; } StaticBatch;

static struct {
    bool ready;
    ZMesh *impostor_quad;
    GLuint occlusion_program;
    char pipeline_error[256];
    GLuint mesh, depth, sky, vao, bill, bill_vao, bill_vbo;
    GLuint shadow_array, shadow_fbo, ssao, ao_blur, brdf, probes;
    int shadow_resolution, shadow_capacity;
    EnvironmentGPU environments[4];
    LightmapGPU lightmaps[64];
    RenderSurface surfaces[MAX_RENDER_SURFACES];
    unsigned long frame, render_frame;
    bool light_uploaded;
    int tile_texture_height;
    GLuint previous_bones,copy_prog,effects_prog,fxaa_prog,lut_texture; ZColorLUT lut; char lut_path[256];
    GLuint post, bloom_prog, light_data, tile_data;
    ZForwardTiles tiles;
    ZRender3DStats stats;
    MaterialGPU materials[128]; ShaderGPU shaders[64]; StaticBatch batches[16]; ZTexture white;
    struct { char path[256]; ZTexture tex; } *tex;
    int tex_count, tex_cap;
} R3;

#define U(prog, name) glGetUniformLocation(prog, name)

static void ensure(void) {
    if (R3.ready) return;
    R3.occlusion_program=program("#version 330 core\nlayout(location=0) in vec3 p;uniform mat4 uVP,uModel;void main(){gl_Position=uVP*uModel*vec4(p,1);}","#version 330 core\nvoid main(){}");
    const float positions[]={-.5f,-.5f,0,.5f,-.5f,0,.5f,.5f,0,-.5f,.5f,0};
    const float uv[]={0,1,1,1,1,0,0,0};const uint32_t indices[]={0,1,2,0,2,3};
    R3.impostor_quad=z_mesh_create(positions,NULL,uv,4,indices,6);
    R3.post = program(VS_SKY, FS_POST);
    glGenTextures(1,&R3.previous_bones); glBindTexture(GL_TEXTURE_2D,R3.previous_bones);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,4,64,0,GL_RGBA,GL_FLOAT,NULL); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    R3.copy_prog=program(VS_SKY,FS_POST_COPY);
    R3.effects_prog=program(VS_SKY,FS_EFFECTS); R3.fxaa_prog=program(VS_SKY,FS_FXAA);
    R3.bloom_prog = program(VS_SKY, FS_BLOOM);
    glGenTextures(1, &R3.light_data); glGenTextures(1, &R3.tile_data);
    R3.mesh = program(VS_MESH, FS_MESH);
    char *depth_source=shader_depth_source(FS_MESH);
    R3.depth = program(VS_MESH, depth_source); z_free(depth_source);
    R3.sky = program(VS_SKY, FS_SKY);
    R3.ssao = program(VS_SKY, FS_SSAO); R3.ao_blur = program(VS_SKY, FS_AO_BLUR);
    glGenTextures(1, &R3.probes);
    R3.bill = program(VS_BILL, FS_BILL);
    glGenVertexArrays(1, &R3.bill_vao);
    glGenBuffers(1, &R3.bill_vbo);
    glBindVertexArray(R3.bill_vao);
    glBindBuffer(GL_ARRAY_BUFFER, R3.bill_vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)(sizeof(float) * 3));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 9, (const void *)(sizeof(float) * 5));
    glBindVertexArray(0);
    glGenVertexArrays(1, &R3.vao);
    unsigned char white[4]={255,255,255,255}; R3.white=z_texture_create(white,1,1,true);
    R3.ready = true;
}

static const ZTexture *get_tex(const char *path) {
    if (!path[0]) return NULL;
    for (int i = 0; i < R3.tex_count; i++) if (!strcmp(R3.tex[i].path, path)) return R3.tex[i].tex.id ? &R3.tex[i].tex : NULL;
    if (R3.tex_count == R3.tex_cap) { R3.tex_cap = R3.tex_cap ? R3.tex_cap * 2 : 32; R3.tex = z_realloc(R3.tex, sizeof *R3.tex * (size_t)R3.tex_cap); }
    int w, h;
    unsigned char *px = z_image_load_rgba(path, &w, &h);
    memset(&R3.tex[R3.tex_count], 0, sizeof R3.tex[0]);
    snprintf(R3.tex[R3.tex_count].path, 256, "%s", path);
    if (px) {
        R3.tex[R3.tex_count].tex = z_texture_create_ex(px, w, h, (ZTextureImport){true, true, true});
        z_image_free(px);
    } else Z_ERROR("Texture '%s' cannot be loaded", path);
    R3.tex_count++;
    return R3.tex[R3.tex_count - 1].tex.id ? &R3.tex[R3.tex_count - 1].tex : NULL;
}

static void material_cache_free(void);
void z_render3d_shutdown(void) {
    if (!R3.ready) return;
    z_texture_stream_clear();
    z_mesh_free(R3.impostor_quad);
    glDeleteProgram(R3.occlusion_program);
    material_cache_free(); z_texture_destroy(&R3.white);
    for (int i = 0; i < R3.tex_count; i++) z_texture_destroy(&R3.tex[i].tex);
    z_free(R3.tex);
    z_render3d_invalidate_lighting();
    glDeleteTextures(1, &R3.shadow_array); glDeleteFramebuffers(1, &R3.shadow_fbo);
    glDeleteTextures(1, &R3.brdf); glDeleteTextures(1, &R3.probes);
    glDeleteProgram(R3.ssao); glDeleteProgram(R3.ao_blur);
    for (int i = 0; i < MAX_RENDER_SURFACES; i++) {
        RenderSurface *p=&R3.surfaces[i];
        glDeleteQueries(p->occlusion_capacity,p->occlusion_queries);z_free(p->occlusion_queries);
        z_rt_destroy(&p->effects); z_rt_destroy(&p->history);
        glDeleteTextures(1,&p->normal); glDeleteTextures(1,&p->motion); glDeleteTextures(3,p->ms_color); glDeleteTextures(1,&p->ms_depth); glDeleteFramebuffers(1,&p->ms_fbo); for(int j=0;j<p->previous_count;j++) z_free(p->previous_items[j].bones); z_free(p->previous_items);
        z_rt_destroy(&R3.surfaces[i].hdr);
        z_rt_destroy(&R3.surfaces[i].bloom[0]); z_rt_destroy(&R3.surfaces[i].bloom[1]);
        z_rt_destroy(&R3.surfaces[i].scratch);
        z_rt_destroy(&R3.surfaces[i].ao[0]); z_rt_destroy(&R3.surfaces[i].ao[1]);
    }
    z_forward_tiles_free(&R3.tiles);
    glDeleteTextures(1, &R3.light_data); glDeleteTextures(1, &R3.tile_data);
    z_color_lut_free(&R3.lut); glDeleteTextures(1,&R3.lut_texture); glDeleteTextures(1,&R3.previous_bones); glDeleteProgram(R3.copy_prog); glDeleteProgram(R3.effects_prog); glDeleteProgram(R3.fxaa_prog);
    glDeleteProgram(R3.post); glDeleteProgram(R3.bloom_prog);
    glDeleteProgram(R3.mesh); glDeleteProgram(R3.depth); glDeleteProgram(R3.sky); glDeleteProgram(R3.bill); glDeleteVertexArrays(1, &R3.bill_vao); glDeleteBuffers(1, &R3.bill_vbo);
    glDeleteVertexArrays(1, &R3.vao);
    z_mesh_cache_clear();
    z_model_cache_clear();
    z_terrain_cache_clear();
    memset(&R3, 0, sizeof R3);
}

/* --------------------------------------------------------------------- scene */

typedef struct Item { ZEntity e; const ZEntityData *d; const ZMesh *mesh; ZMat4 model; float dist; ZMeshRenderer mr; const ZTexture *tex, *ntex; ZMat4 *bones; int nbones; GLuint lightmap; MaterialGPU *material; GLuint color_texture,normal_texture,material_textures[4]; bool transparent,can_static; int instance; bool visible,impostor,conservative_bounds; ZVec3 bounds_min,bounds_max; GLuint query; } Item;

static void material_error(char *destination,const char *message) {
    if(strcmp(destination,message)) { snprintf(destination,Z_MATERIAL_ERROR,"%s",message); Z_ERROR("Material: %s",message); }
}
static ShaderGPU *material_shader(const ZMaterial *material) {
    if(material->shader_kind==Z_MATERIAL_BUILTIN) return NULL;
    ShaderGPU *entry=NULL;
    for(int i=0;i<64;i++) if(R3.shaders[i].used && R3.shaders[i].kind==material->shader_kind && !strcmp(R3.shaders[i].path,material->shader)) { entry=&R3.shaders[i]; break; }
    if(!entry) for(int i=0;i<64;i++) if(!R3.shaders[i].used) { entry=&R3.shaders[i]; entry->used=true; entry->kind=material->shader_kind; snprintf(entry->path,256,"%s",material->shader); break; }
    if(!entry) { R3.stats.material_fallbacks++; return NULL; }
    if(entry->checked_frame==R3.render_frame) return entry;
    entry->checked_frame=R3.render_frame;
    size_t bytes=0; char *text=z_read_file(material->shader,&bytes); uint64_t raw=text?z_material_hash(text,bytes):0; z_free(text);
    if(entry->attempted && entry->attempted_hash==raw) return entry;
    entry->attempted=true; entry->attempted_hash=raw;
    ZMaterialSource fresh={0}; char error[Z_MATERIAL_ERROR]={0};
    if(!z_material_source_load(material,&fresh,error)) { material_error(entry->error,error); R3.stats.shader_errors++; return entry; }
    if(entry->color && fresh.hash==entry->source.hash) {
        z_material_source_free(&entry->source); entry->source=fresh; entry->error[0]=0; return entry;
    }
    char *vertex=shader_with_hooks(VS_MESH,fresh.glsl),*fragment=shader_with_hooks(FS_MESH,fresh.glsl);
    char *depth=shader_depth_source(fragment); GLuint color=program(vertex,fragment),depth_program=0;
    if(color) depth_program=program(vertex,depth);
    z_free(vertex); z_free(fragment); z_free(depth);
    if(!color || !depth_program) {
        if(color) glDeleteProgram(color);
        if(depth_program) glDeleteProgram(depth_program);
        snprintf(error,sizeof error,"%.255s: %.1750s",material->shader,shader_log[0]?shader_log:"GLSL compilation failed"); material_error(entry->error,error);
        z_material_source_free(&fresh); R3.stats.shader_errors++; return entry;
    }
    if(entry->color) glDeleteProgram(entry->color);
    if(entry->depth) glDeleteProgram(entry->depth);
    entry->color=color; entry->depth=depth_program; z_material_source_free(&entry->source); entry->source=fresh; entry->error[0]=0; R3.stats.shader_compiles++;
    return entry;
}
static MaterialGPU *material_asset(const char *path) {
    if(!path[0]) return NULL;
    MaterialGPU *entry=NULL;
    for(int i=0;i<128;i++) if(R3.materials[i].used && !strcmp(R3.materials[i].path,path)) { entry=&R3.materials[i]; break; }
    if(!entry) for(int i=0;i<128;i++) if(!R3.materials[i].used) { entry=&R3.materials[i]; entry->used=true; snprintf(entry->path,256,"%s",path); break; }
    if(!entry) { R3.stats.material_fallbacks++; return NULL; }
    if(entry->checked_frame!=R3.render_frame) {
        entry->checked_frame=R3.render_frame;
        size_t bytes=0; char *text=z_read_file(path,&bytes); uint64_t hash=text?z_material_hash(text,bytes):0; z_free(text);
        if(!entry->attempted || entry->attempted_hash!=hash) {
            entry->attempted=true; entry->attempted_hash=hash; ZMaterial fresh; char error[Z_MATERIAL_ERROR];
            if(z_material_load(&fresh,path,error)) { entry->asset=fresh; entry->valid=true; entry->error[0]=0; }
            else material_error(entry->error,error);
        }
        if(entry->valid) {
            ShaderGPU *requested=material_shader(&entry->asset); entry->requested_shader=requested;
            if(entry->asset.shader_kind==Z_MATERIAL_BUILTIN || (requested&&requested->color&&requested->depth) || !entry->shader) entry->shader=requested;
        }
    }
    return entry->valid?entry:NULL;
}
const char *z_render3d_material_error(const char *path) {
    for(int i=0;i<128;i++) if(R3.materials[i].used&&!strcmp(R3.materials[i].path,path)) {
        MaterialGPU *m=&R3.materials[i]; return m->error[0]?m->error:m->requested_shader?m->requested_shader->error:"";
    }
    return "";
}
void z_render3d_reload_postfx(void) {
    for(int i=0;i<MAX_RENDER_SURFACES;i++) R3.surfaces[i].history_valid=false;
    R3.lut_path[0]=1; R3.lut_path[1]=0;
}
void z_render3d_reload_materials(void) {
    z_texture_stream_clear();
    for(int i=0;i<R3.tex_count;i++) z_texture_destroy(&R3.tex[i].tex);
    z_free(R3.tex); R3.tex=NULL; R3.tex_count=R3.tex_cap=0;
    for(int i=0;i<128;i++) { R3.materials[i].attempted=false; R3.materials[i].checked_frame=0; }
    for(int i=0;i<64;i++) { R3.shaders[i].attempted=false; R3.shaders[i].checked_frame=0; }
}
static void material_cache_free(void) {
    for(int i=0;i<64;i++) {
        if(R3.shaders[i].color) glDeleteProgram(R3.shaders[i].color);
        if(R3.shaders[i].depth) glDeleteProgram(R3.shaders[i].depth);
        z_material_source_free(&R3.shaders[i].source);
    }
    for(int i=0;i<16;i++) if(R3.batches[i].mesh) z_mesh_free(R3.batches[i].mesh);
}
static GLuint item_program(const Item *it,bool depth) {
    ShaderGPU *shader=it->material?it->material->shader:NULL;
    return shader && shader->color && shader->depth ? (depth?shader->depth:shader->color) : (depth?R3.depth:R3.mesh);
}
static void material_bind(const Item *it,GLuint program,ZVec3 eye,float time) {
    const MaterialGPU *material=it->material;
    glUniform1f(U(program,"uZMCurrentTime"),time); glUniform1f(U(program,"uZMTime"),time); glUniform3f(U(program,"uEye"),eye.x,eye.y,eye.z);
    glUniform1f(U(program,"uZMAlphaCutoff"),it->impostor?.5f:material&&material->asset.mode==Z_MATERIAL_MASKED?material->asset.alpha_cutoff:-1);
    float parameters[16][4]={0};
    if(material) for(int i=0;i<16;i++) {
        if(material->asset.parameter_overrides&(1u<<i)) memcpy(parameters[i],material->asset.parameters[i],sizeof parameters[i]);
        else if(material->shader) memcpy(parameters[i],material->shader->source.defaults[i],sizeof parameters[i]);
    }
    for(int i=0;i<16;i++) if(it->mr.material_overrides&(1u<<i)) memcpy(parameters[i],it->mr.material_parameters[i],sizeof parameters[i]);
    glUniform4fv(U(program,"uZMParameters[0]"),16,&parameters[0][0]);
    const char *names[]={"uZMTexture0","uZMTexture1","uZMTexture2","uZMTexture3"};
    for(int i=0;i<4;i++) { glUniform1i(U(program,names[i]),12+i); glActiveTexture(GL_TEXTURE0+(GLenum)(12+i)); glBindTexture(GL_TEXTURE_2D,it->material_textures[i]?it->material_textures[i]:R3.white.id); }
    glActiveTexture(GL_TEXTURE0);
}

static int cmp_far_first(const void *a, const void *b) { float x = ((const Item *)a)->dist, y = ((const Item *)b)->dist; return x < y ? 1 : x > y ? -1 : 0; }

static int collect(const ZScene *s, ZVec3 eye, Item **out) {
    int n = 0, cap = 64;
    Item *it = z_alloc(sizeof(Item) * (size_t)cap);
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if ((d->mask & Z_COMP_MESH) && z_model_is_path(d->mesh.mesh)) {   /* glTF: one item per primitive, posed by the clip */
            const ZModel *md = z_model_get(d->mesh.mesh);
            if (!md) continue;
            if(md->skin_count==0&&md->anim_count==0){
                ZSceneOptimization imported;
                const ZSceneOptimization *lods=&d->mesh.optimization;
                if(!lods->lod_mesh[0][0]&&!lods->lod_mesh[1][0]&&!lods->lod_mesh[2][0]&&z_asset_lods(d->mesh.mesh,&imported))lods=&imported;
                ZVec3 center=z_v3_mul(z_v3_add(md->bounds_min,md->bounds_max),.5f);
                center=z_mat4_point3(z_entity_world_matrix(s,e),center);
                int level=z_scene_lod(lods,z_v3_len(z_v3_sub(center,eye)));
                if(level>=0&&z_model_is_path(lods->lod_mesh[level])){
                    const ZModel *lower=z_model_get(lods->lod_mesh[level]);
                    if(lower&&lower->skin_count==0&&lower->anim_count==0){md=lower;R3.stats.lod_items++;}
                }
            }
            ZMat4 *world_nodes = z_alloc(sizeof(ZMat4) * (size_t)(md->node_count + 1));
            if(!z_anim3d_entity_world(s,e,md,world_nodes)) z_model_pose(md, d->mesh.anim[0] ? z_model_anim_index(md, d->mesh.anim) : -1, d->mesh.anim_time, d->mesh.anim_loop, world_nodes);
            ZMat4 ew = z_entity_world_matrix(s, e);
            ZMat4 *skin_mats[8] = {0};
            for (int pi = 0; pi < md->part_count; pi++) {
                const ZModelPart *pt = &md->parts[pi];
                if (n == cap) { cap *= 2; it = z_realloc(it, sizeof(Item) * (size_t)cap); }
                ZMeshRenderer mr = pt->mat;
                mr.color.r *= d->mesh.color.r; mr.color.g *= d->mesh.color.g; mr.color.b *= d->mesh.color.b; mr.color.a *= d->mesh.color.a;
                mr.emissive.r += d->mesh.emissive.r * d->mesh.emissive.a; mr.emissive.g += d->mesh.emissive.g * d->mesh.emissive.a; mr.emissive.b += d->mesh.emissive.b * d->mesh.emissive.a;
                mr.emissive.a = 1.0f;
                snprintf(mr.material,sizeof mr.material,"%s",d->mesh.material); mr.static_batch=d->mesh.static_batch;mr.optimization=d->mesh.optimization;
                mr.material_overrides=d->mesh.material_overrides; memcpy(mr.material_parameters,d->mesh.material_parameters,sizeof mr.material_parameters);
                snprintf(mr.lightmap, sizeof mr.lightmap, "%s", d->mesh.lightmap);
                mr.cast_shadow = d->mesh.cast_shadow; mr.receive_shadow = d->mesh.receive_shadow; mr.unlit = d->mesh.unlit; mr.double_sided |= d->mesh.double_sided;
                if (d->mesh.uv_scale.x > 0) mr.uv_scale = d->mesh.uv_scale;
                Item item;
                memset(&item, 0, sizeof item);
                item.e = e; item.d = d; item.mesh = pt->mesh; item.mr = mr; item.tex = pt->color_tex; item.ntex = pt->normal_tex;
                if (pt->skin >= 0 && pt->skin < 8) {
                    if (!skin_mats[pt->skin]) {
                        skin_mats[pt->skin] = z_alloc(sizeof(ZMat4) * Z_MODEL_MAX_JOINTS);
                        z_model_skin_matrices(md, pt->skin, world_nodes, skin_mats[pt->skin]);
                    }
                    item.bones = skin_mats[pt->skin]; item.nbones = md->skins[pt->skin].joint_count;
                    item.model = ew;
                } else item.model = z_mat4_mul(ew, world_nodes[pt->node]);
                ZVec3 c = z_mat4_point3(item.model, z_v3(0, 0, 0));
                item.dist = z_v3_len(z_v3_sub(c, eye));
                it[n++] = item;
            }
            z_free(world_nodes);
            continue;
        }
        const ZMesh *m;
        ZMeshRenderer mr;
        const ZTexture *tex = NULL;
        if (d->mask & Z_COMP_TERRAIN) {
            m = z_terrain_mesh(&d->terrain);
            tex = z_terrain_color_texture(&d->terrain);
            memset(&mr, 0, sizeof mr);
            mr.color = Z_COLOR_WHITE; mr.roughness = d->terrain.roughness; mr.uv_scale = (ZVec2){1, 1}; mr.cast_shadow = mr.receive_shadow = true;
            snprintf(mr.lightmap, sizeof mr.lightmap, "%s", d->terrain.lightmap);
        } else { m = z_mesh_get(d->mesh.mesh); mr = d->mesh; }
        if (!m) continue;
        if (n == cap) { cap *= 2; it = z_realloc(it, sizeof(Item) * (size_t)cap); }
        ZMat4 model = z_entity_world_matrix(s, e);
        ZVec3 c = z_mat4_point3(model, z_v3((m->bounds_min.x + m->bounds_max.x) * 0.5f, (m->bounds_min.y + m->bounds_max.y) * 0.5f, (m->bounds_min.z + m->bounds_max.z) * 0.5f));
        it[n++] = (Item){.e=e,.d=d,.mesh=m,.model=model,.dist=z_v3_len(z_v3_sub(c,eye)),.mr=mr,.tex=tex};
    }
    int base_count=n;
    for(int i=0;i<base_count;i++) {
        Item base=it[i];const ZSceneOptimization *o=&base.d->mesh.optimization;
        if(!(base.d->mask&Z_COMP_MESH)||z_model_is_path(base.d->mesh.mesh)||base.bones||o->vegetation_count<=0)continue;
        int count=o->vegetation_count>Z_VEGETATION_MAX?Z_VEGETATION_MAX:o->vegetation_count;
        /* Bound total expanded instances even for adversarial scenes. */
        if(count>Z_VEGETATION_MAX-n+1)count=Z_VEGETATION_MAX-n+1;
        if(count<1)count=1;
        for(int k=0;k<count;k++) {
            Item copy=base;copy.instance=k+1;copy.model=z_mat4_mul(base.model,z_vegetation_transform(o,k));
            ZVec3 centre=z_mat4_point3(copy.model,z_v3_mul(z_v3_add(copy.mesh->bounds_min,copy.mesh->bounds_max),.5f));
            copy.dist=z_v3_len(z_v3_sub(centre,eye));copy.mr.lightmap[0]=0;copy.mr.static_batch=false;
            if(k==0)it[i]=copy;else {if(n==cap){cap*=2;it=z_realloc(it,sizeof(Item)*(size_t)cap);}it[n++]=copy;}
        }
    }
    *out = it;
    return n;
}

typedef struct LightU {
    float pos[MAX_LIGHTS][4], dir[MAX_LIGHTS][4], col[MAX_LIGHTS][4], spot[MAX_LIGHTS][4];
    ZEntity entities[MAX_LIGHTS];
    int count, map_count, shadow_count;
    int shadow_base[MAX_LIGHTS], shadow_maps[MAX_LIGHTS];
    float splits[MAX_LIGHTS][4]; ZMat4 matrices[Z_SHADOW_LAYERS];
    ZVec3 ambient;
} LightU;

static void gather_lights(const ZScene *s, LightU *L) {
    memset(L, 0, sizeof *L);
    for (int i = 0; i < MAX_LIGHTS; i++) L->shadow_base[i] = -1;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & Z_COMP_LIGHT)) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        const ZLight *l = &d->light;
        if (l->bake_only) continue;
        float k = l->intensity;
        if (l->type == Z_LIGHT_GLOBAL) { L->ambient = z_v3_add(L->ambient, z_v3(l->color.r * k, l->color.g * k, l->color.b * k)); continue; }
        if (L->count >= MAX_LIGHTS) { R3.stats.dropped_lights++; continue; }
        ZMat4 w = z_entity_world_matrix(s, e);
        ZVec3 fwd = z_v3_norm(z_mat4_dir3(w, z_v3(0, 0, -1))), pos = z_v3(w.m[12], w.m[13], w.m[14]);
        int n = L->count++; L->entities[n] = e;
        if (l->type == Z_LIGHT_DIRECTIONAL) {
            ZVec3 to = z_v3_mul(fwd, -1.0f);
            L->pos[n][0] = to.x; L->pos[n][1] = to.y; L->pos[n][2] = to.z; L->pos[n][3] = 2;
        } else {
            L->pos[n][0] = pos.x; L->pos[n][1] = pos.y; L->pos[n][2] = pos.z; L->pos[n][3] = l->type == Z_LIGHT_SPOT ? 1.0f : 0.0f;
            float half = l->cone * 0.5f * Z_DEG2RAD, inner = fmaxf(0, half - l->cone_soft * Z_DEG2RAD);
            L->dir[n][0] = fwd.x; L->dir[n][1] = fwd.y; L->dir[n][2] = fwd.z; L->dir[n][3] = cosf(half);
            L->spot[n][0] = cosf(inner) > cosf(half) + 1e-4f ? cosf(inner) : cosf(half) + 1e-4f;
        }
        L->col[n][0] = l->color.r * k; L->col[n][1] = l->color.g * k; L->col[n][2] = l->color.b * k; L->col[n][3] = l->radius > 0 ? l->radius : 10.0f;
    }
}

static void set_mat(GLuint prog, const char *name, ZMat4 m) { glUniformMatrix4fv(U(prog, name), 1, GL_FALSE, m.m); }

static void set_skin(GLuint prog, const Item *it) {
    glUniform1i(U(prog, "uSkinned"), it->bones != NULL);
    if (it->bones) glUniformMatrix4fv(U(prog, "uBones[0]"), it->nbones, GL_FALSE, it->bones[0].m);
}

static void item_bind(const Item *it, GLuint prog, int mode) {
    const ZMeshRenderer *m = &it->mr;
    set_mat(prog, "uModel", it->model);
    glUniform4f(U(prog, "uColor"), m->color.r, m->color.g, m->color.b, m->color.a);
    glUniform3f(U(prog, "uEmissive"), m->emissive.r * m->emissive.a, m->emissive.g * m->emissive.a, m->emissive.b * m->emissive.a);
    glUniform1f(U(prog, "uMetal"), m->metallic);
    glUniform1f(U(prog, "uRough"), m->roughness);
    glUniform2f(U(prog, "uUVScale"), m->uv_scale.x != 0 ? m->uv_scale.x : 1, m->uv_scale.y != 0 ? m->uv_scale.y : 1);
    glUniform1i(U(prog, "uUnlit"), mode ? mode : m->unlit);
    if (mode == 3) glUniform1i(U(prog, "uMeshTriangles"), it->mesh->index_count / 3);
    glUniform1i(U(prog, "uReceive"), m->receive_shadow);
    set_skin(prog, it);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, it->color_texture);
    glUniform1i(U(prog, "uHasTex"), it->color_texture != 0);
    glActiveTexture(GL_TEXTURE0 + 1);
    glBindTexture(GL_TEXTURE_2D, it->normal_texture);
    glUniform1i(U(prog, "uHasNormal"), it->normal_texture != 0);
    glActiveTexture(GL_TEXTURE0);
    if (m->double_sided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0 + 11); glBindTexture(GL_TEXTURE_2D, it->lightmap);
    glUniform1i(U(prog, "uHasLightmap"), it->lightmap != 0);
    glActiveTexture(GL_TEXTURE0);
}


/* One frame context shared by graph callbacks. Storage is retained across frames,
 * and resized transactionally; logical resource hazards are tracked by the graph. */
typedef struct Frame3D Frame3D;
typedef struct PipelineBinding { Frame3D *frame; int index; } PipelineBinding;
struct Frame3D {
    const ZScene *s; const ZRenderView3D *v;
    int w, h, n; Item *items; LightU lights;
    EnvironmentGPU *environment;
    GLint fbo, viewport[4];
    RenderSurface *surface;
    ZRenderPipeline pipeline; bool ssao,bloom; ZRenderView3D view; ZMat4 original_projection; bool temporal_valid,gbuffer;
    PipelineBinding bindings[Z_RENDER_PIPELINE_PASSES];
};

static void post3d_sync(Frame3D *f);
static void pipeline_callback(void *data) {
    PipelineBinding *binding=data; Frame3D *f=binding->frame; const ZRenderPipelinePass *pass=&f->pipeline.passes[binding->index];
    ZRenderPipelineContext context={0}; context.scene=f->s; context.view=f->v; context.width=f->w; context.height=f->h; memcpy(context.viewport,f->viewport,sizeof context.viewport);
    context.hdr_fbo=f->surface->hdr.fbo; context.hdr_color=f->surface->hdr.color.id; context.depth=f->surface->hdr.depth;
    context.ao=f->ssao?f->surface->ao[1].color.id:0; context.shadow_array=f->pipeline.settings.shadows?R3.shadow_array:0;
    context.output_fbo=(uint32_t)f->fbo; context.scratch_fbo=f->surface->scratch.fbo; context.scratch_color=f->surface->scratch.color.id;
    bool output=pass->stage==Z_RENDER_AFTER_POST;
    glBindFramebuffer(GL_FRAMEBUFFER,output?(GLuint)f->fbo:f->surface->hdr.fbo);
    if(output) glViewport(f->viewport[0],f->viewport[1],f->viewport[2],f->viewport[3]); else glViewport(0,0,f->w,f->h);
    glUseProgram(0); glBindVertexArray(0); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    pass->execute(&context,pass->user);
    if(!output&&f->surface->ms_samples&&(pass->writes&(Z_RENDER_HDR|Z_RENDER_DEPTH))) post3d_sync(f);
    /* Restore shared engine invariants; every subsequent built-in pass binds its
     * own program, target, textures and draw state. Extensions own their GL objects. */
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); glDepthMask(GL_TRUE); glDisable(GL_SCISSOR_TEST); glDisable(GL_POLYGON_OFFSET_FILL); glDisable(GL_FRAMEBUFFER_SRGB);
    glDepthFunc(GL_LEQUAL); glCullFace(GL_BACK); glBindVertexArray(0); glUseProgram(0); glActiveTexture(GL_TEXTURE0);
}
static void pipeline_stage(ZRenderGraph *g,Frame3D *f,ZRenderPipelineStage stage,const int resources[6]) {
    for(int i=0;i<f->pipeline.pass_count;i++) {
        const ZRenderPipelinePass *p=&f->pipeline.passes[i]; if(p->stage!=stage) continue;
        uint32_t reads=0,writes=0;
        for(int k=0;k<6;k++) { if(p->reads&(1u<<k)) reads|=Z_RG_BIT(resources[k]); if(p->writes&(1u<<k)) writes|=Z_RG_BIT(resources[k]); }
        f->bindings[i].frame=f; f->bindings[i].index=i; z_rg_pass(g,p->name,reads,writes,pipeline_callback,&f->bindings[i]);
    }
}
static bool frame_pipeline(Frame3D *f) {
    z_render_pipeline_init(&f->pipeline);
    if(z_render_pipeline_validate(&f->s->render_settings)) f->pipeline.settings=f->s->render_settings;
    if(f->s->render_pipeline[0] && !z_render_pipeline_load(&f->pipeline.settings,f->s->render_pipeline)) {
        if(strcmp(R3.pipeline_error,f->s->render_pipeline)) { Z_ERROR("Cannot load pipeline '%s'; using scene policy",f->s->render_pipeline); snprintf(R3.pipeline_error,256,"%s",f->s->render_pipeline); }
    } else R3.pipeline_error[0]=0;
    if(f->v->pipeline) {
        const ZRenderPipeline *p=f->v->pipeline;
        if(!z_render_pipeline_validate(&p->settings)||p->pass_count<0||p->pass_count>Z_RENDER_PIPELINE_PASSES) return false;
        f->pipeline.settings=p->settings;
        for(int i=0;i<p->pass_count;i++) if(!z_render_pipeline_add(&f->pipeline,&p->passes[i])) return false;
    }
    f->ssao=f->s->lighting3d.ssao&&f->pipeline.settings.ssao&&f->pipeline.settings.depth_prepass;
    f->bloom=f->v->bloom_intensity>0&&f->pipeline.settings.bloom;
    return true;
}

static void mesh_setup(Frame3D *f,GLuint P);
static bool same_properties(const Item *a,const Item *b,bool color) {
    if(a->impostor!=b->impostor)return false;
    if(a->material!=b->material||a->color_texture!=b->color_texture||a->normal_texture!=b->normal_texture||a->lightmap!=b->lightmap||a->bones||b->bones) return false;
    if(a->mr.metallic!=b->mr.metallic||a->mr.roughness!=b->mr.roughness||a->mr.double_sided!=b->mr.double_sided||a->mr.unlit!=b->mr.unlit||a->mr.receive_shadow!=b->mr.receive_shadow) return false;
    if(memcmp(&a->mr.emissive,&b->mr.emissive,sizeof(ZColor))||memcmp(&a->mr.uv_scale,&b->mr.uv_scale,sizeof(ZVec2))||a->mr.material_overrides!=b->mr.material_overrides) return false;
    for(int k=0;k<16;k++) if((a->mr.material_overrides&(1u<<k))&&memcmp(a->mr.material_parameters[k],b->mr.material_parameters[k],sizeof(float)*4)) return false;
    return !color || !memcmp(&a->mr.color,&b->mr.color,sizeof(ZColor));
}
static int item_order(const void *va,const void *vb) {
    const Item *a=*(Item *const *)va,*b=*(Item *const *)vb;
    uintptr_t ak[]={(uintptr_t)a->material,a->color_texture,a->normal_texture,a->lightmap,(uintptr_t)a->mesh};
    uintptr_t bk[]={(uintptr_t)b->material,b->color_texture,b->normal_texture,b->lightmap,(uintptr_t)b->mesh};
    for(int k=0;k<5;k++) if(ak[k]!=bk[k]) return ak[k]<bk[k]?-1:1;
    return a->e<b->e?-1:a->e>b->e?1:0;
}
#include "scene_opt_render.h"
static void prepare_materials(Frame3D *f) {
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i]; it->material=material_asset(it->mr.material);
        if(it->material) {
            const ZMaterial *m=&it->material->asset;
            it->mr.color.r*=m->color.r; it->mr.color.g*=m->color.g; it->mr.color.b*=m->color.b; it->mr.color.a*=m->color.a;
            it->mr.emissive.r=it->mr.emissive.r*it->mr.emissive.a+m->emission.r*m->emission.a;
            it->mr.emissive.g=it->mr.emissive.g*it->mr.emissive.a+m->emission.g*m->emission.a;
            it->mr.emissive.b=it->mr.emissive.b*it->mr.emissive.a+m->emission.b*m->emission.a; it->mr.emissive.a=1;
            if(m->albedo[0]) { snprintf(it->mr.texture,256,"%s",m->albedo); it->tex=NULL; }
            if(m->normal_map[0]) { snprintf(it->mr.normal_map,256,"%s",m->normal_map); it->ntex=NULL; }
            it->mr.metallic=m->metallic; it->mr.roughness=m->roughness; it->mr.double_sided|=m->double_sided; it->mr.unlit|=m->unlit;
            it->transparent=m->mode==Z_MATERIAL_TRANSPARENT;

        } else it->transparent=it->mr.color.a<0.99f;
        it->can_static=it->mr.static_batch&&!it->bones&&!it->d->mesh.anim_playing&&(!(it->d->mask&Z_COMP_BODY3D)||it->d->body3d.type==Z_BODY_STATIC);
        if(it->material&&it->material->shader&&(it->material->shader->source.deforms_vertices||it->material->shader->source.object_space)) it->can_static=false;
        if(it->material&&it->material->shader&&it->material->shader->source.deforms_vertices) it->mr.lightmap[0]=0;
    }
    prepare_visibility(f);
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i];if(!it->visible&&!it->mr.cast_shadow)continue;
        const ZTexture *texture=it->tex?it->tex:item_texture(it,it->mr.texture,f);it->color_texture=texture?texture->id:0;
        texture=it->ntex?it->ntex:item_texture(it,it->mr.normal_map,f);it->normal_texture=texture?texture->id:0;
        if(it->material)for(int k=0;k<4;k++){texture=item_texture(it,it->material->asset.textures[k],f);it->material_textures[k]=texture?texture->id:0;}
    }
}
static uint64_t batch_hash(Item *const *items,int count) {
    uint64_t hash=UINT64_C(14695981039346656037);
    for(int i=0;i<count;i++) {
        uint64_t parts[]={ (uint64_t)(uintptr_t)items[i]->mesh,items[i]->mesh->content_hash,items[i]->lightmap,z_material_hash(items[i]->model.m,sizeof(ZMat4)) };
        hash^=z_material_hash(parts,sizeof parts); hash*=UINT64_C(1099511628211);
    }
    return hash;
}
static ZMesh *static_mesh(Item *const *items,int count) {
    uint64_t hash=batch_hash(items,count); StaticBatch *entry=&R3.batches[0];
    for(int i=0;i<16;i++) { if(R3.batches[i].mesh&&R3.batches[i].hash==hash) { R3.batches[i].frame=++R3.frame; return R3.batches[i].mesh; } if(R3.batches[i].frame<entry->frame) entry=&R3.batches[i]; }
    const ZMesh **meshes=z_alloc(sizeof *meshes*(size_t)count); ZMat4 *models=z_alloc(sizeof *models*(size_t)count);
    for(int i=0;i<count;i++) { meshes[i]=items[i]->mesh; models[i]=items[i]->model; }
    ZMesh *mesh=z_mesh_merge(meshes,models,count); z_free(meshes); z_free(models); if(!mesh) return NULL;
    if(entry->mesh) z_mesh_free(entry->mesh);
    entry->mesh=mesh; entry->hash=hash; entry->frame=++R3.frame; return mesh;
}
static int previous_order(const void *a,const void *b) {
    const PreviousItem *x=a,*y=b;
    if(x->entity!=y->entity) return x->entity<y->entity?-1:1;
    if(x->instance!=y->instance)return x->instance<y->instance?-1:1;
    uintptr_t xm=(uintptr_t)x->mesh,ym=(uintptr_t)y->mesh;return xm<ym?-1:xm>ym;
}
static const PreviousItem *previous_item(Frame3D *f,const Item *item) {
    PreviousItem key={0};key.entity=item->e;key.mesh=item->mesh;key.instance=item->instance;
    return f->temporal_valid&&f->surface->previous_count?bsearch(&key,f->surface->previous_items,(size_t)f->surface->previous_count,sizeof key,previous_order):NULL;
}
static ZMat4 previous_model(Frame3D *f,const Item *item) {
    const PreviousItem *p=previous_item(f,item);return p?p->model:item->model;
}
static void bind_previous(Frame3D *f,const Item *item,GLuint program) {
    if(U(program,"uMotionEnabled")<0) return;
    bool temporal=f->pipeline.settings.post.aa==Z_AA_TAA||f->pipeline.settings.post.motion_blur;
    const PreviousItem *old=previous_item(f,item);
    glUniform1i(U(program,"uMotionEnabled"),temporal);
    glUniform1f(U(program,"uZMPreviousTime"),f->temporal_valid?f->surface->previous_time:f->v->time);
    set_mat(program,"uPreviousVP",f->temporal_valid?f->surface->previous_vp:z_mat4_mul(f->v->proj,f->v->view));
    set_mat(program,"uPreviousModel",old?old->model:item->model);
    set_mat(program,"uPreviousInvProjection",z_mat4_inverse(f->temporal_valid?f->surface->previous_projection:f->v->proj));
    glUniform1i(U(program,"uPreviousBones"),9); glActiveTexture(GL_TEXTURE0+9); glBindTexture(GL_TEXTURE_2D,R3.previous_bones);
    if(temporal&&item->bones) {
        const ZMat4 *bones=old&&old->nbones==item->nbones&&old->bones?old->bones:item->bones;
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,4,item->nbones,GL_RGBA,GL_FLOAT,bones[0].m);
    }
}
static void bind_submission(Frame3D *f,const Item *item,GLuint program,bool depth,ZMat4 vp) {
    if(depth) { glUseProgram(program); set_mat(program,"uVP",vp); }
    else { mesh_setup(f,program); glUniform1i(U(program,"uUseAO"),f->ssao&&!item->transparent); }
    bind_previous(f,item,program);
    item_bind(item,program,f->v->debug_view); material_bind(item,program,f->v->eye,f->v->time);
    glUniform1i(U(program,"uInstanced"),0); R3.stats.material_switches++;
}
static void submit_group(Frame3D *f,Item *const *items,int count,bool depth,ZMat4 vp) {
    const Item *first=items[0]; GLuint program=item_program(first,depth); bind_submission(f,first,program,depth,vp);
    bool instancing=f->pipeline.settings.instancing&&!first->bones&&(!first->material||first->material->asset.instancing);
    bool temporal=f->pipeline.settings.post.aa==Z_AA_TAA||f->pipeline.settings.post.motion_blur;
    bool moved=false;
    if(temporal) for(int i=0;i<count;i++) { ZMat4 previous=previous_model(f,items[i]); if(memcmp(&previous,&items[i]->model,sizeof previous)) moved=true; }
    if(moved) instancing=false;
    bool same_mesh=true,static_allowed=f->v->debug_view!=3&&!moved&&f->pipeline.settings.static_batching;
    for(int i=0;i<count;i++) { if(items[i]->mesh!=first->mesh) same_mesh=false; if(!items[i]->can_static||!same_properties(first,items[i],true)) static_allowed=false; }
    if(count>1&&static_allowed&&(!same_mesh||!instancing)) {
        ZMesh *batch=static_mesh(items,count);
        if(batch) { set_mat(program,"uPreviousModel",z_mat4_identity()); set_mat(program,"uModel",z_mat4_identity()); z_mesh_draw(batch); R3.stats.submitted_triangles += batch->index_count/3; R3.stats.mesh_draw_calls++; R3.stats.batch_draw_calls++; R3.stats.batched_meshes+=count; return; }
    }
    if(count>1&&same_mesh&&instancing) {
        ZMeshInstance *instances=z_alloc(sizeof *instances*(size_t)count);
        for(int i=0;i<count;i++) instances[i]=(ZMeshInstance){items[i]->model,items[i]->mr.color};
        glUniform1i(U(program,"uInstanced"),1); z_mesh_draw_instanced(first->mesh,instances,count); glUniform1i(U(program,"uInstanced"),0); z_free(instances);
        R3.stats.submitted_triangles += (uint64_t)(first->mesh->index_count/3)*count; R3.stats.mesh_draw_calls++; R3.stats.instance_draw_calls++; R3.stats.instances+=count; return;
    }
    for(int i=0;i<count;i++) {
        if(i) { bind_previous(f,items[i],program); item_bind(items[i],program,f->v->debug_view); material_bind(items[i],program,f->v->eye,f->v->time); }
        z_mesh_draw(items[i]->mesh); R3.stats.submitted_triangles += items[i]->mesh->index_count/3; R3.stats.mesh_draw_calls++;
    }
}
static void submit_opaque(Frame3D *f,bool depth,bool shadows,ZMat4 vp) {
    Item **items=z_alloc(sizeof *items*(size_t)(f->n+1)); int count=0;
    ZFrustum frustum=z_frustum_from_matrix(vp);
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i];if(it->transparent)continue;
        if(shadows) {if(!it->mr.cast_shadow)continue;if(it->conservative_bounds&&!z_frustum_aabb(&frustum,it->bounds_min,it->bounds_max))continue;}
        else if(!it->visible)continue;
        if(!depth&&!shadows&&it->query) {
            GLuint ready=0,result=1;glGetQueryObjectuiv(it->query,GL_QUERY_RESULT_AVAILABLE,&ready);
            if(ready){glGetQueryObjectuiv(it->query,GL_QUERY_RESULT,&result);if(!result){R3.stats.occlusion_culled++;continue;}}
        }
        items[count++]=it;
    }
    qsort(items,(size_t)count,sizeof *items,item_order);
    int limit=f->pipeline.settings.batch_limit;
    for(int i=0;i<count;) {
        int end=i+1;
        while(end<count&&end-i<limit&&same_properties(items[i],items[end],false)) {
            /* Different geometry may join a static batch only when both sides opted in. */
            if(items[end]->mesh!=items[i]->mesh&&(!items[i]->can_static||!items[end]->can_static||!same_properties(items[i],items[end],true))) break;
            end++;
        }
        submit_group(f,&items[i],end-i,depth,vp); i=end;
    }
    z_free(items);
}

static bool hdr_target(ZRenderTarget *rt, int w, int h, bool depth) {
    if (rt->fbo && rt->color.width == w && rt->color.height == h) return true;
    ZRenderTarget fresh = {0}; fresh.has_depth = depth;
    glGenFramebuffers(1, &fresh.fbo); glBindFramebuffer(GL_FRAMEBUFFER, fresh.fbo);
    glGenTextures(1, &fresh.color.id); glBindTexture(GL_TEXTURE_2D, fresh.color.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fresh.color.id, 0);
    fresh.color.width = w; fresh.color.height = h;
    if (depth) {
        glGenTextures(1, &fresh.depth); glBindTexture(GL_TEXTURE_2D, fresh.depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, fresh.depth, 0);
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { z_rt_destroy(&fresh); Z_ERROR("HDR target incomplete (%dx%d)", w, h); return false; }
    z_rt_destroy(rt); *rt = fresh; return true;
}
static RenderSurface *acquire_surface(int w, int h,const ZScene *owner,uint64_t id,GLint output) {
    RenderSurface *oldest = &R3.surfaces[0];
    for (int i = 0; i < MAX_RENDER_SURFACES; i++) {
        RenderSurface *surface = &R3.surfaces[i];
        if (surface->hdr.fbo && surface->hdr.color.width == w && surface->hdr.color.height == h && surface->owner==owner && surface->history_id==id && surface->output==output) {
            surface->last_use = ++R3.frame; return surface;
        }
        if (surface->last_use < oldest->last_use) oldest = surface;
    }
    oldest->history_valid=false; oldest->owner=owner; oldest->history_id=id; oldest->output=output; oldest->last_use = ++R3.frame; return oldest;
}
static void scene_target(Frame3D *f) {
    glBindFramebuffer(GL_FRAMEBUFFER, f->surface->ms_samples?f->surface->ms_fbo:f->surface->hdr.fbo); glViewport(0, 0, f->w, f->h);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glCullFace(GL_BACK);
}
#include "post3d_render.h"

static void pass_shadows(void *ctx) {
    Frame3D *f = ctx; LightU *L = &f->lights; const ZLighting3D *settings = &f->s->lighting3d;
    int resolution = settings->shadow_resolution;
    if (resolution < 256) resolution = 256;
    if (resolution > 2048) resolution = 2048;
    ZVec3 bmin = z_v3(1e30f,1e30f,1e30f), bmax = z_v3(-1e30f,-1e30f,-1e30f);
    for (int i = 0; i < f->n; i++) {
        Item *it = &f->items[i]; if (!it->mr.cast_shadow || it->transparent) continue;
        for (int c = 0; c < 8; c++) {
            ZVec3 p = z_mat4_point3(it->model,z_v3((c&1)?it->mesh->bounds_max.x:it->mesh->bounds_min.x,(c&2)?it->mesh->bounds_max.y:it->mesh->bounds_min.y,(c&4)?it->mesh->bounds_max.z:it->mesh->bounds_min.z));
            float pad=it->material?it->material->asset.bounds_padding:0;
            bmin=z_v3(fminf(bmin.x,p.x-pad),fminf(bmin.y,p.y-pad),fminf(bmin.z,p.z-pad)); bmax=z_v3(fmaxf(bmax.x,p.x+pad),fmaxf(bmax.y,p.y+pad),fmaxf(bmax.z,p.z+pad));
        }
    }
    static const float cube[6][6] = {{1,0,0,0,-1,0},{-1,0,0,0,-1,0},{0,1,0,0,0,1},{0,-1,0,0,0,-1},{0,0,1,0,-1,0},{0,0,-1,0,-1,0}};
    for (int i = 0; i < L->count; i++) {
        const ZEntityData *d=z_entity_get_const(f->s,L->entities[i]); if(!d || !d->light.shadows) continue;
        int maps=d->light.type==Z_LIGHT_DIRECTIONAL?4:d->light.type==Z_LIGHT_POINT?6:1;
        if(L->shadow_count>=Z_SHADOW_LIGHTS || L->map_count+maps>Z_SHADOW_LAYERS) { R3.stats.dropped_shadow_lights++; continue; }
        ZMat4 world=z_entity_world_matrix(f->s,L->entities[i]); ZVec3 pos=z_v3(world.m[12],world.m[13],world.m[14]);
        ZVec3 dir=z_v3_norm(z_mat4_dir3(world,z_v3(0,0,-1))),up=fabsf(dir.y)>0.95f?z_v3(0,0,1):z_v3(0,1,0);
        int base=L->map_count;
        if(maps==4) {
            if(!z_csm_build(f->v->view,f->v->proj,dir,settings->shadow_distance,settings->cascade_lambda,resolution,bmin,bmax,&L->matrices[base],L->splits[i])) continue;
        } else if(maps==6) {
            ZMat4 projection=z_mat4_perspective(90*Z_DEG2RAD,1,0.05f,fmaxf(0.1f,L->col[i][3]));
            for(int face=0;face<6;face++) {
                ZVec3 direction=z_v3(cube[face][0],cube[face][1],cube[face][2]),axis=z_v3(cube[face][3],cube[face][4],cube[face][5]);
                L->matrices[base+face]=z_mat4_mul(projection,z_mat4_look_at(pos,z_v3_add(pos,direction),axis));
            }
        } else {
            ZMat4 projection=z_mat4_perspective(z_clamp(d->light.cone*Z_DEG2RAD,0.02f,3.10f),1,0.05f,fmaxf(0.1f,L->col[i][3]));
            L->matrices[base]=z_mat4_mul(projection,z_mat4_look_at(pos,z_v3_add(pos,dir),up));
        }
        L->shadow_base[i]=base; L->shadow_maps[i]=maps; L->map_count+=maps; L->shadow_count++;
    }
    if(!L->map_count) return;
    glActiveTexture(GL_TEXTURE0);
    if(!R3.shadow_array) { glGenTextures(1,&R3.shadow_array); glGenFramebuffers(1,&R3.shadow_fbo); }
    glBindTexture(GL_TEXTURE_2D_ARRAY,R3.shadow_array);
    if(R3.shadow_resolution!=resolution || L->map_count>R3.shadow_capacity) {
        int capacity=4; while(capacity<L->map_count) capacity*=2;
        R3.shadow_capacity=capacity;
        glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_DEPTH_COMPONENT24,resolution,resolution,R3.shadow_capacity,0,GL_DEPTH_COMPONENT,GL_FLOAT,NULL);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER); glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
        float border[4]={1,1,1,1}; glTexParameterfv(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_BORDER_COLOR,border); R3.shadow_resolution=resolution;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,R3.shadow_fbo); glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
    glViewport(0,0,resolution,resolution); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2,4); glCullFace(GL_BACK);
    glUseProgram(R3.depth);
    for(int layer=0;layer<L->map_count;layer++) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,R3.shadow_array,0,layer);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
            Z_ERROR("Shadow array framebuffer incomplete");
            for(int i=0;i<L->count;i++) { L->shadow_base[i]=-1; L->shadow_maps[i]=0; } break;
        }
        glClear(GL_DEPTH_BUFFER_BIT); set_mat(R3.depth,"uVP",L->matrices[layer]);
        submit_opaque(f,true,true,L->matrices[layer]);
    }
    glDisable(GL_POLYGON_OFFSET_FILL); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    R3.stats.shadow_lights=L->shadow_count; R3.stats.shadow_maps=L->map_count;
}
static void pass_depth(void *ctx) {
    Frame3D *f = ctx; scene_target(f);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glClearColor(f->v->clear.r, f->v->clear.g, f->v->clear.b, 1);
    GLenum attachments[3]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2}; glDrawBuffers(f->gbuffer?3:1,attachments);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    float zero[4]={0}; if(f->gbuffer) { glClearBufferfv(GL_COLOR,1,zero); glClearBufferfv(GL_COLOR,2,zero); }
    glDrawBuffers(1,attachments);
    glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE); glDepthFunc(GL_LESS);
    if(f->pipeline.settings.depth_prepass) submit_opaque(f,true,false,z_mat4_mul(f->v->proj,f->v->view));
    issue_occlusion(f);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); glDepthFunc(GL_LEQUAL);
}
static void upload_texture(GLuint texture, GLint format, GLenum external, GLenum type, int w, int h, const void *data, bool fresh) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (fresh) glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, external, type, data);
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, external, type, data);
}
static void pass_lights(void *ctx) {
    Frame3D *f = ctx; LightU *L = &f->lights;
    float packed[MAX_LIGHTS][6][4] = {0};
    for (int i = 0; i < L->count; i++) {
        memcpy(packed[i][0], L->pos[i], sizeof packed[i][0]); memcpy(packed[i][1], L->dir[i], sizeof packed[i][1]);
        memcpy(packed[i][2], L->col[i], sizeof packed[i][2]); memcpy(packed[i][3], L->spot[i], sizeof packed[i][3]);
        packed[i][4][0] = (float)L->shadow_base[i]; packed[i][4][1] = (float)L->shadow_maps[i]; packed[i][4][2] = L->pos[i][3];
        memcpy(packed[i][5], L->splits[i], sizeof packed[i][5]);
    }
    glActiveTexture(GL_TEXTURE0);
    upload_texture(R3.light_data, GL_RGBA32F, GL_RGBA, GL_FLOAT, 6, MAX_LIGHTS, packed, !R3.light_uploaded);
    R3.light_uploaded = true;
    upload_texture(R3.tile_data, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, Z_FORWARD_LIST_WIDTH, R3.tiles.texture_height, R3.tiles.data, R3.tile_texture_height != R3.tiles.texture_height);
    R3.tile_texture_height = R3.tiles.texture_height;
}
static ZVec3 cube_direction(int face,float x,float y) {
    switch(face) {
        case 0: return z_v3_norm(z_v3(1,-y,-x)); case 1: return z_v3_norm(z_v3(-1,-y,x));
        case 2: return z_v3_norm(z_v3(x,1,y)); case 3: return z_v3_norm(z_v3(x,-1,-y));
        case 4: return z_v3_norm(z_v3(x,-y,1)); default: return z_v3_norm(z_v3(-x,-y,-1));
    }
}
static void release_lightmap_texture(LightmapGPU *entry) {
    GLuint texture=entry->texture; entry->texture=0; if(!texture) return;
    for(int i=0;i<64;i++) if(R3.lightmaps[i].texture==texture) return;
    glDeleteTextures(1,&texture);
}
void z_render3d_invalidate_lighting(void) {
    for(int i=0;i<4;i++) {
        EnvironmentGPU *e=&R3.environments[i]; z_environment_free(&e->cpu);
        if(e->cube) glDeleteTextures(1,&e->cube);
        if(e->panorama) glDeleteTextures(1,&e->panorama);
        memset(e,0,sizeof *e);
    }
    for(int i=0;i<64;i++) {
        LightmapGPU *m=&R3.lightmaps[i]; z_lightmap_free(&m->cpu);
        release_lightmap_texture(m);
        memset(m,0,sizeof *m);
    }
}
static EnvironmentGPU *environment_gpu(const ZScene *scene,ZColor sky) {
    const char *path=scene->lighting3d.environment; EnvironmentGPU *e=&R3.environments[0];
    for(int i=0;i<4;i++) {
        EnvironmentGPU *candidate=&R3.environments[i];
        if(candidate->used && !strcmp(candidate->path,path) && (path[0] || !memcmp(&candidate->sky,&sky,sizeof sky))) { candidate->stamp=++R3.frame; return candidate; }
        if(candidate->stamp<e->stamp) e=candidate;
    }
    z_environment_free(&e->cpu); if(e->cube) glDeleteTextures(1,&e->cube); if(e->panorama) glDeleteTextures(1,&e->panorama);
    memset(e,0,sizeof *e); snprintf(e->path,sizeof e->path,"%s",path); e->sky=sky; e->used=true; e->stamp=++R3.frame;
    if(!path[0] || !z_environment_load(&e->cpu,path)) z_environment_sky(&e->cpu,sky);
    glActiveTexture(GL_TEXTURE0); glGenTextures(1,&e->panorama); glBindTexture(GL_TEXTURE_2D,e->panorama);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGB16F,e->cpu.width,e->cpu.height,0,GL_RGB,GL_FLOAT,e->cpu.rgb);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenTextures(1,&e->cube); glBindTexture(GL_TEXTURE_CUBE_MAP,e->cube);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAX_LEVEL,IBL_LEVELS-1);
    float *pixels=z_alloc(sizeof(float)*IBL_SIZE*IBL_SIZE*4);
    for(int mip=0;mip<IBL_LEVELS;mip++) {
        int size=IBL_SIZE>>mip;
        for(int face=0;face<6;face++) {
            for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
                ZVec3 n=cube_direction(face,2*(x+0.5f)/size-1,2*(y+0.5f)/size-1);
                ZVec3 c=z_environment_prefilter(&e->cpu,n,(float)mip/(IBL_LEVELS-1),128); float *p=pixels+(y*size+x)*4;
                p[0]=c.x; p[1]=c.y; p[2]=c.z; p[3]=1;
            }
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+(GLenum)face,mip,GL_RGBA16F,size,size,0,GL_RGBA,GL_FLOAT,pixels);
        }
    }
    z_free(pixels); return e;
}
static void ensure_brdf(void) {
    if(R3.brdf) return;
    float *pixels=z_alloc(sizeof(float)*64*64*4);
    for(int y=0;y<64;y++) for(int x=0;x<64;x++) {
        ZVec2 v=z_environment_brdf((x+0.5f)/64,(y+0.5f)/64,256); float *p=pixels+(y*64+x)*4; p[0]=v.x; p[1]=v.y; p[2]=0; p[3]=1;
    }
    glGenTextures(1,&R3.brdf); glBindTexture(GL_TEXTURE_2D,R3.brdf);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,64,64,0,GL_RGBA,GL_FLOAT,pixels);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE); z_free(pixels);
}
static LightmapGPU *lightmap_gpu(const char *path,const ZMesh *source,ZMat4 world) {
    LightmapGPU *entry=NULL;
    for(int i=0;i<64;i++) {
        LightmapGPU *m=&R3.lightmaps[i];
        if(m->used && m->source==source && !strcmp(m->path,path) && !memcmp(m->cpu.world.m,world.m,sizeof world.m)) { m->stamp=++R3.frame; m->frame_used=R3.render_frame; return m; }
        if(m->frame_used!=R3.render_frame && (!entry || m->stamp<entry->stamp)) entry=m;
    }
    if(!entry) { R3.stats.dropped_lightmaps++; return NULL; }
    z_lightmap_free(&entry->cpu); release_lightmap_texture(entry); memset(entry,0,sizeof *entry);
    snprintf(entry->path,sizeof entry->path,"%s",path); entry->source=source; entry->used=true; entry->stamp=++R3.frame; entry->frame_used=R3.render_frame;
    if(!z_lightmap_load(&entry->cpu,path,source,world)) { entry->cpu.world=world; Z_WARN("Ignoring missing/stale lightmap '%s'; rebake the static mesh",path); return entry; }
    for(int i=0;i<64;i++) if(R3.lightmaps[i].texture && !strcmp(R3.lightmaps[i].path,path)) { entry->texture=R3.lightmaps[i].texture; break; }
    if(!entry->texture) {
        glGenTextures(1,&entry->texture); glBindTexture(GL_TEXTURE_2D,entry->texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGB16F,entry->cpu.size,entry->cpu.size,0,GL_RGB,GL_FLOAT,entry->cpu.rgb);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    z_free(entry->cpu.rgb); entry->cpu.rgb=NULL;
    return entry;
}
static void pass_indirect_resources(void *ctx) {
    Frame3D *f=ctx; glActiveTexture(GL_TEXTURE0); glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    f->environment=environment_gpu(f->s,f->v->clear); ensure_brdf();
    float probes[Z_LIGHT_PROBES][10][4]={0}; int count=0;
    for(int i=0;i<f->s->count;i++) {
        const ZEntityData *d=&f->s->slots[i]; ZEntity e=z_entity_handle(d,i);
        if(!d->alive||!(d->mask&Z_COMP_LIGHT_PROBE)||!d->light_probe.baked||!z_entity_active_in_hierarchy(f->s,e)||d->light_probe.radius<=0) continue;
        if(count==Z_LIGHT_PROBES) { R3.stats.dropped_probes++; continue; }
        for(int k=0;k<9;k++) { ZVec3 c=z_v3_mul(d->light_probe.sh[k],fmaxf(0,d->light_probe.intensity)); probes[count][k][0]=c.x; probes[count][k][1]=c.y; probes[count][k][2]=c.z; }
        ZVec3 p=z_entity_world_position3(f->s,e); probes[count][9][0]=p.x; probes[count][9][1]=p.y; probes[count][9][2]=p.z; probes[count][9][3]=d->light_probe.radius; count++;
    }
    upload_texture(R3.probes,GL_RGBA32F,GL_RGBA,GL_FLOAT,10,Z_LIGHT_PROBES,probes,true); R3.stats.probes=count;
    for(int i=0;i<f->n;i++) {
        Item *it=&f->items[i];
        if(!it->mr.lightmap[0]||it->bones||it->transparent) continue;
        LightmapGPU *m=lightmap_gpu(it->mr.lightmap,it->mesh,it->model);
        if(m && m->cpu.mesh) { it->mesh=m->cpu.mesh; it->lightmap=m->texture; R3.stats.lightmapped_meshes++; }
    }
}
static void ao_target(Frame3D *f,int index) {
    ZRenderTarget *target=&f->surface->ao[index]; glBindFramebuffer(GL_FRAMEBUFFER,target->fbo); glViewport(0,0,target->color.width,target->color.height);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glDepthMask(GL_FALSE);
    glBindVertexArray(R3.vao); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,f->surface->hdr.depth);
}
static void pass_ssao(void *ctx) {
    Frame3D *f=ctx; const ZLighting3D *s=&f->s->lighting3d; ao_target(f,0); glUseProgram(R3.ssao);
    glUniform1i(U(R3.ssao,"uDepth"),0); set_mat(R3.ssao,"uInvProjection",z_mat4_inverse(f->v->proj)); set_mat(R3.ssao,"uProjection",f->v->proj);
    glUniform1f(U(R3.ssao,"uRadius"),fmaxf(0.001f,s->ssao_radius)); glUniform1f(U(R3.ssao,"uBias"),fmaxf(0,s->ssao_bias)); glUniform1f(U(R3.ssao,"uStrength"),fmaxf(0,s->ssao_strength));
    glDrawArrays(GL_TRIANGLES,0,3);
}
static void pass_ssao_filter(void *ctx) {
    Frame3D *f=ctx; ao_target(f,1); glUseProgram(R3.ao_blur);
    glUniform1i(U(R3.ao_blur,"uDepth"),0); glUniform1i(U(R3.ao_blur,"uAO"),1); set_mat(R3.ao_blur,"uInvProjection",z_mat4_inverse(f->v->proj));
    glActiveTexture(GL_TEXTURE0+1); glBindTexture(GL_TEXTURE_2D,f->surface->ao[0].color.id); glDrawArrays(GL_TRIANGLES,0,3); glActiveTexture(GL_TEXTURE0);
}

static void mesh_setup(Frame3D *f,GLuint P) {
    const ZRenderView3D *v = f->v; LightU L = f->lights;
    scene_target(f);
    glUseProgram(P);
    set_mat(P, "uVP", z_mat4_mul(v->proj, v->view));
    glUniform3f(U(P, "uEye"), v->eye.x, v->eye.y, v->eye.z);
    glUniform3f(U(P, "uAmbient"), L.ambient.x, L.ambient.y, L.ambient.z);
    glUniform3f(U(P, "uSky"), v->clear.r, v->clear.g, v->clear.b);
    glUniform1i(U(P, "uLights"), 4); glUniform1i(U(P, "uTiles"), 5);
    glUniform1i(U(P, "uTileColumns"), R3.tiles.columns);
    glActiveTexture(GL_TEXTURE0 + 4); glBindTexture(GL_TEXTURE_2D, R3.light_data);
    glActiveTexture(GL_TEXTURE0 + 5); glBindTexture(GL_TEXTURE_2D, R3.tile_data);
    const ZLighting3D *settings = &f->s->lighting3d;
    set_mat(P, "uView", v->view);
    glUniformMatrix4fv(U(P, "uShadowMatrices[0]"), Z_SHADOW_LAYERS, GL_FALSE, L.matrices[0].m);
    glUniform1f(U(P, "uShadowTexel"), 1.0f / (R3.shadow_resolution > 0 ? R3.shadow_resolution : 1024));
    glUniform1f(U(P, "uShadowBias"), fmaxf(0, settings->shadow_bias));
    glUniform1f(U(P, "uShadowNormalBias"), fmaxf(0, settings->shadow_normal_bias));
    glUniform1i(U(P, "uTex"), 0); glUniform1i(U(P, "uNormalTex"), 1); glUniform1i(U(P, "uShadowMaps"), 2);
    glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D_ARRAY, R3.shadow_array);
    glUniform1i(U(P, "uEnvironment"), 6); glActiveTexture(GL_TEXTURE0 + 6); glBindTexture(GL_TEXTURE_CUBE_MAP, f->environment->cube);
    glUniform1i(U(P, "uBRDF"), 7); glActiveTexture(GL_TEXTURE0 + 7); glBindTexture(GL_TEXTURE_2D, R3.brdf);
    glUniform1i(U(P, "uAO"), 8); glActiveTexture(GL_TEXTURE0 + 8); glBindTexture(GL_TEXTURE_2D, f->ssao ? f->surface->ao[1].color.id : 0);
    glUniform1i(U(P, "uProbes"), 10); glActiveTexture(GL_TEXTURE0 + 10); glBindTexture(GL_TEXTURE_2D, R3.probes);
    glUniform1i(U(P, "uLightmap"), 11);
    glUniform3fv(U(P, "uEnvironmentSH[0]"), 9, &f->environment->cpu.sh[0].x);
    glUniform1f(U(P, "uEnvironmentIntensity"), fmaxf(0, settings->environment_intensity));
    glUniform1f(U(P, "uEnvironmentRotation"), settings->environment_rotation * Z_DEG2RAD);
    glUniform1f(U(P, "uEnvironmentLOD"), IBL_LEVELS-1);
    glUniform1i(U(P, "uProbeCount"), R3.stats.probes);
    glUniform2f(U(P, "uRenderSize"), (float)f->w, (float)f->h);
    glUniform1i(U(P, "uUseAO"), 0);
    glActiveTexture(GL_TEXTURE0);


}
static void pass_opaque(void *ctx) {
    Frame3D *f = ctx; const ZRenderView3D *v = f->v; scene_target(f);
    glDisable(GL_BLEND); glDepthMask(GL_FALSE);
    if (f->pipeline.settings.sky && v->sky && f->s->lighting3d.environment_sky) {
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glUseProgram(R3.sky);
        set_mat(R3.sky, "uInvVP", z_mat4_inverse(z_mat4_mul(v->proj, v->view)));
        glUniform1i(U(R3.sky, "uEnvironmentSky"), 9);
        glActiveTexture(GL_TEXTURE0 + 9); glBindTexture(GL_TEXTURE_2D, f->environment->panorama); glActiveTexture(GL_TEXTURE0);
        glUniform1f(U(R3.sky, "uIntensity"), fmaxf(0, f->s->lighting3d.environment_intensity));
        glUniform1f(U(R3.sky, "uRotation"), f->s->lighting3d.environment_rotation * Z_DEG2RAD);
        glUniform3f(U(R3.sky, "uEye"), v->eye.x, v->eye.y, v->eye.z);
        glBindVertexArray(R3.vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
    }


    glDepthMask(f->pipeline.settings.depth_prepass?GL_FALSE:GL_TRUE);
    GLenum attachments[3]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2}; glDrawBuffers(f->gbuffer?3:1,attachments);
    submit_opaque(f,false,false,z_mat4_mul(v->proj,v->view));
    glDrawBuffers(1,attachments);
}
static void pass_transparent(void *ctx) {
    Frame3D *f = ctx; const ZScene *s = f->s; const ZRenderView3D *v = f->v; scene_target(f);
    Item *tr = z_alloc(sizeof(Item) * (size_t)(f->n + 1)); int tn = 0;
    for (int i = 0; i < f->n; i++) if (f->items[i].transparent && f->items[i].visible) tr[tn++] = f->items[i];
    qsort(tr, (size_t)tn, sizeof(Item), cmp_far_first);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    for (int i = 0; i < tn; i++) { Item *item=&tr[i]; bind_submission(f,item,item_program(item,false),false,z_mat4_mul(v->proj,v->view)); z_mesh_draw(item->mesh); R3.stats.submitted_triangles += item->mesh->index_count/3; R3.stats.mesh_draw_calls++; }
    z_free(tr);
    {   /* 3D particles: camera-facing quads, depth tested, no depth writes */
        ZVec3 right = z_v3_norm(z_v3(v->view.m[0], v->view.m[4], v->view.m[8])), up = z_v3_norm(z_v3(v->view.m[1], v->view.m[5], v->view.m[9]));
        glUseProgram(R3.bill);
        set_mat(R3.bill, "uVP", z_mat4_mul(v->proj, v->view));
        glUniform1i(U(R3.bill, "uTex"), 0);
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        for (int i = 0; i < s->count; i++) {
            const ZEntityData *d = &s->slots[i];
            if (!d->alive || !(d->mask & Z_COMP_PARTICLES) || !d->particles.mode3d) continue;
            ZEntity e = z_entity_handle(d, i);
            if (!z_entity_active_in_hierarchy(s, e)) continue;
            ZParticleQuad *q;
            int qn = z_particles_quads3d(s, e, &q);
            if (!qn) continue;
            float *vb = z_alloc(sizeof(float) * 9 * 6 * (size_t)qn);
            static const float cx[4] = {-1, 1, 1, -1}, cy[4] = {-1, -1, 1, 1};
            static const int tri[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < qn; k++)
                for (int t = 0; t < 6; t++) {
                    int c = tri[t];
                    float cs = cosf(q[k].rot), sn = sinf(q[k].rot), rx = cx[c] * cs - cy[c] * sn, ry = cx[c] * sn + cy[c] * cs, h = q[k].size * 0.5f;
                    float *o = vb + ((size_t)k * 6 + (size_t)t) * 9;
                    o[0] = q[k].pos.x + (right.x * rx + up.x * ry) * h; o[1] = q[k].pos.y + (right.y * rx + up.y * ry) * h; o[2] = q[k].pos.z + (right.z * rx + up.z * ry) * h;
                    o[3] = (cx[c] + 1) * 0.5f; o[4] = 1.0f - (cy[c] + 1) * 0.5f;
                    o[5] = q[k].color.r; o[6] = q[k].color.g; o[7] = q[k].color.b; o[8] = q[k].color.a;
                }
            const ZTexture *pt = get_tex(d->particles.texture);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, pt ? pt->id : 0);
            glUniform1i(U(R3.bill, "uHasTex"), pt != NULL);
            glBlendFunc(GL_SRC_ALPHA, d->particles.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            glBindVertexArray(R3.bill_vao);
            glBindBuffer(GL_ARRAY_BUFFER, R3.bill_vbo);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(float) * 9 * 6 * (size_t)qn), vb, GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, qn * 6);
            glBindVertexArray(0);
            z_free(vb); z_free(q);
        }
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_TRUE);
    }

}
static void bloom_axis(Frame3D *f, int axis) {
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE);
    glUseProgram(R3.bloom_prog); glUniform1i(U(R3.bloom_prog, "uHDR"), 0); glBindVertexArray(R3.vao);
    ZRenderTarget *target = &f->surface->bloom[axis];
    glBindFramebuffer(GL_FRAMEBUFFER, target->fbo); glViewport(0, 0, target->color.width, target->color.height);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, axis == 0 ? f->surface->hdr.color.id : f->surface->bloom[0].color.id);
    glUniform1f(U(R3.bloom_prog, "uThreshold"), axis == 0 ? fmaxf(0, f->v->bloom_threshold) : -1);
    glUniform2f(U(R3.bloom_prog, "uStep"), axis == 0 ? 1.0f / target->color.width : 0, axis == 1 ? 1.0f / target->color.height : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
static void pass_bloom_horizontal(void *ctx) { bloom_axis(ctx, 0); }
static void pass_bloom_vertical(void *ctx) { bloom_axis(ctx, 1); }
static void pass_post(void *ctx) {
    Frame3D *f = ctx;
    bool fxaa=f->pipeline.settings.post.aa==Z_AA_FXAA||(f->pipeline.settings.post.aa==Z_AA_TAA&&!f->v->history_id);
    if(fxaa) { glBindFramebuffer(GL_FRAMEBUFFER,f->surface->effects.fbo); glViewport(0,0,f->w,f->h); }
    else { glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)f->fbo); glViewport(f->viewport[0], f->viewport[1], f->viewport[2], f->viewport[3]); }
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE);
    glUseProgram(R3.post); glUniform1i(U(R3.post,"uHDR"),0); glUniform1i(U(R3.post,"uBloom"),1);
    glUniform1f(U(R3.post,"uExposure"), (f->v->exposure > 0 ? f->v->exposure : 1)*f->pipeline.settings.exposure);
    glUniform1i(U(R3.post,"uLUT"),2); glActiveTexture(GL_TEXTURE0+2); glBindTexture(GL_TEXTURE_3D,R3.lut_texture);
    glUniform1f(U(R3.post,"uLUTStrength"),R3.lut_texture?f->pipeline.settings.post.lut_strength:0);
    glUniform1f(U(R3.post,"uLUTSize"),(float)R3.lut.size);
    glUniform3fv(U(R3.post,"uLUTMin"),1,R3.lut.domain_min); glUniform3fv(U(R3.post,"uLUTMax"),1,R3.lut.domain_max);
    glUniform1i(U(R3.post,"uToneMapping"),f->pipeline.settings.tone_mapping);
    glUniform1f(U(R3.post,"uBloomK"), f->bloom ? fmaxf(0, f->v->bloom_intensity) : 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,f->surface->hdr.color.id);
    glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, f->bloom ? f->surface->bloom[1].color.id : f->surface->hdr.color.id);
    glBindVertexArray(R3.vao); glDrawArrays(GL_TRIANGLES,0,3);
    if(fxaa) {
        R3.stats.post_passes++;
        glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)f->fbo); glViewport(f->viewport[0],f->viewport[1],f->viewport[2],f->viewport[3]);
        glUseProgram(R3.fxaa_prog); post3d_bind_texture(R3.fxaa_prog,"uSource",0,f->surface->effects.color.id);
        glUniform2f(U(R3.fxaa_prog,"uPixel"),1.0f/f->w,1.0f/f->h); glUniform1i(U(R3.fxaa_prog,"uEnabled"),1); glDrawArrays(GL_TRIANGLES,0,3);
    }
    /* Keep caller depth for subsequent world-space overlays. */
    glBindFramebuffer(GL_READ_FRAMEBUFFER,f->surface->hdr.fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)f->fbo);
    glBlitFramebuffer(0,0,f->w,f->h,f->viewport[0],f->viewport[1],f->viewport[0]+f->viewport[2],f->viewport[1]+f->viewport[3],GL_DEPTH_BUFFER_BIT,GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)f->fbo);
}
ZRender3DStats z_render3d_stats(void) { return R3.stats; }
size_t z_render3d_target_bytes(void){size_t bytes=(size_t)R3.shadow_resolution*R3.shadow_resolution*R3.shadow_capacity*4;for(int i=0;i<MAX_RENDER_SURFACES;i++){RenderSurface*s=&R3.surfaces[i];const ZRenderTarget*targets[]={&s->hdr,&s->bloom[0],&s->bloom[1],&s->ao[0],&s->ao[1],&s->scratch,&s->effects,&s->history};for(int j=0;j<8;j++)if(targets[j]->fbo)bytes+=(size_t)targets[j]->color.width*targets[j]->color.height*(8+(targets[j]->has_depth?4:0));size_t pixels=(size_t)s->hdr.color.width*s->hdr.color.height;if(s->normal)bytes+=pixels*8;if(s->motion)bytes+=pixels*8;if(s->ms_fbo)bytes+=pixels*s->ms_samples*(s->gbuffer?28:12);}return bytes;}

void z_render3d_scene(const ZScene *s, const ZRenderView3D *v, int w, int h) {
    if (!s || !v || w <= 0 || h <= 0) return;
    if (w > 16384 || h > 16384) { Z_ERROR("Forward+ view exceeds supported dimensions"); return; }
    ensure(); memset(&R3.stats,0,sizeof R3.stats); R3.render_frame++;
    if (!R3.mesh || !R3.depth || !R3.sky || !R3.bill || !R3.ssao || !R3.ao_blur || !R3.post || !R3.bloom_prog) return;
    Frame3D frame = {0}; Frame3D *f = &frame; f->s = s; f->v = v; f->w = w; f->h = h;
    if(!frame_pipeline(f)) { Z_ERROR("Invalid render pipeline"); return; }
    GLint read_fbo; glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read_fbo);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&f->fbo); glGetIntegerv(GL_VIEWPORT,f->viewport);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_FRAMEBUFFER_SRGB); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    f->surface = acquire_surface(w, h,s,v->history_id,f->fbo);
    if (!hdr_target(&f->surface->hdr,w,h,true)) goto restore;
    if(!post3d_prepare(f)) goto restore;
    if (f->ssao && (!hdr_target(&f->surface->ao[0], w > 1 ? w/2 : 1, h > 1 ? h/2 : 1, false) || !hdr_target(&f->surface->ao[1], w > 1 ? w/2 : 1, h > 1 ? h/2 : 1, false))) goto restore;
    if (f->bloom && (!hdr_target(&f->surface->bloom[0],w > 1 ? w/2 : 1,h > 1 ? h/2 : 1,false) || !hdr_target(&f->surface->bloom[1],w > 1 ? w/2 : 1,h > 1 ? h/2 : 1,false))) goto restore;
    for(int i=0;i<f->pipeline.pass_count;i++) if((f->pipeline.passes[i].reads|f->pipeline.passes[i].writes)&Z_RENDER_SCRATCH) { if(!hdr_target(&f->surface->scratch,w,h,false)) goto restore; break; }
    z_texture_stream_begin();
    f->n = collect(s,v->stable_detail_eye?v->detail_eye:v->eye,&f->items);
    select_detail(f);
    prepare_materials(f);
    gather_lights(s, &f->lights);
    if (v->default_light && f->lights.count == 0) {
        LightU *L = &f->lights; ZVec3 to = z_v3_norm(z_v3(0.45f,0.8f,0.5f));
        L->pos[0][0]=to.x; L->pos[0][1]=to.y; L->pos[0][2]=to.z; L->pos[0][3]=2;
        L->col[0][0]=L->col[0][1]=L->col[0][2]=2.6f; L->count=1;
        L->ambient=z_v3_add(L->ambient,z_v3(0.3f,0.33f,0.4f));
    }
    ZForwardLight bounds[MAX_LIGHTS];
    for (int i=0;i<f->lights.count;i++) bounds[i]=(ZForwardLight){z_v3(f->lights.pos[i][0],f->lights.pos[i][1],f->lights.pos[i][2]),f->lights.col[i][3],f->lights.pos[i][3]>1.5f};
    if (!z_forward_tiles_build(&R3.tiles,z_mat4_mul(v->proj,v->view),w,h,bounds,f->lights.count)) goto cleanup;
    GLint max_texture; glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max_texture);
    if (R3.tiles.texture_height > max_texture) { Z_ERROR("Forward+ tile list exceeds texture limits"); goto cleanup; }
    R3.stats.lights=f->lights.count; R3.stats.tiles=R3.tiles.columns*R3.tiles.rows;
    R3.stats.light_indices=R3.tiles.index_count; R3.stats.max_lights_per_tile=R3.tiles.max_lights;
    ZRenderGraph g; z_rg_init(&g);
    int shadow=z_rg_resource(&g,"shadow maps",!f->pipeline.settings.shadows), depth=z_rg_resource(&g,"scene depth",false);
    int hdr=z_rg_resource(&g,"linear HDR",false), lights=z_rg_resource(&g,"tile light lists",false);
    int indirect=z_rg_resource(&g,"IBL probes lightmaps",false), ao_raw=z_rg_resource(&g,"SSAO raw",false), ao=z_rg_resource(&g,"SSAO filtered",!f->ssao);
    int bloom_x=z_rg_resource(&g,"HDR bloom horizontal",false);
    int bloom=z_rg_resource(&g,"HDR bloom",false), output=z_rg_resource(&g,"caller framebuffer",true);
    int normals=z_rg_resource(&g,"world normals and roughness",false), motion=z_rg_resource(&g,"motion and metallic",false);
    int history=z_rg_resource(&g,"previous temporal HDR and depth",true);
    int scratch=z_rg_resource(&g,"extension scratch",false); int resources[6]={hdr,depth,ao,shadow,output,scratch};
    z_rg_pass(&g,"IBL and baked resources",0,Z_RG_BIT(indirect),pass_indirect_resources,f);
    if(f->pipeline.settings.shadows) z_rg_pass(&g,"shadows",0,Z_RG_BIT(shadow),pass_shadows,f);
    z_rg_pass(&g,"depth prepass",0,Z_RG_BIT(depth)|Z_RG_BIT(hdr)|Z_RG_BIT(normals)|Z_RG_BIT(motion),pass_depth,f);
    if(f->surface->ms_samples) z_rg_pass(&g,"MSAA depth resolve",Z_RG_BIT(depth)|Z_RG_BIT(hdr),Z_RG_BIT(depth)|Z_RG_BIT(hdr),post3d_resolve,f);
    pipeline_stage(&g,f,Z_RENDER_AFTER_DEPTH,resources);
    if(f->ssao) {
        z_rg_pass(&g,"SSAO",Z_RG_BIT(depth),Z_RG_BIT(ao_raw),pass_ssao,f);
        z_rg_pass(&g,"SSAO bilateral filter",Z_RG_BIT(depth)|Z_RG_BIT(ao_raw),Z_RG_BIT(ao),pass_ssao_filter,f);
    }
    z_rg_pass(&g,"Forward+ light lists",Z_RG_BIT(shadow),Z_RG_BIT(lights),pass_lights,f);
    pipeline_stage(&g,f,Z_RENDER_BEFORE_OPAQUE,resources);
    z_rg_pass(&g,"sky and opaque",Z_RG_BIT(indirect)|(f->ssao?Z_RG_BIT(ao):0)|Z_RG_BIT(hdr)|Z_RG_BIT(depth)|Z_RG_BIT(shadow)|Z_RG_BIT(lights),Z_RG_BIT(hdr)|Z_RG_BIT(normals)|Z_RG_BIT(motion)|(!f->pipeline.settings.depth_prepass?Z_RG_BIT(depth):0),pass_opaque,f);
    if(f->surface->ms_samples) z_rg_pass(&g,"MSAA opaque resolve",Z_RG_BIT(hdr)|Z_RG_BIT(depth),Z_RG_BIT(hdr)|Z_RG_BIT(depth),post3d_resolve,f);
    pipeline_stage(&g,f,Z_RENDER_AFTER_OPAQUE,resources);
    if(f->pipeline.settings.transparent) z_rg_pass(&g,"transparent and particles",Z_RG_BIT(indirect)|Z_RG_BIT(depth)|Z_RG_BIT(shadow)|Z_RG_BIT(lights)|Z_RG_BIT(hdr),Z_RG_BIT(hdr),pass_transparent,f);
    if(f->surface->ms_samples) z_rg_pass(&g,"MSAA color resolve",Z_RG_BIT(hdr)|Z_RG_BIT(depth),Z_RG_BIT(hdr)|Z_RG_BIT(depth),post3d_resolve,f);
    pipeline_stage(&g,f,Z_RENDER_AFTER_TRANSPARENT,resources);
    pipeline_stage(&g,f,Z_RENDER_BEFORE_POST,resources);
    const ZPost3D *post=&f->pipeline.settings.post;
    uint32_t screen=Z_RG_BIT(hdr)|Z_RG_BIT(depth),geometry=screen|Z_RG_BIT(normals)|Z_RG_BIT(motion);
    if(post->ssr) z_rg_pass(&g,"screen-space reflections",geometry,Z_RG_BIT(hdr),post3d_ssr,f);
    if(post->fog) z_rg_pass(&g,"volumetric height fog",screen|Z_RG_BIT(shadow),Z_RG_BIT(hdr),post3d_fog,f);
    if(post->aa==Z_AA_TAA) z_rg_pass(&g,"TAA reprojection and history",geometry|Z_RG_BIT(history),Z_RG_BIT(hdr)|Z_RG_BIT(history),post3d_taa,f);
    if(post->motion_blur) z_rg_pass(&g,"motion blur",geometry,Z_RG_BIT(hdr),post3d_motion_blur,f);
    if(post->dof) z_rg_pass(&g,"depth of field",screen,Z_RG_BIT(hdr),post3d_dof,f);
    if (f->bloom) {
        z_rg_pass(&g,"HDR bloom horizontal",Z_RG_BIT(hdr),Z_RG_BIT(bloom_x),pass_bloom_horizontal,f);
        z_rg_pass(&g,"HDR bloom vertical",Z_RG_BIT(bloom_x),Z_RG_BIT(bloom),pass_bloom_vertical,f);
    }
    z_rg_pass(&g,"post and present",Z_RG_BIT(hdr)|Z_RG_BIT(depth)|(f->bloom?Z_RG_BIT(bloom):0),Z_RG_BIT(output),pass_post,f);
    pipeline_stage(&g,f,Z_RENDER_AFTER_POST,resources);
    if (!z_rg_execute(&g)) Z_ERROR("Render graph: %s",g.error);
    else { R3.stats.passes=g.pass_count; post3d_remember(f); }
cleanup:;
    Item *items=f->items; int n=f->n;
    for (int i = 0; i < n; i++) {   /* skin matrix arrays are shared between the parts of one entity */
        if (!items[i].bones) continue;
        ZMat4 *b = items[i].bones;
        for (int k = i; k < n; k++) if (items[k].bones == b) items[k].bones = NULL;
        z_free(b);
    }
    z_free(items);
    ZTextureStreamStats streaming=z_texture_stream_stats();R3.stats.streamed_texture_bytes=streaming.resident_bytes;R3.stats.streamed_texture_uploads=streaming.uploads;

restore:
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)f->fbo); glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read_fbo);
    glViewport(f->viewport[0],f->viewport[1],f->viewport[2],f->viewport[3]);
    for (int unit=15;unit>=0;unit--) { glActiveTexture(GL_TEXTURE0+(GLenum)unit); glBindTexture(GL_TEXTURE_2D,0); if(unit==2) { glBindTexture(GL_TEXTURE_3D,0); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE,0); } if(unit==6) glBindTexture(GL_TEXTURE_CUBE_MAP,0); if(unit==2) glBindTexture(GL_TEXTURE_2D_ARRAY,0); }
    glBindVertexArray(0); glUseProgram(0); glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (srgb) glEnable(GL_FRAMEBUFFER_SRGB);
}

ZRenderView3D z_render3d_view_from_camera(const ZScene *s, ZEntity cam, float aspect) {
    ZRenderView3D v;
    memset(&v, 0, sizeof v);
    const ZEntityData *d = z_entity_get_const(s, cam);
    ZMat4 world = z_entity_world_matrix(s, cam);
    v.proj = z_mat4_mul(z_camera_view_proj(s, cam, aspect), z_mat4_identity());
    v.view = z_mat4_inverse_affine(world);
    /* z_camera_view_proj already contains the view; split it back out for the shader (proj = vp * inverse(view)) */
    v.proj = z_mat4_mul(z_camera_view_proj(s, cam, aspect), world);
    v.eye = z_v3(world.m[12], world.m[13], world.m[14]);
    v.clear = d ? d->camera.clear_color : (ZColor){0.4f, 0.5f, 0.7f, 1};
    v.history_id = (uint64_t)cam + 1;
    v.sky = true;
    static double shader_epoch=0; if(shader_epoch==0) shader_epoch=z_time_now(); v.time=(float)(z_time_now()-shader_epoch);
    if (d && d->camera.fx.enabled && d->camera.fx.bloom) {
        v.bloom_intensity = d->camera.fx.bloom_intensity; v.bloom_threshold = d->camera.fx.bloom_threshold;
    }
    return v;
}

void z_scene_render_3d(const ZScene *s, ZEntity cam, int w, int h) {
    ZRenderView3D v = z_render3d_view_from_camera(s, cam, h > 0 ? (float)w / (float)h : 1.0f);
    z_render3d_scene(s, &v, w, h);
}

/* ------------------------------------------------------------------- picking */

bool z_entity_mesh_bounds(const ZScene *s, ZEntity e, ZVec3 *bmin, ZVec3 *bmax) {
    const ZEntityData *d = z_entity_get_const(s, e);
    if (!d || !(d->mask & Z_COMP_MESH)) return false;
    ZMat4 w = z_entity_world_matrix(s, e);
    if (z_model_is_path(d->mesh.mesh)) {
        const ZModel *md = z_model_get(d->mesh.mesh);
        if (!md) return false;
        ZVec3 lo = z_v3(1e30f, 1e30f, 1e30f), hi = z_v3(-1e30f, -1e30f, -1e30f);
        for (int c = 0; c < 8; c++) {
            ZVec3 p = z_mat4_point3(w, z_v3((c & 1) ? md->bounds_max.x : md->bounds_min.x, (c & 2) ? md->bounds_max.y : md->bounds_min.y, (c & 4) ? md->bounds_max.z : md->bounds_min.z));
            for (int k = 0; k < 3; k++) { (&lo.x)[k] = fminf((&lo.x)[k], (&p.x)[k]); (&hi.x)[k] = fmaxf((&hi.x)[k], (&p.x)[k]); }
        }
        if (bmin) *bmin = lo;
        if (bmax) *bmax = hi;
        return true;
    }
    const ZMesh *m = z_mesh_get(d->mesh.mesh);
    if (!m) return false;
    ZVec3 mesh_min=m->bounds_min,mesh_max=m->bounds_max;
    const ZSceneOptimization *o=&d->mesh.optimization;
    if(o->vegetation_count>0) {
        float minscale=isfinite(o->vegetation_scale_min)&&o->vegetation_scale_min>0?o->vegetation_scale_min:1;
        float scale=isfinite(o->vegetation_scale_max)&&o->vegetation_scale_max>=minscale?o->vegetation_scale_max:minscale;
        float x=fmaxf(fabsf(mesh_min.x),fabsf(mesh_max.x)),z=fmaxf(fabsf(mesh_min.z),fabsf(mesh_max.z));
        float r=sqrtf(x*x+z*z)*scale;
        float ax=isfinite(o->vegetation_area.x)?fmaxf(0,o->vegetation_area.x)*.5f:0;
        float az=isfinite(o->vegetation_area.y)?fmaxf(0,o->vegetation_area.y)*.5f:0;
        mesh_min=z_v3(-ax-r,fminf(mesh_min.y*minscale,mesh_min.y*scale),-az-r);
        mesh_max=z_v3(ax+r,fmaxf(mesh_max.y*minscale,mesh_max.y*scale),az+r);
    }
    ZVec3 lo = z_v3(1e30f, 1e30f, 1e30f), hi = z_v3(-1e30f, -1e30f, -1e30f);
    for (int c = 0; c < 8; c++) {
        ZVec3 p = z_mat4_point3(w, z_v3((c & 1) ? mesh_max.x : mesh_min.x, (c & 2) ? mesh_max.y : mesh_min.y, (c & 4) ? mesh_max.z : mesh_min.z));
        for (int k = 0; k < 3; k++) { (&lo.x)[k] = fminf((&lo.x)[k], (&p.x)[k]); (&hi.x)[k] = fmaxf((&hi.x)[k], (&p.x)[k]); }
    }
    if (bmin) *bmin = lo;
    if (bmax) *bmax = hi;
    return true;
}

ZEntity z_scene_pick_mesh(const ZScene *s, ZVec3 origin, ZVec3 dir, float *out) {
    ZEntity best = Z_NULL_ENTITY;
    float bd = 1e30f;
    for (int i = 0; i < s->count; i++) {
        const ZEntityData *d = &s->slots[i];
        if (!d->alive || !(d->mask & (Z_COMP_MESH | Z_COMP_TERRAIN))) continue;
        ZEntity e = z_entity_handle(d, i);
        if (!z_entity_active_in_hierarchy(s, e)) continue;
        if (d->mask & Z_COMP_TERRAIN) {
            ZMat4 w = z_entity_world_matrix(s, e);
            float t;
            if (z_terrain_raycast(&d->terrain, w, z_mat4_inverse(w), origin, dir, 2000.0f, &t, NULL) && t < bd) { bd = t; best = e; }
            continue;
        }
        if (z_model_is_path(d->mesh.mesh)) {   /* models are picked by their bounding box */
            ZVec3 lo, hi;
            if (!z_entity_mesh_bounds(s, e, &lo, &hi)) continue;
            float t0 = 0, t1 = 1e30f;
            bool hit = true;
            for (int k = 0; k < 3 && hit; k++) {
                float o = (&origin.x)[k], dd = (&dir.x)[k];
                if (fabsf(dd) < 1e-8f) { if (o < (&lo.x)[k] || o > (&hi.x)[k]) hit = false; continue; }
                float ta = ((&lo.x)[k] - o) / dd, tb = ((&hi.x)[k] - o) / dd;
                if (ta > tb) { float tt = ta; ta = tb; tb = tt; }
                t0 = fmaxf(t0, ta); t1 = fminf(t1, tb);
                if (t0 > t1) hit = false;
            }
            if (hit && t0 < bd) { bd = t0; best = e; }
            continue;
        }
        const ZMesh *m = z_mesh_get(d->mesh.mesh);
        if (!m) continue;
        ZMat4 world=z_entity_world_matrix(s,e);const ZSceneOptimization *opt=&d->mesh.optimization;
        int count=opt->vegetation_count>0?opt->vegetation_count:1;if(count>Z_VEGETATION_MAX)count=Z_VEGETATION_MAX;
        for(int instance=0;instance<count;instance++) {
            ZMat4 model=opt->vegetation_count>0?z_mat4_mul(world,z_vegetation_transform(opt,instance)):world;
            ZMat4 inv=z_mat4_inverse(model);
            ZVec3 lo=z_mat4_point3(inv,origin),ld=z_mat4_dir3(inv,dir); /* preserve world-space t */
            float t=z_mesh_raycast(m,lo,ld);if(t>0&&t<bd){bd=t;best=e;}
        }
    }
    if (out) *out = bd;
    return best;
}
