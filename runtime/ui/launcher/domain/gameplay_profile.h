// Gameplay Profiles & Modular Gameplay Enhancements domain model.
// Pure C++17: zero ImGui/SDL/OS UI dependencies.
//
// Architectural boundaries:
// - Gameplay Profiles (Vanilla / Complete Edition / Custom) are strictly separate from Cheats
//   (Tools > Cheats) and Debug Tools (Updates & Diagnostics / Settings > Advanced).
// - Profiles are independent of Scarlet/Violet game installation state and NEVER modify save files.
// - Compatibility per game slot (Violet / Scarlet) is explicitly modeled and resolved per slot.
// - In Milestone 2, EnhancementRegistry starts empty (zero fake/placeholder enhancements).
#pragma once

#include "game_slot.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace launcher {

enum class GameplayProfileKind {
    Vanilla = 0,
    CompleteEdition = 1,
    Custom = 2,
};

enum class EnhancementCategory {
    Encounters = 0,
    Evolution,
    QualityOfLife,
    World,
    Battle,
};

// Explicit bitmask representing which game versions an enhancement supports.
enum class GameCompatibility : uint8_t {
    None = 0,
    Violet = 1u << 0,
    Scarlet = 1u << 1,
    Both = Violet | Scarlet,
};

static inline bool is_compatible(GameCompatibility compat, GameSlot slot) {
    const uint8_t mask = static_cast<uint8_t>(compat);
    const uint8_t bit = (slot == GameSlot::Scarlet)
                            ? static_cast<uint8_t>(GameCompatibility::Scarlet)
                            : static_cast<uint8_t>(GameCompatibility::Violet);
    return (mask & bit) != 0;
}

const char *gameplay_profile_key(GameplayProfileKind kind);
const char *gameplay_profile_name(GameplayProfileKind kind);
bool gameplay_profile_from_key(const std::string &key, GameplayProfileKind &out);
const char *compatibility_label(GameCompatibility compat);
const char *enhancement_category_label(EnhancementCategory cat);

struct EnhancementDescriptor {
    std::string id;
    std::string name;
    std::string description;
    EnhancementCategory category = EnhancementCategory::QualityOfLife;
    GameCompatibility compatibility = GameCompatibility::Both;
    bool included_in_complete_edition = false;
    bool requires_restart = true;
    std::string name_pt = {}, description_pt = {};  // (the other languages are found by the English: runtime/ui_text.c)
};

struct GameplayProfileConfig {
    GameplayProfileKind active_profile = GameplayProfileKind::Vanilla;
    // Preserved independently of active_profile so switching Custom -> Vanilla -> Custom is lossless.
    std::vector<std::string> custom_enabled_ids;
};

struct ResolvedEnhancement {
    // Stored by value (never a raw pointer into EnhancementRegistry's vector) so snapshots are immune
    // to reallocation / Heap-Use-After-Free.
    EnhancementDescriptor descriptor;
    bool selected = false;    // Selected by current profile or custom map
    bool compatible = false;  // Explicitly compatible with target GameSlot
    bool effective = false;   // selected && compatible
};

struct ResolvedGameplayProfile {
    GameplayProfileKind active_profile = GameplayProfileKind::Vanilla;
    GameSlot game_slot = GameSlot::Violet;
    bool is_non_vanilla = false;   // True when user selected Complete Edition or Custom preference
    bool is_modified = false;      // True iff effective_count > 0 (actual runtime enhancements active)
    size_t registered_count = 0;
    size_t effective_count = 0;
    size_t incompatible_selected_count = 0;
    std::vector<ResolvedEnhancement> items;
};

enum class ProfileLoadStatus {
    Ok = 0,
    NotFound,
    CorruptFallback,
};

class EnhancementRegistry {
public:
    // Registers a modular enhancement descriptor. Rejects empty or duplicate IDs.
    bool register_enhancement(EnhancementDescriptor desc);

    const std::vector<EnhancementDescriptor> &all() const { return items_; }
    const EnhancementDescriptor *find(const std::string &id) const;
    size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }

private:
    std::vector<EnhancementDescriptor> items_;
};

// Resolves `cfg` against `reg` for a specific `GameSlot` (Violet or Scarlet).
ResolvedGameplayProfile resolve_gameplay_profile(const GameplayProfileConfig &cfg,
                                                 const EnhancementRegistry &reg,
                                                 GameSlot slot);

// Switches active profile without discarding saved custom selections.
void select_gameplay_profile(GameplayProfileConfig &cfg, GameplayProfileKind kind);

// Toggles an individual enhancement.
// - Rejects enabling (`enabled == true`) an enhancement incompatible with `slot` (including GameCompatibility::None)
//   without mutating `cfg`.
// - If currently on Vanilla or CompleteEdition, transitions cleanly to Custom seeded from the prior profile's
//   selected items (preserving cross-slot Complete Edition items!) before applying the toggle.
// Returns false if `id` is unregistered or incompatible for enabling.
bool set_custom_enhancement_enabled(GameplayProfileConfig &cfg,
                                    const EnhancementRegistry &reg,
                                    GameSlot slot,
                                    const std::string &id,
                                    bool enabled);

// Pure string INI serialization / parsing (handles UTF-8 BOM, CRLF, validates version == 1,
// cleanly resets `out` to Vanilla on malformed inputs with zero partial-state leakage).
std::string serialize_gameplay_profile_ini(const GameplayProfileConfig &cfg);
bool parse_gameplay_profile_ini(const std::string &text, GameplayProfileConfig &out);

// Atomic UTF-8-safe file persistence (gameplay_profiles.ini inside data_root).
// Uses MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) on Windows and
// fsync + rename on POSIX.
ProfileLoadStatus load_gameplay_profile_file_status(const std::string &path, GameplayProfileConfig &out);
bool load_gameplay_profile_file(const std::string &path, GameplayProfileConfig &out);
bool save_gameplay_profile_file(const std::string &path, const GameplayProfileConfig &cfg,
                                std::string *out_err = nullptr);

}  // namespace launcher
