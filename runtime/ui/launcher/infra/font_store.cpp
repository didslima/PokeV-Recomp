#include "font_store.h"

#include <cctype>
#include <filesystem>

namespace launcher {

namespace {

namespace fs = std::filesystem;

constexpr const char *kStandardFonts[] = {
    "nintendo_udsg-r_std_003.bfttf",
    "nintendo_udsg-r_std_003.ttf",
    "nintendo_udsgr_std_003.ttf",
    "nintendo_udsgr_std_003.bfttf",
};

constexpr const char *kExtendedFonts[] = {
    "nintendo_ext_003.bfttf",
    "nintendo_ext_003.ttf",
};

// (one group per SharedFontType of runtime/hle/pl.c: either name serves)
constexpr const char *kCjkFonts[][2] = {
    {"nintendo_udsg-r_org_zh-cn_003.bfttf", "nintendo_udsg-r_org_zh-cn_003.ttf"},
    {"nintendo_udsg-r_ext_zh-cn_003.bfttf", "nintendo_udsg-r_ext_zh-cn_003.ttf"},
    {"nintendo_udjxh-db_zh-tw_003.bfttf", "nintendo_udjxh-db_zh-tw_003.ttf"},
    {"nintendo_udsg-r_ko_003.bfttf", "nintendo_udsg-r_ko_003.ttf"},
};

fs::path to_fs_path(const std::string &u8) {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(u8.begin(), u8.end()));
#else
    return fs::u8path(u8);
#endif
}

}  // namespace

std::string font_basename_lower(const std::string &path) {
    size_t slash = path.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    for (char &c : base) c = (char)std::tolower((unsigned char)c);
    return base;
}

bool font_is_recognized_name(const std::string &low) {
    for (const char *n : kStandardFonts) {
        if (low == n) return true;
    }
    for (const char *n : kExtendedFonts) {
        if (low == n) return true;
    }
    for (const auto &group : kCjkFonts) {
        for (const char *n : group) {
            if (low == n) return true;
        }
    }
    return false;
}

FontStatus font_store_status(const std::string &fonts_dir) {
    FontStatus st;
    std::error_code ec;
    fs::path dir = to_fs_path(fonts_dir);
    for (const char *n : kStandardFonts) {
        if (fs::is_regular_file(dir / n, ec)) {
            st.has_standard = true;
            break;
        }
    }
    for (const char *n : kExtendedFonts) {
        if (fs::is_regular_file(dir / n, ec)) {
            st.has_extended = true;
            break;
        }
    }
    st.has_cjk = true;
    for (const auto &group : kCjkFonts) {
        st.has_cjk &= fs::is_regular_file(dir / group[0], ec) || fs::is_regular_file(dir / group[1], ec);
    }
    return st;
}

FontImportResult font_store_import(const std::vector<std::string> &source_paths,
                                   const std::string &fonts_dir) {
    FontImportResult res;
    if (source_paths.empty()) return res;

    std::error_code ec;
    fs::path dir = to_fs_path(fonts_dir);
    fs::create_directories(dir, ec);
    if (ec) {
        res.failed = (int)source_paths.size();
        return res;
    }

    for (const auto &src_str : source_paths) {
        std::string low = font_basename_lower(src_str);
        if (!font_is_recognized_name(low)) {
            res.skipped++;
            continue;
        }
        fs::path src = to_fs_path(src_str);
        fs::path dst = dir / low;
        fs::path tmp = dir / (low + ".tmp");
        ec.clear();
        fs::copy_file(src, tmp, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            fs::remove(tmp, ec);
            res.failed++;
            continue;
        }
        ec.clear();
        fs::rename(tmp, dst, ec);
        if (ec) {
            // Fallback on platforms where rename over existing fails.
            std::error_code ec2;
            fs::remove(dst, ec2);
            ec.clear();
            fs::rename(tmp, dst, ec);
        }
        if (ec) {
            std::error_code ec2;
            fs::remove(tmp, ec2);
            res.failed++;
            continue;
        }
        res.imported++;
    }
    return res;
}

int font_store_remove_all(const std::string &fonts_dir) {
    int removed = 0;
    std::error_code ec;
    fs::path dir = to_fs_path(fonts_dir);
    for (const char *n : kStandardFonts) {
        ec.clear();
        if (fs::remove(dir / n, ec)) removed++;
    }
    for (const char *n : kExtendedFonts) {
        ec.clear();
        if (fs::remove(dir / n, ec)) removed++;
    }
    for (const auto &group : kCjkFonts) {
        for (const char *n : group) {
            ec.clear();
            if (fs::remove(dir / n, ec)) removed++;
        }
    }
    return removed;
}

}  // namespace launcher
