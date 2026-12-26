// Native Updates & Diagnostics view hosted inside AppShell (Updates, Diagnostics, About).
// Preserves full IUpdaterService contract (PR #63) including Markdown release notes,
// SHA-256 download/verify/cancel, Windows recovery, redacted diagnostics copy, and log tail viewer.
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

namespace launcher::views {

void render_updates_view(LauncherController &ctrl, const ui_design::FontSet &fonts);

}  // namespace launcher::views
