#include "dlc_panel.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/primitives.h"
#include "../components/progress.h"
#include "../components/toast_overlay.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

bool dlc_panel_visible(const LauncherController &ctrl, GameSlot slot, DlcPanelPlace place) {
    const LauncherAppState &st = ctrl.state();
    if (st.dlc.busy && st.dlc.target_slot == slot) return true;
    if (!ctrl.has_game_files(slot)) return false;
    return place == DlcPanelPlace::GameCard || st.games[slot_index(slot)].dlc_count == 0;
}

void render_dlc_panel(LauncherController &ctrl, const ui_design::FontSet &fonts, GameSlot slot, DlcPanelPlace place) {
    if (!dlc_panel_visible(ctrl, slot, place)) return;
    const LauncherAppState &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const int idx = slot_index(slot);
    const DlcSlotState &last = st.dlc.slots[idx];
    const float btn_h = ui_design::sc(36.0f);

    const char *where = place == DlcPanelPlace::Home ? "home" : "gc";
    char id_add[48], id_cancel[48];
    std::snprintf(id_add, sizeof id_add, "##%s_dlc_add_%s", where, slot_key(slot));
    std::snprintf(id_cancel, sizeof id_cancel, "##%s_dlc_cancel_%s", where, slot_key(slot));
    if (st.dlc.busy && st.dlc.target_slot == slot) {
        const float f = std::min(st.dlc.progress, 0.99f);
        char label[96];
        std::snprintf(label, sizeof label, UI_TR("Adding the DLC... %d%%", "Adicionando a DLC... %d%%"),
                      static_cast<int>(std::max(f, 0.0f) * 100.0f));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_secondary, "%s", label);
        if (fonts.caption) ImGui::PopFont();
        ui::progress_bar(f, nullptr, 8.0f);
        ImGui::Spacing();
        if (ui::button(id_cancel, st.dlc.cancel_requested ? UI_TR("Cancelling...", "Cancelando...")
                                                         : UI_TR("Cancel", "Cancelar"),
                       ui::ButtonVariant::Secondary, !st.dlc.cancel_requested, ui_design::Icon::Close, 0.0f, btn_h)) {
            ctrl.request_cancel_dlc();
        }
    } else {
        const bool keys = last.needs_keys;
        const char *label = keys ? UI_TR("Choose prod.keys", "Escolher prod.keys") : UI_TR("Add DLC", "Adicionar DLC");
        if (ui::button(id_add, label, ui::ButtonVariant::Secondary, !ctrl.is_exclusive_action_blocked(),
                       keys ? ui_design::Icon::Folder : ui_design::Icon::Import, 0.0f, btn_h)) {
            ctrl.request_add_dlc(slot);
        }

        std::string failed;
        const char *hint;
        if (last.failed) {
            failed = ui::localize_toast_text(last.message);
            hint = failed.c_str();
        } else if (st.games[idx].dlc_count == 0 && st.ryujinx_has_dlc[idx]) {
            hint = UI_TR("Your DLC was found in Ryujinx: one click adds it here too.",
                         "A sua DLC foi encontrada no Ryujinx: um clique a adiciona aqui também.");
        } else if (place == DlcPanelPlace::Home) {
            hint = UI_TR("Do you have the DLC? Choose its file (.nsp) to play The Teal Mask and The Indigo Disk.",
                         "Você tem a DLC? Escolha o arquivo dela (.nsp) para jogar The Teal Mask e The Indigo Disk.");
        } else {
            hint = UI_TR("Your own DLC: .nsp or .xci with your prod.keys next to it, or .nup (no keys).",
                         "A sua própria DLC: .nsp ou .xci com o seu prod.keys ao lado, ou .nup (sem keys).");
        }
        // (beside the button where a readable column is left, under it otherwise)
        const float below = ImGui::GetCursorScreenPos().y, top = ImGui::GetItemRectMin().y;
        ui::same_row(ui_design::sc(220.0f), ui_design::sc(ui_design::SP_3));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        const float text_h = ImGui::CalcTextSize(hint, nullptr, false, ImGui::GetContentRegionAvail().x).y;
        if (ImGui::GetCursorScreenPos().y < below && text_h < btn_h) {  // (one or two lines: level with the button)
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, top + (btn_h - text_h) * 0.5f));
        }
        ImGui::PushStyleColor(ImGuiCol_Text, last.failed ? t.status_danger : t.text_secondary);
        ImGui::TextWrapped("%s", hint);
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();
    }
}

}  // namespace launcher::views
