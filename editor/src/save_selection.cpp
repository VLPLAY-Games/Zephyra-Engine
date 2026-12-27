#include "save_review.h"
#include <map>
#include <filesystem>

bool save_selected(std::vector<PendingSave> &rows, std::string &error) {
    error.clear();
    std::map<std::filesystem::path, bool> destinations;
    for (auto &row : rows) {
        for (auto &name : {row.path, row.companion}) {
            if (name.empty()) continue;
            auto path = std::filesystem::u8path(name).lexically_normal();
            auto [previous, inserted] = destinations.emplace(path, row.selected);
            if (!inserted && (row.selected || previous->second)) {
                error = "Conflicting open documents. Resolve shared file first: " + name;
                return false;
            }
        }
    }
    for (auto it=rows.begin(); it!=rows.end();) {
        if (!it->selected) { ++it; continue; }
        if (!it->save()) {
            error = "Could not save " + it->path + ". Check the console and try again.";
            return false;
        }
        it = rows.erase(it);
    }
    return true;
}
