// Cross-platform UTF-8 filesystem path helpers (fixes Windows ANSI fopen/stat/remove failures on non-ASCII paths).
#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <sys/stat.h>
#endif

namespace launcher {

static inline std::filesystem::path utf8_path(const std::string &p) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(p.data()), p.size()));
#else
    return std::filesystem::u8path(p);
#endif
}

static inline std::string utf8_from_path(const std::filesystem::path &p) {
#if defined(__cpp_char8_t)
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char *>(u8.data()), u8.size());
#else
    return p.u8string();
#endif
}

static inline FILE *utf8_fopen(const std::string &path, const char *mode) {
#ifdef _WIN32
    std::filesystem::path fp = std::filesystem::u8path(path);
    std::wstring wmode;
    for (const char *c = mode; c && *c; ++c) wmode.push_back(static_cast<wchar_t>(*c));
    return _wfopen(fp.c_str(), wmode.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

static inline bool utf8_file_exists(const std::string &path) {
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::u8path(path), ec) && !ec;
}

static inline bool utf8_is_regular_file(const std::string &path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::u8path(path), ec) && !ec;
}

static inline void utf8_remove_file(const std::string &path) {
    std::error_code ec;
    std::filesystem::remove(std::filesystem::u8path(path), ec);
}

}  // namespace launcher
