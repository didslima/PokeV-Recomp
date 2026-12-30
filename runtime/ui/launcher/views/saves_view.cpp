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

namespace {

void draw_save_party_strip(ImDrawList *dl, ImVec2 origin, float max_w, float icon_sz,
                           const std::vector<PartyMon> &party,
                           const std::function<uint64_t(int, int, bool, bool)> &lookup_party_icon) {
    if (!dl || party.empty()) return;
    const auto &t = ui_design::tokens();
    const float gap = ui_design::sc(4.0f);
    const float rad = ui_design::sc(ui_design::RAD_SM);
    const size_t count = std::min<size_t>(party.size(), 6);
    for (size_t i = 0; i < count; i++) {
        const float x = origin.x + static_cast<float>(i) * (icon_sz + gap);
        if (x + icon_sz > origin.x + max_w + 1.0f) break;
        const ImVec2 a(x, origin.y);
        const ImVec2 b(x + icon_sz, origin.y + icon_sz);
        const auto &mon = party[i];
        dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_2), rad);
        dl->AddRect(a, b, ui_design::to_u32(mon.shiny ? ui_design::with_alpha(t.status_warning, 0.55f) : t.border_subtle),
                    rad, 0, 1.0f);
        const uint64_t tex = lookup_party_icon ? lookup_party_icon(mon.species, mon.form, mon.shiny, mon.egg) : 0;
        if (tex != 0) {
            dl->AddImage(static_cast<ImTextureID>(tex), ImVec2(a.x + 1.0f, a.y + 1.0f), ImVec2(b.x - 1.0f, b.y - 1.0f));
        } else {
            ui_design::draw_pokeball_fallback(dl, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), icon_sz * 0.34f);
        }
        if (ImGui::IsMouseHoveringRect(a, b)) {
            if (mon.egg) {
                ImGui::SetTooltip("%s", UI_TR("Egg", "Ovo"));
            } else {
                ImGui::SetTooltip("%s · %s %d%s", mon.name.c_str(), UI_TR("Lv.", "Nv."), mon.level,
                                  mon.shiny ? " (Shiny)" : "");
            }
        }
    }
}

}  // namespace

void render_saves_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const std::function<uint64_t(int, int, bool, bool)> &lookup_party_icon) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.saves_slot;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const ui::GameCta cta(is_scarlet);
    const ImVec4 gacc = ui_design::game_accent(is_scarlet);
    const auto &save = st.saves[idx];
    const bool busy = st.build.busy || st.maintenance_busy || st.save_op_busy;
    const bool day_first = (st.ui_lang == UI_LANG_PT || st.ui_lang == UI_LANG_ES);
    const bool comma_dec = day_first;

    // Independent Violet / Scarlet slot bar (explicitly decoupled from Play's active game)
    if (ui::card_begin("##saves_slot_bar", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        const float bar_avail = ImGui::GetContentRegionAvail().x;
        const float sw_w = std::min(ui_design::sc(280.0f), bar_avail);
        GameSlot cur_slot = slot;
        if (ui::game_switcher("##saves_slot_switcher", &cur_slot, !st.save_op_busy, false, sw_w)) {
            ctrl.set_saves_slot(cur_slot);
        }

        const char *iso_msg = UI_TR("Violet and Scarlet saves are stored in separate folders and never mix.",
                                    "Os saves de Violet e Scarlet ficam em pastas separadas e nunca se misturam.");
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        const float msg_w = ImGui::CalcTextSize(iso_msg).x;
        if (bar_avail >= sw_w + ui_design::sc(ui_design::SP_4) + std::min(msg_w, ui_design::sc(260.0f))) {
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_4));
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(9.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
            ImGui::TextWrapped("%s", iso_msg);
            ImGui::PopStyleColor();
        } else {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
            ImGui::TextWrapped("%s", iso_msg);
            ImGui::PopStyleColor();
        }
        if (fonts.caption) ImGui::PopFont();
    }
    ui::card_end();

    if (st.save_op_busy) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        ui::banner("##saves_busy_banner", ui::SemanticTone::Info,
                   UI_TR("Save operation in progress...", "Operação de save em andamento..."),
                   UI_TR("Copying or archiving save files safely under exclusive lock.",
                         "Copiando ou arquivando arquivos de save com segurança sob bloqueio exclusivo."));
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool side_by_side = avail_w >= ui_design::sc(820.0f);
    const float col_sp = ui_design::sc(ui_design::SP_4);
    const float left_w = side_by_side ? std::floor((avail_w - col_sp) * 0.46f) : avail_w;
    const float right_w = side_by_side ? std::max(ui_design::sc(260.0f), avail_w - left_w - col_sp) : avail_w;

    // ---- Left Card: Current Save Summary & Actions
    if (ui::card_begin("##saves_current_card", ImVec2(left_w, 0.0f), gacc, ImGuiWindowFlags_NoScrollbar)) {
        // Subtle game-accent header wash
        {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos();
            const ImVec2 ws = ImGui::GetWindowSize();
            const float wash_h = std::min(ws.y - ui_design::sc(3.0f), ui_design::sc(68.0f));
            if (wash_h > ui_design::sc(4.0f)) {
                dl->AddRectFilledMultiColor(ImVec2(wp.x + 1.5f, wp.y + 1.5f),
                                            ImVec2(wp.x + ws.x - 1.5f, wp.y + 1.5f + wash_h),
                                            ui_design::to_u32(ui_design::with_alpha(gacc, 0.11f)),
                                            ui_design::to_u32(ui_design::with_alpha(gacc, 0.11f)),
                                            ui_design::to_u32(ui_design::with_alpha(gacc, 0.0f)),
                                            ui_design::to_u32(ui_design::with_alpha(gacc, 0.0f)));
            }
        }

        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
        if (fonts.h2) ImGui::PopFont();

        const char *st_lbl = save.exists && save.has_main
                                 ? UI_TR("Save present", "Save encontrado")
                                 : UI_TR("No save yet", "Sem save ainda");
        const std::optional<ui_design::Icon> st_ic =
            (save.exists && save.has_main) ? std::optional<ui_design::Icon>(ui_design::Icon::Check) : std::nullopt;
        const float badge_est = ImGui::CalcTextSize(st_lbl).x + (st_ic ? ui_design::sc(34.0f) : ui_design::sc(22.0f));
        ui::align_right(badge_est);
        ui::badge(st_lbl, save.exists && save.has_main ? ui::SemanticTone::Success : ui::SemanticTone::Neutral, st_ic);

        ui::divider(ui_design::SP_3);

        // Recessed metadata well
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
        if (ImGui::BeginChild("##saves_meta_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            std::string folder_lbl = !save.slot0_path.empty() ? save.slot0_path : slot_default_save_root(slot);
            ui::kv_row(UI_TR("Folder", "Pasta"), folder_lbl.c_str());

            if (save.exists && !save.adventure.trainer_name.empty()) {
                ui::kv_row(UI_TR("Trainer", "Treinador"), save.adventure.trainer_name.c_str());
            }
            if (save.exists && save.adventure.has_playtime) {
                char pt_buf[48];
                std::snprintf(pt_buf, sizeof pt_buf, "%dh %02dm", save.adventure.play_hours, save.adventure.play_minutes);
                ui::kv_row(UI_TR("Play Time", "Tempo de jogo"), pt_buf);
            }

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
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        const auto &cur_party = st.party[idx];
        if (!cur_party.empty()) {
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Current party", "Equipe atual"));
            if (fonts.caption) ImGui::PopFont();
            const float icon_sz = ui_design::sc(34.0f);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float pw = ImGui::GetContentRegionAvail().x;
            ImGui::Dummy(ImVec2(pw, icon_sz));
            draw_save_party_strip(ImGui::GetWindowDrawList(), p0, pw, icon_sz, cur_party, lookup_party_icon);
        }

        ui::divider(ui_design::SP_3);

        const float btn_h = ui_design::sc(36.0f);
        const float gap_sp = ui_design::sc(ui_design::SP_2);
        const float row_avail = ImGui::GetContentRegionAvail().x;
        const char *imp_lbl = UI_TR("Import save...", "Importar save...");
        const char *exp_lbl = UI_TR("Export (.zip)", "Exportar (.zip)");
        const float btn_extra = ui_design::sc(28.0f + 15.0f + 8.0f);
        const float imp_w = ImGui::CalcTextSize(imp_lbl, nullptr, true).x + btn_extra;
        const float exp_w = ImGui::CalcTextSize(exp_lbl, nullptr, true).x + btn_extra;
        if (ui::button("##saves_import_btn", imp_lbl,
                       ui::ButtonVariant::Primary, !busy, ui_design::Icon::Import, 0.0f, btn_h)) {
            ctrl.request_choose_save_import(slot);
        }
        if (imp_w + gap_sp + exp_w <= row_avail) {
            ImGui::SameLine(0.0f, gap_sp);
        } else {
            ImGui::Spacing();
        }
        if (ui::button("##saves_export_btn", exp_lbl,
                       ui::ButtonVariant::Secondary, !busy && save.exists && save.has_main,
                       ui_design::Icon::Export, 0.0f, btn_h)) {
            ctrl.request_choose_save_export(slot);
        }

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
        if (ui::button("##saves_open_dir", UI_TR("Open folder", "Abrir pasta"),
                       ui::ButtonVariant::Secondary, !save.save_root.empty(),
                       ui_design::Icon::Folder, 0.0f, btn_h)) {
            ctrl.request_open_save_folder(slot);
        }

        ui::same_row(ui::button_width(UI_TR("New game...", "Novo jogo..."), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##saves_new_game", UI_TR("New game...", "Novo jogo..."),
                       ui::ButtonVariant::Secondary, !busy && save.exists,
                       ui_design::Icon::Refresh, 0.0f, btn_h)) {
            ctrl.open_confirm_new_game(slot);
        }

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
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
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_4));
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
    }

    // ---- Right Card: Automatic Backup History
    if (ui::card_begin("##saves_backups_card", ImVec2(right_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Automatic Backups", "Backups automáticos"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        char cnt_buf[24];
        std::snprintf(cnt_buf, sizeof cnt_buf, "%zu", save.backups.size());
        ui::badge(cnt_buf, save.backups.empty() ? ui::SemanticTone::Neutral : ui::SemanticTone::Info);

        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s",
                           UI_TR("Created before every import, restore, Pokémon edit, or save cheat.",
                                 "Criados antes de cada importação, restauração, edição de Pokémon ou cheat."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);

        if (save.backups.empty()) {
            ui::empty_state("##saves_no_backups", ui_design::Icon::Restore,
                            UI_TR("No backups yet", "Nenhum backup ainda"),
                            UI_TR("Backups for this game will appear here automatically whenever your save is replaced or edited.",
                                  "Os backups deste jogo aparecerão aqui automaticamente sempre que o save for substituído ou editado."));
        } else {
            float total_list_h = ui_design::sc(4.0f);
            for (const auto &bak : save.backups) {
                total_list_h += ui_design::sc(bak.party.empty() ? 66.0f : 98.0f);
            }
            const float list_h = std::min(ui_design::sc(460.0f), total_list_h);
            ImGui::BeginChild("##saves_backup_list", ImVec2(0.0f, list_h), false,
                              ImGuiWindowFlags_NoBackground);
            for (size_t i = 0; i < save.backups.size(); i++) {
                const auto &bak = save.backups[i];
                ImGui::PushID(static_cast<int>(i));

                ImVec2 row_a = ImGui::GetCursorScreenPos();
                const float rw = ImGui::GetContentRegionAvail().x;
                const bool has_party = !bak.party.empty();
                const float rh = ui_design::sc(has_party ? 90.0f : 58.0f);
                const ImVec2 row_b(row_a.x + rw, row_a.y + rh);
                const bool row_hov = ImGui::IsMouseHoveringRect(row_a, row_b);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(row_a, row_b,
                                  ui_design::to_u32(row_hov ? t.surface_2 : t.bg_sidebar), ui_design::sc(ui_design::RAD_MD));
                dl->AddRect(row_a, row_b,
                            ui_design::to_u32(row_hov ? t.border_strong : t.border_subtle),
                            ui_design::sc(ui_design::RAD_MD), 0, 1.0f);

                // Icon medallion
                const ImVec2 med_a(row_a.x + ui_design::sc(12.0f), row_a.y + ui_design::sc(14.0f));
                const ImVec2 med_b(med_a.x + ui_design::sc(30.0f), med_a.y + ui_design::sc(30.0f));
                dl->AddRectFilled(med_a, med_b, ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_SM));
                ui_design::draw_icon(dl, ui_design::Icon::Restore,
                                     ImVec2(med_a.x + ui_design::sc(15.0f), med_a.y + ui_design::sc(15.0f)), ui_design::sc(15.0f),
                                     ui_design::to_u32(gacc));

                const std::string when_str = bak.mtime > 0 ? format_timestamp(bak.mtime, day_first) : bak.name;
                std::string meta;
                if (!bak.adventure.trainer_name.empty()) {
                    meta += bak.adventure.trainer_name;
                    meta += " · ";
                }
                if (bak.adventure.has_playtime) {
                    char pt_buf[32];
                    std::snprintf(pt_buf, sizeof pt_buf, "%dh %02dm · ", bak.adventure.play_hours, bak.adventure.play_minutes);
                    meta += pt_buf;
                }
                meta += bak.name;
                if (bak.bytes > 0) {
                    meta += " · ";
                    meta += format_bytes(bak.bytes, comma_dec);
                }

                const float btn_w = ui_design::sc(112.0f);
                const float text_x = med_b.x + ui_design::sc(12.0f);
                const float text_max = std::max(text_x + ui_design::sc(40.0f), row_b.x - btn_w - ui_design::sc(20.0f));
                dl->PushClipRect(ImVec2(text_x, row_a.y), ImVec2(text_max, row_b.y), true);
                ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                dl->AddText(bf, bf->FontSize * ImGui::GetIO().FontGlobalScale,
                            ImVec2(text_x, row_a.y + ui_design::sc(10.0f)), ui_design::to_u32(t.text_primary), when_str.c_str());
                ImFont *cap = fonts.caption ? fonts.caption : ImGui::GetFont();
                dl->AddText(cap, cap->FontSize * ImGui::GetIO().FontGlobalScale,
                            ImVec2(text_x, row_a.y + ui_design::sc(32.0f)), ui_design::to_u32(t.text_muted), meta.c_str());
                dl->PopClipRect();

                if (has_party) {
                    draw_save_party_strip(dl, ImVec2(text_x, row_a.y + ui_design::sc(52.0f)),
                                          std::max(ui_design::sc(60.0f), text_max - text_x),
                                          ui_design::sc(30.0f), bak.party, lookup_party_icon);
                }

                ImGui::SetCursorScreenPos(ImVec2(row_b.x - btn_w - ui_design::sc(10.0f), row_a.y + (rh - ui_design::sc(32.0f)) * 0.5f));
                if (ui::button("##bak_restore", UI_TR("Restore", "Restaurar"),
                               ui::ButtonVariant::Secondary, !busy, ui_design::Icon::Restore, btn_w, ui_design::sc(32.0f))) {
                    ctrl.open_confirm_restore_backup(slot, bak.path, when_str);
                }

                ImGui::SetCursorScreenPos(ImVec2(row_a.x, row_b.y + ui_design::sc(ui_design::SP_2)));
                ImGui::Dummy(ImVec2(1.0f, 0.0f));
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
