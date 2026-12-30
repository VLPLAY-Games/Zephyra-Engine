#pragma once
#include <filesystem>
#include <fstream>
#include <string>
inline const char *package_key_ignore_rules() {
    return "\n# Zephyra local package keys; keep these untracked\n/.zephyra-package.key\n/.zephyra-package.key.new\n*.zpak.key\n*.zpak.key.*\n";
}
/* Append without replacing project rules. Refuse symlinks or invalid/oversized
 * destinations; key generation must not leave a newly unignored key behind. */
inline bool ensure_package_key_ignore(const std::filesystem::path &root) {
    namespace fs=std::filesystem;std::error_code ec;auto path=root/".gitignore";
    if(fs::is_symlink(path,ec))return false;
    ec.clear();bool exists=fs::exists(path,ec);if(ec)return false;
    std::string text,rules=package_key_ignore_rules();
    if(exists) {
        if(!fs::is_regular_file(path,ec)||ec||fs::file_size(path,ec)>1024*1024||ec)return false;
        std::ifstream input(path,std::ios::binary);text.assign(std::istreambuf_iterator<char>(input),{});
        if(input.bad()||!input)return false;
    }
    if(text.size()>=rules.size()&&text.compare(text.size()-rules.size(),rules.size(),rules)==0)return true;
    std::ofstream output(path,std::ios::binary|std::ios::app);output<<rules;output.close();return bool(output);
}
