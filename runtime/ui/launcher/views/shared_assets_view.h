// Native Shared Assets sub-view hosted under Games -> Shared Assets.
// Manages shared Switch game fonts (via cross-platform font_store), shared object cache info,
// and links cleanly to Tools -> HD Textures without duplicating installation delete controls.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

void render_shared_assets_view(LauncherController &ctrl, const ui_design::FontSet &fonts);

}  // namespace launcher::views
