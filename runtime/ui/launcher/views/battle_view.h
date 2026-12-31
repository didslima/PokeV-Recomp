// The "battle of the day" (battle_poll.h) in the start screen's status bar: a small button, and the panel it opens.
#pragma once

#include "../../design/typography.h"

namespace launcher::views {

// Draws the button ending at `right` (screen pixels) on the bar from `bar_y`, `bar_h` tall, and its panel above it while
// open. Returns the button's left edge; `right` when there is none (turned off, or no answer from the server yet).
float render_battle_status(const ui_design::FontSet &fonts, float right, float bar_y, float bar_h);

}  // namespace launcher::views
