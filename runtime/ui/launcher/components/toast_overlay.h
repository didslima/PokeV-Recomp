// Non-blocking bottom-right toast notification overlay backed by NotificationCenter.
#pragma once

#include "../app/notifications.h"

#include <string>

namespace launcher::ui {

// A message of the workflows or the controller, in the player's language (as it is if it isn't one of ours).
std::string localize_toast_text(const std::string &src);

// Renders up to NotificationCenter::kMaxVisible toasts above the bottom status bar.
// Hovering over any toast pauses expiry countdown.
void draw_toast_overlay(NotificationCenter &center, float bottom_inset = 48.0f);

}  // namespace launcher::ui
