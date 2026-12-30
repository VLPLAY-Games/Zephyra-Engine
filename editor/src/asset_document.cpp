#include "asset_document.h"
#include "zephyra/data_type.h"
#include "content_search.h"
#include "zephyra/audio.h"
#include "zephyra/input.h"
#include "zephyra/render_pipeline.h"
#include "zephyra/ai.h"
#include "zephyra/animation.h"
#include "zephyra/sprite2d.h"
#include "zephyra/timeline.h"
#include "zephyra/level_tools.h"
#include "zephyra/localization.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <memory>
#include <set>
#include <atomic>
namespace fs=std::filesystem;
static constexpr AssetCapability capabilities[]={
 {".zstruct","Struct","Stable typed fields and defaults",true},{".zenum","Enum","Stable enumerator identities and values",true},
 {".wav","Wave audio","Audio defaults / preview / import",true},{".ogg","Vorbis audio","Audio defaults / preview / import",true},{".mp3","MP3 audio","Audio defaults / preview / import",true},{".flac","FLAC audio","Audio defaults / preview / import",true},
 {".zinput","Input actions","Actions, contexts, bindings, dead zones + validated source",true},
 {".zpipeline","Render pipeline","Quality properties + validated source",true},
 {".zaudioevent","Audio event","Validated event source",true},{".zbt","Behavior tree","Validated tree source",true},
 {".zloc","Localization","Validated localization source",true},{".zfont","Font descriptor","Validated fallback source / font preview",true},
 {".zatlas","Sprite atlas","Validated regions source",true},{".cube","Color LUT","Validated 3D LUT source",true},
 {".zspline","Spline","Validated spline source / Level Tools",true},{".zscatter","Scatter","Validated scatter source / Level Tools",true},
 {".zgraph","Visual script","Visual Graph editor",false},{".zactor","Actor class","Actor Viewport / Event Graph",false},{".zscene","Scene","Scene editor / Scene Script",false},{".zprefab","Prefab","Scene Inspector",false},
 {".zmat","Material","Material editor",false},{".zshadergraph","Shader graph","Material graph editor",false},
 {".zanim","Animation clip","Animation editor",false},{".zctrl","Animator controller","Controller editor",false},{".ztimeline","Timeline","Timeline editor",false},
 {".zanim3d","3D animation","Animation authoring editor",false},{".zskel2d","2D skeleton","Skeleton/weights authoring editor",false},
 {".znav","Navigation mesh","Binary inspector / Level Tools baker",false},{".zheight","Height field","Binary inspector / terrain tools",false},{".zbrush","Brush mesh","Binary inspector / Level Tools modeling",false},
 {".zscenes","Scene set","Scene-set source inspection / Scenes panel",false},
 {".png","Image","Image preview / import properties",false},{".jpg","Image","Image preview / import properties",false},{".jpeg","Image","Image preview / import properties",false},{".ico","Icon","Icon preview",false},{".bmp","Image","Image preview / import properties",false},{".tga","Image","Image preview / import properties",false},{".hdr","HDR image","Image import properties",false},{".psd","Photoshop image","Layered image import properties",false},{".ase","Aseprite image","Sprite import properties",false},{".aseprite","Aseprite image","Sprite import properties",false},
 {".ttf","Font face","Font preview / import properties",false},{".otf","Font face","Font preview / import properties",false},
 {".obj","Static model","Mesh import / simplification / LOD properties",false},{".gltf","glTF model","Mesh/animation import properties",false},{".glb","glTF model","Mesh/animation import properties",false},{".fbx","FBX model","Model import properties",false},{".usd","USD scene","Model import properties",false},{".usda","USD scene","Model import properties",false},{".usdc","USD scene","Model import properties",false},{".usdz","USD archive","Model import properties",false},
 {".glsl","GLSL source","Source editor; compile validation is performed by the material renderer",true},{".vert","Vertex shader","Source editor; compile validation is performed by the material renderer",true},{".frag","Fragment shader","Source editor; compile validation is performed by the material renderer",true},{".zshader","Custom shader","Source editor; compile validation is performed by the material renderer",true},
 {".txt","Text","UTF-8 text source",true},{".json","JSON data","Validated JSON source",true}
};
const AssetCapability &asset_capability(const std::string &path) {
    auto ext=content_search_fold(fs::u8path(path).extension().u8string());
    for(auto &c:capabilities)if(ext==c.extension)return c;
    static const AssetCapability unsupported{"","Unregistered data","Read-only metadata/source inspection; no native property schema registered",false};
    return unsupported;
}
static std::string read(const std::string &path) {
    std::ifstream in(fs::u8path(path),std::ios::binary);
    if(!in)throw std::runtime_error("Cannot read "+path);
    if(fs::file_size(fs::u8path(path))>2*1024*1024)throw std::runtime_error("Property source exceeds the 2 MiB editing limit; use its dedicated importer/editor.");
    return std::string(std::istreambuf_iterator<char>(in),{});
}
static bool audio(const std::string &path) {
    auto e=content_search_fold(fs::u8path(path).extension().u8string());
    return e==".wav"||e==".ogg"||e==".mp3"||e==".flac";
}
bool AssetDocument::open(const std::string &source) {
    asset=source;path=audio(source)?source+".zaudio":source;
    editable=asset_capability(source).source_editable;error.clear();text.clear();saved.clear();disk.clear();disk_exists=false;
    try {
        auto source_path=fs::u8path(source).lexically_normal();
        if(source_path.is_absolute()||source_path.generic_string().rfind("Assets/",0)!=0||!fs::is_regular_file(source_path))throw std::runtime_error("Select an existing project asset under Assets/.");
        asset=source_path.generic_u8string();path=audio(asset)?asset+".zaudio":asset;
        for(auto current=source_path;!current.empty();current=current.parent_path())if(fs::is_symlink(current))throw std::runtime_error("Linked asset paths are read-only.");
        if(fs::is_symlink(fs::u8path(path)))throw std::runtime_error("Linked property sources are not editable.");
        disk_exists=fs::exists(fs::u8path(path));disk=disk_exists?read(path):"";
        text=disk;
        if(audio(source)&&!disk_exists) { ZAudioAssetSettings s;z_audio_asset_defaults(&s);char buf[512];z_audio_asset_settings_encode(&s,buf,sizeof buf);text=buf; }
        saved=text;
        return true;
    } catch(const std::exception &e) {error=e.what();editable=false;return false;}
}
static bool lut(const std::string &path) {
    std::istringstream in(read(path));std::string line;int edge=0,count=0;float low[3]={0,0,0},high[3]={1,1,1};
    while(std::getline(in,line)) {
        auto comment=line.find('#');if(comment!=std::string::npos)line.erase(comment);
        std::istringstream row(line);std::string key;row>>key;if(key.empty())continue;
        if(key=="TITLE")continue;
        if(key=="LUT_3D_SIZE") {if(edge||!(row>>edge)||edge<2||edge>64)return false;}
        else if(key=="DOMAIN_MIN"||key=="DOMAIN_MAX") {float *v=key=="DOMAIN_MIN"?low:high;if(!(row>>v[0]>>v[1]>>v[2]))return false;}
        else {std::istringstream rgb(line);float a,b,c;std::string tail;if(!(rgb>>a>>b>>c)||!isfinite(a)||!isfinite(b)||!isfinite(c)||(rgb>>tail))return false;++count;continue;}
        std::string extra;if(row>>extra)return false;
    }
    for(int i=0;i<3;i++)if(!isfinite(low[i])||!isfinite(high[i])||low[i]>=high[i])return false;
    return edge&&count==edge*edge*edge;
}
#include <nlohmann/json.hpp>
bool asset_validate_document(const std::string &path,std::string &error) {
    auto ext=content_search_fold(fs::u8path(path).extension().u8string());
    bool ok=false;error.clear();
    try {
        auto text=read(path);
        if(text.find('\0')!=std::string::npos)throw std::runtime_error("Text source contains a NUL byte.");
        if(ext==".zaudio") {ZAudioAssetSettings s;ok=z_audio_asset_settings_decode(&s,text.c_str());}
        else if(ext==".zstruct"||ext==".zenum") {auto type=std::make_unique<ZDataType>();ok=z_data_type_load(type.get(),path.c_str())&&type->enumeration==(ext==".zenum");}
        else if(ext==".zinput") {auto v=std::make_unique<ZInputMap>();z_input_map_init(v.get(),nullptr);ok=z_input_map_load(v.get(),path.c_str());z_input_map_free(v.get());}
        else if(ext==".zpipeline") {ZRenderPipelineSettings v;ok=z_render_pipeline_load(&v,path.c_str());}
        else if(ext==".zaudioevent") {auto v=std::make_unique<ZAudioEvent>();ok=z_audio_event_load(v.get(),path.c_str());}
        else if(ext==".zbt") {auto v=std::make_unique<ZBehaviorTree>();ok=z_ai_tree_load(v.get(),path.c_str());}
        else if(ext==".zatlas") {auto v=std::make_unique<ZSpriteAtlas>();ok=z_sprite_atlas_load(v.get(),path.c_str());}
        else if(ext==".zspline") {auto v=std::make_unique<ZSpline>();ok=z_spline_load(v.get(),path.c_str());}
        else if(ext==".zscatter") {auto v=std::make_unique<ZScatterAsset>();ok=z_scatter_asset_load(v.get(),path.c_str());}
        else if(ext==".zloc")ok=z_loc_validate(path.c_str());
        else if(ext==".zfont") {
            std::istringstream in(text);std::string line;std::getline(in,line);if(!line.empty()&&line.back()=='\r')line.pop_back();ok=line=="ZFONT 1";int count=0;
            while(ok&&std::getline(in,line)) {if(line.empty()||line=="\r")continue;std::istringstream row(line);std::string key,face,extra;row>>key>>std::quoted(face);ok=(key=="font"||key=="fallback"||key=="face")&&!face.empty()&&face.size()<256&&fs::is_regular_file(fs::u8path(face))&&!(row>>extra);++count;}
            ok=ok&&count>0&&count<=9;
        } else if(ext==".cube")ok=lut(path);
        else if(ext==".json")ok=!nlohmann::json::parse(text,nullptr,false).is_discarded();
        else ok=ext==".txt"||ext==".glsl"||ext==".frag"||ext==".vert"||ext==".zshader";
        if(!ok)error="Invalid "+ext+" document. The existing file has not been changed.";
    } catch(const std::exception &e) {error=e.what();}
    return ok;
}
bool AssetDocument::save() {
    if(!editable){error="This format is read-only here; use its dedicated editor/importer.";return false;}
    static std::atomic<unsigned> serial{0};
    fs::path temp;bool staged=false;
    try {
        auto file=fs::u8path(path);
        for(auto parent=file.parent_path();!parent.empty();parent=parent.parent_path())if(fs::is_symlink(parent))throw std::runtime_error("Linked property directories are not editable.");
        if(fs::is_symlink(file)||fs::exists(file)!=disk_exists||(disk_exists&&read(path)!=disk))throw std::runtime_error("The file changed externally. Reload or resolve the conflict before saving.");
        if(text.size()>2*1024*1024)throw std::runtime_error("Property source exceeds 2 MiB.");
        temp=file.parent_path()/("."+file.stem().u8string()+".validate-"+std::to_string(++serial)+file.extension().u8string());
        if(fs::exists(temp))throw std::runtime_error("Validation staging file already exists.");
        staged=true;
        if(!z_write_file(temp.u8string().c_str(),text.data(),text.size()))throw std::runtime_error("Cannot write validation staging file.");
        if(!asset_validate_document(temp.u8string(),error)) {fs::remove(temp);return false;}
        if(fs::exists(file)!=disk_exists||(disk_exists&&read(path)!=disk))throw std::runtime_error("The file changed during validation. Reload before saving.");
        if(!z_replace_file(temp.u8string().c_str(),path.c_str()))throw std::runtime_error("Cannot atomically replace property source.");
        disk=saved=text;disk_exists=true;error.clear();return true;
    } catch(const std::exception &e) {error=e.what();std::error_code ec;if(staged&&!temp.empty())fs::remove(temp,ec);return false;}
}
