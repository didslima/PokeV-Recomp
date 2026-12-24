#include "saves_model.h"

#include <algorithm>
#include <cstdio>

namespace launcher {

void saves_sort_backups(std::vector<BackupEntry> &backups) {
    std::sort(backups.begin(), backups.end(), [](const BackupEntry &a, const BackupEntry &b) {
        if (a.mtime != b.mtime) return a.mtime > b.mtime;
        return a.name > b.name;
    });
}

std::string saves_next_backup_path(const std::string &save_root, std::time_t now,
                                   const std::function<bool(const std::string &)> &exists_fn) {
    struct tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char stamp[48];
    std::strftime(stamp, sizeof stamp, "backup-%Y%m%d-%H%M%S", &tm_buf);
    std::string prefix = save_root;
    while (!prefix.empty() && (prefix.back() == '/' || prefix.back() == '\\')) prefix.pop_back();
    std::string base = prefix.empty() ? std::string(stamp) : (prefix + "/" + stamp);
    std::string candidate = base;
    for (int i = 2; exists_fn && exists_fn(candidate) && i < 1000; i++) {
        candidate = base + "-" + std::to_string(i);
    }
    if (exists_fn && exists_fn(candidate)) {
        return {};  // Exhausted collision slots; caller must refuse rather than overwrite existing backup.
    }
    return candidate;
}

std::string format_bytes(uint64_t bytes, bool comma_decimal) {
    char buf[64];
    if (bytes < 1024ull) {
        std::snprintf(buf, sizeof buf, "%llu B", (unsigned long long)bytes);
    } else if (bytes < 1024ull * 1024ull) {
        std::snprintf(buf, sizeof buf, "%.1f KB", (double)bytes / 1024.0);
    } else if (bytes < 1024ull * 1024ull * 1024ull) {
        std::snprintf(buf, sizeof buf, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof buf, "%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    }
    std::string out(buf);
    if (comma_decimal) {
        for (char &c : out) {
            if (c == '.') c = ',';
        }
    }
    return out;
}

std::string format_timestamp(std::time_t t, bool day_first) {
    if (t <= 0) return {};
    struct tm tm_buf{};
#ifdef _WIN32
    if (localtime_s(&tm_buf, &t) != 0) return {};
#else
    if (!localtime_r(&t, &tm_buf)) return {};
#endif
    char buf[64];
    std::strftime(buf, sizeof buf, day_first ? "%d/%m/%Y %H:%M" : "%Y-%m-%d %H:%M", &tm_buf);
    return buf;
}

}  // namespace launcher
