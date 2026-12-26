#pragma once
#include <atomic>
#include <filesystem>
#include <string>

struct StarterJob {
    std::atomic<bool> cancel{false};
    std::atomic<unsigned> received{0};
    static constexpr unsigned size = 19014;
    std::string install(const std::filesystem::path &project, const std::filesystem::path &offline = {});
};
