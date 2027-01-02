// Unified Scarlet / Violet game switcher & save-target isolation banner.
// Replaces 5 copy-pasted implementations in legacy launcher.mm, with full keyboard/gamepad nav.
#pragma once

#include "../domain/game_slot.h"

#include "imgui.h"
#include <optional>

namespace launcher::ui {

// Segmented 2-option Scarlet/Violet switcher (`full_width`: fills available width when true; `width` > 0: exactly that,
// in physical pixels, or what is available). It needs no child window around it: one with a size of its own cut the
// control off at 125% and hid Scarlet at 200%.
// Returns true if `*slot` changed.
// `hold_mask` (bit per slot_index): segments that also play their game when held for a second; `*held` is set then.
bool game_switcher(const char *id, GameSlot *slot, bool enabled = true, bool full_width = false, float width = 0.0f,
                   unsigned hold_mask = 0, std::optional<GameSlot> *held = nullptr);

// Hold-to-play on the item just submitted (the rail's switchers), drawn over `a`..`b`: Violet (the future) in neon,
// Scarlet (the past) in 8-bit blocks. Mouse, Enter / Space or the pad's A.
struct HoldPlay {
    bool fired = false;    // held all the way, once
    bool consumed = false; // held too long to be a click: ignore the item's press
    bool drawing = false;  // the effect is over the item: its label goes on top again
    const char *label = nullptr;  // "Play!" once full, else null
};
HoldPlay hold_to_play(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, GameSlot slot);

// The same animations on a Play button (the item just submitted): a click (`clicked`) runs them, and true comes back once,
// when they are over and the game is to start. Leaving the page or another game shown before that drops it.
bool play_animation(bool clicked, GameSlot slot);

// Compact read-only banner making the currently targeted Scarlet/Violet save path unmistakable
// on Pokémon, Cheats, and Saves screens.
void game_target_banner(GameSlot slot, const char *save_path, const char *status_detail = nullptr);

}  // namespace launcher::ui
