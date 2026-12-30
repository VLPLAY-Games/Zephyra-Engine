#pragma once
#include "zephyra/graph.h"
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
struct GraphPreview {
    std::string generated,issue;
    int problem=-1;
    bool stale=true;
    uint64_t compiled_revision=0;
    std::vector<std::pair<std::string,uint64_t>> dependencies;
    using Modified=std::function<bool(const std::string&)>;
    static uint64_t revision(const ZGraph &g) {
        uint64_t hash=14695981039346656037ULL;
        auto append=[&](const void *data,size_t size){auto p=(const unsigned char *)data;for(size_t i=0;i<size;++i)hash=(hash^p[i])*1099511628211ULL;};
        append(g.name,strlen(g.name)+1);append(g.parent,strlen(g.parent)+1);
        append(g.nodes,sizeof *g.nodes*g.node_count);append(g.links,sizeof *g.links*g.link_count);append(g.vars,sizeof *g.vars*g.var_count);
        return hash;
    }
    static uint64_t file_revision(const std::string &path) {
        std::ifstream file(std::filesystem::u8path(path),std::ios::binary);if(!file)return 0;
        uint64_t hash=14695981039346656037ULL;char block[4096];
        while(file){file.read(block,sizeof block);for(std::streamsize i=0;i<file.gcount();++i)hash=(hash^(unsigned char)block[i])*1099511628211ULL;}
        return file.bad()?0:hash;
    }
    bool compile(const ZGraph &g,Modified modified={}) {
        char diagnostic[512]={0};char *text=z_graph_compile(&g,"preview",&problem,diagnostic,sizeof diagnostic);
        issue=diagnostic;stale=false;compiled_revision=revision(g);dependencies.clear();
        if(*g.path)dependencies.emplace_back(g.path,file_revision(g.path));
        std::string path=g.parent;
        for(int depth=0;!path.empty()&&depth<16;++depth) {
            dependencies.emplace_back(path,file_revision(path));
            if(modified&&modified(path)){issue="Save the modified parent Actor/graph before compiling its dependent graph.";stale=true;break;}
            ZGraph parent;z_graph_init(&parent,"");bool loaded=z_graph_load(&parent,path.c_str());
            path=parent.parent;z_graph_free(&parent);if(!loaded)break;
        }
        bool ok=text&&issue.empty()&&!stale;
        if(ok)generated=text;
        if(text)z_free(text);
        return ok;
    }
    bool refresh(const ZGraph &g,Modified modified={}) {
        if(revision(g)!=compiled_revision)stale=true;
        for(auto &dep:dependencies)if(file_revision(dep.first)!=dep.second ||
            (dep.first!=g.path&&modified&&modified(dep.first)))stale=true;
        return stale;
    }
};
