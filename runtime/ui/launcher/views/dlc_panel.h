// "Add DLC" for one game: the button, what it will do or how it went, and the running import's bar. The same panel on Home
// (the active game) and on the Games page's cards; LauncherController::request_add_dlc() does the work.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

enum class DlcPanelPlace {
    Home,      // only while the game has no DLC (or one is being added): one row, nothing once it is there
    GameCard,  // always: another DLC can be added, or one that was damaged added again
};

// Whether render_dlc_panel() would draw anything.
bool dlc_panel_visible(const LauncherController &ctrl, GameSlot slot, DlcPanelPlace place);
void render_dlc_panel(LauncherController &ctrl, const ui_design::FontSet &fonts, GameSlot slot, DlcPanelPlace place);

}  // namespace launcher::views
