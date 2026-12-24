#include "nuzlocke_reader.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace launcher {

namespace {

uint64_t fnv1a_64(const char *data, size_t len) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) {
        h ^= (unsigned char)data[i];
        h *= 1099511628211ull;
    }
    return h;
}

std::string trim_cr(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

}  // namespace

NuzlockeSummary nuzlocke_parse_text(const std::string &content) {
    NuzlockeSummary out;
    if (content.empty()) return out;

    // Normalize line endings when computing FNV-1a up to the "check " line (matching sv_nuzlocke.c).
    std::string prefix_for_hash;
    size_t pos = 0;
    bool first_line = true;
    bool seen_over = false;
    bool seen_given_up = false;

    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        size_t next_pos = (nl == std::string::npos) ? content.size() : nl + 1;
        std::string raw_line = content.substr(pos, next_pos - pos);
        std::string line = trim_cr(raw_line);
        pos = next_pos;

        if (line.rfind("check ", 0) == 0) {
            out.checksum_present = true;
            char *endp = nullptr;
            unsigned long long expected = std::strtoull(line.c_str() + 6, &endp, 16);
            if (endp && endp != line.c_str() + 6) {
                uint64_t actual = fnv1a_64(prefix_for_hash.data(), prefix_for_hash.size());
                out.checksum_valid = (actual == (uint64_t)expected);
            }
            continue;
        }
        prefix_for_hash += raw_line;

        if (first_line) {
            first_line = false;
            if (line.rfind("nuzlocke ", 0) == 0) {
                out.format_version = std::atoi(line.c_str() + 9);
                continue;
            } else {
                out.format_version = 1;
            }
        }

        if (line.empty()) continue;
        if (line == "started") {
            out.started = true;
        } else if (line == "over") {
            seen_over = true;
        } else if (line == "given up") {
            seen_given_up = true;
        } else if (line.rfind("area ", 0) == 0) {
            out.areas.push_back(line.substr(5));
        } else if (line.rfind("family ", 0) == 0) {
            out.families.push_back(line.substr(7));
        } else if (line.rfind("event ", 0) == 0) {
            // Format: event <time> <kind> <text...>
            std::istringstream iss(line.substr(6));
            NuzlockeEvent ev;
            if (iss >> ev.time_str >> ev.kind) {
                std::getline(iss, ev.text);
                if (!ev.text.empty() && ev.text[0] == ' ') ev.text.erase(0, 1);
                out.recent_events.push_back(std::move(ev));
            }
        } else {
            // Dead entry: <EC> Lv.<n> <name>
            size_t lv_pos = line.find(" Lv.");
            if (lv_pos != std::string::npos && lv_pos > 0) {
                NuzlockeDeadMon d;
                d.ec_hex = line.substr(0, lv_pos);
                const char *lv_str = line.c_str() + lv_pos + 4;
                char *after_lv = nullptr;
                d.level = (int)std::strtol(lv_str, &after_lv, 10);
                if (after_lv && *after_lv == ' ') d.name = after_lv + 1;
                out.dead.push_back(std::move(d));
            }
        }
    }

    if (seen_given_up) {
        out.state = NuzlockeState::GivenUp;
    } else if (seen_over) {
        out.state = NuzlockeState::GameOver;
    } else if (out.started || out.format_version >= 2 || !out.dead.empty() || !out.areas.empty()) {
        out.state = NuzlockeState::Active;
    }

    return out;
}

NuzlockeSummary nuzlocke_read_file(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return nuzlocke_parse_text(ss.str());
}

}  // namespace launcher
