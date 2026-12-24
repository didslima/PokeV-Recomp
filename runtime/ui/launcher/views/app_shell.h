// Main Application Shell (Hybrid B+A desktop chrome):
// - Responsive left sidebar rail (220 px expanded / 68 px collapsed < 1100 px)
// - Split Scarlet/Violet V brand mark, unified GameSwitcher, 7 primary nav sections, bottom-left language switcher
// - Constrained content workspace hosting native M2 views + legacy views during incremental migration
// - 36 px bottom status/task bar, centralized confirmation modal host, non-blocking toast overlay
// - Full keyboard & controller shortcuts (Ctrl+1..7, Q/E, L1/R1, Esc/B)
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"
#include "games_view.h"
#include "home_view.h"
#include "pokemon_view.h"
#include "tools_view.h"

#include "imgui.h"
#include <functional>

namespace launcher::views {

struct AppShellCallbacks {
    HomeViewCallbacks home;
    GamesViewCallbacks games;
    PokemonViewCallbacks pokemon;
    ToolsViewCallbacks tools;

    // Legacy content host for views migrating in Milestone 3 (receives content pane origin & size).
    std::function<void(NavSection section, ImVec2 origin, ImVec2 size)> render_legacy_section;

    // True while user is typing in an OSK/text input or capturing a controller/keyboard binding.
    std::function<bool()> is_input_captured;
};

void render_app_shell(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const AppShellCallbacks &cb, bool draw_toasts = true);

// Renders the non-blocking toast overlay above the bottom status bar.
// Call after hosted legacy ImGui windows and modals so toasts are never occluded.
void render_app_shell_toasts(LauncherController &ctrl);

// Processes Esc / Gamepad B back-to-Home navigation after hosted legacy views have had a
// chance to consume Back (e.g. Settings -> Controls subpages).
void handle_shell_back_shortcut(LauncherController &ctrl, bool input_captured);

}  // namespace launcher::views
