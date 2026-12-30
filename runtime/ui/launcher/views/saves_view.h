// Native Saves & Backups sub-view hosted under Games -> Saves & Backups.
// Provides independent Scarlet/Violet slot inspection (never mutates Play's active game),
// async save import/export (.zip or folder), and confirmed backup restoration via SaveWorkflow.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

#include <cstdint>
#include <functional>

namespace launcher::views {

void render_saves_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const std::function<uint64_t(int, int, bool, bool)> &lookup_party_icon = {});

}  // namespace launcher::views
