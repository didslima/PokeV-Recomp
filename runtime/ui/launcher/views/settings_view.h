// Native Settings screen hosted inside AppShell.
// Preserves 100% single-source-of-truth parity with F1 in-game menu by delegating each
// category pane to menu_draw_category_content() (no duplicated settings state or diverging logic).
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

void render_settings_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                          bool input_captured);

}  // namespace launcher::views
