#pragma once
#include <atomic>
#include <filesystem>
#include <string>

struct StorePackage {
    std::string folder = "Starter", kind = "assets";
    std::string digest = "4788524decea5022ad469b64296338315a4da24a9ca236022ebc9bbd29b5cd6d";
    std::string url = "https://github.com/VLPLAY-Games/zephyra-assets/releases/download/starter-0.1.0/starter-0.1.0.zip";
    unsigned bytes = 19014;
    std::filesystem::path destination() const;
    bool installed(const std::filesystem::path &project) const;
};
struct StarterJob {
    std::atomic<bool> cancel{false};
    std::atomic<unsigned> received{0};
    static constexpr unsigned size = 19014;
    StorePackage package;
    std::string catalog();
    std::string install(const std::filesystem::path &project, const std::filesystem::path &offline = {});
};
extern bool show_store;
void panel_store();
void store_shutdown();
