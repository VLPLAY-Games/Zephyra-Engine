#include "starter.h"
#include <fstream>
#include <iostream>
#include <random>
namespace fs = std::filesystem;

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    auto project = fs::temp_directory_path() / ("zephyra-store-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(project)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{project};
    std::ofstream(project / "Demo.zproject") << "ZPROJECT 1\n";
    const auto archive = fs::u8path(argv[1]);
    StarterJob job;
    job.package.kind = "plugin";
    job.package.folder = "Controls";
    job.package.bytes = static_cast<unsigned>(fs::file_size(archive));
    job.package.digest = argv[2];
    job.package.url = "https://github.com/VLPLAY-Games/zephyra-assets/releases/download/test/controls.zip";
    auto dest = project / "Plugins/Controls/input.zinput";
    job.cancel = true;
    if (job.install(project, archive).empty() || fs::exists(dest)) return 2;
    job.cancel = false;
    job.package.digest.assign(64, '0');
    if (job.install(project, archive).empty() || fs::exists(dest)) return 3;
    job.package.digest = argv[2];
    job.package.folder = "Other";
    if (job.install(project, archive).empty() || fs::exists(dest)) return 4;
    job.package.folder = "Controls";
    auto error = job.install(project, archive);
    if (!error.empty()) {
        std::cerr << error << '\n';
        return 5;
    }
    std::string header;
    std::getline(std::ifstream(dest), header);
    if (header != "ZINPUT 1" || fs::exists(project / "Assets/Controls") || !job.package.installed(project)) return 6;
    auto other = job.package;
    other.digest.assign(64, '0');
    if (other.installed(project)) return 9;
    other.folder = "CON";
    if (!other.destination().empty()) return 10;
    std::ofstream(dest) << "local changes";
    if (job.install(project, archive).empty()) return 7;
    std::getline(std::ifstream(dest), header);
    return header == "local changes" ? 0 : 8;
}
