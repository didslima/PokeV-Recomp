// Accessible input components: TextField, SearchBar, ToggleSwitch, NumericStepper.
// Every text input routes through ui_input_text() (runtime/ui/osk.h) so controller users always get the OSK.
#pragma once

#include "imgui.h"
#include <cstddef>

namespace launcher::ui {

// Single-line text field backed by ui_input_text() (gamepad OSK enabled automatically).
bool text_field(const char *id, char *buf, size_t cap, const char *placeholder = "",
                float width = -1.0f, ImGuiInputTextFlags flags = 0, const char *osk_title = nullptr);

// Search input with magnifying glass icon and clear button (when non-empty).
bool search_bar(const char *id, char *buf, size_t cap, const char *placeholder, float width = 260.0f);

// Accessible pill toggle switch (38x20 px) supporting keyboard/gamepad activation and focus ring.
bool toggle_switch(const char *id, bool *value, bool enabled = true);

// Compact numeric stepper (`-` / editable value / `+`) for Cheat quantities (1..999, ±10) or levels.
// Returns true if `*value` changed.
bool numeric_stepper(const char *id, int *value, int min_val, int max_val, int step = 10, bool enabled = true);

}  // namespace launcher::ui
