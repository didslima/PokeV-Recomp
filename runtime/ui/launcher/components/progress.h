// Progress bars, spinners, step checklists, and cancellable background task banners.
#pragma once

#include "imgui.h"
#include <cstddef>

namespace launcher::ui {

enum class StepState {
    Pending = 0,
    Active,
    Done,
    Failed,
};

struct ChecklistStep {
    const char *label = "";
    StepState state = StepState::Pending;
};

// Draws a crisp 8 px linear progress bar (fraction < 0 renders indeterminate sliding bar).
void progress_bar(float fraction, const char *right_label = nullptr, float height = 8.0f);

// Draws a compact circular spinner centered at `center` with radius `radius`.
void spinner(ImDrawList *dl, ImVec2 center, float radius, ImU32 col);

// Draws a vertical step checklist (e.g. Read files -> Compile code -> Draw button icons).
void step_checklist(const ChecklistStep *steps, size_t count);

// Draws a cancellable task bar with progress, safety caption, and optional Cancel button.
// Returns true if Cancel was clicked.
bool cancellable_task_bar(const char *id, const char *title, float fraction,
                          const char *cancel_label = nullptr, bool cancel_enabled = true,
                          const char *safety_caption = nullptr);

}  // namespace launcher::ui
