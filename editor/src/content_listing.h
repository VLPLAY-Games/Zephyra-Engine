#pragma once
#include <filesystem>
#include <algorithm>
#include <vector>

struct ContentItem {
    std::filesystem::path path;
    bool dir;
};

// Search and Recursive always stay inside the selected folder. Never traverse
// links or hidden/internal directories, even when their children would match.
inline std::vector<ContentItem> content_list_folder(const std::filesystem::path &folder, bool deep,
                                                    std::error_code &ec) {
    namespace fs = std::filesystem;
    std::vector<ContentItem> items;
    for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        bool link = it->is_symlink(ec);
        if (ec)
            break;
        bool dir = it->is_directory(ec);
        if (ec)
            break;
        std::string name = it->path().filename().string();
        std::string extension = it->path().extension().u8string();
        for (char &c : extension) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        bool internal = (!name.empty() && name[0] == '.') || extension == ".zmeta" || extension == ".zimport" || extension == ".zaudio";
        if (link || internal || !deep)
            it.disable_recursion_pending();
        if (!link && !internal)
            items.push_back({it->path(), dir});
    }
    std::sort(items.begin(), items.end(),
              [](const ContentItem &a, const ContentItem &b) { return a.dir != b.dir ? a.dir : a.path < b.path; });
    return items;
}
