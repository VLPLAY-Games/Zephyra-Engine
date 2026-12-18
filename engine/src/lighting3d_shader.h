/* Embedded GLSL 330 lighting kernels. */
#define LIGHTING3D_GLSL \
    "uniform sampler2DArray uShadowMaps;\n" \
    "uniform mat4 uShadowMatrices[32];\n" \
    "uniform mat4 uView;\n" \
    "uniform float uShadowTexel, uShadowBias, uShadowNormalBias;\n" \
    "uniform samplerCube uEnvironment;\n" \
    "uniform sampler2D uBRDF, uAO, uProbes, uLightmap;\n" \
    "uniform vec3 uEnvironmentSH[9];\n" \
    "uniform float uEnvironmentIntensity, uEnvironmentRotation, uEnvironmentLOD;\n" \
    "uniform int uProbeCount, uUseAO, uHasLightmap;\n" \
    "uniform vec2 uRenderSize;\n" \
    "vec3 environmentDirection(vec3 d) {\n" \
    "    float a = -uEnvironmentRotation;\n" \
    "    return vec3(cos(a)*d.x+sin(a)*d.z,d.y,-sin(a)*d.x+cos(a)*d.z);\n" \
    "}\n" \
    "void shBasis(vec3 n, out float b[9]) {\n" \
    "    b[0]=0.282094792; b[1]=0.488602512*n.y; b[2]=0.488602512*n.z; b[3]=0.488602512*n.x;\n" \
    "    b[4]=1.092548431*n.x*n.y; b[5]=1.092548431*n.y*n.z; b[6]=0.315391565*(3.0*n.z*n.z-1.0);\n" \
    "    b[7]=1.092548431*n.x*n.z; b[8]=0.546274215*(n.x*n.x-n.y*n.y);\n" \
    "}\n" \
    "vec3 diffuseEnvironment(vec3 n, vec3 position) {\n" \
    "    float basis[9]; shBasis(environmentDirection(n),basis); vec3 e=vec3(0);\n" \
    "    for(int k=0;k<9;k++) e+=uEnvironmentSH[k]*basis[k]*(k==0?3.14159265:k<4?2.0943951:0.78539816);\n" \
    "    e=max(e,vec3(0))*uEnvironmentIntensity;\n" \
    "    shBasis(n,basis); vec3 probes=vec3(0); float weights=0.0, coverage=0.0;\n" \
    "    for(int i=0;i<uProbeCount;i++) {\n" \
    "        vec4 p=texelFetch(uProbes,ivec2(9,i),0); float distance=length(position-p.xyz);\n" \
    "        if(distance>=p.w || p.w<=0.0) continue;\n" \
    "        float fade=smoothstep(0.0,0.2,1.0-distance/p.w); coverage=max(coverage,fade); float weight=fade/max(distance*distance,0.01); vec3 c=vec3(0);\n" \
    "        for(int k=0;k<9;k++) c+=texelFetch(uProbes,ivec2(k,i),0).rgb*basis[k]*(k==0?3.14159265:k<4?2.0943951:0.78539816);\n" \
    "        probes+=max(c,vec3(0))*weight; weights+=weight;\n" \
    "    }\n" \
    "    return mix(e,probes/max(weights,0.00001),coverage);\n" \
    "}\n" \
    "float shadowLayer(int layer,vec3 position,float nl) {\n" \
    "    vec4 projected=uShadowMatrices[layer]*vec4(position,1.0);\n" \
    "    if(projected.w<=0.0) return 1.0;\n" \
    "    vec3 p=projected.xyz/projected.w*0.5+0.5;\n" \
    "    if(any(lessThan(p,vec3(0)))||any(greaterThan(p,vec3(1)))) return 1.0;\n" \
    "    float bias=max(uShadowNormalBias*(1.0-nl),uShadowBias), visibility=0.0;\n" \
    "    for(int x=-1;x<=1;x++) for(int y=-1;y<=1;y++) {\n" \
    "        vec2 uv=p.xy+vec2(x,y)*uShadowTexel;\n" \
    "        visibility+=(p.z-bias>texture(uShadowMaps,vec3(uv,float(layer))).r)?0.0:1.0;\n" \
    "    }\n" \
    "    return visibility/9.0;\n" \
    "}\n" \
    "float lightShadow(int light,vec3 position,float nl) {\n" \
    "    vec4 info=texelFetch(uLights,ivec2(4,light),0);\n" \
    "    int base=int(info.x),count=int(info.y); if(base<0||count==0) return 1.0;\n" \
    "    if(info.z>1.5) {\n" \
    "        float depth=-(uView*vec4(position,1)).z;\n" \
    "        vec4 splits=texelFetch(uLights,ivec2(5,light),0);\n" \
    "        if(depth>splits.w) return 1.0;\n" \
    "        int cascade=depth<splits.x?0:depth<splits.y?1:depth<splits.z?2:3;\n" \
    "        float visibility=shadowLayer(base+cascade,position,nl);\n" \
    "        float start=cascade==0?0.0:splits[cascade-1],end=splits[cascade];\n" \
    "        float blend=smoothstep(mix(start,end,0.9),end,depth);\n" \
    "        if(cascade<3) visibility=mix(visibility,shadowLayer(base+cascade+1,position,nl),blend);\n" \
    "        else visibility=mix(visibility,1.0,blend);\n" \
    "        return visibility;\n" \
    "    }\n" \
    "    if(count==6) {\n" \
    "        vec3 delta=position-texelFetch(uLights,ivec2(0,light),0).xyz,a=abs(delta); int face;\n" \
    "        if(a.x>=a.y && a.x>=a.z) face=delta.x>0.0?0:1;\n" \
    "        else if(a.y>=a.z) face=delta.y>0.0?2:3;\n" \
    "        else face=delta.z>0.0?4:5;\n" \
    "        return shadowLayer(base+face,position,nl);\n" \
    "    }\n" \
    "    return shadowLayer(base,position,nl);\n" \
    "}\n"
static const char *FS_SSAO =
    "#version 330 core\n"
    "in vec2 vP; out vec4 oCol;\n"
    "uniform sampler2D uDepth;\n"
    "uniform mat4 uInvProjection,uProjection;\n"
    "uniform float uRadius,uBias,uStrength;\n"
    "vec3 position(vec2 uv) { float d=texture(uDepth,uv).r; vec4 p=uInvProjection*vec4(uv*2.0-1.0,d*2.0-1.0,1); return p.xyz/p.w; }\n"
    "void main() {\n"
    "    vec2 uv=vP*0.5+0.5;\n"
    "    if(texture(uDepth,uv).r>=0.999999) { oCol=vec4(1); return; }\n"
    "    vec3 p=position(uv),dx=dFdx(p),dy=dFdy(p),n=normalize(cross(dx,dy));\n"
    "    if(dot(n,-p)<0.0) n=-n;\n"
    "    float angle=6.2831853*fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);\n"
    "    vec3 random=vec3(cos(angle),sin(angle),0),t=normalize(random-n*dot(random,n)),b=cross(n,t);\n"
    "    float occlusion=0.0;\n"
    "    for(int i=0;i<24;i++) {\n"
    "        float u=(float(i)+0.5)/24.0,phi=float(i)*2.39996323;\n"
    "        vec3 h=vec3(sqrt(u)*cos(phi),sqrt(u)*sin(phi),sqrt(1.0-u));\n"
    "        float scale=mix(0.1,1.0,u*u);\n"
    "        vec3 samplePosition=p+mat3(t,b,n)*h*uRadius*scale;\n"
    "        vec4 clip=uProjection*vec4(samplePosition,1); vec2 sampleUV=clip.xy/clip.w*0.5+0.5;\n"
    "        if(any(lessThan(sampleUV,vec2(0)))||any(greaterThan(sampleUV,vec2(1)))) continue;\n"
    "        if(texture(uDepth,sampleUV).r>=0.999999) continue;\n"
    "        float z=position(sampleUV).z;\n"
    "        float range=smoothstep(0.0,1.0,uRadius/max(abs(p.z-z),0.0001));\n"
    "        occlusion+=(z>=samplePosition.z+uBias?1.0:0.0)*range;\n"
    "    }\n"
    "    float ao=clamp(1.0-uStrength*occlusion/24.0,0.0,1.0); oCol=vec4(ao,ao,ao,1);\n"
    "}\n"
    ;
static const char *FS_AO_BLUR =
    "#version 330 core\n"
    "in vec2 vP; out vec4 oCol;\n"
    "uniform sampler2D uDepth,uAO;\n"
    "uniform mat4 uInvProjection;\n"
    "float viewZ(vec2 uv) { float z=texture(uDepth,uv).r; vec4 p=uInvProjection*vec4(uv*2.0-1.0,z*2.0-1.0,1); return p.z/p.w; }\n"
    "void main() {\n"
    "    vec2 uv=vP*0.5+0.5,stepUV=1.0/vec2(textureSize(uAO,0)); float center=viewZ(uv),sum=0.0,weight=0.0;\n"
    "    for(int x=-2;x<=2;x++) for(int y=-2;y<=2;y++) {\n"
    "        vec2 p=uv+vec2(x,y)*stepUV;\n"
    "        float w=exp(-float(x*x+y*y)/4.0)*exp(-abs(viewZ(p)-center)*20.0);\n"
    "        sum+=texture(uAO,p).r*w; weight+=w;\n"
    "    }\n"
    "    oCol=vec4(vec3(sum/max(weight,0.0001)),1);\n"
    "}\n"
    ;
