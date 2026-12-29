#include "starter.h"
#include <fstream>
#include <random>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#if LIBCURL_VERSION_NUM >= 0x075500
#include <curl/options.h>
#endif
#endif
#include "sdk_check.h"

extern "C" int stbi_zlib_decode_noheader_buffer(char *, int, const char *, int);
namespace fs = std::filesystem;
namespace {
struct Transfer {
    StarterJob &job;
    std::ostream &output;
    unsigned limit;
    std::string host, path;
    unsigned status = 0;
    std::string error{};
    bool append(const char *bytes, size_t count) {
        if (job.cancel || count > limit - job.received.load())
            return false;
        if (!output.write(bytes, count))
            return false;
        job.received += unsigned(count);
        return true;
    }
};
#ifdef _WIN32
struct InternetHandle {
    HINTERNET value;
    ~InternetHandle() {
        if (value)
            WinHttpCloseHandle(value);
    }
};
bool fetch(Transfer &transfer) {
    InternetHandle session{WinHttpOpen(L"Zephyra Hub", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.value) session.value = WinHttpOpen(L"Zephyra Hub", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 10000, 10000))
        return false;
    InternetHandle server{WinHttpConnect(session.value,
                                         std::wstring(transfer.host.begin(), transfer.host.end()).c_str(),
                                         INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!server.value)
        return false;
    InternetHandle request{WinHttpOpenRequest(server.value, L"GET",
                                              std::wstring(transfer.path.begin(), transfer.path.end()).c_str(),
                                              nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE)};
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!request.value ||
        !WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy) ||
        !WinHttpSendRequest(request.value, nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr))
        return false;
    DWORD status = 0, length = sizeof status;
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &status, &length, nullptr)) return false;
    transfer.status = status;
    if (status != 200) { transfer.error = "HTTP " + std::to_string(status); return false; }
    char buf[8192];
    DWORD count;
    while (WinHttpReadData(request.value, buf, sizeof buf, &count)) {
        if (!count)
            return true;
        if (!transfer.append(buf, count))
            return false;
    }
    return false;
}
#else
size_t write_data(char *ptr, size_t size, size_t count, void *data) {
    return static_cast<Transfer *>(data)->append(ptr, size * count) ? size * count : 0;
}
int progress(void *user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<StarterJob *>(user)->cancel.load();
}
bool fetch(Transfer &transfer) {
    static const auto initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK)
        return false;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle)
        return false;
    CURL *c = handle.get();
    CURLcode redirect;
#if LIBCURL_VERSION_NUM >= 0x075500
    redirect = curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    // Some distributions compile with newer headers than the linked libcurl.
    if (redirect == CURLE_UNKNOWN_OPTION) {
        const auto *legacy = curl_easy_option_by_name("REDIR_PROTOCOLS");
        if (legacy) redirect = curl_easy_setopt(c, legacy->id, long(CURLPROTO_HTTPS));
    }
#else
    redirect = curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS));
#endif
    if (redirect != CURLE_OK) { transfer.error = curl_easy_strerror(redirect); return false; }
    auto set = [&](CURLoption option, auto value) {
        const auto result = curl_easy_setopt(c, option, value);
        if (result != CURLE_OK) transfer.error = "curl option " + std::to_string(int(option)) + ": " + curl_easy_strerror(result);
        return result;
    };
    if (set( CURLOPT_URL, ("https://" + transfer.host + transfer.path).c_str()) ||
        set( CURLOPT_USERAGENT, "Zephyra-Hub/0.2") ||
        set( CURLOPT_FOLLOWLOCATION, 1L) || set( CURLOPT_MAXREDIRS, 4L) ||
        set( CURLOPT_FAILONERROR, 1L) || set( CURLOPT_NOSIGNAL, 1L) ||
        set( CURLOPT_CONNECTTIMEOUT, 5L) || set( CURLOPT_TIMEOUT, 30L) ||
        set( CURLOPT_NOPROGRESS, 0L) || set( CURLOPT_XFERINFOFUNCTION, progress) ||
        set( CURLOPT_XFERINFODATA, &transfer.job) ||
        set( CURLOPT_WRITEFUNCTION, write_data) ||
        set( CURLOPT_WRITEDATA, &transfer))
        return false;
    long status = 0;
    const auto result = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    transfer.status = unsigned(status);
    if (result != CURLE_OK) transfer.error = curl_easy_strerror(result);
    else if (status != 200) transfer.error = "HTTP " + std::to_string(status);
    return result == CURLE_OK && status == 200;
}
#endif

// Data-only ZIP subset. Never materialize links or archive permissions.
static bool validFolder(const std::string &name) {
    static const std::regex folder("[A-Za-z0-9_-]{1,64}");
    static const std::regex device("con|prn|aux|nul|com[0-9]|lpt[0-9]", std::regex::icase);
    return std::regex_match(name, folder) && !std::regex_match(name, device);
}
void unpack(const std::string &data, const fs::path &stage, StarterJob &job) {
    auto get = [&](size_t offset, int n) {
        unsigned value = 0;
        while (n)
            value = value * 256 + static_cast<unsigned char>(data.at(offset + --n));
        return value;
    };
    const auto &pkg = job.package;
    const std::string prefix = (pkg.kind == "plugin" ? "Plugins/" : "Assets/") + pkg.folder + "/";
    size_t pos = 0, total = 0;
    int files = 0;
    while (get(pos, 4) == 0x04034b50) {
        if (job.cancel)
            throw std::runtime_error("Installation cancelled");
        unsigned method = get(pos + 8, 2), packed = get(pos + 18, 4), size = get(pos + 22, 4);
        unsigned length = get(pos + 26, 2), extra = get(pos + 28, 2);
        if ((get(pos + 6, 2) & ~2048u) || size > 64 * 1024 * 1024 || (total += size) > 256 * 1024 * 1024 ||
            files >= 16384)
            throw std::runtime_error("Invalid package archive");
        auto name = data.substr(pos + 30, length);
        pos += 30 + length + extra;
        if (pos + packed > data.size() || name.empty() || name.find("..") != std::string::npos ||
            name.find_first_of("\\:") != std::string::npos)
            throw std::runtime_error("Invalid archive path");
        auto source = data.data() + pos;
        pos += packed;
        if (name.back() == '/')
            continue;
        if (name == "LICENSE")
            name = prefix + "LICENSE.txt";
        if (name.rfind(prefix, 0))
            throw std::runtime_error("Unexpected package entry");
        fs::path dest = stage;
        for (auto &part : fs::u8path(name.substr(prefix.size()))) {
            auto v = part.u8string();
            if (v.empty() || v.front() == '.' || v.back() == ' ' || v.back() == '.' ||
                v.find_first_of("<>:\"/\\|?*") != std::string::npos || v.find(char(0)) != std::string::npos ||
                std::regex_match(v, std::regex("(con|prn|aux|nul|com[0-9]|lpt[0-9])([.].*)?", std::regex::icase)))
                throw std::runtime_error("Unsafe archive entry");
            dest /= part;
        }
        if (fs::exists(dest))
            throw std::runtime_error("Duplicate package entry");
        fs::create_directories(dest.parent_path());
        std::string bytes(size, '\0');
        if (!method && packed == size)
            bytes.assign(source, size);
        else if (method != 8 || stbi_zlib_decode_noheader_buffer(bytes.data(), size, source, packed) != int(size))
            throw std::runtime_error("Cannot unpack package file");
        std::ofstream out(dest, std::ios::binary);
        out.write(bytes.data(), bytes.size());
        out.close();
        if (!out)
            throw std::runtime_error("Cannot write package file");
        ++files;
    }
    if (!files || get(pos, 4) != 0x02014b50 || (pkg.digest == StorePackage{}.digest && files != 27))
        throw std::runtime_error("Incomplete starter pack");
}
} // namespace

fs::path StorePackage::destination() const {
    if (!validFolder(folder) || (kind != "plugin" && kind != "assets"))
        return {};
    return fs::path(kind == "plugin" ? "Plugins" : "Assets") / folder;
}

bool StorePackage::installed(const fs::path &project) const {
    auto dest = destination();
    if (dest.empty()) return false;
    auto marker = project / dest / ".zpackage";
    std::error_code ec;
    if (fs::is_symlink(project / dest.parent_path(), ec) || fs::is_symlink(project / dest, ec) ||
        fs::is_symlink(marker, ec) || fs::file_size(marker, ec) != 76 || ec) return false;
    std::ifstream input(marker, std::ios::binary);
    std::string header, hash;
    return std::getline(input, header) && header == "ZPACKAGE 1" &&
           std::getline(input, hash) && hash == digest;
}

std::string StarterJob::install(const fs::path &project, const fs::path &offline) try {
    const std::string origin = "https://github.com";
    if (!validFolder(package.folder) || (package.kind != "plugin" && package.kind != "assets") ||
        !std::regex_match(package.digest, std::regex("[a-f0-9]{64}")) || !package.bytes ||
        package.bytes > 128 * 1024 * 1024 ||
        package.url.rfind(origin + "/VLPLAY-Games/zephyra-assets/releases/download/", 0))
        return "Invalid catalog entry";
    auto assets = project / (package.kind == "plugin" ? "Plugins" : "Assets");
    if (!fs::is_directory(project) || fs::is_symlink(assets))
        return "Choose a project with a local Assets folder";
    bool valid = false;
    for (const auto &item : fs::directory_iterator(project))
        if (item.is_regular_file() && item.path().extension() == ".zproject")
            valid = true;
    if (!valid)
        return "No .zproject in the selected folder";
    if (fs::exists(assets / package.folder))
        return "Destination already exists. Existing files were kept.";
    fs::create_directories(assets);
    auto temp = project / (".starter-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(temp))
        return "Cannot create temporary directory";
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } cleanup{temp};
    auto archive = temp / "starter.zip";
    if (offline.empty()) {
        for (int attempt = 0; attempt < 3 && !cancel; ++attempt) {
            received = 0;
            std::ofstream out(archive, std::ios::binary);
            Transfer transfer{*this, out, package.bytes, "github.com", package.url.substr(origin.size())};
            if (fetch(transfer) && received == package.bytes)
                break;
            if (attempt == 2 && !cancel)
                return "HTTPS download failed. Check your connection or use the offline archive.";
        }
    } else {
        if (fs::file_size(offline) != package.bytes)
            return "Unexpected package archive size";
        fs::copy_file(offline, archive);
    }
    if (cancel)
        return "Installation cancelled";
    std::string bytes;
    if (!sdk_check(archive, package.digest.c_str(), &bytes).empty())
        return "Cannot verify package (SHA-256). Installation stopped.";
    unpack(bytes, temp / "content", *this);
    // Publish the receipt and contents together, outside the asset index.
    std::ofstream receipt(temp / "content" / ".zpackage", std::ios::binary);
    receipt << "ZPACKAGE 1\n" << package.digest << '\n';
    receipt.close();
    if (!receipt) return "Cannot register project package";
    if (cancel)
        return "Installation cancelled";
    if (fs::exists(assets / package.folder) || fs::is_symlink(assets))
        return "Package folder changed";
    fs::rename(temp / "content", assets / package.folder);
    return {};
} catch (const std::exception &e) {
    return e.what();
}

std::string StarterJob::catalog() {
    for (auto host : {"vlplay-games.github.io", "raw.githubusercontent.com"}) {
        std::ostringstream out;
        received = 0;
        Transfer transfer{*this, out, 2097152, host,
                          host[0] == 'v' ? "/zephyra-assets/index.json"
                                         : "/VLPLAY-Games/zephyra-assets/main/index.json"};
        if (fetch(transfer))
            return out.str();
        if (cancel)
            break;
    }
    return {};
}
