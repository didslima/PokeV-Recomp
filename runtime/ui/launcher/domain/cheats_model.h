// Pure C++17 domain model for PokeV-Recomp Launcher Cheats (offline PKHeX save cheats + persistent runtime toggles).
// Zero ImGui/SDL/OS dependencies: directly compilable by headless unit tests (tools/test_cheats.py & test_launcher_foundation.py).
#pragma once

#include <string>
#include <vector>

namespace launcher {

enum CheatCategory {
    CHEAT_CAT_ALL = 0,
    CHEAT_CAT_ITEMS = 1,
    CHEAT_CAT_TRAINING = 2,
    CHEAT_CAT_TMS = 3,
    CHEAT_CAT_SHINY = 4,
    N_CHEAT_CATS = 5,
};

struct CheatEntry {
    const char *id;
    int category;
    const char *name_en;
    const char *name_pt;
    const char *desc_en;
    const char *desc_pt;
    bool has_qty;
    int default_qty;
    int max_qty;
    bool supported;
    int qty;
    bool applied;
    bool toggle;   // ON/OFF read from save (zaimport --query), excluded from "Apply all in category"
    bool runtime;  // ON/OFF stored in larecomp.ini, never sent to zaimport
};

// Shiny Charm state read from save via `zaimport --cheat --query shiny_charm`.
struct CheatToggleState {
    std::string key;  // slot|size|mtime
    bool valid = false;
    bool owned = false;
    bool dex_known = false;
    bool dex_complete = false;
    bool can_remove = false;
    std::string err;
};

// Returns a fresh initialized vector of all 15 PokeV-Recomp launcher cheats.
std::vector<CheatEntry> default_cheat_catalog();

// The game's item whose bag icon stands for a cheat (icons: cache/item_icons, made from the player's own game files by
// zaprompts --item-icons); 0: none fits (the shiny odds: the shiny mark is drawn).
int cheat_icon_item(const std::string &id);

// Every item above, for zaprompts: "1,632,...".
std::string cheat_icon_item_list();

// Parses a manually entered cheat quantity; rejects empty/non-digit/non-positive text (keeps current_qty)
// and clamps values above max_qty to max_qty.
int cheat_parse_clamp_qty(const char *text, int current_qty, int max_qty);

// Parses "state: owned=1 pokedex_known=1 pokedex_complete=0 can_remove=1 ...";
// returns false unless every field is present and consistent (never trusts an unsupported can_remove).
bool cheat_parse_state(const char *line, CheatToggleState &st);

// True if cheat entry `c` matches the selected category and case-insensitive substring query.
bool cheat_matches_filter(const CheatEntry &c, int category, const std::string &query);

// Returns indices of batch-applicable (quantity, non-toggle, non-runtime, supported) entries matching filter.
std::vector<int> cheat_batch_indices(const std::vector<CheatEntry> &entries, int category, const std::string &query);

// True when the Shiny Charm toggle should be interactive given current save & queried state.
bool cheat_shiny_charm_enabled(bool has_save, bool supported, const CheatToggleState &st);

}  // namespace launcher
