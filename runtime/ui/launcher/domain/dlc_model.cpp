#include "dlc_model.h"
#include "../infra/utf8_path.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <filesystem>

namespace fs = std::filesystem;

namespace launcher {

int count_dlc_images(const std::string &game_dir) {
    if (game_dir.empty()) return 0;
    int n = 0;
    std::error_code ec;
    for (auto it = fs::directory_iterator(utf8_path(game_dir) / "aoc", ec); !ec && it != fs::directory_iterator();
         it.increment(ec)) {
        if (it->path().extension() == ".bin" && !it->path().stem().empty()) n++;
    }
    return n;
}

namespace {

// (4 hex digits at `at`; past the end or not hex: 0)
unsigned hex4(const std::string &s, size_t at) {
    return at < s.size() ? static_cast<unsigned>(std::strtoul(s.substr(at, 4).c_str(), nullptr, 16)) : 0;
}

void put_utf8(std::string &v, unsigned u) {
    if (u < 0x80) {
        v += static_cast<char>(u);
    } else if (u < 0x800) {
        v += static_cast<char>(0xC0 | u >> 6);
        v += static_cast<char>(0x80 | (u & 63));
    } else if (u < 0x10000) {
        v += static_cast<char>(0xE0 | u >> 12);
        v += static_cast<char>(0x80 | (u >> 6 & 63));
        v += static_cast<char>(0x80 | (u & 63));
    } else {
        v += static_cast<char>(0xF0 | u >> 18);
        v += static_cast<char>(0x80 | (u >> 12 & 63));
        v += static_cast<char>(0x80 | (u >> 6 & 63));
        v += static_cast<char>(0x80 | (u & 63));
    }
}

}  // namespace

// The file is a list of {"path": <package>, "dlc_nca_list": [{"path": <...>.nca, ...}]}: every JSON string that ends like
// a package is one (the NCAs' own paths end in .nca), whatever a later Ryujinx names the fields.
std::vector<std::string> parse_ryujinx_dlc_paths(const std::string &s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '"') continue;
        std::string v;
        for (i++; i < s.size() && s[i] != '"'; i++) {
            if (s[i] != '\\' || i + 1 >= s.size()) {
                v += s[i];
                continue;
            }
            const char c = s[++i];
            if (c != 'u') {
                v += c == 'n' ? '\n' : c == 't' ? '\t' : c;
                continue;
            }
            unsigned u = hex4(s, i + 1);
            i += 4;
            if (u >= 0xD800 && u < 0xDC00 && s.compare(std::min(i + 1, s.size()), 2, "\\u") == 0) {  // (a surrogate pair)
                const unsigned lo = hex4(s, i + 3);
                if (lo >= 0xDC00 && lo < 0xE000) {
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                    i += 6;
                }
            }
            put_utf8(v, u >= 0xD800 && u < 0xE000 ? 0xFFFD : u);  // (half a pair is no character: not a path's)
        }
        std::string ext = v.size() > 4 ? v.substr(v.size() - 4) : "";
        for (char &ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if ((ext == ".nsp" || ext == ".xci") && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    }
    return out;
}

std::vector<std::string> find_ryujinx_dlc_packages(const std::vector<std::string> &ryujinx_dirs, GameSlot slot) {
    std::vector<std::string> out;
    const char *title = slot == GameSlot::Scarlet ? "0100a3d008c5c000" : "01008f6008c5e000";
    for (const std::string &d : ryujinx_dirs) {
        try {  // (Windows: a path that isn't valid UTF-8 throws; another program's file never ends the start screen)
            FILE *f = utf8_fopen(d + "/games/" + title + "/dlc.json", "rb");
            if (!f) continue;
            std::string s(1 << 20, 0);
            s.resize(std::fread(&s[0], 1, s.size(), f));
            std::fclose(f);
            for (const std::string &p : parse_ryujinx_dlc_paths(s)) {
                if (utf8_is_regular_file(p) && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
            }
        } catch (const std::exception &) {
        }
    }
    return out;
}

}  // namespace launcher
