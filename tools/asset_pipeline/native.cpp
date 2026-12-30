// Native host-side asset coordinator. All paths are relative to the project.
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <random>
#include <set>
#include <optional>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <io.h>
#include <sys/locking.h>
#else
#include <sys/file.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/wait.h>
#endif
namespace fs=std::filesystem;
using namespace std;
using J=nlohmann::json;
using Changes=map<string,optional<string>>;
static const string library="Library/", journal=library+"native-transaction/";
static string profile="desktop",cancelFile,codec;
static void require(bool ok,string message){if(!ok)throw runtime_error(message);}
static void check(){require(cancelFile.empty()||!fs::exists(cancelFile),"Import cancelled; previous published generation retained");}
static string readFile(fs::path p){
    ifstream f(p,ios::binary);
    require(bool(f)&&!fs::is_symlink(p),"Cannot read "+p.string());
    auto bytes=fs::file_size(p);
    require(bytes<=512ull*1024*1024,"Asset exceeds the 512 MiB input limit: "+p.string());
    string s(bytes,0);
    require(bool(f.read(s.data(),s.size())),"Short read "+p.string());
    return s;
}
static string hexBytes(const unsigned char *p,size_t n){
    string s; for(size_t i=0;i<n;i++){s+="0123456789abcdef"[p[i]>>4];s+="0123456789abcdef"[p[i]&15];}return s;
}
static string uuid(){
    thread_local random_device r; unsigned char bytes[16];
    for(auto &b:bytes)b=r();
    bytes[6]=(bytes[6]&15)|64; bytes[8]=(bytes[8]&63)|128;
    return hexBytes(bytes,16);
}
static string hashData(const string &data,bool sha1=false){
    unsigned char result[32];
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg;
    require(data.size()<=UINT32_MAX,"Asset too large");require(!BCryptOpenAlgorithmProvider(&alg,sha1?BCRYPT_SHA1_ALGORITHM:BCRYPT_SHA256_ALGORITHM,nullptr,0),"Hash provider unavailable");
    auto status=BCryptHash(alg,nullptr,0,(PUCHAR)data.data(),data.size(),result,sha1?20:32);
    BCryptCloseAlgorithmProvider(alg,0);
    require(!status,"Hash failed");
#else
    static void *lib=dlopen("libcrypto.so.3",RTLD_LOCAL|RTLD_NOW);
    require(lib!=nullptr,"Missing libcrypto.so.3");
    using Fn=unsigned char*(*)(const unsigned char*,size_t,unsigned char*);
    auto fn=reinterpret_cast<Fn>(dlsym(lib,sha1?"SHA1":"SHA256"));
    require(fn&&fn((const unsigned char*)data.data(),data.size(),result),"Hash failed");
#endif
    return hexBytes(result,sha1?20:32);
}
static J digest(const string &p){return fs::exists(p)?J(hashData(readFile(p))):J(nullptr);}
static void writeFile(fs::path p,const string &s){
    if(p.has_parent_path())fs::create_directories(p.parent_path());
    auto tmp=p.string()+"."+uuid()+".tmp";
    ofstream f(tmp,ios::binary);f.write(s.data(),s.size());f.close();
    if(!f){fs::remove(tmp);throw runtime_error("Write failed: "+p.string());}
    fs::rename(tmp,p);
}
static string ext(const string &s){
    string e=fs::path(s).extension().string();
    for(char &c:e)c=tolower((unsigned char)c);
    return e;
}
static string asset(string n){
    fs::path p=fs::path(n).lexically_normal();
    auto s=p.generic_string();
    require(!p.is_absolute()&&s.rfind("Assets/",0)==0&&s.size()>7&&s.size()<=240&&s.find_first_of(":\\\"\r\n")==string::npos,"Reference escapes project: "+n);
    fs::path part;
    for(auto &v:p){part/=v;require(!fs::is_symlink(part)&&v.string()[0]!='.',"Unsafe asset path: "+n);}
    return s;
}
static map<string,string> types={
{".png","texture"},{".jpg","texture"},{".jpeg","texture"},{".bmp","texture"},{".tga","texture"},{".psd","texture"},{".hdr","texture"},{".ase","texture"},{".aseprite","texture"},{".obj","model"},{".gltf","model"},{".glb","model"},{".fbx","model"},{".usd","model"},{".usda","model"},{".usdc","model"},{".usdz","model"},{".wav","audio"},{".ogg","audio"},{".mp3","audio"},{".flac","audio"},{".zscene","scene"},{".zscenes","scene_set"},{".zactor","actor"},{".zprefab","prefab"},{".zmat","material"},{".zshader","shader"},{".zshadergraph","shader"},{".glsl","shader"},{".vert","shader"},{".frag","shader"},{".zstruct","struct"},{".zenum","enum"},{".zgraph","script"},{".zanim","animation"},{".zanim3d","animation"},{".zctrl","animation"},{".ttf","font"},{".otf","font"},{".zfont","font"},{".zloc","localization"},{".zatlas","atlas"},{".zskel2d","skeleton"},{".ztimeline","timeline"},{".zaudioevent","audio_event"},{".zbt","behavior"},{".znav","navigation"},{".zinput","input"},{".zbrush","level"},{".zspline","level"},{".zscatter","level"},{".zheight","level"},{".zpipeline","pipeline"},{".cube","lut"},};
static J fresh(string n){
    return {{"version",1},{"id",uuid()},{"type",types.count(ext(n))?types.at(ext(n)):"data"},{"profiles",J::object()},{"settings",J::object()}};
}
static map<string,J> meta;
static map<string,string> ids;
static map<string,set<string>> deps;
static map<string,J> snapshot;
static string resolve(string s){
    if(s.rfind("asset:",0)==0){require(ids.count(s.substr(6)),"Missing ID "+s);return ids.at(s.substr(6));}
    s=asset(s);
    if(meta.count(s))return s;
    static regex alias(R"(\.(sheet\.png|zanim|lod[123]\.(obj|glb))$)");
    auto orig=regex_replace(s,alias,"");
    require(meta.count(orig),"Missing asset: "+s);
    return orig;
}
static string references(string n,string dest,const map<string,string>&moves){
    auto e=ext(n);
    auto text=readFile(n);
    bool project=e==".zproject";
    if(e==".zloc"||e==".zheight"||!(e.rfind(".z",0)==0||e==".glsl"||e==".frag"||e==".vert"||e==".obj"||e==".mtl"))return text;
    static const regex token(R"rx("([^"\r\n]*)"|([^\s"]+))rx");
    static const set<string> skip={"entity","name","tag","scene","uiinput","uistyle","camrig","camrig3","exposed","joint","meshanim","var"};
    static const set<string> nodes={"play_sound","play_music","play_animation","spawn_prefab","load_scene","scene_additive","lut_set","widget_create","class_literal","actor_is_a","reference_get","reference_set"};
    // TREE records contain bounded CBOR values, including nested type paths.
    if(e==".zgraph"||e==".zactor"||e==".zscene"||e==".zprefab"||e==".zstruct") {
        static const regex trees(R"tree((?:\b(?:value|override_value)\s+[0-9]+\s+TREE\s+|"default"\s*:\s*"TREE\s+)([0-9a-f]+))tree");
        string rewritten;size_t offset=0;
        for(sregex_iterator it(text.begin(),text.end(),trees),end;it!=end;++it) {
            auto hex=(*it)[1].str();require(hex.size()%2==0&&hex.size()<=2048,"Invalid composite value in "+n);vector<uint8_t> data;
            for(size_t i=0;i<hex.size();i+=2)data.push_back((uint8_t)stoul(hex.substr(i,2),nullptr,16));
            auto value=J::from_cbor(data,true,false);require(!value.is_discarded(),"Invalid composite encoding in "+n);bool changed=false;
            auto visit=[&](auto &&self,J &part)->void {if(part.is_string()){string path=part.get<string>();if(path.rfind("Assets/",0)!=0&&path.rfind("asset:",0)!=0)return;string ref=resolve(path);deps[n].insert(ref);if(path.rfind("asset:",0)!=0&&moves.count(ref)){part=moves.at(ref)+path.substr(ref.size());changed=true;}}else if(part.is_object()||part.is_array())for(auto &child:part)self(self,child);};visit(visit,value);
            if(!changed)continue;
            auto bytes=J::to_cbor(value);require(bytes.size()<=1024,"Move exceeds composite storage budget in "+n);string encoded;static const char digits[]="0123456789abcdef";
            for(auto b:bytes){encoded+=digits[b>>4];encoded+=digits[b&15];}size_t at=(size_t)std::distance(text.cbegin(),(*it)[1].first);rewritten+=text.substr(offset,at-offset)+encoded;offset=at+hex.size();
        }
        if(offset)text=rewritten+text.substr(offset);
    }
    // Typed defaults encode UTF-8 paths as hexadecimal. Keep these references
    // in the same move/dependency transaction as ordinary quoted asset paths.
    if(e==".zgraph"||e==".zactor"||e==".zscene"||e==".zprefab"||e==".zstruct") {
        static const regex encoded("[0-9a-f]{16,}");string rewritten;size_t offset=0;
        for(sregex_iterator it(text.begin(),text.end(),encoded),end;it!=end;++it) {
            string hex=it->str(),decoded;if(hex.size()%2)continue;
            for(size_t i=0;i<hex.size();i+=2)decoded+=(char)stoul(hex.substr(i,2),nullptr,16);
            if(decoded.rfind("Assets/",0)!=0||decoded.find(char(0))!=string::npos)continue;
            string ref=resolve(decoded);deps[n].insert(ref);
            if(!moves.count(ref))continue;
            string target=moves.at(ref),out;static const char digits[]="0123456789abcdef";
            for(unsigned char c:target){out+=digits[c>>4];out+=digits[c&15];}
            rewritten+=text.substr(offset,it->position()-offset)+out;offset=it->position()+it->length();
        }
        if(offset)text=rewritten+text.substr(offset);
    }
    string result,line;istringstream input(text);
    bool embedded_graph = false;
    while(getline(input,line)){
        istringstream words(line);string field,id,node;words>>field>>id>>node;
        if(field=="actorgraph")embedded_graph=true;
        bool graph_file=e==".zgraph"||embedded_graph;
        int quotes=0;size_t pos=0;
        if(!skip.count(field)&&(!project||field=="startscene"||field=="icon"||field=="localization")&&
           (!graph_file||field=="parent"||(field=="node"&&nodes.count(node)))){
            for(sregex_iterator it(line.begin(),line.end(),token),end;it!=end;++it){
                auto &m=*it;bool q=m[1].matched;quotes+=q;string v=m[q?1:2];
                if(v.empty()||(field=="ui"&&quotes<=1)||((field=="spriteatlas"||field=="spriteskeleton"||graph_file)&&quotes>1)||(field=="ai"&&quotes>2))continue;
                bool relative=(e==".zaudioevent"&&field=="clip"&&q)||(e==".obj"&&field=="mtllib"&&v!=field)||(e==".mtl"&&(field.rfind("map_",0)==0||field=="bump")&&v!=field);
                if(v.rfind("Assets/",0)==0||v.rfind("asset:",0)==0)relative=false;
                else if(!relative)continue;
                auto path=relative?(fs::path(n).parent_path()/v).lexically_normal().generic_string():v;
                auto ref=resolve(path);deps[n].insert(ref);
                if(v.rfind("asset:",0)==0||(!moves.count(ref)&&dest==n))continue;
                string out=(moves.count(ref)?moves.at(ref):ref)+path.substr(ref.size());
                if(relative)out=fs::path(out).lexically_relative(fs::path(dest).parent_path()).generic_string();
                result+=line.substr(pos,m.position()-pos)+(q?J(out).dump():out);pos=m.position()+m.length();
            }
        }
        result+=line.substr(pos);if(!input.eof())result+='\n';
    }
    return result;
}
static bool validId(string id){return id.size()==32&&id.find_first_not_of("0123456789abcdef")==string::npos;}
static void scan(){
    meta.clear();ids.clear();deps.clear();snapshot.clear();
    for(fs::recursive_directory_iterator it("Assets"),end;it!=end;++it){
        const auto &entry=*it;
        check();auto p=entry.path();require(!entry.is_symlink(),"Asset symlink: "+p.string());
        auto extension=ext(p.u8string());
        bool internal=p.filename().string()[0]=='.'||extension==".zmeta"||extension==".zimport"||extension==".zaudio";
        if(entry.is_directory()&&internal)it.disable_recursion_pending();
        if(!entry.is_regular_file()||internal)continue;
        string n=asset(p.generic_string()),side=n+".zmeta";
        require(entry.file_size()<=512ull*1024*1024,"Asset exceeds 512 MiB");
        if(!fs::exists(side))writeFile(side,fresh(n).dump());
        auto m=J::parse(readFile(side));string id=m.at("id");
        require(m.at("version")==1&&validId(id)&&!ids.count(id),"Invalid or duplicate metadata: "+n);
        ids[id]=n;meta[n]=m;
        snapshot[n]={digest(n),digest(side),digest(n+".zimport"),digest(n+".zaudio")};
    }
    for(auto &[n,m]:meta){
        for(auto &d:m.value("dependencies_explicit",J::array()))deps[n].insert(resolve(d));
        if(ext(n).rfind(".z",0)==0||ext(n)==".obj"||ext(n)==".mtl"||m["type"]=="shader")references(n,n,{});
    }
    for(auto &p:fs::directory_iterator("."))if(p.is_regular_file()&&p.path().extension()==".zproject"){
        string n=p.path().filename().string();deps[n];references(n,n,{});
    }
}
static void listAssets(){
    ostringstream out;
    for(auto &[n,m]:meta)deps[n];
    for(auto &[n,references]:deps){
        string tags,id,type="project";
        if(meta.count(n)){
            auto &m=meta.at(n);type=m.at("type");id=m.at("id");
            for(string tag:m.value("tags",J::array()))tags+=(tags.empty()?"":",")+tag;
        }
        out<<quoted(n)<<' '<<quoted(type)<<' '<<quoted(id)<<' '<<quoted(tags)<<' '<<references.size();
        for(auto &d:references)out<<' '<<quoted(d);
        out<<'\n';
    }
    writeFile(library+"content-index.txt",out.str());
}
static string checkedPath(string n){
    if(n=="Assets/.zassets"||(fs::path(n).filename()==n&&ext(n)==".zproject"))return n;
    require(asset(n)==n,"Unsafe path");return n;
}
static void recover(){
    if(!fs::exists(journal))return;
    if(fs::exists(journal+"journal.json")){
        auto state=J::parse(readFile(journal+"journal.json"));int i=0;
        if(!state.at("committed").get<bool>())for(string n:state.at("files")){
            auto backup=journal+to_string(i++);checkedPath(n);
            if(fs::exists(backup))writeFile(n,readFile(backup));
            else if(fs::is_regular_file(n))fs::remove(n);
        }
    }
    fs::remove_all(journal);
}
static string manifest();
static void publish(Changes changes,bool history=true){
    for(auto &[n,data]:changes)if(data&&n.rfind("Assets/",0)==0&&ext(n)!=".zmeta"&&ext(n)!=".zimport"&&ext(n)!=".zaudio"&&!changes.count(n+".zmeta")&&!fs::exists(n+".zmeta"))
        changes[n+".zmeta"]=fresh(n).dump();
    changes["Assets/.zassets"]=nullopt;
    auto rev=uuid(),folder=library+"content-history/"+rev+"/";
    J files=J::array(),rows=J::array();
    fs::create_directories(journal);
    try{
        for(auto &[n,data]:changes){
            checkedPath(n);auto i=to_string(files.size());
            J row={{"path",n},{"before",nullptr},{"after",nullptr}};
            if(fs::exists(n))writeFile(journal+i,readFile(n));
            if(history&&n!="Assets/.zassets"){
                auto save=[&](string key,const string &bytes){
                    auto blob=i+"-"+key;
                    writeFile(folder+blob,bytes);
                    row[key]={{"hash",hashData(bytes)},{"blob",blob}};
                };
                if(fs::exists(n))save("before",readFile(journal+i));
                if(data)save("after",*data);
                rows.push_back(row);
            }
            files.push_back(n);
        }
        if(history)writeFile(folder+"revision.json",J{{"files",rows}}.dump());
        check();
        writeFile(journal+"journal.json",J{{"files",files},{"committed",false}}.dump());
        for(auto &[n,data]:changes){
            if(data)writeFile(n,*data);else if(fs::is_regular_file(n))fs::remove(n);
        }
        scan();writeFile("Assets/.zassets",manifest());
        writeFile(journal+"journal.json",J{{"committed",true}}.dump());
        if(history)cout<<"CONTENT_HISTORY "<<rev<<endl;
    }catch(...){recover();throw;}
    recover();
}
static void restore(string rev,bool undo){
    require(validId(rev),"Invalid history ID");
    auto folder=library+"content-history/"+rev+"/";
    auto history=J::parse(readFile(folder+"revision.json"));Changes changes;
    for(auto &row:history.at("files")){
        string n=checkedPath(row.at("path"));if(n=="Assets/.zassets")continue;
        auto current=row.at(undo?"after":"before"),target=row.at(undo?"before":"after");
        require(digest(n)==(current.is_null()?J(nullptr):current.at("hash")),"File changed outside editor: "+n);
        if(target.is_null())changes[n]=nullopt;
        else{
            string blob=target.at("blob");require(regex_match(blob,regex("[0-9]+-(before|after)")),"Invalid history blob");
            auto bytes=readFile(folder+blob);require(hashData(bytes)==target.at("hash"),"Damaged history");
            changes[n]=move(bytes);
        }
    }
    publish(move(changes),false);
}
static void createAsset(string kind,string dest){
    Changes changes;auto helper="Assets/GeneratedDefaults/"+uuid()+"/";
    string data;
    string white("\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52\x00\x00\x00\x01\x00\x00\x00\x01\x08\x06\x00\x00\x00\x1f\x15\xc4\x89\x00\x00\x00\x0b\x49\x44\x41\x54\x78\x9c\x63\xf8\x0f\x04\x00\x09\xfb\x03\xfd\xfb\x5e\x6b\x2b\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82",68);
    string silence("\x52\x49\x46\x46\x5e\x11\x00\x00\x57\x41\x56\x45\x66\x6d\x74\x20\x10\x00\x00\x00\x01\x00\x01\x00\x22\x56\x00\x00\x44\xac\x00\x00\x02\x00\x10\x00\x64\x61\x74\x61\x3a\x11\x00\x00",44);
    silence.resize(4454);
    if(kind=="texture")data=white;
    else if(kind=="audio")data=silence;
    else if(kind=="model")data="v -0.5 0 0\nv 0.5 0 0\nv 0 1 0\nf 1 2 3\n";
    else if(kind=="localization")data="ZLOC 1\nlanguages en\n\"hello\" \"Hello\"\n";
    else if(kind=="atlas"){changes[helper+"white.png"]=white;data="zatlas 1 1 1\ntexture \""+helper+"white.png\"\nregion \"default\" 0 0 1 1\n";}
    else if(kind=="actor")data="ZSCENE 1\nscene \"Actor\"\nentity 1 0 1 \"Actor\"\nidentity 1 0\ntransform 0 0 0 1 1\nend\n";
    else if(kind=="skeleton"){changes[helper+"white.png"]=white;data="zskel2d 1\ntexture \""+helper+"white.png\"\nbone \"root\" -1 0 0 0 1 1\nmesh \"triangle\" \"-\" 0 1 1 1 1\nv 0 0 0 0 0 1 0 0 0 0 0 0\nv 1 0 1 0 0 1 0 0 0 0 0 0\nv 0 1 0 1 0 1 0 0 0 0 0 0\ntri 0 1 2\n";}
    else if(kind=="shader")data="void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){}\n";
    else if(kind=="data")data="";
    else if(kind=="lut")data="LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    else if(kind=="font"){
        for(auto &[n,m]:meta)if(ext(n)==".ttf"||ext(n)==".otf"){data="ZFONT 1\nfont "+J(n).dump()+"\n";break;}
        require(!data.empty(),"Import TTF/OTF first");
    }else if(kind=="audio_event"){
        auto wav=helper+"silence.wav";changes[wav]=silence;
        data="ZAUDIOEVENT 1 1 4 0 1\nlayer 0 0 1 1 1 1\nclip "+J(fs::path(wav).lexically_relative(fs::path(dest).parent_path()).generic_string()).dump()+"\n";
    }else throw runtime_error("Unknown creator");
    require(fresh(dest)["type"]==kind,"Extension mismatch");
    changes[dest]=data;publish(move(changes));
}
static void browser(string op,string source,string dest,string tags){
    if(op=="list")return listAssets();
    if(op=="history-undo"||op=="history-redo")return restore(source,op=="history-undo");
    if(op!="tags"&&op!="delete"){
        dest=asset(dest);require(!fs::exists(dest)&&!fs::exists(dest+".zmeta"),"Destination already exists");
    }
    if(op=="create")return createAsset(source,dest);
    if(op=="copy-in"||op=="template"){
        if(op=="template")require(fs::canonical(source).lexically_relative(fs::canonical("Editor/ContentTemplates")).generic_string().rfind("..",0)!=0,"Invalid template");
        require(fs::is_regular_file(source)&&fs::file_size(source)<=512ull*1024*1024,"Invalid source");
        return publish({{dest,readFile(source)}});
    }
    source=asset(source);Changes changes;map<string,string> moves;
    require(dest.rfind(source+"/",0)!=0,"Invalid destination");
    for(auto &[n,m]:meta)if(n==source||n.rfind(source+"/",0)==0)moves[n]=dest+n.substr(source.size());
    if(moves.empty()){
        require(fs::is_directory(source)&&fs::is_empty(source),"Missing asset");
        if(op=="move")fs::rename(source,dest);else if(op=="delete")fs::remove(source);else throw runtime_error("Unsupported folder operation");
        return;
    }
    for(auto &[n,d]:moves){
        if(op=="tags"){
            set<string> values;istringstream input(tags);string tag;
            while(getline(input,tag,',')){
                tag.erase(0,tag.find_first_not_of(" "));tag.erase(tag.find_last_not_of(' ')+1);
                require(tag.size()<=64&&tag.find_first_of("|\\\"\n\r")==string::npos,"Invalid tag");
                if(!tag.empty())values.insert(tag);
            }
            require(values.size()<=32,"Too many tags");auto m=meta.at(n);m["tags"]=values;changes[n+".zmeta"]=m.dump();continue;
        }
        if(op=="delete"){
            for(auto &[user,refs]:deps)require(moves.count(user)||!refs.count(n),"Deletion blocked by "+user);
        }else{
            require(op=="move"||(op=="duplicate"&&source==n),"Invalid operation");
            require(ext(n)==ext(d)&&!fs::exists(d)&&!fs::exists(d+".zmeta"),"Invalid destination");
            auto m=meta.at(n);if(op=="duplicate")m["id"]=uuid();
            changes[d]=references(n,d,op=="move"?moves:map<string,string>{});
            if(op=="duplicate"&&(ext(n)==".zstruct"||ext(n)==".zenum")) {auto definition=J::parse(*changes[d]);definition["id"]=uuid();changes[d]=definition.dump(2);}
            changes[d+".zmeta"]=m.dump();
            if(fs::exists(n+".zimport"))changes[d+".zimport"]=readFile(n+".zimport");
            if(fs::exists(n+".zaudio"))changes[d+".zaudio"]=readFile(n+".zaudio");
        }
        if(op!="duplicate")for(string suffix:{"",".zmeta",".zimport",".zaudio"})if(fs::exists(n+suffix))changes[n+suffix]=nullopt;
    }
    if(op=="move")for(auto &[n,refs]:deps){
        bool changed=false;
        for(auto &r:refs)if(moves.count(r))changed=true;
        if(changed&&!moves.count(n))changes[n]=references(n,n,moves);
        if(changed&&meta.count(n)&&meta[n].contains("dependencies_explicit")){
            auto m=meta[n];for(auto &ref:m["dependencies_explicit"])if(moves.count(ref))ref=moves.at(ref);
            changes[(moves.count(n)?moves.at(n):n)+".zmeta"]=m.dump();
        }
    }
    publish(move(changes));
    if(fs::is_directory(source)&&fs::is_empty(source))fs::remove(source);
}

// Runtime-ready assets need no conversion. Refuse formats requiring an offline
// converter rather than publishing source files that the player cannot read.
static string manifest(){
    require(meta.size()<=16384,"Runtime asset limit exceeded");
    ostringstream out;
    out<<"ZASSETS 1\n";
    for(auto &[n,m]:meta)
        out<<m.at("type").get<string>()<<' '<<m.at("id").get<string>()<<' '<<quoted(n)<<'\n';
    return out.str();
}
#include "models.h"
#include "cook.h"

int main(int argc,char **argv) try {
    vector<string> args;
    string destination,tags,patch,mode="srgb",limit="2048",adapter; vector<string> roots; bool force=false;
    for(int i=1;i<argc;i++){
        string key=argv[i];
        if(key[0]!='-'){args.push_back(key);continue;}
        if(key=="--force"){force=true;continue;}
        require(++i<argc,"Missing option value");
        string v=argv[i];
        if(key=="--json")patch=v;
        else if(key=="--max-resolution")limit=v;
        else if(key=="--mode")mode=v;
        else if(key=="--assimp")adapter=v;
        else if(key=="--root")roots.push_back(v);
        else if(key=="--profile")profile=v;
        else if(key=="--tags")tags=v;
        else if(key=="--cancel-file")cancelFile=v;
        else if(key=="--destination")destination=v;
        else require(key=="--codec"||key=="--jobs","Advanced import tools required for "+key);
    }
    require(regex_match(profile,regex("[a-zA-Z0-9_-]+")),"Invalid profile");
    require(!fs::is_symlink("Library")&&!fs::is_symlink("Assets"),"Invalid project directories");
    fs::create_directories(library);
    // The OS releases this lock on process exit, including abnormal termination.
    FILE *lock=fopen(".zephyra-jobs.lock","a+b");
    require(lock!=nullptr,"Cannot open project lock");
#ifdef _WIN32
    rewind(lock);
    require(!_locking(_fileno(lock),_LK_NBLCK,1),"Project busy");
#else
    require(!flock(fileno(lock),LOCK_EX|LOCK_NB),"Project busy");
#endif
    require(!fs::exists(library+"content-transaction"),"Recover pending advanced import transaction first");
    recover();
    scan();
    auto op=args.at(0);
    if(op=="browser")browser(args.at(1),args.size()>2?args[2]:"",destination,tags);
    else if(op=="scan")writeFile("Assets/.zassets",manifest());
    else if(op=="settings"||op=="inspect")editSettings(args,patch);
    else if(op=="preview-source"||op=="apply-source")sourcePreview(args.at(1),limit,mode,op=="apply-source");
    else if(op=="import"||(op=="export"&&!destination.empty())){
        for(auto &[n,m]:meta)if(ext(n)==".glb"||ext(n)==".gltf")modelDependencies(n);
        nativeImport(op=="export"?destination:"",roots,force,adapter);
    }
    else throw runtime_error("Advanced import tools required for "+op);
    return 0;
}catch(const exception &e){
    cerr<<"Native assets: "<<e.what()<<endl;
    return 1;
}
