#include "save_review.h"
#include <map>
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
struct SavePathLess {
    bool operator()(const std::filesystem::path &a,const std::filesystem::path &b) const {
#ifdef _WIN32
        return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
#else
        return a<b;
#endif
    }
};

bool save_selected(std::vector<PendingSave> &rows, std::string &error) {
    error.clear();
    std::map<std::filesystem::path, bool,SavePathLess> destinations;
    for (auto &row : rows) {
        for (auto &name : {row.path, row.companion}) {
            if (name.empty()) continue;
            std::error_code ec;
            auto absolute=std::filesystem::absolute(std::filesystem::u8path(name),ec);
            if(ec){error="Cannot resolve save destination: "+name;return false;}
            auto path=std::filesystem::weakly_canonical(absolute,ec);
            if(ec){error="Cannot resolve save destination: "+name;return false;}
            auto [previous, inserted] = destinations.emplace(path, row.selected);
            if (!inserted && (row.selected || previous->second)) {
                error = "Conflicting open documents. Resolve shared file first: " + name;
                return false;
            }
        }
    }
    for (auto it=rows.begin(); it!=rows.end();) {
        if (!it->selected) { ++it; continue; }
        bool ok=false;
        try {ok=it->save();}catch(const std::exception &e){error="Could not save "+it->path+": "+e.what();return false;}
        if (!ok) {
            error = "Could not save " + it->path + ". Check the console and try again.";
            return false;
        }
        it = rows.erase(it);
    }
    return true;
}
