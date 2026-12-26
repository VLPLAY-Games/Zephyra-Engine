#include "starter.h"
#include <fstream>
#include <random>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif
#include "sdk_check.h"

extern "C" int stbi_zlib_decode_noheader_buffer(char *, int, const char *, int);
namespace fs = std::filesystem;
namespace {
constexpr auto digest = "4788524decea5022ad469b64296338315a4da24a9ca236022ebc9bbd29b5cd6d";
#define STARTER_URL "/VLPLAY-Games/zephyra-assets/releases/download/starter-0.1.0/starter-0.1.0.zip"
struct Transfer {
    StarterJob &job;
    std::ofstream output;
    bool append(const char *bytes, size_t count) {
        if (job.cancel || count > StarterJob::size - job.received.load()) return false;
        if (!output.write(bytes, count)) return false;
        job.received += unsigned(count);
        return true;
    }
};
#ifdef _WIN32
struct InternetHandle {
    HINTERNET value;
    ~InternetHandle() { if (value) WinHttpCloseHandle(value); }
};
bool fetch(Transfer &transfer) {
    InternetHandle session{WinHttpOpen(L"Zephyra Hub", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        nullptr, nullptr, 0)};
    if (!session.value || !WinHttpSetTimeouts(session.value, 5000, 5000, 10000, 10000)) return false;
    InternetHandle server{WinHttpConnect(session.value, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!server.value) return false;
    InternetHandle request{WinHttpOpenRequest(server.value, L"GET", L"" STARTER_URL, nullptr,
                                              nullptr, nullptr, WINHTTP_FLAG_SECURE)};
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!request.value || !WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy)
        || !WinHttpSendRequest(request.value, nullptr, 0, nullptr, 0, 0, 0)
        || !WinHttpReceiveResponse(request.value, nullptr)) return false;
    DWORD status = 0, length = sizeof status;
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &length, nullptr) || status != 200) return false;
    char buf[8192];
    DWORD count;
    while (WinHttpReadData(request.value, buf, sizeof buf, &count)) {
        if (!count) return true;
        if (!transfer.append(buf, count)) return false;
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
    if (initialized != CURLE_OK) return false;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle) return false;
    CURL *c = handle.get();
    if (curl_easy_setopt(c, CURLOPT_URL, "https://github.com" STARTER_URL) ||
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https") ||
#else
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS)) ||
#endif
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L) ||
        curl_easy_setopt(c, CURLOPT_MAXREDIRS, 4L) ||
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L) ||
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L) ||
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L) ||
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L) ||
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L) ||
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progress) ||
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &transfer.job) ||
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_data) ||
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &transfer)) return false;
    long status = 0;
    return curl_easy_perform(c) == CURLE_OK && !curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status) && status == 200;
}
#endif

// Only the pinned Starter archive is supported. No links, data descriptors,
// ZIP64, encrypted entries or paths outside Assets/Starter are extracted.
void unpack(const std::string &data, const fs::path &stage, StarterJob &job) {
    auto get = [&](size_t offset, int n) {
        unsigned value = 0;
        while (n) value = value * 256 + static_cast<unsigned char>(data.at(offset + --n));
        return value;
    };
    size_t pos = 0, total = 0;
    int files = 0;
    while (get(pos, 4) == 0x04034b50) {
        if (job.cancel) throw std::runtime_error("Installation cancelled");
        unsigned method = get(pos+8,2), packed = get(pos+18,4), size = get(pos+22,4);
        unsigned length = get(pos+26,2), extra = get(pos+28,2);
        if (get(pos+6,2) || size > 1024*1024 || (total += size) > 2*1024*1024)
            throw std::runtime_error("Invalid starter archive");
        auto name = data.substr(pos+30, length);
        pos += 30 + length + extra;
        if (pos + packed > data.size() || name.empty() || name.find("..") != std::string::npos ||
            name.find_first_of("\\:") != std::string::npos)
            throw std::runtime_error("Invalid archive path");
        auto source = data.data()+pos;
        pos += packed;
        if (name.back() == '/') continue;
        if (name == "LICENSE") name = "Assets/Starter/LICENSE.txt";
        if (name.rfind("Assets/Starter/",0) || name.at(15) == '/')
            throw std::runtime_error("Unexpected starter entry");
        auto dest = stage / name.substr(15);
        fs::create_directories(dest.parent_path());
        std::string bytes(size, '\0');
        if (!method && packed == size) bytes.assign(source, size);
        else if (method != 8 || stbi_zlib_decode_noheader_buffer(bytes.data(), size, source, packed) != int(size))
            throw std::runtime_error("Cannot unpack starter file");
        std::ofstream out(dest, std::ios::binary);
        out.write(bytes.data(), bytes.size());
        out.close();
        if (!out) throw std::runtime_error("Cannot write starter file");
        ++files;
    }
    if (files != 27) throw std::runtime_error("Incomplete starter pack");
}
}

std::string StarterJob::install(const fs::path &project, const fs::path &offline) try {
    auto assets = project / "Assets";
    if (!fs::is_directory(project) || fs::is_symlink(assets)) return "Choose a project with a local Assets folder";
    bool valid = false;
    for (const auto &item : fs::directory_iterator(project))
        if (item.is_regular_file() && item.path().extension() == ".zproject") valid = true;
    if (!valid) return "No .zproject in the selected folder";
    if (fs::exists(assets/"Starter")) return "Assets/Starter already exists. Existing files were kept.";
    fs::create_directories(assets);
    auto temp = assets / (".starter-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(temp)) return "Cannot create temporary directory";
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{temp};
    auto archive = temp/"starter.zip";
    if (offline.empty()) {
        for (int attempt = 0; attempt < 3 && !cancel; ++attempt) {
            received = 0;
            Transfer transfer{*this, std::ofstream(archive, std::ios::binary)};
            if (fetch(transfer) && received == size) break;
            if (attempt == 2 && !cancel) return "HTTPS download failed. Check your connection or use the offline archive.";
        }
    } else {
        if (fs::file_size(offline) != size) return "Unexpected Starter archive size";
        fs::copy_file(offline, archive);
    }
    if (cancel) return "Installation cancelled";
    std::string bytes;
    if (!sdk_check(archive, digest, &bytes).empty()) return "Cannot verify Starter 0.1.0 (SHA-256). Installation stopped.";
    unpack(bytes, temp/"content", *this);
    if (cancel) return "Installation cancelled";
    if (fs::exists(assets/"Starter")) return "Starter folder already exists";
    fs::rename(temp/"content", assets/"Starter");
    return {};
} catch (const std::exception &e) { return e.what(); }
