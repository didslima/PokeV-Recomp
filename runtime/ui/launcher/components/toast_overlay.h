// Non-blocking bottom-right toast notification overlay backed by NotificationCenter.
#pragma once

#include "../app/notifications.h"

namespace launcher::ui {

// Renders up to NotificationCenter::kMaxVisible toasts above the bottom status bar.
// Hovering over any toast pauses expiry countdown.
void draw_toast_overlay(NotificationCenter &center, float bottom_inset = 48.0f);

}  // namespace launcher::ui
