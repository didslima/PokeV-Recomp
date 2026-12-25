#include "tools_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../menu.h"
#include "../components/dialogs.h"
#include "../components/game_switcher.h"
#include "../components/inputs.h"
#include "../components/primitives.h"
#include "../components/progress.h"

#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "settings.h"
}

// Provided by runtime/ui/menu.mm (shared single-source-of-truth Battle Tower panel).
void menu_draw_category_content(int tab_id, float scale, ImFont *font, ImFont *font_big);

namespace launcher::views {

namespace {

std::string to_lower_copy(const char *s) {
    std::string out;
    if (!s) return out;
    for (; *s; ++s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    return out;
}

bool cheat_matches_localized(const CheatEntry &c, int category, const char *query) {
    if (category != CHEAT_CAT_ALL && c.category != category) return false;
    if (!query || !*query) return true;
    if (cheat_matches_filter(c, category, query)) return true;
    const std::string q = to_lower_copy(query);
    return to_lower_copy(UI_TR(c.name_en, c.name_pt)).find(q) != std::string::npos ||
           to_lower_copy(UI_TR(c.desc_en, c.desc_pt)).find(q) != std::string::npos;
}

std::string format_nuzlocke_time(const std::string &raw) {
    if (raw.empty()) return "—";
    bool all_digits = true;
    for (unsigned char ch : raw) {
        if (!std::isdigit(ch)) {
            all_digits = false;
            break;
        }
    }
    if (!all_digits) return raw;
    long long ts = std::strtoll(raw.c_str(), nullptr, 10);
    if (ts <= 0) return raw;
    time_t tt = static_cast<time_t>(ts);
    struct tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &tt);
#else
    localtime_r(&tt, &lt);
#endif
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d",
                  lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    return buf;
}

// ========================================================================= 1. Mods
void render_mods_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts,
                        const ToolsViewCallbacks &cb) {
    const auto &t = ui_design::tokens();
    std::vector<ModEntry> mods = cb.get_mods ? cb.get_mods() : std::vector<ModEntry>{};
    const bool have_ptbr = mods_has_ptbr_translation(mods);
    const bool mod_busy = cb.is_mod_install_busy ? cb.is_mod_install_busy() : false;
    const std::string mod_status = cb.mod_install_status ? cb.mod_install_status() : std::string{};

    // Featured PT-BR translation card (PKG Traduções attribution preserved)
    if (ui::card_begin("##tools_ptbr_card", ImVec2(0.0f, 0.0f), t.cta_primary, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.cta_primary, "%s",
                           UI_TR("Brazilian Portuguese translation - by PKG Traduções",
                                 "Tradução para português do Brasil - por PKG Traduções"));
        if (fonts.h2) ImGui::PopFont();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           have_ptbr
                               ? UI_TR("Installed: switch it on or off in the list below. Translation credits: PKG Traduções (pkgtraducoes.com.br).",
                                       "Instalada: ligue ou desligue na lista abaixo. Créditos da tradução: PKG Traduções (pkgtraducoes.com.br).")
                               : UI_TR("Download it, then drop the archive on this window (or use Install archive below). Translation credits: PKG Traduções.",
                                       "Baixe e depois arraste o arquivo para esta janela (ou use Instalar arquivo abaixo). Créditos da tradução: PKG Traduções."));
        ImGui::PopStyleColor();
        ImGui::Spacing();

        if (!have_ptbr) {
            if (ui::button("##tools_ptbr_dl", UI_TR("Download", "Baixar"),
                           ui::ButtonVariant::Primary, true, ui_design::Icon::Updates)) {
                if (cb.ptbr_download_url) ctrl.request_open_url(cb.ptbr_download_url());
            }
            ImGui::SameLine(0.0f, ui_design::SP_2);
        }
        if (ui::button("##tools_ptbr_site", UI_TR("PKG's site", "Site da PKG"),
                       ui::ButtonVariant::Secondary)) {
            if (cb.ptbr_site_url) ctrl.request_open_url(cb.ptbr_site_url());
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // Action bar + install status
    if (ui::card_begin("##tools_mods_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Installed Mods", "Mods instalados"));
        if (fonts.h2) ImGui::PopFont();
        ImGui::SameLine(0.0f, ui_design::SP_2);
        char cbuf[32];
        std::snprintf(cbuf, sizeof cbuf, "%zu", mods.size());
        ui::badge(cbuf, mods.empty() ? ui::SemanticTone::Neutral : ui::SemanticTone::Info);

        ImGui::Spacing();
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s",
                           UI_TR("Shared across Pokémon Violet and Pokémon Scarlet. Toggle per-game compatibility below, reorder priority with the arrows, or drop a .zip / .rar / .7z / folder anywhere on this window.",
                                 "Compartilhados entre Pokémon Violet e Pokémon Scarlet. Alterne a compatibilidade por jogo abaixo, reordene a prioridade com as setas ou arraste um .zip / .rar / .7z / pasta para esta janela."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Spacing();
        if (ui::button("##tools_mod_arch", UI_TR("Install archive", "Instalar arquivo"),
                       ui::ButtonVariant::Primary, !mod_busy, ui_design::Icon::Folder)) {
            if (cb.open_mod_file_picker) cb.open_mod_file_picker();
        }
        ImGui::SameLine(0.0f, ui_design::SP_2);
        if (ui::button("##tools_mod_dir", UI_TR("Install folder", "Instalar pasta"),
                       ui::ButtonVariant::Secondary, !mod_busy, ui_design::Icon::Folder)) {
            if (cb.open_mod_folder_picker) cb.open_mod_folder_picker();
        }
        ImGui::SameLine(0.0f, ui_design::SP_2);
        if (ui::button("##tools_mod_open", UI_TR("Open mods folder", "Abrir pasta de mods"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Folder)) {
            if (cb.open_mods_folder) cb.open_mods_folder();
        }

        if (mod_busy || !mod_status.empty()) {
            ImGui::Spacing();
            ui::banner("##tools_mod_status",
                       mod_busy ? ui::SemanticTone::Info : ui::SemanticTone::Neutral,
                       mod_busy ? UI_TR("Installing mod...", "Instalando mod...")
                                : UI_TR("Mod status", "Status do mod"),
                       mod_status.empty() ? UI_TR("Extracting mod files into mods/...", "Extraindo arquivos do mod em mods/...")
                                          : mod_status.c_str());
        }

        ui::divider(ui_design::SP_3);

        static std::string pending_delete_mod;
        static bool open_delete_modal = false;

        if (mods.empty()) {
            ui::empty_state("##tools_mods_empty", ui_design::Icon::Tools,
                            UI_TR("No mods installed yet", "Nenhum mod instalado ainda"),
                            UI_TR("Install an archive or folder above, or drag and drop one onto this window.",
                                  "Instale um arquivo ou pasta acima, ou arraste e solte nesta janela."));
        } else {
            for (size_t i = 0; i < mods.size(); i++) {
                const auto &m = mods[i];
                ImGui::PushID(static_cast<int>(i));

                ImVec2 pos = ImGui::GetCursorScreenPos();
                const float rw = ImGui::GetContentRegionAvail().x;
                const float rh = 64.0f;
                ImDrawList *dl = ImGui::GetWindowDrawList();
                ImVec2 b(pos.x + rw, pos.y + rh);

                dl->AddRectFilled(pos, b, ui_design::to_u32(m.global_on ? t.surface_2 : t.surface_1), ui_design::RAD_MD);
                dl->AddRect(pos, b, ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);

                // UTF-8 safe 2-codepoint avatar badge
                ImVec2 av_a(pos.x + 12.0f, pos.y + 12.0f);
                ImVec2 av_b(pos.x + 52.0f, pos.y + 52.0f);
                const ImVec4 info_bg(t.status_info.x, t.status_info.y, t.status_info.z, 0.16f);
                dl->AddRectFilled(av_a, av_b,
                                  ui_design::to_u32(m.global_on ? info_bg : t.surface_hover),
                                  ui_design::RAD_SM);
                const std::string ini = mod_badge_initials(m.name);
                ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
                ImVec2 isz = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, ini.c_str());
                dl->AddText(bf, bfsz,
                            ImVec2(av_a.x + (40.0f - isz.x) * 0.5f, av_a.y + (40.0f - isz.y) * 0.5f),
                            ui_design::to_u32(m.global_on ? t.status_info : t.text_muted), ini.c_str());

                // Mod title + metadata line (clipped cleanly before right-hand controls)
                const float controls_w = 360.0f;
                const float text_x = pos.x + 64.0f;
                const float text_max_x = std::max(text_x + 80.0f, b.x - controls_w);
                dl->PushClipRect(ImVec2(text_x, pos.y), ImVec2(text_max_x, b.y), true);
                dl->AddText(bf, bfsz, ImVec2(text_x, pos.y + 12.0f),
                            ui_design::to_u32(m.global_on ? t.text_primary : t.text_muted), m.name.c_str());

                char sub[224];
                std::snprintf(sub, sizeof sub,
                              UI_TR("%d files · mods/%s · Violet: %s · Scarlet: %s",
                                    "%d arquivos · mods/%s · Violet: %s · Scarlet: %s"),
                              m.files, m.name.c_str(),
                              m.enabled_for(GameSlot::Violet) ? UI_TR("on", "sim") : UI_TR("off", "não"),
                              m.enabled_for(GameSlot::Scarlet) ? UI_TR("on", "sim") : UI_TR("off", "não"));
                ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
                const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
                dl->AddText(cf, cfsz, ImVec2(text_x, pos.y + 36.0f), ui_design::to_u32(t.text_muted), sub);
                dl->PopClipRect();

                // Right-side controls: Violet pill | Scarlet pill | Global toggle | Up | Down | Delete
                float cx = b.x - 344.0f;
                ImGui::SetCursorScreenPos(ImVec2(cx, pos.y + 18.0f));
                ImGui::BeginDisabled(!m.global_on);
                const bool v_on = m.global_on && m.violet_on;
                ImGui::PushStyleColor(ImGuiCol_Button, v_on ? t.violet_tint : t.surface_1);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v_on ? t.violet_tint : t.surface_hover);
                ImGui::PushStyleColor(ImGuiCol_Text, v_on ? t.violet_accent : t.text_muted);
                ImGui::PushStyleColor(ImGuiCol_Border, v_on ? t.violet_accent : t.border_subtle);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_design::RAD_SM);
                if (ImGui::Button("Violet##mv", ImVec2(66.0f, 28.0f))) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, m.global_on, !m.violet_on, m.scarlet_on);
                }
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(4);

                ImGui::SetCursorScreenPos(ImVec2(cx + 72.0f, pos.y + 18.0f));
                const bool s_on = m.global_on && m.scarlet_on;
                ImGui::PushStyleColor(ImGuiCol_Button, s_on ? t.scarlet_tint : t.surface_1);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, s_on ? t.scarlet_tint : t.surface_hover);
                ImGui::PushStyleColor(ImGuiCol_Text, s_on ? t.scarlet_accent : t.text_muted);
                ImGui::PushStyleColor(ImGuiCol_Border, s_on ? t.scarlet_accent : t.border_subtle);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_design::RAD_SM);
                if (ImGui::Button("Scarlet##ms", ImVec2(68.0f, 28.0f))) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, m.global_on, m.violet_on, !m.scarlet_on);
                }
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(4);
                ImGui::EndDisabled();

                // Global ON/OFF toggle
                ImGui::SetCursorScreenPos(ImVec2(cx + 152.0f, pos.y + 22.0f));
                bool g_on = m.global_on;
                if (ui::toggle_switch("##mgon", &g_on, true)) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, g_on, m.violet_on, m.scarlet_on);
                }

                // Up / Down / Delete
                ImGui::SetCursorScreenPos(ImVec2(cx + 204.0f, pos.y + 16.0f));
                if (ui::button("##mup", "^", ui::ButtonVariant::Ghost, i > 0, std::nullopt, 36.0f, 32.0f)) {
                    if (cb.move_mod) cb.move_mod(i, -1);
                }
                ImGui::SetCursorScreenPos(ImVec2(cx + 244.0f, pos.y + 16.0f));
                if (ui::button("##mdn", "v", ui::ButtonVariant::Ghost, i + 1 < mods.size(), std::nullopt, 36.0f, 32.0f)) {
                    if (cb.move_mod) cb.move_mod(i, +1);
                }
                ImGui::SetCursorScreenPos(ImVec2(cx + 284.0f, pos.y + 16.0f));
                if (ui::button("##mrm", "", ui::ButtonVariant::Ghost, true, ui_design::Icon::Trash, 44.0f, 32.0f)) {
                    pending_delete_mod = m.name;
                    open_delete_modal = true;
                }

                ImGui::SetCursorScreenPos(ImVec2(pos.x, b.y + ui_design::SP_2));
                ImGui::Dummy(ImVec2(1.0f, 0.0f));
                ImGui::PopID();
            }
        }

        if (open_delete_modal) {
            ImGui::OpenPopup("##tools_confirm_rmmod");
            open_delete_modal = false;
        }
        char rm_title[160];
        std::snprintf(rm_title, sizeof rm_title,
                      UI_TR("Delete mod \"%s\"?", "Apagar o mod \"%s\"?"),
                      pending_delete_mod.c_str());
        ui::ConfirmResult rm_res = ui::confirm_modal(
            "##tools_confirm_rmmod", rm_title,
            UI_TR("Its folder in mods/ is deleted permanently. To keep it without loading it, simply switch it off.",
                  "A pasta dele em mods/ será apagada permanentemente. Para mantê-lo sem carregar, basta desligá-lo."),
            UI_TR("Delete", "Apagar"), UI_TR("Cancel", "Cancelar"), true);
        if (rm_res == ui::ConfirmResult::Confirmed && !pending_delete_mod.empty()) {
            if (cb.delete_mod) cb.delete_mod(pending_delete_mod);
            pending_delete_mod.clear();
        } else if (rm_res == ui::ConfirmResult::Cancelled) {
            pending_delete_mod.clear();
        }
    }
    ui::card_end();
}

// ========================================================================= 2. Cheats
void render_cheats_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts,
                          const ToolsViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();

    // Independent Violet/Scarlet target slot for save cheats (syncs when user switches active game globally)
    static GameSlot last_global_slot = GameSlot::Violet;
    static GameSlot cheat_slot = GameSlot::Violet;
    static bool slot_inited = false;
    if (!slot_inited || last_global_slot != st.active_game) {
        cheat_slot = st.active_game;
        last_global_slot = st.active_game;
        slot_inited = true;
    }

    static std::vector<CheatEntry> catalog;
    if (catalog.empty()) catalog = default_cheat_catalog();
    static int active_cat = CHEAT_CAT_ALL;
    static char search_buf[128] = "";

    const bool has_save = cb.has_save_for_slot ? cb.has_save_for_slot(cheat_slot) : false;
    const int sidx = slot_index(cheat_slot);
    CheatWorkflowSnapshot wf_snap{};
    if (cb.cheat_workflow) {
        cb.cheat_workflow->refresh_shiny_charm(cheat_slot, false);
        wf_snap = cb.cheat_workflow->snapshot();
    }
    const bool busy = wf_snap.apply_running || wf_snap.query_running || st.build.busy || st.save_op_busy || st.maintenance_busy;

    // Header + Save selector card
    if (ui::card_begin("##tools_cheats_hdr", ImVec2(0.0f, 0.0f),
                       ui_design::game_accent(cheat_slot == GameSlot::Scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Save & Runtime Cheats", "Cheats de save e runtime"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine();
        const float sw_w = 240.0f;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > sw_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - sw_w));
        ImGui::BeginChild("##cheat_slot_box", ImVec2(sw_w, 34.0f), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        if (ui::game_switcher("##cheat_slot_sw", &cheat_slot, !busy, true)) {
            if (cb.cheat_workflow) cb.cheat_workflow->refresh_shiny_charm(cheat_slot, true);
        }
        ImGui::EndChild();

        ImGui::Spacing();
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s",
                           UI_TR("Cheats are independent of Gameplay Profiles and Enhancements. Save cheats create an automatic backup before editing and verify save integrity via PKHeX.",
                                 "Cheats são independentes de Perfis de Jogo e Aprimoramentos. Cheats de save criam backup automático antes de editar e validam a integridade via PKHeX."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        if (!has_save) {
            ImGui::Spacing();
            ui::banner("##cheat_no_save", ui::SemanticTone::Warning,
                       UI_TR("No save file found for this game yet", "Nenhum save encontrado para este jogo ainda"),
                       UI_TR("Launch the game and save at least once to unlock save cheats. Runtime toggles below remain available.",
                             "Inicie o jogo e salve ao menos uma vez para liberar cheats de save. Os cheats de runtime abaixo continuam disponíveis."));
        }
        if (wf_snap.apply_running) {
            ImGui::Spacing();
            ui::banner("##cheat_applying", ui::SemanticTone::Info,
                       UI_TR("Applying cheats...", "Aplicando cheats..."),
                       UI_TR("Backing up save and verifying integrity under exclusive save lock.",
                             "Fazendo backup do save e verificando integridade sob bloqueio exclusivo."));
        } else if (!wf_snap.last_message[sidx].empty()) {
            ImGui::Spacing();
            ui::banner("##cheat_result",
                       wf_snap.last_failed[sidx] ? ui::SemanticTone::Danger : ui::SemanticTone::Success,
                       wf_snap.last_failed[sidx] ? UI_TR("Cheat operation failed", "Falha ao aplicar cheat")
                                                 : UI_TR("Cheats updated", "Cheats atualizados"),
                       wf_snap.last_message[sidx].c_str());
        }

        ui::divider(ui_design::SP_3);

        // Category pills + Search + Apply all in category
        const char *cats[N_CHEAT_CATS] = {
            UI_TR("All", "Todos"),
            UI_TR("Items", "Itens"),
            UI_TR("Training", "Treino"),
            UI_TR("TMs", "TMs"),
            UI_TR("Shiny Cheats", "Cheats de Shiny"),
        };
        ui::subtab_bar("##cheat_cats", cats, N_CHEAT_CATS, &active_cat, cheat_slot == GameSlot::Scarlet);

        ImGui::Spacing();
        ui::search_bar("##cheat_search", search_buf, sizeof search_buf,
                       UI_TR("Search cheats...", "Buscar cheats..."), 280.0f);

        std::vector<int> batch_idx;
        for (size_t i = 0; i < catalog.size(); i++) {
            const auto &e = catalog[i];
            if (!e.supported || e.toggle || e.runtime) continue;
            if (cheat_matches_localized(e, active_cat, search_buf)) batch_idx.push_back(static_cast<int>(i));
        }
        if (!batch_idx.empty()) {
            ImGui::SameLine(0.0f, ui_design::SP_3);
            char batch_lbl[96];
            std::snprintf(batch_lbl, sizeof batch_lbl,
                          UI_TR("Apply all in category (%zu)", "Aplicar todos da categoria (%zu)"),
                          batch_idx.size());
            if (ui::button("##cheat_apply_all", batch_lbl, ui::ButtonVariant::Primary,
                           has_save && !busy && cb.cheat_workflow != nullptr)) {
                std::vector<std::pair<std::string, int>> items;
                items.reserve(batch_idx.size());
                for (int idx : batch_idx) {
                    items.emplace_back(catalog[idx].id, catalog[idx].qty);
                }
                cb.cheat_workflow->apply_cheats(cheat_slot, items, "");
            }
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // Cheat entries list
    if (ui::card_begin("##tools_cheats_list", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        int shown = 0;
        for (size_t i = 0; i < catalog.size(); i++) {
            CheatEntry &c = catalog[i];
            if (!cheat_matches_localized(c, active_cat, search_buf)) continue;
            shown++;
            ImGui::PushID(static_cast<int>(i));

            const auto &slot_applied = wf_snap.applied_ids[sidx];
            const bool was_applied =
                std::find(slot_applied.begin(), slot_applied.end(), c.id) != slot_applied.end();

            ImVec2 pos = ImGui::GetCursorScreenPos();
            const float rw = ImGui::GetContentRegionAvail().x;
            const float rh = 72.0f;
            ImDrawList *dl = ImGui::GetWindowDrawList();
            ImVec2 b(pos.x + rw, pos.y + rh);
            dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_2), ui_design::RAD_MD);
            dl->AddRect(pos, b, ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);

            const float text_x = pos.x + 16.0f;
            const float right_w = c.has_qty ? 324.0f : 220.0f;
            dl->PushClipRect(ImVec2(text_x, pos.y), ImVec2(std::max(text_x + 120.0f, b.x - right_w), b.y), true);

            ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
            const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
            const char *name = UI_TR(c.name_en, c.name_pt);
            dl->AddText(bf, bfsz, ImVec2(text_x, pos.y + 12.0f), ui_design::to_u32(t.text_primary), name);

            // Description / Shiny Charm live status
            std::string sub = UI_TR(c.desc_en, c.desc_pt);
            if (c.toggle) {
                const auto &sc = wf_snap.shiny_charm_for(cheat_slot);
                if (wf_snap.query_running_for(cheat_slot) || (wf_snap.query_running && !sc.valid)) {
                    sub = UI_TR("Reading save Pokédex & Shiny Charm status...",
                                "Lendo status da Pokédex e do Amuleto Brilhante...");
                } else if (!has_save) {
                    sub = UI_TR("Save required to toggle Shiny Charm.", "Necessário ter um save para alternar.");
                } else if (!sc.err.empty()) {
                    sub = sc.err;
                } else if (sc.valid) {
                    if (sc.owned && !sc.can_remove) {
                        sub = UI_TR("Owned legitimately (Paldea Pokédex complete — cannot remove).",
                                    "Obtido legitimamente (Pokédex de Paldea completa — não pode remover).");
                    } else if (sc.owned) {
                        sub = UI_TR("Currently in bag (added via cheat — toggle OFF to remove).",
                                    "Na mochila (adicionado via cheat — desligue para remover).");
                    } else {
                        sub = UI_TR("Not in bag — toggle ON to add Shiny Charm to Key Items.",
                                    "Não está na mochila — ligue para adicionar aos Itens-Chave.");
                    }
                }
            }
            ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
            const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
            dl->AddText(cf, cfsz, ImVec2(text_x, pos.y + 38.0f), ui_design::to_u32(t.text_muted), sub.c_str());
            dl->PopClipRect();

            // Right-hand controls per cheat type
            if (c.runtime) {
                ImGui::SetCursorScreenPos(ImVec2(b.x - 166.0f, pos.y + 24.0f));
                ui::badge(UI_TR("Runtime", "Runtime"), ui::SemanticTone::Info);
                ImGui::SetCursorScreenPos(ImVec2(b.x - 62.0f, pos.y + 26.0f));
                bool on = cb.get_runtime_cheat ? cb.get_runtime_cheat(cheat_slot, c.id) : false;
                if (ui::toggle_switch("##rt_tog", &on, true)) {
                    if (cb.set_runtime_cheat) cb.set_runtime_cheat(cheat_slot, c.id, on);
                }
            } else if (c.toggle) {
                const auto &sc = wf_snap.shiny_charm_for(cheat_slot);
                const bool en = !busy && cb.cheat_workflow != nullptr &&
                                cheat_shiny_charm_enabled(has_save, c.supported, sc);
                ImGui::SetCursorScreenPos(ImVec2(b.x - 196.0f, pos.y + 24.0f));
                ui::badge(sc.owned ? UI_TR("Owned", "Possui") : UI_TR("Save toggle", "Save"),
                          sc.owned ? ui::SemanticTone::Success : ui::SemanticTone::Neutral);
                ImGui::SetCursorScreenPos(ImVec2(b.x - 62.0f, pos.y + 26.0f));
                bool on = sc.valid && sc.owned;
                if (ui::toggle_switch("##sc_tog", &on, en)) {
                    if (on) {
                        cb.cheat_workflow->apply_cheats(cheat_slot, {{c.id, 1}}, "");
                    } else {
                        cb.cheat_workflow->apply_cheats(cheat_slot, {}, c.id);
                    }
                }
            } else {
                if (was_applied) {
                    ImGui::SetCursorScreenPos(ImVec2(b.x - 316.0f, pos.y + 24.0f));
                    ui::badge(UI_TR("Applied", "Aplicado"), ui::SemanticTone::Success);
                }
                ImGui::SetCursorScreenPos(ImVec2(b.x - 234.0f, pos.y + 20.0f));
                ui::numeric_stepper("##cqty", &c.qty, 1, c.max_qty, 10, has_save && !busy);
                ImGui::SetCursorScreenPos(ImVec2(b.x - 96.0f, pos.y + 20.0f));
                if (ui::button("##capply", UI_TR("Apply", "Aplicar"), ui::ButtonVariant::Secondary,
                               has_save && !busy && c.supported && cb.cheat_workflow != nullptr,
                               std::nullopt, 80.0f, 32.0f)) {
                    cb.cheat_workflow->apply_cheats(cheat_slot, {{c.id, c.qty}}, "");
                }
            }

            ImGui::SetCursorScreenPos(ImVec2(pos.x, b.y + ui_design::SP_2));
            ImGui::Dummy(ImVec2(1.0f, 0.0f));
            ImGui::PopID();
        }
        if (shown == 0) {
            ui::empty_state("##tools_cheats_empty", ui_design::Icon::Search,
                            UI_TR("No matching cheats", "Nenhum cheat encontrado"),
                            UI_TR("Try clearing the search box or switching to the All category.",
                                  "Tente limpar a busca ou selecionar a categoria Todos."));
        }
    }
    ui::card_end();
}

// ========================================================================= 3. Battle Tower
void render_battle_tower_subtab(const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    if (ui::card_begin("##tools_tower_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s",
                           UI_TR("Shared with the in-game F1 menu · saved automatically",
                                 "Compartilhado com o menu F1 do jogo · salvo automaticamente"));
        if (fonts.caption) ImGui::PopFont();
        ui::divider(ui_design::SP_3);

        // Single-source-of-truth Battle Tower panel (tab_tower(false) in menu.mm, category 13)
        ImGui::BeginChild("##tools_tower_body", ImVec2(0.0f, 520.0f), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NavFlattened);
        const float scale = 1.0f;
        ImFont *f_body = fonts.body ? fonts.body : ImGui::GetFont();
        ImFont *f_h2 = fonts.h2 ? fonts.h2 : f_body;
        menu_draw_category_content(13, scale, f_body, f_h2);
        ImGui::EndChild();
    }
    ui::card_end();
}

// ========================================================================= 4. HD Textures
void render_hd_textures_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts,
                               const ToolsViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();

    // Throttle filesystem probe to 0.5s (with immediate refresh on re-entry or user action).
    static HdTexturesSnapshot cached_hd{};
    static auto last_hd_probe = std::chrono::steady_clock::time_point{};
    static int last_hd_frame = -100;
    static bool force_hd_probe = true;
    const auto now_tp = std::chrono::steady_clock::now();
    const int cur_frame = ImGui::GetFrameCount();
    if (force_hd_probe || cur_frame - last_hd_frame > 2 ||
        (now_tp - last_hd_probe) >= std::chrono::milliseconds(500)) {
        cached_hd = cb.probe_hd_textures ? cb.probe_hd_textures() : HdTexturesSnapshot{};
        last_hd_probe = now_tp;
        force_hd_probe = false;
    }
    last_hd_frame = cur_frame;
    const HdTexturesSnapshot &hd = cached_hd;

    if (ui::card_begin("##tools_hd_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("HD Textures", "Texturas HD"));
        if (fonts.h2) ImGui::PopFont();

        const char *badge_lbl = UI_TR("Not created", "Não criadas");
        ui::SemanticTone tone = ui::SemanticTone::Neutral;
        if (!hd.have_tool) {
            badge_lbl = UI_TR("Unavailable", "Indisponível");
            tone = ui::SemanticTone::Neutral;
        } else if (hd.running) {
            badge_lbl = UI_TR("Creating", "Criando");
            tone = ui::SemanticTone::Info;
        } else if (!hd.usable || hd.status_code == 6) {
            badge_lbl = UI_TR("Incompatible", "Incompatível");
            tone = ui::SemanticTone::Danger;
        } else if (hd.alpha_old) {
            badge_lbl = UI_TR("Update needed", "Precisa atualizar");
            tone = ui::SemanticTone::Warning;
        } else if (hd.ready) {
            badge_lbl = UI_TR("Ready", "Prontas");
            tone = ui::SemanticTone::Success;
        } else if (hd.status_code > 0 || hd.hd_exit_code > 0) {
            badge_lbl = UI_TR("Stopped (error)", "Parou (erro)");
            tone = ui::SemanticTone::Danger;
        } else if (hd.has_progress) {
            badge_lbl = UI_TR("Paused", "Pausado");
            tone = ui::SemanticTone::Warning;
        }

        ImGui::SameLine();
        const float bw = ImGui::CalcTextSize(badge_lbl).x + 22.0f;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > bw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - bw));
        ui::badge(badge_lbl, tone);

        ui::divider(ui_design::SP_3);

        // Exact legacy status line coverage
        char status_line[320];
        if (!hd.have_tool) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Not in this build (zahd missing)", "Não incluído nesta versão (falta o zahd)"));
        } else if (hd.running && !hd.has_progress) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Starting: counting the game's textures...",
                                "Começando: contando as texturas do jogo..."));
        } else if (hd.running) {
            const int pct = hd.total > 0 ? static_cast<int>(100 * hd.done / hd.total) : 0;
            if (hd.eta_minutes >= 0) {
                std::snprintf(status_line, sizeof status_line,
                              UI_TR("Creating: %ld / %ld (%d%%) · about %d h %02d min left",
                                    "Criando: %ld / %ld (%d%%) · cerca de %d h %02d min restantes"),
                              hd.done, hd.total, pct, hd.eta_minutes / 60, hd.eta_minutes % 60);
            } else {
                std::snprintf(status_line, sizeof status_line,
                              UI_TR("Creating: %ld / %ld (%d%%)", "Criando: %ld / %ld (%d%%)"),
                              hd.done, hd.total, pct);
            }
        } else if (!hd.usable || hd.status_code == 6) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Made for another version: delete them and create them again",
                                "Feitas para outra versão: apague e crie de novo"));
        } else if (hd.alpha_old && hd.status_code <= 0) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Made by an earlier version: Continue makes again the textures it got wrong (white eyes on some Pokémon, black boxes on the DLC titles)",
                                "Feitas por uma versão anterior: Continuar refaz as texturas que ela errou (olhos brancos em alguns Pokémon, caixas pretas nos títulos das DLCs)"));
        } else if (hd.ready) {
            std::snprintf(status_line, sizeof status_line,
                          UI_TR("Ready: %ld textures, all checked", "Prontas: %ld texturas, todas conferidas"),
                          hd.total);
        } else if (hd.status_code == 3) {
            std::snprintf(status_line, sizeof status_line,
                          UI_TR("Incomplete: %ld textures couldn't be made (textures/hd.missing). Continue tries them again.",
                                "Incompletas: %ld texturas não puderam ser feitas (textures/hd.missing). Continuar tenta de novo."),
                          hd.total - hd.done);
        } else if (hd.status_code == 4) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Stopped: Real-ESRGAN or texconv made nothing (a Vulkan graphics card it can use? an antivirus?). See textures/hd.log.",
                                "Parou: o Real-ESRGAN ou o texconv não fez nada (uma placa com Vulkan que ele possa usar? um antivírus?). Veja textures/hd.log."));
        } else if (hd.status_code == 5) {
            std::snprintf(status_line, sizeof status_line,
                          UI_TR("Stopped: not enough disk space (%s)", "Parou: falta espaço em disco (%s)"),
                          hd.status_text.c_str());
        } else if (hd.status_code > 0 || hd.hd_exit_code > 0) {
            std::snprintf(status_line, sizeof status_line,
                          UI_TR("Stopped by an error at %ld / %ld (see textures/hd.log)",
                                "Parou por um erro em %ld / %ld (veja textures/hd.log)"),
                          hd.done, hd.total);
        } else if (hd.has_progress && hd.done >= hd.total) {
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Made, not checked yet: Continue checks every texture",
                                "Feitas, ainda não conferidas: Continuar confere cada textura"));
        } else if (hd.has_progress) {
            std::snprintf(status_line, sizeof status_line,
                          UI_TR("Paused at %ld / %ld", "Pausado em %ld / %ld"), hd.done, hd.total);
        } else {
            std::snprintf(status_line, sizeof status_line, "%s", UI_TR("Not created", "Não criadas"));
        }

        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
        ImGui::PushStyleColor(ImGuiCol_Text,
                              tone == ui::SemanticTone::Danger    ? t.status_danger
                              : tone == ui::SemanticTone::Success ? t.status_success
                              : tone == ui::SemanticTone::Info    ? t.status_info
                                                                  : t.text_primary);
        ImGui::TextWrapped("%s", status_line);
        ImGui::PopStyleColor();
        if (fonts.body_bold) ImGui::PopFont();

        if (hd.has_progress && hd.total > 0) {
            ImGui::Spacing();
            const float frac = std::clamp(static_cast<float>(hd.done) / static_cast<float>(hd.total), 0.0f, 1.0f);
            ui::progress_bar(frac, nullptr, 8.0f);
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Scales the game's textures to twice their size with Real-ESRGAN on your graphics card, from your own game files. The whole game takes hours and ~30 GB (Violet on an RTX 4060: ~12 h); small textures go first. It pauses while you play and goes on when this screen opens. Textures already made are used at the next start. Switch them in Settings > Video > Textures (F1 in game).",
                                 "Amplia as texturas do jogo para o dobro do tamanho com o Real-ESRGAN na sua placa de vídeo, a partir dos seus arquivos do jogo. O jogo inteiro leva horas e ~30 GB (Violet numa RTX 4060: ~12 h); as texturas pequenas vêm primeiro. Pausa enquanto você joga e continua quando esta tela abre. As texturas já feitas valem no próximo início. Troque em Configurações > Vídeo > Texturas (F1 no jogo)."));
        ImGui::PopStyleColor();

        ui::divider(ui_design::SP_3);

        const bool busy = st.build.busy || st.maintenance_busy;
        if (!hd.running) {
            const char *btn_lbl = (hd.has_progress && (hd.done < hd.total || hd.alpha_old))
                                      ? UI_TR("Continue", "Continuar")
                                      : UI_TR("Create HD textures", "Criar texturas HD");
            const bool can_start = hd.have_tool && hd.have_game && !busy && !hd.ready && hd.usable;
            if (ui::button("##tools_hd_start", btn_lbl, ui::ButtonVariant::Primary, can_start, ui_design::Icon::Play)) {
                ImGui::OpenPopup("##tools_confirm_hdmake");
            }
        } else {
            if (ui::button("##tools_hd_pause", UI_TR("Pause", "Pausar"), ui::ButtonVariant::Secondary)) {
                if (cb.pause_hd_textures) cb.pause_hd_textures();
                force_hd_probe = true;
            }
        }
        ImGui::SameLine(0.0f, ui_design::SP_2);
        if (ui::button("##tools_hd_del", UI_TR("Delete HD textures", "Apagar texturas HD"),
                       ui::ButtonVariant::Danger, (hd.has_progress || hd.dir_exists) && !busy, ui_design::Icon::Trash)) {
            ImGui::OpenPopup("##tools_confirm_hddel");
        }

        // Disk-space checked Create / Continue confirmation modal
        double need = (hd.left_bytes >= 0.0 ? hd.left_bytes : 30e9) + 5e9;
        double have = -1.0;
        std::error_code ec;
        std::filesystem::space_info sp = std::filesystem::space(std::filesystem::current_path(ec), ec);
        if (!ec) have = static_cast<double>(sp.available);
        const bool room = (have < 0.0 || have >= need);

        char qbuf[700];
        std::string now_str = have >= 0.0
                                  ? (std::string(UI_TR(" (now: ", " (agora: ")) +
                                     std::to_string(static_cast<long>(have / 1e9)) + " GB)")
                                  : std::string();
        std::snprintf(qbuf, sizeof qbuf,
                      UI_TR("This takes hours: Violet took ~12 h on an RTX 4060 (slower cards take longer). It needs about %.0f GB free on this drive%s. Small textures are made first; you can pause at any time.",
                            "Isto leva horas: o Violet levou ~12 h numa RTX 4060 (placas mais lentas levam mais). Precisa de cerca de %.0f GB livres neste disco%s. As texturas pequenas vêm primeiro; dá para pausar a qualquer momento."),
                      need / 1e9, now_str.c_str());

        ui::ConfirmResult mk_res = ui::confirm_modal(
            "##tools_confirm_hdmake",
            UI_TR("Start HD texture upscaling?", "Iniciar ampliação de texturas HD?"),
            qbuf,
            room ? UI_TR("Start", "Começar") : UI_TR("Not enough disk space", "Espaço insuficiente"),
            UI_TR("Cancel", "Cancelar"), !room,
            room ? UI_TR("It also turns on HD textures (Settings > Textures, F1 in game).",
                         "Também liga as texturas HD (Configurações > Texturas, F1 no jogo).")
                 : UI_TR("Free up disk space on this drive before starting.",
                         "Libere espaço em disco neste drive antes de começar."),
            room);
        if (mk_res == ui::ConfirmResult::Confirmed && room) {
            if (cb.start_hd_textures) cb.start_hd_textures();
            force_hd_probe = true;
        }

        ui::ConfirmResult del_res = ui::confirm_modal(
            "##tools_confirm_hddel",
            UI_TR("Delete HD textures?", "Apagar texturas HD?"),
            UI_TR("Delete the HD textures? Making them again takes hours.",
                  "Apagar as texturas HD? Fazê-las de novo leva horas."),
            UI_TR("Delete", "Apagar"), UI_TR("Cancel", "Cancelar"), true);
        if (del_res == ui::ConfirmResult::Confirmed) {
            if (cb.delete_hd_textures) cb.delete_hd_textures();
            force_hd_probe = true;
        }
    }
    ui::card_end();
}

// ========================================================================= 5. Nuzlocke
void render_nuzlocke_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts,
                            const ToolsViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();

    static GameSlot last_global = GameSlot::Violet;
    static GameSlot nuz_slot = GameSlot::Violet;
    static bool inited = false;
    static NuzlockeSummary cached_nuz{};
    static GameSlot cached_nuz_slot = GameSlot::Violet;
    static auto last_nuz_probe = std::chrono::steady_clock::time_point{};
    static int last_nuz_frame = -100;
    bool force_nuz_probe = false;
    if (!inited || last_global != st.active_game) {
        nuz_slot = st.active_game;
        last_global = st.active_game;
        inited = true;
        force_nuz_probe = true;
    }

    const auto now_tp = std::chrono::steady_clock::now();
    const int cur_frame = ImGui::GetFrameCount();
    if (force_nuz_probe || cached_nuz_slot != nuz_slot || cur_frame - last_nuz_frame > 2 ||
        (now_tp - last_nuz_probe) >= std::chrono::milliseconds(500)) {
        cached_nuz = cb.probe_nuzlocke ? cb.probe_nuzlocke(nuz_slot) : NuzlockeSummary{};
        cached_nuz_slot = nuz_slot;
        last_nuz_probe = now_tp;
    }
    last_nuz_frame = cur_frame;
    const NuzlockeSummary &nuz = cached_nuz;

    // Run status card (strictly read-only on nuzlocke.txt)
    if (ui::card_begin("##tools_nuz_card", ImVec2(0.0f, 0.0f),
                       ui_design::game_accent(nuz_slot == GameSlot::Scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Nuzlocke Run Inspector", "Inspetor de Nuzlocke"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine();
        const float sw_w = 240.0f;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > sw_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - sw_w));
        ImGui::BeginChild("##nuz_slot_box", ImVec2(sw_w, 34.0f), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        ui::game_switcher("##nuz_slot_sw", &nuz_slot, true, true);
        ImGui::EndChild();

        ui::divider(ui_design::SP_3);

        // Status badge + read-only note
        const char *st_lbl = UI_TR("No run recorded", "Nenhuma run registrada");
        ui::SemanticTone st_tone = ui::SemanticTone::Neutral;
        if (nuz.state == NuzlockeState::Active) {
            st_lbl = UI_TR("Active run", "Run ativa");
            st_tone = ui::SemanticTone::Success;
        } else if (nuz.state == NuzlockeState::GameOver) {
            st_lbl = UI_TR("Game Over", "Fim de jogo");
            st_tone = ui::SemanticTone::Danger;
        } else if (nuz.state == NuzlockeState::GivenUp) {
            st_lbl = UI_TR("Ended by player", "Encerrada pelo jogador");
            st_tone = ui::SemanticTone::Warning;
        }

        ui::badge(st_lbl, st_tone);
        if (nuz.checksum_present) {
            ImGui::SameLine(0.0f, ui_design::SP_2);
            ui::badge(nuz.checksum_valid ? UI_TR("Integrity OK", "Integridade OK")
                                         : UI_TR("Modified outside game", "Modificado fora do jogo"),
                      nuz.checksum_valid ? ui::SemanticTone::Info : ui::SemanticTone::Warning);
        }

        ImGui::Spacing();
        if (nuz.state == NuzlockeState::None) {
            ui::empty_state("##tools_nuz_empty", ui_design::Icon::Tools,
                            UI_TR("No Nuzlocke run found for this game", "Nenhuma run de Nuzlocke encontrada"),
                            UI_TR("Start or configure a Nuzlocke run from the in-game F1 menu. This view is strictly read-only and never modifies your run file.",
                                  "Inicie ou configure uma run de Nuzlocke no menu F1 dentro do jogo. Esta tela é somente leitura e nunca altera seu arquivo de run."));
        } else {
            char b_areas[32], b_fam[32], b_dead[32];
            std::snprintf(b_areas, sizeof b_areas, "%zu", nuz.areas.size());
            std::snprintf(b_fam, sizeof b_fam, "%zu", nuz.families.size());
            std::snprintf(b_dead, sizeof b_dead, "%zu", nuz.dead.size());

            ui::kv_row(UI_TR("Areas used", "Áreas usadas"), b_areas);
            ui::kv_row(UI_TR("Evolution families caught", "Famílias capturadas"), b_fam);
            ui::kv_row(UI_TR("Fallen Pokémon", "Pokémon caídos"), b_dead,
                       nuz.dead.empty() ? std::optional<ImVec4>(t.status_success) : std::optional<ImVec4>(t.status_danger),
                       false);

            if (!nuz.dead.empty()) {
                ui::divider(ui_design::SP_3);
                if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                ImGui::TextColored(t.text_primary, "%s", UI_TR("Graveyard", "Cemitério"));
                if (fonts.body_bold) ImGui::PopFont();
                ImGui::Spacing();
                for (const auto &d : nuz.dead) {
                    char line[128];
                    std::snprintf(line, sizeof line, "• %s (%s %d)", d.name.c_str(), UI_TR("Lv.", "Nv."), d.level);
                    ImGui::TextColored(t.text_secondary, "%s", line);
                }
            }

            if (!nuz.recent_events.empty()) {
                ui::divider(ui_design::SP_3);
                if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                ImGui::TextColored(t.text_primary, "%s", UI_TR("Recent Run Log", "Registro recente da run"));
                if (fonts.body_bold) ImGui::PopFont();
                ImGui::Spacing();
                ImGui::BeginChild("##nuz_ev_scroll", ImVec2(0.0f, 160.0f), false, ImGuiWindowFlags_NoBackground);
                const size_t start = nuz.recent_events.size() > 25 ? nuz.recent_events.size() - 25 : 0;
                for (size_t i = start; i < nuz.recent_events.size(); i++) {
                    const auto &ev = nuz.recent_events[i];
                    const std::string ts = format_nuzlocke_time(ev.time_str);
                    const std::string &msg = !ev.text.empty() ? ev.text : ev.kind;
                    ImGui::TextColored(t.text_muted, "[%s] %s", ts.c_str(), msg.c_str());
                }
                ImGui::EndChild();
            }
        }

        ui::divider(ui_design::SP_3);

        // Nuzlocke watermark preference (saved in larecomp.ini)
        bool wm = cb.get_nuzlocke_watermark ? cb.get_nuzlocke_watermark() : false;
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Show Nuzlocke watermark in-game", "Mostrar marca d'água Nuzlocke no jogo"));
        ImGui::SameLine();
        const float rem2 = ImGui::GetContentRegionAvail().x;
        if (rem2 > 44.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem2 - 44.0f));
        if (ui::toggle_switch("##nuz_wm_tog", &wm, true)) {
            if (cb.set_nuzlocke_watermark) cb.set_nuzlocke_watermark(wm);
        }
    }
    ui::card_end();
}

}  // namespace

void render_tools_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const ToolsViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);

    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Tools", "Ferramentas"));
    if (fonts.h1) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    const char *subtabs[5] = {
        UI_TR("Mods", "Mods"),
        UI_TR("Cheats", "Cheats"),
        UI_TR("Battle Tower", "Torre de Batalha"),
        UI_TR("HD Textures", "Texturas HD"),
        UI_TR("Nuzlocke", "Nuzlocke"),
    };
    int cur_tab = static_cast<int>(st.tools_tab);
    if (cur_tab < 0 || cur_tab > 4) cur_tab = 0;
    if (ui::subtab_bar("##tools_native_subtabs", subtabs, 5, &cur_tab, is_scarlet)) {
        ctrl.set_tools_subtab(static_cast<ToolsSubTab>(cur_tab));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    switch (st.tools_tab) {
        case ToolsSubTab::Mods:
            render_mods_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::Cheats:
            render_cheats_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::BattleTower:
            render_battle_tower_subtab(fonts);
            break;
        case ToolsSubTab::HdTextures:
            render_hd_textures_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::Nuzlocke:
            render_nuzlocke_subtab(ctrl, fonts, cb);
            break;
    }
}

}  // namespace launcher::views
