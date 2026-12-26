// Unified Scarlet / Violet game switcher & save-target isolation banner.
// Replaces 5 copy-pasted implementations in legacy launcher.mm, with full keyboard/gamepad nav.
#pragma once

#include "../domain/game_slot.h"

namespace launcher::ui {

// Segmented 2-option Scarlet/Violet switcher (`full_width`: fills available width when true; `width` > 0: exactly that,
// in physical pixels, or what is available). It needs no child window around it: one with a size of its own cut the
// control off at 125% and hid Scarlet at 200%.
// Returns true if `*slot` changed.
bool game_switcher(const char *id, GameSlot *slot, bool enabled = true, bool full_width = false, float width = 0.0f);

// Compact read-only banner making the currently targeted Scarlet/Violet save path unmistakable
// on Pokémon, Cheats, and Saves screens.
void game_target_banner(GameSlot slot, const char *save_path, const char *status_detail = nullptr);

}  // namespace launcher::ui
