// Standardized modal & destructive confirmation dialogs.
// Every modal uniformly handles BOTH Escape and GamepadFaceRight (B) to cancel/close,
// and destructive confirmations focus the Cancel button by default for safety.
#pragma once

#include "imgui.h"

namespace launcher::ui {

enum class ConfirmResult {
    Open = 0,
    Confirmed,
    Cancelled,
};

// Opens and draws a centered modal container. Pairs with modal_end() when returning true.
bool modal_begin(const char *popup_id, float max_width = 480.0f);
void modal_end();

// True if user pressed Escape or GamepadFaceRight (B) while this modal is focused.
bool modal_cancel_requested();

// Reusable confirmation modal (destructive or standard). Call ImGui::OpenPopup(popup_id) to show.
// `destructive`: styles confirm button as DangerSolid and focuses Cancel on first open.
ConfirmResult confirm_modal(const char *popup_id, const char *title, const char *body,
                            const char *confirm_label, const char *cancel_label,
                            bool destructive = true, const char *safety_note = nullptr,
                            bool confirm_enabled = true);

}  // namespace launcher::ui
