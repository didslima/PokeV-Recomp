// Native Pokémon Manager & PKHeX.Core Editor hosted inside AppShell (full-height two-column workspace).
// Preserves 100% parity with pokemon_tab.h: independent Violet/Scarlet selector, accent-insensitive search,
// Shiny/Illegal filter chips, Party + 6x5 Box/Search grid with 6-icon/frame throttle, and full PKHeX.Core editor.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"
#include "../app/pokemon_workflow.h"

#include <cstdint>
#include <functional>

namespace launcher::views {

struct PokemonViewCallbacks {
    PokemonWorkflow *workflow = nullptr;
    // Opens the file dialog for wonder cards (.wc9) and Pokémon files (.pk*); the picks go to workflow->check_gifts().
    std::function<void(bool to_party)> pick_cards;
    // Called once per frame while Pokémon view is visible to poll/kick background icon extraction.
    std::function<void()> kick_icons;
    // Looks up/loads a Pokémon icon texture; decrements `budget` whenever a new GPU texture is uploaded.
    std::function<uint64_t(int species, int form, bool shiny, bool egg, int &budget)> lookup_icon;
    // The same for the items they hold, by the item's number (0: not made yet, or it has none).
    std::function<void()> kick_item_icons;
    std::function<uint64_t(int item, int &budget)> lookup_item_icon;
};

// Returns the localized empty-state heading / body corresponding to a load error category.
const char *pokemon_error_heading(PokemonLoadErrorKind kind);
const char *pokemon_error_body(PokemonLoadErrorKind kind, const std::string &raw_error);

// Whether the boxes and the editor fit side by side in `avail_w` physical pixels (one above the other, in a page that
// scrolls, otherwise).
bool pokemon_panes_fit(float avail_w);

void render_pokemon_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                         const PokemonViewCallbacks &cb);

}  // namespace launcher::views
