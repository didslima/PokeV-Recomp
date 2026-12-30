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
#include <optional>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

namespace {

const char *firmware_label(const LauncherAppState &st) {
    if (st.firmware.busy) return UI_TR("Importing fonts...", "Importando fontes...");
    if (st.firmware.needs_keys) return UI_TR("Firmware: choose prod.keys", "Firmware: escolher prod.keys");
    const FontStatus &f = st.font_status;
    return f.has_standard && f.has_extended && f.has_cjk ? UI_TR("Firmware added", "Firmware adicionado")
                                                          : UI_TR("Add Firmware", "Adicionar Firmware");
}

// The console's fonts from the player's firmware, shared by both games (no game needs to be set up for it).
void firmware_button(LauncherController &ctrl, float btn_h) {
    const LauncherAppState &st = ctrl.state();
    const FontStatus &f = st.font_status;
    const bool added = f.has_standard && f.has_extended && f.has_cjk && !st.firmware.needs_keys;
    if (ui::button("##games_firmware_add", firmware_label(st), ui::ButtonVariant::Secondary,
                   !st.firmware.busy && !ctrl.is_exclusive_action_blocked(),
                   st.firmware.needs_keys ? ui_design::Icon::Folder : added ? ui_design::Icon::Check : ui_design::Icon::Import,
                   0.0f, btn_h)) {
        ctrl.request_add_firmware();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", UI_TR("Optional: your Switch firmware (.zip) has the fonts the console draws text with. Add it if Chinese or Korean text shows missing characters.",
                                      "Opcional: o firmware do seu Switch (.zip) tem as fontes que o console usa nos textos. Adicione se textos em chinês ou coreano aparecerem com caracteres faltando."));
    }
}

}  // namespace

bool dlc_panel_visible(const LauncherController &ctrl, GameSlot slot, DlcPanelPlace place) {
    const LauncherAppState &st = ctrl.state();
    if (place == DlcPanelPlace::GamesPage) return true;  // (the firmware's button needs no game set up)
    if (st.dlc.busy && st.dlc.target_slot == slot) return true;
    return ctrl.has_game_files(slot) && st.games[slot_index(slot)].dlc_count == 0;
}

void render_dlc_panel(LauncherController &ctrl, const ui_design::FontSet &fonts, GameSlot slot, DlcPanelPlace place) {
    if (!dlc_panel_visible(ctrl, slot, place)) return;
    const LauncherAppState &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool both = place == DlcPanelPlace::GamesPage;
    if (both) {  // (the game being served, else the one with something to say)
        slot = GameSlot::Violet;
        for (GameSlot s : {GameSlot::Scarlet, GameSlot::Violet}) {
            const DlcSlotState &l = st.dlc.slots[slot_index(s)];
            if (st.dlc.busy ? st.dlc.target_slot == s : l.failed) slot = s;
        }
        for (GameSlot s : {GameSlot::Scarlet, GameSlot::Violet})
            if (!st.dlc.busy && st.dlc.slots[slot_index(s)].needs_keys) slot = s;
    }
    const int idx = slot_index(slot);
    const bool no_game = both && !ctrl.has_game_files(GameSlot::Violet) && !ctrl.has_game_files(GameSlot::Scarlet);
    // Both games: which of those set up have their DLC, and one that doesn't
    std::optional<GameSlot> has, lacks;
    bool offered = false;  // (Ryujinx has the one missing)
    for (GameSlot s : {GameSlot::Scarlet, GameSlot::Violet}) {
        if (!ctrl.has_game_files(s)) continue;
        if (st.games[slot_index(s)].dlc_count > 0) { has = s; continue; }
        lacks = s;
        offered |= st.ryujinx_has_dlc[slot_index(s)];
    }
    const bool added = both && has && !lacks;
    const DlcSlotState &last = st.dlc.slots[idx];
    const float btn_h = ui_design::sc(36.0f);

    char id_add[48], id_cancel[48];
    std::snprintf(id_add, sizeof id_add, "##%s_dlc_add%s%s", both ? "games" : "home", both ? "" : "_", both ? "" : slot_key(slot));
    std::snprintf(id_cancel, sizeof id_cancel, "##%s_dlc_cancel%s%s", both ? "games" : "home", both ? "" : "_", both ? "" : slot_key(slot));
    if (st.dlc.busy && st.dlc.target_slot == slot) {
        const float f = std::min(st.dlc.progress, 0.99f);
        char label[96];
        const int n = std::snprintf(label, sizeof label, UI_TR("Adding the DLC... %d%%", "Adicionando a DLC... %d%%"),
                                    static_cast<int>(std::max(f, 0.0f) * 100.0f));
        if (both && n > 0 && n < static_cast<int>(sizeof label))
            std::snprintf(label + n, sizeof label - static_cast<size_t>(n), " · %s", slot_display_name(slot));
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
    } else if (no_game && !st.dlc.busy) {
        firmware_button(ctrl, btn_h);
        const FontStatus &f = st.font_status;
        if (st.firmware.failed || !(f.has_standard && f.has_extended && f.has_cjk)) {  // (imported: the button says so)
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, st.firmware.failed ? t.status_danger : t.text_secondary);
            ImGui::TextWrapped("%s", st.firmware.failed
                                         ? ui::localize_toast_text(st.firmware.message).c_str()
                                         : UI_TR("Chinese or Korean text missing characters? Add your Switch firmware (.zip) to use the console's own fonts.",
                                                 "Faltam caracteres em textos em chinês ou coreano? Adicione o firmware do seu Switch (.zip) para usar as fontes do console."));
            ImGui::PopStyleColor();
            if (fonts.caption) ImGui::PopFont();
        }
    } else {
        const bool keys = last.needs_keys;
        const char *label = keys ? UI_TR("Choose prod.keys", "Escolher prod.keys")
                          : added ? UI_TR("DLC added", "DLC adicionada") : UI_TR("Add DLC", "Adicionar DLC");
        if (ui::button(id_add, label, ui::ButtonVariant::Secondary, !ctrl.is_exclusive_action_blocked(),
                       keys ? ui_design::Icon::Folder : added ? ui_design::Icon::Check : ui_design::Icon::Import, 0.0f, btn_h)) {
            if (both) ctrl.request_add_dlc_games();
            else ctrl.request_add_dlc(slot);
        }

        std::string failed;  // (or another text made here)
        const char *hint;
        if (last.failed) {
            failed = ui::localize_toast_text(last.message);
            hint = failed.c_str();
        } else if (both ? offered : st.games[idx].dlc_count == 0 && st.ryujinx_has_dlc[idx]) {
            hint = UI_TR("Your DLC was found in Ryujinx: one click adds it here too.",
                         "A sua DLC foi encontrada no Ryujinx: um clique a adiciona aqui também.");
        } else if (place == DlcPanelPlace::Home) {
            hint = UI_TR("Do you have the DLC? Choose its file (.nsp) to play The Teal Mask and The Indigo Disk.",
                         "Você tem a DLC? Escolha o arquivo dela (.nsp) para jogar The Teal Mask e The Indigo Disk.");
        } else if (added) {
            hint = UI_TR("Every game set up here has its DLC. To add one again, click and choose its file.",
                         "Todos os jogos configurados aqui já têm a DLC. Para adicionar de novo, clique e escolha o arquivo.");
        } else if (has) {
            char some[256];
            std::snprintf(some, sizeof some, UI_TR("%s already has its DLC. For %s, choose that game's own file (.nsp, .xci or .nup).",
                                                   "%s já tem a DLC. Para o %s, escolha o arquivo desse jogo (.nsp, .xci ou .nup)."),
                          slot_display_name(*has), slot_display_name(*lacks));
            failed = some;
            hint = failed.c_str();
        } else {
            hint = UI_TR("One button for both games: choose Violet's DLC, Scarlet's, or both files at once (.nsp, .xci or .nup). Each goes to its own game.",
                         "Um botão para os dois jogos: escolha a DLC do Violet, a do Scarlet ou os dois arquivos de uma vez (.nsp, .xci ou .nup). Cada uma vai para o seu jogo.");
        }
        const float dlc_top = ImGui::GetItemRectMin().y;
        bool failed_now = last.failed;
        if (both) {
            ui::same_row(ui::button_width(firmware_label(st), true), ui_design::sc(ui_design::SP_2));
            firmware_button(ctrl, btn_h);
            if (st.firmware.failed && !last.failed) {  // (the DLC's own failure first)
                failed = ui::localize_toast_text(st.firmware.message);
                hint = failed.c_str();
                failed_now = true;
            }
        }
        // (beside the button where a readable column is left, under it otherwise)
        const float below = ImGui::GetCursorScreenPos().y, top = dlc_top;
        ui::same_row(ui_design::sc(220.0f), ui_design::sc(ui_design::SP_3));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        const float text_h = ImGui::CalcTextSize(hint, nullptr, false, ImGui::GetContentRegionAvail().x).y;
        if (ImGui::GetCursorScreenPos().y < below && text_h < btn_h) {  // (one or two lines: level with the button)
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, top + (btn_h - text_h) * 0.5f));
        }
        ImGui::PushStyleColor(ImGuiCol_Text, failed_now ? t.status_danger : t.text_secondary);
        ImGui::TextWrapped("%s", hint);
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();
    }
}

}  // namespace launcher::views
