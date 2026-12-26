#include "dialogs.h"

#include "primitives.h"
#include "../../design/theme.h"

#include <algorithm>

namespace launcher::ui {

bool modal_cancel_requested() {
    return ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
           ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
}

bool modal_begin(const char *popup_id, float max_width) {
    const auto &t = ui_design::tokens();
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    float w = std::min(ui_design::sc(max_width), std::max(ui_design::sc(300.0f), ds.x - ui_design::sc(48.0f)));
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_PopupBg, t.surface_modal);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_strong);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_design::sc(ui_design::RAD_XL));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_6), ui_design::sc(ui_design::SP_6)));

    bool open = ImGui::BeginPopupModal(popup_id, nullptr,
                                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar |
                                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (!open) {
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }
    return open;
}

void modal_end() {
    ImGui::EndPopup();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

ConfirmResult confirm_modal(const char *popup_id, const char *title, const char *body,
                            const char *confirm_label, const char *cancel_label,
                            bool destructive, const char *safety_note,
                            bool confirm_enabled) {
    if (!modal_begin(popup_id, 480.0f)) return ConfirmResult::Open;

    const auto &t = ui_design::tokens();
    ConfirmResult res = ConfirmResult::Open;

    if (title && *title) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
        ImGui::TextWrapped("%s", title);
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
    if (body && *body) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", body);
        ImGui::PopStyleColor();
    }
    if (safety_note && *safety_note) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s", safety_note);
        ImGui::PopStyleColor();
    }

    divider(ui_design::SP_4);

    // Focus Cancel by default on destructive dialogs (or when Confirm is disabled) for safety.
    const bool focus_cancel = destructive || !confirm_enabled;
    if (button("##modal_cancel", cancel_label ? cancel_label : "Cancel", ButtonVariant::Secondary) ||
        modal_cancel_requested()) {
        ImGui::CloseCurrentPopup();
        res = ConfirmResult::Cancelled;
    }
    if (focus_cancel) {
        ImGui::SetItemDefaultFocus();
    }

    same_row(button_width(confirm_label ? confirm_label : "Confirm", false), ui_design::sc(ui_design::SP_3));
    if (button("##modal_confirm", confirm_label ? confirm_label : "Confirm",
               destructive ? ButtonVariant::DangerSolid : ButtonVariant::Primary, confirm_enabled)) {
        if (confirm_enabled) {
            ImGui::CloseCurrentPopup();
            res = ConfirmResult::Confirmed;
        }
    }
    if (!focus_cancel) {
        ImGui::SetItemDefaultFocus();
    }

    modal_end();
    return res;
}

}  // namespace launcher::ui
