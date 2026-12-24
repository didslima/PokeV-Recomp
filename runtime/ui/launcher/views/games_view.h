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
    // Delegates Saves & Backups and Shared Assets sub-tabs to existing legacy UI during M2.
    std::function<void()> render_legacy_saves;
    std::function<void()> render_legacy_shared_assets;
};

void render_games_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const GamesViewCallbacks &cb);

}  // namespace launcher::views
