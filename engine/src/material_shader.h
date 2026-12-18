/* Shared ABI for hand-authored GLSL and generated material graphs. */
#define ZM_DECL \
    "uniform float uZMTime; uniform vec4 uZMParameters[16]; uniform float uZMAlphaCutoff;\n" \
    "uniform sampler2D uZMTexture0,uZMTexture1,uZMTexture2,uZMTexture3;\n" \
    "struct ZMInput { vec3 position,localPosition,normal,view; vec2 uv; mat3 tangentToWorld; };\n" \
    "struct ZMSurface { vec4 color; vec3 emission; float metallic,roughness; vec3 normal; float alphaClip; };\n" \
    "vec3 zmNormalize(vec3 v){ return dot(v,v)>1e-12 ? normalize(v) : vec3(0,0,1); }\n" \
    "vec4 zmSafeDenominator(vec4 v){ return mix(vec4(-1),vec4(1),step(vec4(0),v))*max(abs(v),vec4(0.00001)); }\n" \
    "vec4 zmSRGB(vec4 c){ return vec4(pow(max(c.rgb,vec3(0)),vec3(2.2)),c.a); }\n"
#define ZM_DEFAULT_HOOKS \
    "/*ZM_BEGIN*/\n" \
    "void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){}\n" \
    "void zMaterialSurface(ZMInput i,inout ZMSurface m){}\n" \
    "/*ZM_END*/\n"
