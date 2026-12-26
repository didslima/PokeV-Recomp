#include "nuzlocke_reader.h"
#include "../infra/utf8_path.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace launcher {

namespace {

// Matches runtime/hle/sv_nuzlocke.c fnv(): 32-bit FNV-1a over the raw prefix before "\ncheck ".
uint32_t fnv1a_32(const char *data, size_t len) {
    uint32_t h = 0x811c9dc5u;
    for (size_t i = 0; i < len; i++) {
        h ^= static_cast<uint8_t>(data[i]);
        h *= 0x01000193u;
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

    // Match runtime/hle/sv_nuzlocke.c state_check(): locate the LAST "\ncheck " line and compare
    // its 8-hex value against 32-bit FNV-1a of the raw bytes preceding that line.
    size_t last_check_pos = std::string::npos;
    for (size_t search = 0;;) {
        size_t found = content.find("\ncheck ", search);
        if (found == std::string::npos) break;
        last_check_pos = found + 1;
        search = found + 1;
    }
    if (last_check_pos != std::string::npos) {
        out.checksum_present = true;
        unsigned int expected = 0;
        if (std::sscanf(content.c_str() + last_check_pos, "check %8x", &expected) == 1) {
            const uint32_t actual = fnv1a_32(content.data(), last_check_pos);
            out.checksum_valid = (actual == static_cast<uint32_t>(expected));
        }
    }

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
            continue;
        }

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
    std::ifstream f(utf8_path(path), std::ios::binary);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return nuzlocke_parse_text(ss.str());
}

}  // namespace launcher
