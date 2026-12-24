#include "saves_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/game_switcher.h"
#include "../components/primitives.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

void render_saves_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.saves_slot;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const auto &save = st.saves[idx];
    const bool busy = st.build.busy || st.maintenance_busy || st.save_op_busy;
    const bool day_first = (st.ui_lang == UI_LANG_PT || st.ui_lang == UI_LANG_ES);
    const bool comma_dec = day_first;

    // Independent Violet / Scarlet slot bar (explicitly decoupled from Play's active game)
    if (ui::card_begin("##saves_slot_bar", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        GameSlot cur_slot = slot;
        ImGui::BeginChild("##saves_sw_wrap", ImVec2(300.0f, 36.0f), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        if (ui::game_switcher("##saves_slot_switcher", &cur_slot, !st.save_op_busy, false)) {
            ctrl.set_saves_slot(cur_slot);
        }
        ImGui::EndChild();

        ImGui::SameLine(0.0f, ui_design::SP_4);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 9.0f);
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s",
                           UI_TR("Violet and Scarlet saves are stored in separate folders and never mix.",
                                 "Os saves de Violet e Scarlet ficam em pastas separadas e nunca se misturam."));
        if (fonts.caption) ImGui::PopFont();
    }
    ui::card_end();

    if (st.save_op_busy) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
        ui::banner("##saves_busy_banner", ui::SemanticTone::Info,
                   UI_TR("Save operation in progress...", "Operação de save em andamento..."),
                   UI_TR("Copying or archiving save files safely under exclusive lock.",
                         "Copiando ou arquivando arquivos de save com segurança sob bloqueio exclusivo."));
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool side_by_side = avail_w >= 820.0f;
    const float left_w = side_by_side ? std::floor((avail_w - ui_design::SP_4) * 0.46f) : avail_w;
    const float right_w = side_by_side ? std::max(260.0f, avail_w - left_w - ui_design::SP_4) : avail_w;

    // ---- Left Card: Current Save Summary & Actions
    if (ui::card_begin("##saves_current_card", ImVec2(left_w, 0.0f), ui_design::game_accent(is_scarlet),
                       ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine();
        const char *st_lbl = save.exists && save.has_main
                                 ? UI_TR("Save present", "Save encontrado")
                                 : UI_TR("No save yet", "Sem save ainda");
        const float badge_est = ImGui::CalcTextSize(st_lbl).x + 22.0f;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > badge_est) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - badge_est));
        ui::badge(st_lbl, save.exists && save.has_main ? ui::SemanticTone::Success : ui::SemanticTone::Neutral);

        ui::divider(ui_design::SP_3);

        std::string folder_lbl = !save.slot0_path.empty() ? save.slot0_path : slot_default_save_root(slot);
        ui::kv_row(UI_TR("Folder", "Pasta"), folder_lbl.c_str());

        std::string ts = (save.exists && save.mtime > 0)
                             ? format_timestamp(save.mtime, day_first)
                             : std::string("—");
        ui::kv_row(UI_TR("Last Save", "Último save"), ts.c_str());

        std::string sz = (save.exists && save.bytes > 0)
                             ? format_bytes(save.bytes, comma_dec)
                             : std::string("—");
        ui::kv_row(UI_TR("Size", "Tamanho"), sz.c_str());

        char bak_cnt[32];
        std::snprintf(bak_cnt, sizeof bak_cnt, "%zu", save.backups.size());
        ui::kv_row(UI_TR("Backups", "Backups"), bak_cnt, std::nullopt, save.has_nuzlocke);

        if (save.has_nuzlocke) {
            ui::kv_row("Nuzlocke", UI_TR("Record present", "Registro encontrado"),
                       t.status_info, false);
        }

        ui::divider(ui_design::SP_3);

        if (ui::button("##saves_import_btn", UI_TR("Import save...", "Importar save..."),
                       ui::ButtonVariant::Primary, !busy, ui_design::Icon::Restore)) {
            ctrl.request_choose_save_import(slot);
        }
        ImGui::SameLine(0.0f, ui_design::SP_2);
        if (ui::button("##saves_export_btn", UI_TR("Export (.zip)", "Exportar (.zip)"),
                       ui::ButtonVariant::Secondary, !busy && save.exists && save.has_main,
                       ui_design::Icon::Folder)) {
            ctrl.request_choose_save_export(slot);
        }

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        if (ui::button("##saves_open_dir", UI_TR("Open folder", "Abrir pasta"),
                       ui::ButtonVariant::Secondary, !save.save_root.empty(), ui_design::Icon::Folder)) {
            ctrl.request_open_save_folder(slot);
        }

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s",
                           UI_TR("Drop a Switch save folder or JKSV .zip anywhere on this window to import. Your current save is always backed up automatically first.",
                                 "Arraste uma pasta de save do Switch ou um .zip do JKSV para esta janela para importar. Seu save atual sempre vira backup automaticamente antes."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();
    }
    ui::card_end();

    if (side_by_side) {
        ImGui::SameLine(0.0f, ui_design::SP_4);
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));
    }

    // ---- Right Card: Automatic Backup History
    if (ui::card_begin("##saves_backups_card", ImVec2(right_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Automatic Backups", "Backups automáticos"));
        if (fonts.h2) ImGui::PopFont();

        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s",
                           UI_TR("Created before every import, restore, Pokémon edit, or save cheat.",
                                 "Criados antes de cada importação, restauração, edição de Pokémon ou cheat."));
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);

        if (save.backups.empty()) {
            ui::empty_state("##saves_no_backups", ui_design::Icon::Restore,
                            UI_TR("No backups yet", "Nenhum backup ainda"),
                            UI_TR("Backups for this game will appear here automatically whenever your save is replaced or edited.",
                                  "Os backups deste jogo aparecerão aqui automaticamente sempre que o save for substituído ou editado."));
        } else {
            const float list_h = std::min(360.0f, static_cast<float>(save.backups.size()) * 64.0f + 8.0f);
            ImGui::BeginChild("##saves_backup_list", ImVec2(0.0f, list_h), false,
                              ImGuiWindowFlags_NoBackground);
            for (size_t i = 0; i < save.backups.size(); i++) {
                const auto &bak = save.backups[i];
                ImGui::PushID(static_cast<int>(i));

                ImVec2 row_a = ImGui::GetCursorScreenPos();
                const float rw = ImGui::GetContentRegionAvail().x;
                const float rh = 54.0f;
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(row_a, ImVec2(row_a.x + rw, row_a.y + rh),
                                  ui_design::to_u32(t.surface_2), ui_design::RAD_MD);
                dl->AddRect(row_a, ImVec2(row_a.x + rw, row_a.y + rh),
                            ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);

                ui_design::draw_icon(dl, ui_design::Icon::Restore,
                                     ImVec2(row_a.x + 20.0f, row_a.y + rh * 0.5f), 16.0f,
                                     ui_design::to_u32(t.text_secondary));

                const std::string when_str = bak.mtime > 0 ? format_timestamp(bak.mtime, day_first) : bak.name;
                std::string meta = bak.name;
                if (bak.bytes > 0) {
                    meta += " · ";
                    meta += format_bytes(bak.bytes, comma_dec);
                }

                const float btn_w = 104.0f;
                const float text_x = row_a.x + 38.0f;
                const float text_max = std::max(text_x + 40.0f, row_a.x + rw - btn_w - 20.0f);
                dl->PushClipRect(ImVec2(text_x, row_a.y), ImVec2(text_max, row_a.y + rh), true);
                if (fonts.body_bold) {
                    dl->AddText(fonts.body_bold, fonts.body_bold->FontSize * ImGui::GetIO().FontGlobalScale,
                                ImVec2(text_x, row_a.y + 8.0f), ui_design::to_u32(t.text_primary), when_str.c_str());
                } else {
                    dl->AddText(ImVec2(text_x, row_a.y + 8.0f), ui_design::to_u32(t.text_primary), when_str.c_str());
                }
                ImFont *cap = fonts.caption ? fonts.caption : ImGui::GetFont();
                dl->AddText(cap, cap->FontSize * ImGui::GetIO().FontGlobalScale,
                            ImVec2(text_x, row_a.y + 30.0f), ui_design::to_u32(t.text_muted), meta.c_str());
                dl->PopClipRect();

                ImGui::SetCursorScreenPos(ImVec2(row_a.x + rw - btn_w - 10.0f, row_a.y + 11.0f));
                if (ui::button("##bak_restore", UI_TR("Restore", "Restaurar"),
                               ui::ButtonVariant::Secondary, !busy, std::nullopt, btn_w, 32.0f)) {
                    ctrl.open_confirm_restore_backup(slot, bak.path, when_str);
                }

                ImGui::SetCursorScreenPos(ImVec2(row_a.x, row_a.y + rh + ui_design::SP_2));
                ImGui::Dummy(ImVec2(1.0f, 0.0f));
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
