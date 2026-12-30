// Core domain entities for Pokémon Scarlet & Violet slot identity, installation readiness, and setup errors.
// Pure C++17 header: zero ImGui/SDL/OS dependencies.
#pragma once

#include <cstdint>
#include <string>

namespace launcher {

enum class GameSlot {
    Violet = 0,
    Scarlet = 1,
};

inline constexpr int kGameSlotCount = 2;

static inline int slot_index(GameSlot s) {
    return s == GameSlot::Scarlet ? 1 : 0;
}

static inline GameSlot slot_from_name(const char *name) {
    if (name && std::string(name) == "scarlet") return GameSlot::Scarlet;
    return GameSlot::Violet;
}

static inline const char *slot_key(GameSlot s) {
    return s == GameSlot::Scarlet ? "scarlet" : "violet";
}

static inline const char *slot_display_name(GameSlot s) {
    return s == GameSlot::Scarlet ? "Pok\xc3\xa9mon Scarlet" : "Pok\xc3\xa9mon Violet";
}

static inline const char *slot_short_name(GameSlot s) {
    return s == GameSlot::Scarlet ? "Scarlet" : "Violet";
}

static inline int slot_to_active_game_setting(GameSlot s) {
    return s == GameSlot::Scarlet ? 2 : 1;
}

static inline std::string slot_default_save_root(GameSlot s) {
    return s == GameSlot::Scarlet ? "save/scarlet" : "save";
}

enum class GameReadiness {
    NotInstalled = 0,
    ForeignFiles,
    NeedsRebuild,
    ResumableBuild,
    Ready,
};

enum class SetupFailure {
    None = 0,
    NotFound,
    Compressed,
    NoKeys,
    BadKeys,
    WrongVersion,
    ForeignGame,
    ImportFailed,
    CompileFailed,
    OutOfMemory,
};

struct GameInstallation {
    GameSlot slot = GameSlot::Violet;
    GameReadiness readiness = GameReadiness::NotInstalled;
    std::string install_dir;         // e.g. "extracted", "games/violet", "games/scarlet"
    std::string version;             // e.g. "4.0.0"
    std::string foreign_description; // non-empty when readiness == ForeignFiles
    bool has_dlc = false;
    int dlc_count = 0;
    bool build_cache_present = false;
    bool build_resumable = false;
    bool unavailable = false;
    bool custom_dir = false;         // true when install_dir comes from user-selected custom folder
};

}  // namespace launcher
