// Gameplay Enhancements & Profiles view (Milestone 2 architectural boundary).
// Exposes Vanilla / Complete Edition / Custom profile selection with persistent configuration,
// active Scarlet/Violet compatibility context, and modular enhancement list rendering.
// In Milestone 2, renders an honest empty state when zero enhancements are registered (no fake data).
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

void render_enhancements_view(LauncherController &ctrl, const ui_design::FontSet &fonts);

}  // namespace launcher::views
