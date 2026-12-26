#include "mods_model.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace launcher {

namespace {

std::string lower_ascii(const std::string &s) {
    std::string out = s;
    for (char &c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}

}  // namespace

std::vector<std::string> mods_decode_list(const char *encoded) {
    std::vector<std::string> out;
    if (!encoded || !*encoded) return out;
    const char *p = encoded;
    while (*p) {
        const char *bar = p;
        while (*bar && *bar != '|') ++bar;
        if (bar > p) out.emplace_back(p, (size_t)(bar - p));
        p = *bar ? bar + 1 : bar;
    }
    return out;
}

std::string mods_encode_list(const std::vector<std::string> &names, size_t max_len) {
    std::string out;
    for (const auto &n : names) {
        if (n.empty()) continue;
        size_t need = n.size() + (out.empty() ? 0 : 1);
        if (out.size() + need > max_len) break;
        if (!out.empty()) out.push_back('|');
        out += n;
    }
    return out;
}

void mods_apply_preferences(std::vector<ModEntry> &mods, const char *order_list,
                            const char *global_off, const char *violet_off, const char *scarlet_off) {
    auto order_vec = mods_decode_list(order_list);
    auto to_set = [](const char *s) {
        auto v = mods_decode_list(s);
        return std::unordered_set<std::string>(v.begin(), v.end());
    };
    const auto g_off = to_set(global_off);
    const auto v_off = to_set(violet_off);
    const auto s_off = to_set(scarlet_off);

    for (auto &m : mods) {
        m.global_on = (g_off.find(m.name) == g_off.end());
        m.violet_on = (v_off.find(m.name) == v_off.end());
        m.scarlet_on = (s_off.find(m.name) == s_off.end());
    }

    auto rank_of = [&](const std::string &name) -> size_t {
        for (size_t i = 0; i < order_vec.size(); i++) {
            if (order_vec[i] == name) return i;
        }
        return order_vec.size();
    };

    std::sort(mods.begin(), mods.end(), [&](const ModEntry &a, const ModEntry &b) {
        size_t ra = rank_of(a.name);
        size_t rb = rank_of(b.name);
        if (ra != rb) return ra < rb;
        return a.name < b.name;
    });
}

bool mods_move(std::vector<ModEntry> &mods, size_t index, int delta) {
    if (index >= mods.size() || delta == 0) return false;
    if (delta < 0 && index == 0) return false;
    if (delta > 0 && index + 1 >= mods.size()) return false;
    size_t target = (delta < 0) ? index - 1 : index + 1;
    std::swap(mods[index], mods[target]);
    return true;
}

bool mods_move_to_front(std::vector<ModEntry> &mods, const std::string &name) {
    for (size_t i = 0; i < mods.size(); i++) {
        if (mods[i].name == name) {
            if (i == 0) return true;
            ModEntry item = std::move(mods[i]);
            mods.erase(mods.begin() + (std::ptrdiff_t)i);
            mods.insert(mods.begin(), std::move(item));
            return true;
        }
    }
    return false;
}

int mods_count_enabled(const std::vector<ModEntry> &mods, GameSlot slot) {
    int count = 0;
    for (const auto &m : mods) {
        if (m.enabled_for(slot)) count++;
    }
    return count;
}

bool mods_has_ptbr_translation(const std::vector<ModEntry> &mods) {
    for (const auto &m : mods) {
        std::string lo = lower_ascii(m.name);
        if (lo.find("tradu") != std::string::npos ||
            lo.find("pt-br") != std::string::npos ||
            lo.find("ptbr") != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::string mod_badge_initials(const std::string &name) {
    std::string out;
    size_t i = 0;
    int cp_count = 0;
    while (i < name.size() && cp_count < 2) {
        unsigned char b = (unsigned char)name[i];
        size_t len = 1;
        if ((b & 0x80u) == 0) len = 1;
        else if ((b & 0xE0u) == 0xC0u) len = 2;
        else if ((b & 0xF0u) == 0xE0u) len = 3;
        else if ((b & 0xF8u) == 0xF0u) len = 4;
        if (i + len > name.size()) break;  // incomplete trailing UTF-8 sequence: stop cleanly
        if (len == 1) {
            out.push_back((char)std::toupper(b));
        } else {
            out.append(name, i, len);
        }
        i += len;
        cp_count++;
    }
    return out.empty() ? "?" : out;
}

}  // namespace launcher
