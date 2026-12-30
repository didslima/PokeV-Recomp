// Games management view (Concept D layout):
// - Underline sub-tabs: Installations | Saves & Backups | Shared Assets
// - Side-by-side Pokémon Violet & Pokémon Scarlet installation cards with 3 px edge strips
// - Explicit setup, compile, recompile, cancellable progress, async FileSizeCache, error details
// - Preserves strict distinction between game installation state and Gameplay Profile config
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

#include <functional>

namespace launcher::views {

struct GamesViewCallbacks {
    // Triggered when the user clicks Play directly from a Ready game card.
    std::function<void(GameSlot)> on_play_slot;
    // Optional party icon texture lookup (species, form, shiny, egg) -> ImTextureID as uint64_t (0 = fallback).
    std::function<uint64_t(int, int, bool, bool)> lookup_party_icon;
};

void render_games_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const GamesViewCallbacks &cb);

}  // namespace launcher::views
