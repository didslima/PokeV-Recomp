// Unified Scarlet / Violet game switcher & save-target isolation banner.
// Replaces 5 copy-pasted implementations in legacy launcher.mm, with full keyboard/gamepad nav.
#pragma once

#include "../domain/game_slot.h"

namespace launcher::ui {

// Segmented 2-option Scarlet/Violet switcher (`full_width`: fills available width when true).
// Returns true if `*slot` changed.
bool game_switcher(const char *id, GameSlot *slot, bool enabled = true, bool full_width = false);

// Compact read-only banner making the currently targeted Scarlet/Violet save path unmistakable
// on Pokémon, Cheats, and Saves screens.
void game_target_banner(GameSlot slot, const char *save_path, const char *status_detail = nullptr);

}  // namespace launcher::ui
