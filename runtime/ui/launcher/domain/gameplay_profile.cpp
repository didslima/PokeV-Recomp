#include "gameplay_profile.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <errno.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace launcher {

namespace {

constexpr size_t kMaxProfileFileBytes = 64 * 1024;

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string &s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}
#endif

std::string trim_copy(const std::string &s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

bool valid_enhancement_id(const std::string &id) {
    if (id.empty() || id.size() > 64) return false;
    for (unsigned char c : id) {
        if (!(std::isalnum(c) || c == '-' || c == '_')) return false;
    }
    return true;
}

void normalize_id_list(std::vector<std::string> &ids) {
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [](const std::string &s) { return !valid_enhancement_id(s); }),
              ids.end());
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

bool contains_id(const std::vector<std::string> &ids, const std::string &id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

const char *gameplay_profile_key(GameplayProfileKind kind) {
    switch (kind) {
        case GameplayProfileKind::CompleteEdition: return "complete_edition";
        case GameplayProfileKind::Custom:          return "custom";
        case GameplayProfileKind::Vanilla:
        default:                                   return "vanilla";
    }
}

const char *gameplay_profile_name(GameplayProfileKind kind) {
    switch (kind) {
        case GameplayProfileKind::CompleteEdition: return "Complete Edition";
        case GameplayProfileKind::Custom:          return "Custom";
        case GameplayProfileKind::Vanilla:
        default:                                   return "Vanilla";
    }
}

bool gameplay_profile_from_key(const std::string &key, GameplayProfileKind &out) {
    if (key == "vanilla") {
        out = GameplayProfileKind::Vanilla;
        return true;
    }
    if (key == "complete_edition") {
        out = GameplayProfileKind::CompleteEdition;
        return true;
    }
    if (key == "custom") {
        out = GameplayProfileKind::Custom;
        return true;
    }
    return false;
}

const char *compatibility_label(GameCompatibility compat) {
    switch (compat) {
        case GameCompatibility::Both:    return "Violet & Scarlet";
        case GameCompatibility::Violet:  return "Violet only";
        case GameCompatibility::Scarlet: return "Scarlet only";
        case GameCompatibility::None:
        default:                         return "Unavailable";
    }
}

const char *enhancement_category_label(EnhancementCategory cat) {
    switch (cat) {
        case EnhancementCategory::Encounters:    return "Encounters";
        case EnhancementCategory::Evolution:     return "Evolution";
        case EnhancementCategory::QualityOfLife: return "Quality of Life";
        case EnhancementCategory::World:         return "World";
        case EnhancementCategory::Battle:        return "Battle";
        default:                                 return "Other";
    }
}

bool EnhancementRegistry::register_enhancement(EnhancementDescriptor desc) {
    if (!valid_enhancement_id(desc.id) || desc.name.empty()) return false;
    if (find(desc.id) != nullptr) return false;
    items_.push_back(std::move(desc));
    return true;
}

const EnhancementDescriptor *EnhancementRegistry::find(const std::string &id) const {
    for (const auto &it : items_) {
        if (it.id == id) return &it;
    }
    return nullptr;
}

ResolvedGameplayProfile resolve_gameplay_profile(const GameplayProfileConfig &cfg,
                                                 const EnhancementRegistry &reg,
                                                 GameSlot slot) {
    ResolvedGameplayProfile res;
    res.active_profile = cfg.active_profile;
    res.game_slot = slot;
    res.is_non_vanilla = (cfg.active_profile != GameplayProfileKind::Vanilla);
    res.registered_count = reg.size();
    res.items.reserve(reg.size());

    for (const auto &desc : reg.all()) {
        ResolvedEnhancement item;
        item.descriptor = desc;
        item.compatible = is_compatible(desc.compatibility, slot);

        switch (cfg.active_profile) {
            case GameplayProfileKind::Vanilla:
                item.selected = false;
                break;
            case GameplayProfileKind::CompleteEdition:
                item.selected = desc.included_in_complete_edition;
                break;
            case GameplayProfileKind::Custom:
                item.selected = contains_id(cfg.custom_enabled_ids, desc.id);
                break;
        }
        item.effective = item.selected && item.compatible;
        if (item.effective) {
            res.effective_count++;
        } else if (item.selected && !item.compatible) {
            res.incompatible_selected_count++;
        }
        res.items.push_back(std::move(item));
    }
    res.is_modified = (res.effective_count > 0);
    return res;
}

void select_gameplay_profile(GameplayProfileConfig &cfg, GameplayProfileKind kind) {
    cfg.active_profile = kind;
}

bool set_custom_enhancement_enabled(GameplayProfileConfig &cfg,
                                    const EnhancementRegistry &reg,
                                    GameSlot slot,
                                    const std::string &id,
                                    bool enabled) {
    const EnhancementDescriptor *desc = reg.find(id);
    if (desc == nullptr) return false;

    const bool compat = is_compatible(desc->compatibility, slot);
    if (enabled && !compat) {
        // Never allow enabling an enhancement that is incompatible with the active game slot
        // (including GameCompatibility::None), and never mutate `cfg` when rejecting.
        return false;
    }
    if (!enabled && !compat) {
        // Allow removing an already-present cross-slot item only while in Custom; do not fork a preset.
        if (cfg.active_profile != GameplayProfileKind::Custom ||
            !contains_id(cfg.custom_enabled_ids, id)) {
            return false;
        }
    }

    if (cfg.active_profile != GameplayProfileKind::Custom) {
        // Seed Custom from the prior profile's *selected* items (not slot-filtered `effective`)
        // so cross-slot Complete Edition items are preserved when switching back to the other game.
        ResolvedGameplayProfile cur = resolve_gameplay_profile(cfg, reg, slot);
        cfg.custom_enabled_ids.clear();
        for (const auto &it : cur.items) {
            if (it.selected) {
                cfg.custom_enabled_ids.push_back(it.descriptor.id);
            }
        }
        cfg.active_profile = GameplayProfileKind::Custom;
    }

    auto it = std::find(cfg.custom_enabled_ids.begin(), cfg.custom_enabled_ids.end(), id);
    if (enabled) {
        if (it == cfg.custom_enabled_ids.end()) cfg.custom_enabled_ids.push_back(id);
    } else {
        if (it != cfg.custom_enabled_ids.end()) cfg.custom_enabled_ids.erase(it);
    }
    normalize_id_list(cfg.custom_enabled_ids);
    return true;
}

std::string serialize_gameplay_profile_ini(const GameplayProfileConfig &cfg) {
    std::vector<std::string> ids = cfg.custom_enabled_ids;
    normalize_id_list(ids);

    std::ostringstream oss;
    oss << "# PokeV-Recomp gameplay profile configuration (independent of saves and cheats)\n";
    oss << "version = 1\n";
    oss << "profile = " << gameplay_profile_key(cfg.active_profile) << "\n";
    oss << "custom_enabled = ";
    for (size_t i = 0; i < ids.size(); i++) {
        if (i > 0) oss << ",";
        oss << ids[i];
    }
    oss << "\n";
    return oss.str();
}

bool parse_gameplay_profile_ini(const std::string &text, GameplayProfileConfig &out) {
    out = GameplayProfileConfig{};

    std::string input = text;
    // Strip UTF-8 BOM if saved by external editors (e.g. Windows Notepad).
    if (input.size() >= 3 &&
        static_cast<unsigned char>(input[0]) == 0xEF &&
        static_cast<unsigned char>(input[1]) == 0xBB &&
        static_cast<unsigned char>(input[2]) == 0xBF) {
        input.erase(0, 3);
    }

    GameplayProfileConfig parsed;
    bool saw_profile_key = false;
    bool profile_valid = false;
    bool bad_version = false;

    std::istringstream iss(input);
    std::string line;
    while (std::getline(iss, line)) {
        std::string trimmed = trim_copy(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;

        std::string key = trim_copy(trimmed.substr(0, eq));
        std::string val = trim_copy(trimmed.substr(eq + 1));

        if (key == "version") {
            if (val != "1") bad_version = true;
        } else if (key == "profile") {
            saw_profile_key = true;
            GameplayProfileKind k = GameplayProfileKind::Vanilla;
            if (gameplay_profile_from_key(val, k)) {
                parsed.active_profile = k;
                profile_valid = true;
            } else {
                // Corrupt duplicate/override invalidates profile instead of keeping an earlier value.
                profile_valid = false;
            }
        } else if (key == "custom_enabled") {
            parsed.custom_enabled_ids.clear();
            std::istringstream css(val);
            std::string tok;
            while (std::getline(css, tok, ',')) {
                std::string t = trim_copy(tok);
                if (valid_enhancement_id(t)) parsed.custom_enabled_ids.push_back(t);
            }
            normalize_id_list(parsed.custom_enabled_ids);
        }
    }

    if (bad_version || !saw_profile_key || !profile_valid) {
        // Clean fallback to Vanilla with zero partial-state leakage.
        out = GameplayProfileConfig{};
        return false;
    }

    out = std::move(parsed);
    return true;
}

ProfileLoadStatus load_gameplay_profile_file_status(const std::string &path, GameplayProfileConfig &out) {
    out = GameplayProfileConfig{};
    if (path.empty()) return ProfileLoadStatus::NotFound;

    FILE *f = nullptr;
#ifdef _WIN32
    std::wstring wpath = utf8_to_wide(path);
    if (wpath.empty()) return ProfileLoadStatus::NotFound;
    f = _wfopen(wpath.c_str(), L"rb");
    if (!f) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            return ProfileLoadStatus::NotFound;
        }
        return ProfileLoadStatus::CorruptFallback;
    }
#else
    f = std::fopen(path.c_str(), "rb");
    if (!f) {
        return (errno == ENOENT) ? ProfileLoadStatus::NotFound : ProfileLoadStatus::CorruptFallback;
    }
#endif

    std::string data;
    char buf[4096];
    while (data.size() < kMaxProfileFileBytes) {
        const size_t want = std::min(sizeof(buf), kMaxProfileFileBytes - data.size());
        const size_t got = std::fread(buf, 1, want, f);
        if (got > 0) data.append(buf, got);
        if (got < want) break;
    }
    const bool read_err = (std::ferror(f) != 0);
    const bool truncated_cap = (data.size() >= kMaxProfileFileBytes && std::fgetc(f) != EOF);
    std::fclose(f);

    if (read_err || truncated_cap) {
        out = GameplayProfileConfig{};
        return ProfileLoadStatus::CorruptFallback;
    }
    return parse_gameplay_profile_ini(data, out) ? ProfileLoadStatus::Ok : ProfileLoadStatus::CorruptFallback;
}

bool load_gameplay_profile_file(const std::string &path, GameplayProfileConfig &out) {
    return load_gameplay_profile_file_status(path, out) == ProfileLoadStatus::Ok;
}

bool save_gameplay_profile_file(const std::string &path, const GameplayProfileConfig &cfg,
                                std::string *out_err) {
    if (path.empty()) {
        if (out_err) *out_err = "Empty gameplay profile path";
        return false;
    }
    const std::string tmp = path + ".tmp";
    const std::string body = serialize_gameplay_profile_ini(cfg);

#ifdef _WIN32
    std::wstring wpath = utf8_to_wide(path);
    std::wstring wtmp = utf8_to_wide(tmp);
    if (wpath.empty() || wtmp.empty()) {
        if (out_err) *out_err = "Invalid UTF-8 gameplay profile path";
        return false;
    }
    FILE *f = _wfopen(wtmp.c_str(), L"wb");
    if (!f) {
        if (out_err) *out_err = "Could not open temporary file for writing";
        return false;
    }
    const bool write_ok =
        (body.empty() || std::fwrite(body.data(), 1, body.size(), f) == body.size()) &&
        std::fflush(f) == 0 &&
        _commit(_fileno(f)) == 0;
    const bool close_ok = (std::fclose(f) == 0);
    if (!write_ok || !close_ok) {
        DeleteFileW(wtmp.c_str());
        if (out_err) *out_err = "Failed writing gameplay profile configuration";
        return false;
    }
    // Atomic replace on Windows — never delete the existing config before MoveFileExW succeeds.
    if (!MoveFileExW(wtmp.c_str(), wpath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(wtmp.c_str());
        if (out_err) *out_err = "Failed replacing gameplay profile configuration file";
        return false;
    }
    return true;
#else
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) {
        if (out_err) *out_err = "Could not open temporary file for writing";
        return false;
    }
    const bool write_ok =
        (body.empty() || std::fwrite(body.data(), 1, body.size(), f) == body.size()) &&
        std::fflush(f) == 0 &&
        fsync(fileno(f)) == 0;
    const bool close_ok = (std::fclose(f) == 0);
    if (!write_ok || !close_ok) {
        std::remove(tmp.c_str());
        if (out_err) *out_err = "Failed writing gameplay profile configuration";
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        if (out_err) *out_err = "Failed replacing gameplay profile configuration file";
        return false;
    }
    return true;
#endif
}

}  // namespace launcher
