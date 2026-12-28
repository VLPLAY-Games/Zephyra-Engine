#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <bcrypt.h>
#else
#include <dlfcn.h>
#endif

// Keep verification independent of the executable under inspection.
inline std::string sdk_check(const std::filesystem::path &path, const char *expected, std::string *verified = nullptr, uint64_t max_bytes = 128ull * 1024 * 1024) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || !size || size > max_bytes || std::filesystem::is_symlink(path, ec))
        return "Missing or invalid SDK component: " + path.u8string();
    std::string bytes(size, '\0');
    std::ifstream input(path, std::ios::binary);
    if (!input.read(bytes.data(), size) || input.peek() != EOF)
        return "Cannot read SDK component: " + path.u8string();
    unsigned char hash[32];
#ifdef _WIN32
    BCRYPT_ALG_HANDLE provider;
    if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
        return "Cannot start the Windows SHA-256 provider";
    auto status = BCryptHash(provider, nullptr, 0, reinterpret_cast<PUCHAR>(bytes.data()),
                             static_cast<ULONG>(size), hash, sizeof hash);
    BCryptCloseAlgorithmProvider(provider, 0);
    if (status) return "SHA-256 verification failed";
#else
    static void *lib = dlopen("libcrypto.so.3", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return "Install libcrypto.so.3 to verify the SDK";
    using Digest = unsigned char *(*)(const unsigned char *, size_t, unsigned char *);
    static auto digest = reinterpret_cast<Digest>(dlsym(lib, "SHA256"));
    if (!digest || !digest(reinterpret_cast<const unsigned char *>(bytes.data()), size, hash))
        return "SHA-256 verification failed";
#endif
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned char value : hash)
        if (*expected++ != digits[value >> 4] || *expected++ != digits[value & 15])
            return "Restore the matching SDK. SHA-256 mismatch for " + path.filename().u8string();
    if (verified) verified->swap(bytes);
    return {};
}
