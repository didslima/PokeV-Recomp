// Home dashboard view — Approved Hybrid B+A direction:
// - Concept B's split hero card (Active game + pills + Play CTA on left; Session Summary on right)
// - Concept A's 3 px Scarlet/Violet card edge strips
// - Concept B's 65/35 lower workspace (3x2 Active Party grid + Status & Quick Actions panel)
// - Clearly visible Active Gameplay Profile (Vanilla / Complete Edition / Custom) using real data only
#pragma once

#include "../../design/typography.h"
#include "../app/launcher_controller.h"

#include <cstdint>
#include <functional>

namespace launcher::views {

// Why the party has no pictures (nullptr: it has them, or nothing to say).
struct PartyIconsNote {
    const char *text = nullptr;  // already translated
    int exit_code = 0;           // the helper's, 0: none to show
    bool failed = false;         // true: a warning, with "Try again"
};

struct HomeViewCallbacks {
    // Optional lookup for cached party sprite texture -> ImTextureID (0 = fallback Poké Ball).
    std::function<uint64_t(uint16_t species, uint8_t form, bool shiny, bool egg)> lookup_party_icon;
    std::function<PartyIconsNote()> party_icons_note;
    std::function<void()> retry_party_icons;
    // Invoked when Play is clicked and controller.request_play() returns true (triggers onboarding/boot).
    std::function<void()> on_play_triggered;
};

void render_home_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const HomeViewCallbacks &cb);

}  // namespace launcher::views
