// Pure C++17 domain model for shared mod management with deterministic priority & Violet/Scarlet isolation.
// Includes UTF-8-safe 2-codepoint badge generation (fixing multi-byte slicing in legacy launcher.mm).
#pragma once

#include "game_slot.h"

#include <string>
#include <vector>

namespace launcher {

struct ModEntry {
    std::string name;
    int files = 0;
    bool global_on = true;
    bool violet_on = true;
    bool scarlet_on = true;
    bool has_unrun_code = false;  // Mod carries unsupported exefs code (not a known sv_plugin like Compass)

    bool enabled_for(GameSlot slot) const {
        if (!global_on) return false;
        return slot == GameSlot::Scarlet ? scarlet_on : violet_on;
    }
};

// Decodes a '|'-separated settings list into entries (ignoring empty tokens).
std::vector<std::string> mods_decode_list(const char *encoded);

// Encodes entries into a '|'-separated list fitting within `max_len` (null-terminated).
std::string mods_encode_list(const std::vector<std::string> &names, size_t max_len = 1023);

// Applies persisted order & off-lists onto discovered mod entries (new/unlisted mods sort alphabetically after ordered).
void mods_apply_preferences(std::vector<ModEntry> &mods, const char *order_list,
                            const char *global_off, const char *violet_off, const char *scarlet_off);

// Reorders mod at `index` up (-1) or down (+1). Returns true if moved.
bool mods_move(std::vector<ModEntry> &mods, size_t index, int delta);

// Moves `name` to index 0 (highest priority, used after installing a new mod).
bool mods_move_to_front(std::vector<ModEntry> &mods, const std::string &name);

// Counts mods effectively enabled for `slot` (global_on && per-slot on).
int mods_count_enabled(const std::vector<ModEntry> &mods, GameSlot slot);

// True if any installed mod name indicates a PT-BR translation (e.g. "tradu", "pt-br", "ptbr").
bool mods_has_ptbr_translation(const std::vector<ModEntry> &mods);

// Extracts up to 2 complete UTF-8 codepoints (ASCII uppercased) for mod avatar badge; never splits multi-byte sequences.
std::string mod_badge_initials(const std::string &name);

}  // namespace launcher
