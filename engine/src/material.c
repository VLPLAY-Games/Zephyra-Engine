#include "zephyra/material.h"
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>

static const ZMaterialNodeDef definitions[ZMN_COUNT]={
    {"output","PBR Surface",8,{"Base Color","Emission","Metallic","Roughness","World Normal","Opacity","Alpha Clip","Vertex Offset"}},
    {"constant","Constant RGBA",0,{0}},{"parameter","Parameter",0,{0}},{"uv","UV",0,{0}},{"time","Time",0,{0}},
    {"position","Local Position",0,{0}},{"world","World Position",0,{0}},{"normal","Normal",0,{0}},{"view","View Direction",0,{0}},
    {"base_color","Base Color",0,{0}},{"emission","Emission",0,{0}},{"metallic","Metallic",0,{0}},{"roughness","Roughness",0,{0}},
    {"texture","Texture Sample",1,{"UV"}},{"add","Add",2,{"A","B"}},{"subtract","Subtract",2,{"A","B"}},
    {"multiply","Multiply",2,{"A","B"}},{"divide","Divide",2,{"A","B"}},{"mix","Mix",3,{"A","B","Factor (.x)"}},
    {"clamp","Clamp",3,{"Value","Minimum","Maximum"}},{"power","Power",2,{"Base","Exponent"}},
    {"sine","Sine",1,{"Value"}},{"cosine","Cosine",1,{"Value"}},{"abs","Absolute",1,{"Value"}},
    {"fract","Fraction",1,{"Value"}},{"one_minus","One Minus",1,{"Value"}},{"normalize","Normalize XYZ",1,{"Value"}},
    {"dot","Dot XYZ",2,{"A","B"}},{"smoothstep","Smoothstep",3,{"Edge 0","Edge 1","Value"}},
    {"channel","Channel",1,{"RGBA"}},{"combine","Combine",4,{"R (.x)","G (.x)","B (.x)","A (.x)"}},
    {"checker","Checker",2,{"UV","Scale (.x)"}},{"fresnel","Fresnel",1,{"Power (.x)"}},{"normal_map","Tangent Normal Map",2,{"RGB","Strength (.x)"}}
};
const ZMaterialNodeDef *z_material_node_def(ZMaterialNodeType type) { return type>=0&&type<ZMN_COUNT?&definitions[type]:NULL; }
uint64_t z_material_hash(const void *bytes,size_t size) {
    uint64_t h=UINT64_C(14695981039346656037); const unsigned char *p=bytes;
    for(size_t i=0;i<size;i++) { h^=p[i]; h*=UINT64_C(1099511628211); } return h;
}
void z_material_defaults(ZMaterial *m) {
    memset(m,0,sizeof *m); snprintf(m->name,sizeof m->name,"Material"); m->color=Z_COLOR_WHITE; m->emission=(ZColor){0,0,0,1};
    m->roughness=0.6f; m->alpha_cutoff=0.5f; m->instancing=true;
}
void z_material_graph_init(ZMaterialGraph *g,const char *name) { memset(g,0,sizeof *g); snprintf(g->name,sizeof g->name,"%s",name?name:"Shader"); g->next_id=1; z_material_graph_add(g,ZMN_OUTPUT,500,40); }
ZMaterialNode *z_material_graph_node(ZMaterialGraph *g,int id) { for(int i=0;i<g->count;i++) if(g->nodes[i].id==id) return &g->nodes[i]; return NULL; }
static int node_index(const ZMaterialGraph *g,int id) { for(int i=0;i<g->count;i++) if(g->nodes[i].id==id) return i; return -1; }
int z_material_graph_add(ZMaterialGraph *g,ZMaterialNodeType type,float x,float y) {
    if(g->count>=Z_MATERIAL_NODES||!z_material_node_def(type)||g->next_id<=0||g->next_id>=1000000) return -1;
    ZMaterialNode *n=&g->nodes[g->count++]; memset(n,0,sizeof *n); n->id=g->next_id++; n->type=type; n->x=x; n->y=y;
    for(int k=0;k<8;k++) n->input[k]=-1;
    n->value[3]=1; return n->id;
}
void z_material_graph_remove(ZMaterialGraph *g,int id) {
    int index=node_index(g,id); if(index<0) return;
    for(int i=0;i<g->count;i++) for(int k=0;k<8;k++) if(g->nodes[i].input[k]==id) g->nodes[i].input[k]=-1;
    memmove(&g->nodes[index],&g->nodes[index+1],sizeof(ZMaterialNode)*(size_t)(g->count-index-1)); g->count--;
}
static bool fail(char *error,const char *format,...) { if(error) { va_list args; va_start(args,format); vsnprintf(error,Z_MATERIAL_ERROR,format,args); va_end(args); } return false; }
static bool visit(const ZMaterialGraph *g,int index,int state[Z_MATERIAL_NODES],char *error) {
    if(state[index]==1) return fail(error,"Cycle at node %d",g->nodes[index].id);
    if(state[index]==2) return true;
    state[index]=1; const ZMaterialNode *n=&g->nodes[index];
    for(int k=0;k<definitions[n->type].inputs;k++) if(n->input[k]>=0) {
        int up=node_index(g,n->input[k]); if(up<0) return fail(error,"Missing source %d at node %d input %d",n->input[k],n->id,k);
        if(g->nodes[up].type==ZMN_OUTPUT) return fail(error,"Surface output cannot be used as an input");
        if(!visit(g,up,state,error)) return false;
    }
    state[index]=2; return true;
}
bool z_material_graph_validate(const ZMaterialGraph *g,char *error) {
    if(error) error[0]=0;
    if(!g||g->count<1||g->count>Z_MATERIAL_NODES) return fail(error,"Invalid graph size");
    int outputs=0,state[Z_MATERIAL_NODES]={0},parameters[16]; for(int i=0;i<16;i++) parameters[i]=-1;
    for(int i=0;i<g->count;i++) {
        const ZMaterialNode *n=&g->nodes[i]; if(!z_material_node_def(n->type)||n->id<1||n->id>=1000000) return fail(error,"Invalid node");
        for(int j=0;j<i;j++) if(n->id==g->nodes[j].id) return fail(error,"Duplicate node ID %d",n->id);
        outputs+=n->type==ZMN_OUTPUT;
        for(int k=0;k<8;k++) if(n->input[k]<-1) return fail(error,"Invalid input ID at node %d",n->id);
        for(int k=0;k<4;k++) if(!isfinite(n->value[k])) return fail(error,"Non-finite value at node %d",n->id);
        if(!isfinite(n->x)||!isfinite(n->y)) return fail(error,"Invalid node position");
        if((n->type==ZMN_PARAMETER&&(n->slot<0||n->slot>=16))||(n->type==ZMN_TEXTURE&&(n->slot<0||n->slot>=4))||(n->type==ZMN_CHANNEL&&(n->slot<0||n->slot>3))) return fail(error,"Invalid slot at node %d",n->id);
        if(n->type==ZMN_PARAMETER) {
            int previous=parameters[n->slot];
            if(previous>=0 && (memcmp(n->value,g->nodes[previous].value,sizeof n->value)||strcmp(n->name,g->nodes[previous].name))) return fail(error,"Parameter slot %d has conflicting definitions",n->slot);
            parameters[n->slot]=i;
        }
        for(int k=definitions[n->type].inputs;k<8;k++) if(n->input[k]!=-1) return fail(error,"Unused input at node %d",n->id);
    }
    if(outputs!=1) return fail(error,"Graph needs exactly one PBR Surface output");
    for(int i=0;i<g->count;i++) if(!visit(g,i,state,error)) return false;
    return true;
}
bool z_material_graph_connect(ZMaterialGraph *g,int from,int to,int input,char *error) {
    ZMaterialNode *n=z_material_graph_node(g,to),*source=z_material_graph_node(g,from);
    if(!n||!source||input<0||input>=definitions[n->type].inputs||source->type==ZMN_OUTPUT) return fail(error,"Invalid connection");
    int old=n->input[input]; n->input[input]=from; if(z_material_graph_validate(g,error)) return true; n->input[input]=old; return false;
}
typedef struct Text { char *data; size_t length,capacity; bool failed; } Text;
static void append(Text *t,const char *format,...) {
    if(t->failed) return;
    va_list args; va_start(args,format); va_list copy; va_copy(copy,args); int bytes=vsnprintf(NULL,0,format,copy); va_end(copy);
    if(bytes<0||t->length+(size_t)bytes>1024*1024) { t->failed=true; va_end(args); return; }
    size_t needed=t->length+(size_t)bytes+1; if(needed>t->capacity) { t->capacity=needed*2; t->data=z_realloc(t->data,t->capacity); }
    vsnprintf(t->data+t->length,t->capacity-t->length,format,args); t->length+=(size_t)bytes; va_end(args);
}
static void literal(char out[160],const float value[4]) {
    snprintf(out,160,"vec4(%.9e,%.9e,%.9e,%.9e)",value[0],value[1],value[2],value[3]);
}
/* Stage-local DFS emits each reachable expression once. Unconnected operations
 * get explicit neutral defaults rather than depending on undefined GLSL values. */
static bool emit(const ZMaterialGraph *g,int index,bool vertex,int seen[128],Text *t,char *error) {
    if(seen[index]) return true;
    const ZMaterialNode *n=&g->nodes[index];
    if(vertex&&(n->type==ZMN_WORLD_POSITION||n->type==ZMN_VIEW||n->type==ZMN_BASE_COLOR||n->type==ZMN_EMISSION||n->type==ZMN_METALLIC||n->type==ZMN_ROUGHNESS||n->type==ZMN_FRESNEL||n->type==ZMN_NORMAL_MAP)) return fail(error,"Node %d (%s) is not valid in the vertex graph",n->id,definitions[n->type].name);
    char input[8][160];
    for(int k=0;k<8;k++) {
        if(n->input[k]>=0) { int up=node_index(g,n->input[k]); if(!emit(g,up,vertex,seen,t,error)) return false; snprintf(input[k],sizeof input[k],"n%d",n->input[k]); }
        else snprintf(input[k],sizeof input[k],"vec4(%s)",(k==1&&(n->type==ZMN_MULTIPLY||n->type==ZMN_DIVIDE||n->type==ZMN_POWER||n->type==ZMN_NORMAL_MAP||n->type==ZMN_CLAMP||n->type==ZMN_CHECKER))||(n->type==ZMN_COMBINE&&k==3)?"1.0":"0.0");
    }
    if((n->type==ZMN_TEXTURE||n->type==ZMN_CHECKER) && n->input[0]<0) snprintf(input[0],sizeof input[0],"vec4(zmUV,0.0,1.0)");
    if(n->type==ZMN_FRESNEL&&n->input[0]<0) snprintf(input[0],sizeof input[0],"vec4(5.0)");
    if(n->type==ZMN_NORMAL_MAP&&n->input[0]<0) snprintf(input[0],sizeof input[0],"vec4(0.5,0.5,1.0,1.0)");
    if(n->type==ZMN_SMOOTHSTEP&&n->input[1]<0) snprintf(input[1],sizeof input[1],"vec4(1.0)");
    append(t,"    vec4 n%d = ",n->id);
    switch(n->type) {
        case ZMN_CONSTANT: { char v[160]; literal(v,n->value); append(t,"%s",v); break; }
        case ZMN_PARAMETER: append(t,"uZMParameters[%d]",n->slot); break;
        case ZMN_UV: append(t,"vec4(zmUV,0.0,1.0)"); break;
        case ZMN_TIME: append(t,"vec4(uZMTime)"); break;
        case ZMN_POSITION: append(t,"vec4(zmLocalPosition,1.0)"); break;
        case ZMN_WORLD_POSITION: append(t,"vec4(i.position,1.0)"); break;
        case ZMN_NORMAL: append(t,"vec4(zmNormal,0.0)"); break;
        case ZMN_VIEW: append(t,"vec4(i.view,0.0)"); break;
        case ZMN_BASE_COLOR: append(t,"m.color"); break;
        case ZMN_EMISSION: append(t,"vec4(m.emission,1.0)"); break;
        case ZMN_METALLIC: append(t,"vec4(m.metallic)"); break;
        case ZMN_ROUGHNESS: append(t,"vec4(m.roughness)"); break;
        case ZMN_TEXTURE:
            if(n->srgb) append(t,"zmSRGB(");
            append(t,vertex?"textureLod(uZMTexture%d,(%s).xy,0.0)":"texture(uZMTexture%d,(%s).xy)",n->slot,input[0]);
            if(n->srgb) append(t,")");
            break;
        case ZMN_ADD: append(t,"%s + %s",input[0],input[1]); break;
        case ZMN_SUBTRACT: append(t,"%s - %s",input[0],input[1]); break;
        case ZMN_MULTIPLY: append(t,"%s * %s",input[0],input[1]); break;
        case ZMN_DIVIDE: append(t,"%s / zmSafeDenominator(%s)",input[0],input[1]); break;
        case ZMN_MIX: append(t,"mix(%s,%s,(%s).x)",input[0],input[1],input[2]); break;
        case ZMN_CLAMP: append(t,"clamp(%s,min(%s,%s),max(%s,%s))",input[0],input[1],input[2],input[1],input[2]); break;
        case ZMN_POWER: append(t,"pow(max(%s,vec4(0.00001)),%s)",input[0],input[1]); break;
        case ZMN_SINE: case ZMN_COSINE: case ZMN_ABS: case ZMN_FRACT: append(t,"%s(%s)",n->type==ZMN_SINE?"sin":n->type==ZMN_COSINE?"cos":n->type==ZMN_ABS?"abs":"fract",input[0]); break;
        case ZMN_ONE_MINUS: append(t,"vec4(1.0)-%s",input[0]); break;
        case ZMN_NORMALIZE: append(t,"vec4(zmNormalize((%s).xyz),0.0)",input[0]); break;
        case ZMN_DOT: append(t,"vec4(dot((%s).xyz,(%s).xyz))",input[0],input[1]); break;
        case ZMN_SMOOTHSTEP: append(t,"smoothstep(%s,%s+vec4(0.000001),%s)",input[0],input[1],input[2]); break;
        case ZMN_CHANNEL: append(t,"vec4((%s)[%d])",input[0],n->slot); break;
        case ZMN_COMBINE: append(t,"vec4((%s).x,(%s).x,(%s).x,(%s).x)",input[0],input[1],input[2],input[3]); break;
        case ZMN_CHECKER: append(t,"vec4(mod(floor((%s).x*(%s).x)+floor((%s).y*(%s).x),2.0))",input[0],input[1],input[0],input[1]); break;
        case ZMN_FRESNEL: append(t,"vec4(pow(1.0-clamp(dot(zmNormalize(i.normal),zmNormalize(i.view)),0.0,1.0),max((%s).x,0.0001)))",input[0]); break;
        case ZMN_NORMAL_MAP: append(t,"vec4(zmNormalize(i.tangentToWorld*vec3(((%s).xy*2.0-1.0)*(%s).x,(%s).z*2.0-1.0)),0.0)",input[0],input[1],input[0]); break;
        default: return fail(error,"Invalid expression node");
    }
    append(t,";\n"); seen[index]=1; return !t->failed;
}
bool z_material_graph_compile(const ZMaterialGraph *g,ZMaterialSource *source,char *error) {
    if(!z_material_graph_validate(g,error)) return false;
    int output=0; for(int i=0;i<g->count;i++) if(g->nodes[i].type==ZMN_OUTPUT) output=i;
    const ZMaterialNode *o=&g->nodes[output]; Text t={0}; int seen[128]={0};
    append(&t,"void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){\n    vec3 zmLocalPosition=position,zmNormal=normal; vec2 zmUV=uv;\n");
    if(o->input[7]>=0) { if(!emit(g,node_index(g,o->input[7]),true,seen,&t,error)) { z_free(t.data); return false; } append(&t,"    position += n%d.xyz;\n",o->input[7]); }
    append(&t,"}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){\n    vec3 zmLocalPosition=i.localPosition,zmNormal=i.normal; vec2 zmUV=i.uv;\n");
    memset(seen,0,sizeof seen);
    /* Expressions read the original surface, so emitting precedes all assignments. */
    for(int k=0;k<7;k++) if(o->input[k]>=0 && !emit(g,node_index(g,o->input[k]),false,seen,&t,error)) { z_free(t.data); return false; }
    const char *fields[]={"color","emission","metallic","roughness","normal","color.a","alphaClip"};
    for(int k=0;k<7;k++) if(o->input[k]>=0) append(&t,"    m.%s = n%d%s;\n",fields[k],o->input[k],k==0?"":k==1||k==4?".xyz":".x");
    append(&t,"}\n"); if(t.failed) { z_free(t.data); return fail(error,"Generated shader is too large"); }
    ZMaterialSource fresh={0};
    for(int i=0;i<g->count;i++) if(seen[i]&&g->nodes[i].type==ZMN_POSITION) fresh.object_space=true;
    fresh.glsl=t.data; fresh.hash=z_material_hash(t.data,t.length); fresh.deforms_vertices=o->input[7]>=0;
    for(int i=0;i<g->count;i++) if(g->nodes[i].type==ZMN_PARAMETER) { int slot=g->nodes[i].slot; memcpy(fresh.defaults[slot],g->nodes[i].value,sizeof fresh.defaults[slot]); snprintf(fresh.names[slot],32,"%s",g->nodes[i].name); }
    z_material_source_free(source); *source=fresh; return true;
}
void z_material_source_free(ZMaterialSource *source) { z_free(source->glsl); memset(source,0,sizeof *source); }
static void write_string(FILE *f,const char *s) {
    fputc('"',f); for(;*s;s++) { if(*s=='"'||*s=='\\') fputc('\\',f); if(*s=='\n') fputs("\\n",f); else if(*s=='\r') fputs("\\r",f); else fputc((unsigned char)*s,f); } fputc('"',f);
}
static bool read_string(const char *line,char *out,size_t cap) {
    const char *p=strchr(line,'"'); if(!p) return false; p++; size_t length=0;
    while(*p&&*p!='"') {
        char c=*p++; if(c=='\\') { if(!*p) return false; c=*p++; if(c=='n') c='\n'; else if(c=='r') c='\r'; else if(c!='\\'&&c!='"') return false; }
        if(length+1>=cap) return false;
        out[length++]=c;
    }
    if(*p!='"') return false;
    out[length]=0; p++; while(isspace((unsigned char)*p)) p++; return !*p;
}
static FILE *atomic_file(const char *path,char temporary[512]) { if(!path||strlen(path)>480) return NULL; snprintf(temporary,512,"%s.tmp",path); return fopen(temporary,"wb"); }
static bool commit_file(FILE *file,const char *temporary,const char *path) {
    bool ok=!ferror(file); if(fclose(file)) ok=false;
    if(ok) ok=z_replace_file(temporary,path);
    if(!ok) remove(temporary);
    return ok;
}
bool z_material_graph_save(const ZMaterialGraph *g,const char *path) {
    char error[Z_MATERIAL_ERROR],temporary[512]; if(!z_material_graph_validate(g,error)) return false;
    FILE *f=atomic_file(path,temporary); if(!f) return false;
    fputs("ZSHADERGRAPH 1\nname ",f); write_string(f,g->name); fputc('\n',f);
    for(int i=0;i<g->count;i++) {
        const ZMaterialNode *n=&g->nodes[i]; fprintf(f,"node %d %s %.9g %.9g %d %d %.9g %.9g %.9g %.9g ",n->id,definitions[n->type].key,n->x,n->y,n->slot,n->srgb,n->value[0],n->value[1],n->value[2],n->value[3]); write_string(f,n->name); fputc('\n',f);
    }
    for(int i=0;i<g->count;i++) for(int k=0;k<8;k++) if(g->nodes[i].input[k]>=0) fprintf(f,"link %d %d %d\n",g->nodes[i].input[k],g->nodes[i].id,k);
    return commit_file(f,temporary,path);
}
bool z_material_graph_load(ZMaterialGraph *out,const char *path,char *error) {
    size_t bytes; char *text=z_read_file(path,&bytes); if(!text) return fail(error,"Cannot read shader graph '%s'",path);
    if(bytes>256*1024) { z_free(text); return fail(error,"Shader graph exceeds size limit"); }
    ZMaterialGraph g={0}; g.next_id=1; char *save=NULL,*line=strtok_r(text,"\r\n",&save); bool ok=line&&!strcmp(line,"ZSHADERGRAPH 1");
    for(line=strtok_r(NULL,"\r\n",&save);ok&&line;line=strtok_r(NULL,"\r\n",&save)) {
        if(!strncmp(line,"name ",5)) ok=read_string(line,g.name,sizeof g.name);
        else if(!strncmp(line,"node ",5)) {
            int id,slot,srgb; float x,y,value[4]; char key[48];
            if(sscanf(line+5,"%d %47s %f %f %d %d %f %f %f %f",&id,key,&x,&y,&slot,&srgb,&value[0],&value[1],&value[2],&value[3])!=10||g.count>=128) { ok=false; break; }
            int type=-1; for(int k=0;k<ZMN_COUNT;k++) if(!strcmp(key,definitions[k].key)) type=k;
            if(type<0) { ok=false; break; }
            ZMaterialNode *n=&g.nodes[g.count++]; memset(n,0,sizeof *n); n->id=id; n->type=(ZMaterialNodeType)type; n->x=x; n->y=y; n->slot=slot; n->srgb=srgb!=0; memcpy(n->value,value,sizeof value);
            for(int k=0;k<8;k++) n->input[k]=-1;
            ok=read_string(line,n->name,sizeof n->name); if(id>=g.next_id&&id<1000000) g.next_id=id+1;
        } else if(!strncmp(line,"link ",5)) {
            int from,to,pin; if(sscanf(line+5,"%d %d %d",&from,&to,&pin)!=3) { ok=false; break; }
            ZMaterialNode *n=z_material_graph_node(&g,to); if(!n||pin<0||pin>=8||n->input[pin]>=0) { ok=false; break; } n->input[pin]=from;
        } else if(line[0]!='#') ok=false;
    }
    z_free(text); if(!ok) return fail(error,"Invalid shader graph format: %s",path);
    if(!z_material_graph_validate(&g,error)) return false;
    *out=g; return true;
}
static bool material_valid(const ZMaterial *m,char *error) {
    if(m->shader_kind<0||m->shader_kind>Z_MATERIAL_GLSL||m->mode<0||m->mode>Z_MATERIAL_TRANSPARENT) return fail(error,"Invalid material mode");
    if(m->shader_kind!=Z_MATERIAL_BUILTIN&&!m->shader[0]) return fail(error,"Shader path is empty");
    const float color[]={m->color.r,m->color.g,m->color.b,m->color.a,m->emission.r,m->emission.g,m->emission.b,m->emission.a,m->metallic,m->roughness,m->alpha_cutoff,m->bounds_padding};
    for(int i=0;i<12;i++) if(!isfinite(color[i])||color[i]<0) return fail(error,"Invalid material number");
    if(m->color.a>1||m->metallic>1||m->roughness>1||m->alpha_cutoff>1||m->parameter_overrides>>16) return fail(error,"Material value outside its range");
    for(int i=0;i<16;i++) for(int k=0;k<4;k++) if(!isfinite(m->parameters[i][k])) return fail(error,"Invalid parameter value");
    return true;
}
bool z_material_save(const ZMaterial *m,const char *path) {
    char error[Z_MATERIAL_ERROR],temporary[512]; if(!material_valid(m,error)) return false;
    FILE *f=atomic_file(path,temporary); if(!f) return false;
    fputs("ZMAT 1\nname ",f); write_string(f,m->name); fprintf(f,"\nshader %d ",m->shader_kind); write_string(f,m->shader);
    fprintf(f,"\nsurface %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %d %d %d\n",m->color.r,m->color.g,m->color.b,m->color.a,m->emission.r,m->emission.g,m->emission.b,m->emission.a,m->metallic,m->roughness,m->alpha_cutoff,m->bounds_padding,m->mode,m->double_sided,m->unlit,m->instancing);
    fputs("albedo ",f); write_string(f,m->albedo); fputs("\nnormal ",f); write_string(f,m->normal_map); fputc('\n',f);
    for(int i=0;i<16;i++) fprintf(f,"parameter %d %.9g %.9g %.9g %.9g %d\n",i,m->parameters[i][0],m->parameters[i][1],m->parameters[i][2],m->parameters[i][3],!!(m->parameter_overrides&(1u<<i)));
    for(int i=0;i<4;i++) { fprintf(f,"texture %d ",i); write_string(f,m->textures[i]); fputc('\n',f); }
    return commit_file(f,temporary,path);
}
bool z_material_load(ZMaterial *out,const char *path,char *error) {
    size_t bytes; char *text=z_read_file(path,&bytes); if(!text) return fail(error,"Cannot read material '%s'",path);
    if(bytes>64*1024) { z_free(text); return fail(error,"Material exceeds size limit"); }
    ZMaterial m; z_material_defaults(&m); char *save=NULL,*line=strtok_r(text,"\r\n",&save); bool ok=line&&!strcmp(line,"ZMAT 1");
    for(line=strtok_r(NULL,"\r\n",&save);ok&&line;line=strtok_r(NULL,"\r\n",&save)) {
        if(!strncmp(line,"name ",5)) ok=read_string(line,m.name,sizeof m.name);
        else if(!strncmp(line,"albedo ",7)) ok=read_string(line,m.albedo,sizeof m.albedo);
        else if(!strncmp(line,"normal ",7)) ok=read_string(line,m.normal_map,sizeof m.normal_map);
        else if(!strncmp(line,"shader ",7)) { int kind=0; ok=sscanf(line+7,"%d",&kind)==1&&read_string(line,m.shader,sizeof m.shader); m.shader_kind=(ZMaterialShader)kind; }
        else if(!strncmp(line,"surface ",8)) {
            int mode=0,ds=0,ul=0,inst=1;
            ok=sscanf(line+8,"%f %f %f %f %f %f %f %f %f %f %f %f %d %d %d %d",&m.color.r,&m.color.g,&m.color.b,&m.color.a,&m.emission.r,&m.emission.g,&m.emission.b,&m.emission.a,&m.metallic,&m.roughness,&m.alpha_cutoff,&m.bounds_padding,&mode,&ds,&ul,&inst)==16;
            m.mode=(ZMaterialMode)mode; m.double_sided=ds!=0; m.unlit=ul!=0; m.instancing=inst!=0;
        } else if(!strncmp(line,"parameter ",10)) {
            int slot,enabled; float value[4]; ok=sscanf(line+10,"%d %f %f %f %f %d",&slot,&value[0],&value[1],&value[2],&value[3],&enabled)==6&&slot>=0&&slot<16;
            if(ok) { memcpy(m.parameters[slot],value,sizeof value); if(enabled) m.parameter_overrides|=1u<<slot; }
        } else if(!strncmp(line,"texture ",8)) {
            int slot; ok=sscanf(line+8,"%d",&slot)==1&&slot>=0&&slot<4; if(ok) ok=read_string(line,m.textures[slot],256);
        } else if(line[0]!='#') ok=false;
    }
    z_free(text); if(!ok) return fail(error,"Invalid material format: %s",path);
    if(!material_valid(&m,error)) return false;
    if(error) error[0]=0;
    *out=m; return true;
}
bool z_material_source_load(const ZMaterial *m,ZMaterialSource *source,char *error) {
    if(!material_valid(m,error)) return false;
    if(m->shader_kind==Z_MATERIAL_GRAPH) {
        ZMaterialGraph *graph=z_alloc(sizeof *graph); bool ok=z_material_graph_load(graph,m->shader,error)&&z_material_graph_compile(graph,source,error); z_free(graph); return ok;
    }
    ZMaterialSource fresh={0};
    if(m->shader_kind==Z_MATERIAL_GLSL) {
        size_t bytes; fresh.glsl=z_read_file(m->shader,&bytes); if(!fresh.glsl) return fail(error,"Cannot read GLSL '%s'",m->shader);
        if(bytes>256*1024||strstr(fresh.glsl,"#version")) { z_material_source_free(&fresh); return fail(error,"GLSL hooks must be <=256 KiB and omit #version"); }
        fresh.deforms_vertices=true; fresh.object_space=true; /* custom code is conservatively excluded from static merging */
    } else {
        const char *text="void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){}\n";
        fresh.glsl=z_alloc(strlen(text)+1); strcpy(fresh.glsl,text);
    }
    fresh.hash=z_material_hash(fresh.glsl,strlen(fresh.glsl)); z_material_source_free(source); *source=fresh; if(error) error[0]=0; return true;
}
