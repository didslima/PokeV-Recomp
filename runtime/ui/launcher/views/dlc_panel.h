// "Add DLC": the button, what it will do or how it went, and the running import's bar. The same panel on Home (the active
// game) and, once for both games, on the Games page; LauncherController::request_add_dlc() / _games() do the work.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

enum class DlcPanelPlace {
    Home,       // the active game: only while the game has no DLC (or one is being added): one row, nothing once it is there
    GamesPage,  // both games (`slot` says nothing), always: "DLC added" once each has its own, and one that was damaged can still be added again
};

// Whether render_dlc_panel() would draw anything.
bool dlc_panel_visible(const LauncherController &ctrl, GameSlot slot, DlcPanelPlace place);
void render_dlc_panel(LauncherController &ctrl, const ui_design::FontSet &fonts, GameSlot slot, DlcPanelPlace place);

}  // namespace launcher::views
