#include "games_view.h"
#include "dlc_panel.h"
#include "install_folder.h"

#include "saves_view.h"
#include "shared_assets_view.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/game_switcher.h"
#include "../components/primitives.h"
#include "../components/progress.h"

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

std::string format_bytes_gb(uint64_t bytes) {
    char buf[48];
    if (bytes >= (1ull << 30)) {
        std::snprintf(buf, sizeof buf, "%.2f GB", static_cast<double>(bytes) / 1e9);
    } else if (bytes >= (1ull << 20)) {
        std::snprintf(buf, sizeof buf, "%.1f MB", static_cast<double>(bytes) / 1e6);
    } else if (bytes > 0) {
        std::snprintf(buf, sizeof buf, "%.1f KB", static_cast<double>(bytes) / 1e3);
    } else {
        return "0 B";
    }
    return buf;
}

void draw_header_wash(ImDrawList *dl, ImVec2 wp, ImVec2 ws, const ImVec4 &accent, bool strong) {
    const float inset = 1.5f;
    const float wash_h = std::min(ws.y - inset * 2.0f, strong ? ui_design::sc(92.0f) : ui_design::sc(64.0f));
    if (wash_h <= ui_design::sc(4.0f)) return;
    const ImVec2 a(wp.x + inset, wp.y + inset);
    const ImVec2 b(wp.x + ws.x - inset, wp.y + inset + wash_h);
    const ImU32 top_col = ui_design::to_u32(ui_design::with_alpha(accent, strong ? 0.14f : 0.06f));
    const ImU32 bot_col = ui_design::to_u32(ui_design::with_alpha(accent, 0.0f));
    dl->PushClipRect(a, b, true);
    dl->AddRectFilledMultiColor(a, b, top_col, top_col, bot_col, bot_col);
    if (strong) {
        dl->AddLine(ImVec2(wp.x + ui_design::sc(ui_design::RAD_LG), wp.y + 1.0f),
                    ImVec2(wp.x + ws.x - ui_design::sc(ui_design::RAD_LG), wp.y + 1.0f),
                    ui_design::to_u32(ui_design::with_alpha(accent, 0.50f)), 1.0f);
    }
    dl->PopClipRect();
}

void render_game_card(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      GameSlot slot, float card_w, const GamesViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const ui::GameCta cta(is_scarlet);
    const auto &game = st.games[idx];
    const auto &sz = st.game_sizes[idx];
    const bool is_active = (st.active_game == slot);
    const bool this_busy = st.build.busy && st.build.target_slot == slot;
    const bool any_busy = st.build.busy || st.maintenance_busy || st.plugin_preparing || st.save_op_busy;
    const ImVec4 gacc = ui_design::game_accent(is_scarlet);

    char card_id[32];
    std::snprintf(card_id, sizeof card_id, "##game_card_%s", slot_key(slot));

    if (ui::card_begin(card_id, ImVec2(card_w, 0.0f), gacc, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        draw_header_wash(dl, wp, ws, gacc, is_active);

        // Uppercase slot kicker + right-aligned Status pill
        std::string status_lbl;
        ui::SemanticTone status_tone = ui::SemanticTone::Neutral;
        std::optional<ui_design::Icon> status_icon = std::nullopt;
        if (this_busy) {
            char pbuf[48];
            int pct = static_cast<int>(std::clamp(st.build.progress, 0.0f, 1.0f) * 100.0f + 0.5f);
            std::snprintf(pbuf, sizeof pbuf, "%s %d%%", UI_TR("Compiling", "Compilando"), pct);
            status_lbl = pbuf;
            status_tone = ui::SemanticTone::Info;
        } else if (game.readiness == GameReadiness::Ready) {
            status_lbl = UI_TR("Ready", "Pronto");
            status_tone = ui::SemanticTone::Success;
            status_icon = ui_design::Icon::Check;
        } else if (game.readiness == GameReadiness::NeedsRebuild) {
            status_lbl = UI_TR("Rebuild needed", "Recompilar");
            status_tone = ui::SemanticTone::Warning;
            status_icon = ui_design::Icon::Warning;
        } else if (game.readiness == GameReadiness::ResumableBuild) {
            status_lbl = UI_TR("Resumable", "Retomável");
            status_tone = ui::SemanticTone::Warning;
            status_icon = ui_design::Icon::Warning;
        } else if (game.readiness == GameReadiness::ForeignFiles) {
            status_lbl = UI_TR("Incompatible", "Incompatível");
            status_tone = ui::SemanticTone::Danger;
            status_icon = ui_design::Icon::Error;
        } else {
            status_lbl = UI_TR("Not set up", "Não configurado");
            status_tone = ui::SemanticTone::Neutral;
        }

        if (fonts.kicker) ImGui::PushFont(fonts.kicker);
        ImGui::TextColored(is_active ? gacc : t.text_muted, "%s",
                           is_active ? UI_TR("ACTIVE GAME", "JOGO ATIVO")
                                     : UI_TR("GAME SLOT", "SLOT DE JOGO"));
        if (fonts.kicker) ImGui::PopFont();

        ImGui::SameLine();
        const float badge_est = ImGui::CalcTextSize(status_lbl.c_str()).x + (status_icon ? ui_design::sc(36.0f) : ui_design::sc(20.0f));
        const float avail_hdr = ImGui::GetContentRegionAvail().x;
        if (avail_hdr > badge_est) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail_hdr - badge_est));
        ui::badge(status_lbl.c_str(), status_tone, status_icon);

        // Game title + Active pill (keep identical row height on active & inactive cards)
        const float title_y = ImGui::GetCursorPosY();
        if (fonts.h1) ImGui::PushFont(fonts.h1);
        else if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
        const float after_title_y = ImGui::GetCursorPosY();
        if (fonts.h1 || fonts.h2) ImGui::PopFont();

        if (is_active) {
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            ImGui::SetCursorPosY(title_y + ui_design::sc(2.0f));
            ui::badge(UI_TR("Active", "Ativo"),
                      is_scarlet ? ui::SemanticTone::Scarlet : ui::SemanticTone::Violet);
        }
        ImGui::SetCursorPosY(after_title_y);

        ui::divider(ui_design::SP_3);

        if (this_busy) {
            // Recessed compilation progress well
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));
            char well_id[48];
            std::snprintf(well_id, sizeof well_id, "##gc_prog_well_%s", slot_key(slot));
            if (ImGui::BeginChild(well_id, ImVec2(0.0f, 0.0f),
                                  ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                char pct_txt[48];
                int pct = static_cast<int>(std::clamp(st.build.progress, 0.0f, 1.0f) * 100.0f + 0.5f);
                std::snprintf(pct_txt, sizeof pct_txt, "%d%%", pct);
                ui::progress_bar(st.build.progress, pct_txt, 8.0f);

                ImGui::Spacing();
                const char *step_lbl =
                    st.build.step == BuildStep::PreparingPrompts
                        ? UI_TR("Preparing controller button icons...", "Preparando os ícones dos botões...")
                    : st.build.step == BuildStep::CompilingCode
                        ? UI_TR("Compiling native game code...", "Compilando o código nativo do jogo...")
                        : UI_TR("Reading and verifying game files...", "Lendo e verificando os arquivos do jogo...");
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                ImGui::TextColored(t.text_secondary, "%s", step_lbl);
                if (fonts.caption) ImGui::PopFont();

                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                auto step_state = [&](BuildStep target) -> ui::StepState {
                    if (static_cast<int>(st.build.step) > static_cast<int>(target)) return ui::StepState::Done;
                    if (st.build.step == target) return ui::StepState::Active;
                    return ui::StepState::Pending;
                };
                const ui::ChecklistStep steps[3] = {
                    {UI_TR("Read & verify game files", "Ler e verificar arquivos do jogo"),
                     step_state(BuildStep::ReadingFiles)},
                    {UI_TR("Compile native game code", "Compilar código nativo do jogo"),
                     step_state(BuildStep::CompilingCode)},
                    {UI_TR("Prepare controller button prompts", "Preparar ícones dos botões"),
                     step_state(BuildStep::PreparingPrompts)},
                };
                ui::step_checklist(steps, 3);
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);

            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
            if (ui::button("##gc_cancel",
                           st.build.cancel_requested ? UI_TR("Cancelling...", "Cancelando...")
                                                     : UI_TR("Cancel Build", "Cancelar compilação"),
                           ui::ButtonVariant::Secondary, !st.build.cancel_requested,
                           ui_design::Icon::Close, 0.0f, ui_design::sc(36.0f))) {
                ctrl.request_cancel_build();
            }
            ImGui::Spacing();
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
            ImGui::TextWrapped("%s",
                               UI_TR("Completed objects are kept so you can resume anytime.",
                                     "Os objetos prontos são mantidos para retomar depois."));
            ImGui::PopStyleColor();
            if (fonts.caption) ImGui::PopFont();
        } else {
            // Recessed metadata well (layered dark-graphite surface depth)
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
            char meta_id[48];
            std::snprintf(meta_id, sizeof meta_id, "##gc_meta_%s", slot_key(slot));
            if (ImGui::BeginChild(meta_id, ImVec2(0.0f, 0.0f),
                                  ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                ui::kv_row(UI_TR("Version", "Versão"),
                           !game.version.empty() ? game.version.c_str() : "—");

                char dlc_buf[64];
                if (game.dlc_count > 0) {
                    std::snprintf(dlc_buf, sizeof dlc_buf,
                                  game.dlc_count == 1 ? UI_TR("1 package installed", "1 pacote instalado")
                                                      : UI_TR("%d packages installed", "%d pacotes instalados"),
                                  game.dlc_count);
                } else if (game.has_dlc) {
                    std::snprintf(dlc_buf, sizeof dlc_buf, "%s", UI_TR("Installed", "Instalada"));
                } else {
                    std::snprintf(dlc_buf, sizeof dlc_buf, "%s", UI_TR("None", "Nenhuma"));
                }
                ui::kv_row("DLC", dlc_buf,
                           game.has_dlc ? std::optional<ImVec4>(gacc) : std::nullopt);

                const float row_height = ImGui::GetTextLineHeight() + ui_design::sc(10.0f);
                const float icon_width = std::max(ui_design::sc(30.0f), row_height);
                const float gap = ui_design::sc(ui_design::SP_2);
                const bool installed = game.readiness != GameReadiness::NotInstalled;
                const char *folder_label = UI_TR("Folder", "Pasta");
                const char *folder_path = game.install_dir.empty() ? "—" : game.install_dir.c_str();
                if (!installed) {
                    ui::kv_row(folder_label, folder_path);
                } else {
                    const bool can_move = ctrl.has_game_files(slot);
                    const float trailing_width = (can_move ? 2 : 1) * (icon_width + gap) + 1.0f;
                    const bool fits = ImGui::GetContentRegionAvail().x >=
                        trailing_width + ImGui::CalcTextSize(folder_label).x + ui_design::sc(60.0f);
                    ui::kv_row(folder_label, folder_path, std::nullopt, fits, fits ? trailing_width : 0.0f);
                    if (fits) ImGui::SameLine(0.0f, gap);

                    if (ui::button("##gc_open_dir", "", ui::ButtonVariant::Secondary, !game.install_dir.empty(),
                                   ui_design::Icon::Folder, icon_width, row_height)) {
                        ctrl.request_open_game_folder(slot);
                    }
                    ImGui::SetItemTooltip("%s", UI_TR("Open Folder", "Abrir pasta"));
                    if (can_move) {
                        ui::same_row(icon_width, gap);
                        if (ui::button("##copy_install", "", ui::ButtonVariant::Secondary, !any_busy,
                                       ui_design::Icon::Copy, icon_width, row_height)) {
                            ctrl.request_choose_game_folder(slot, true);
                        }
                        if (ImGui::BeginItemTooltip()) {
                            ImGui::TextUnformatted(UI_TR("Move Cache", "Mover cache"));
                            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_design::sc(300.0f));
                            ImGui::TextUnformatted(UI_TR("Copies the extracted game files, DLC, and compiled code to a new folder. The original copy stays in place.",
                                                        "Copia os arquivos extraídos, os DLCs e o código compilado para outra pasta. A cópia original permanece no local."));
                            ImGui::PopTextWrapPos();
                            ImGui::EndTooltip();
                        }
                    }
                }

                std::string size_str = "—";
                if (game.readiness != GameReadiness::NotInstalled) {
                    if (sz.state == FileSizeCache::State::Ready) {
                        size_str = format_bytes_gb(sz.bytes);
                    } else if (sz.state == FileSizeCache::State::Pending) {
                        size_str = UI_TR("Calculating...", "Calculando...");
                    }
                }
                ui::kv_row(UI_TR("Size", "Tamanho"), size_str.c_str());
                ui::kv_row(UI_TR("Cache", "Cache"),
                           game.build_cache_present ? UI_TR("cache/objects (shared)", "cache/objects (compartilhado)")
                                                    : UI_TR("Not built yet", "Ainda não compilado"),
                           game.build_cache_present ? std::optional<ImVec4>(t.status_success) : std::nullopt,
                           false, installed ? icon_width + gap : 0.0f);
                if (installed) {
                    ImGui::SameLine(0.0f, gap);
                    if (ui::button("##gc_clear_cache", "", ui::ButtonVariant::Danger,
                                   !any_busy && game.build_cache_present && game.readiness != GameReadiness::ForeignFiles,
                                   ui_design::Icon::Trash, icon_width, row_height)) {
                        ctrl.open_confirm_clear_cache(slot);
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", UI_TR("Clear Cache", "Limpar cache"));
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);

            // Inline error details if this slot failed setup/compile or holds foreign files
            if (game.readiness == GameReadiness::ForeignFiles) {
                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                ui::banner("##gc_foreign", ui::SemanticTone::Danger,
                           UI_TR("Foreign game files refused", "Arquivos de outro jogo recusados"),
                           !game.foreign_description.empty()
                               ? game.foreign_description.c_str()
                               : UI_TR("This folder belongs to another game and was not touched.",
                                       "Esta pasta pertence a outro jogo e não foi alterada."));
            } else if (st.build.failed && st.build.target_slot == slot) {
                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                ui::banner("##gc_err", ui::SemanticTone::Danger,
                           UI_TR("Setup failed", "Falha na preparação"),
                           !st.build.failure_detail.empty()
                               ? st.build.failure_detail.c_str()
                               : UI_TR("Verify your 4.0.0 dump and prod.keys, then try again.",
                                       "Verifique seu dump 4.0.0 e prod.keys e tente novamente."));
            }

            ui::divider(ui_design::SP_3);

            const float btn_h = ui_design::sc(36.0f);
            const float action_gap = ui_design::sc(ui_design::SP_2);
            const char *files_label = UI_TR("Game Files", "Arquivos do jogo");
            const char *recompile_label = UI_TR("Recompile", "Recompilar");
            const float compact_padding = ui_design::sc(16.0f);
            const float files_width = ui::button_width(files_label, true) - compact_padding;
            const float recompile_width = ui::button_width(recompile_label, true) - compact_padding;
            // Keep the two installation actions together when they can fit on their own row.

            if (game.readiness == GameReadiness::Ready) {
                const char *play_label = UI_TR("Play", "Jogar");
                const float play_width = ui::button_width(play_label, true, ui::ButtonVariant::HeroPlay);
                const bool play_clicked = ui::button("##gc_play", play_label,
                                                     is_active ? ui::ButtonVariant::HeroPlay : ui::ButtonVariant::Primary,
                                                     ctrl.can_play(slot), ui_design::Icon::Play, play_width, btn_h);
                if (ui::play_animation(play_clicked, slot)) {
                    if (ctrl.switch_active_game(slot) && !ctrl.state().restart_requested && cb.on_play_slot) {
                        cb.on_play_slot(slot);
                    }
                }
                ui::same_row(recompile_width + action_gap + files_width, action_gap);
                if (ui::button("##gc_recompile", recompile_label, ui::ButtonVariant::Secondary,
                               !any_busy, ui_design::Icon::Refresh, recompile_width, btn_h)) {
                    ctrl.request_recompile(slot);
                }
            } else if (game.readiness == GameReadiness::NeedsRebuild ||
                       game.readiness == GameReadiness::ResumableBuild) {
                const char *cta = (game.readiness == GameReadiness::ResumableBuild)
                                      ? UI_TR("Resume build", "Retomar compilação")
                                      : UI_TR("Compile now", "Compilar agora");
                if (ui::button("##gc_compile", cta,
                               is_active ? ui::ButtonVariant::HeroPlay : ui::ButtonVariant::Primary,
                               !any_busy, ui_design::Icon::Play, 0.0f, btn_h)) {
                    ctrl.request_compile_only(slot);
                }
            } else {
                install_folder(ctrl, game, any_busy);
                if (!st.setup_source_dir.empty() && is_active) {
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::TextColored(t.status_info, "%s", st.setup_source_dir.c_str());
                    if (fonts.caption) ImGui::PopFont();
                    ImGui::Spacing();
                }
                if (ui::button("##gc_choose", UI_TR("Choose source", "Escolher origem"),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Folder, 0.0f, btn_h)) {
                    if (ctrl.switch_active_game(slot) && !ctrl.state().restart_requested) {
                        ctrl.request_choose_folder();
                    }
                }
                ui::same_row(ui::button_width(UI_TR("Set up the game", "Preparar o jogo"), true), ui_design::sc(ui_design::SP_2));
                if (ui::button("##gc_setup", UI_TR("Set up the game", "Preparar o jogo"),
                               ui::ButtonVariant::Primary,
                               !any_busy && is_active && !game.unavailable && !st.setup_source_dir.empty(),
                               ui_design::Icon::Play, 0.0f, btn_h)) {
                    ctrl.request_setup(slot);
                }
            }

            if (ctrl.has_game_files(slot)) {
                ui::same_row(files_width, action_gap);
                if (ui::button("##gc_change_dir", files_label, ui::ButtonVariant::Secondary, !any_busy,
                               ui_design::Icon::Folder, files_width, btn_h)) {
                    ctrl.request_choose_game_folder(slot);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", UI_TR("Select the folder containing the original extracted game files.",
                                                 "Selecione a pasta com os arquivos originais extraídos do jogo."));
                }
                install_folder(ctrl, game, any_busy, false);
            }
        }
    }
    ui::card_end();
}

}  // namespace

void render_games_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const GamesViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);

    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Games", "Jogos"));
    if (fonts.h1) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    const char *subtabs[3] = {
        UI_TR("Installations", "Instalações"),
        UI_TR("Saves & Backups", "Saves e Backups"),
        UI_TR("Shared Assets", "Recursos compartilhados"),
    };
    const ui_design::Icon subtab_icons[3] = {
        ui_design::Icon::Games,
        ui_design::Icon::Restore,
        ui_design::Icon::Layers,
    };
    int cur_tab = static_cast<int>(st.games_tab);
    if (ui::subtab_bar("##games_subtabs", subtabs, 3, &cur_tab, is_scarlet, subtab_icons)) {
        ctrl.set_games_subtab(static_cast<GamesSubTab>(cur_tab));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    if (st.games_tab == GamesSubTab::Saves) {
        render_saves_view(ctrl, fonts, cb.lookup_party_icon);
        return;
    }
    if (st.games_tab == GamesSubTab::SharedAssets) {
        render_shared_assets_view(ctrl, fonts);
        return;
    }

    // ---- Installations Sub-tab
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool side_by_side = avail_w >= ui_design::sc(860.0f);
    const float card_w = side_by_side ? std::floor((avail_w - ui_design::sc(ui_design::SP_4)) * 0.5f) : avail_w;

    render_game_card(ctrl, fonts, GameSlot::Violet, card_w, cb);
    if (side_by_side) {
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_4));
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
    }
    render_game_card(ctrl, fonts, GameSlot::Scarlet, card_w, cb);

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // The DLC, once for both games
    if (dlc_panel_visible(ctrl, st.active_game, DlcPanelPlace::GamesPage)) {
        if (ui::card_begin("##games_dlc_strip", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            render_dlc_panel(ctrl, fonts, st.active_game, DlcPanelPlace::GamesPage);
        }
        ui::card_end();
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
    }

    // Shared Compilation Cache footer strip
    if (ui::card_begin("##shared_cache_strip", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        const float strip_w = ImGui::GetContentRegionAvail().x;
        const char *open_lbl = UI_TR("Open Data Folder", "Abrir pasta de dados");
        const float btn_w = ImGui::CalcTextSize(open_lbl).x + ui_design::sc(52.0f);
        const char *cache_title = UI_TR("Shared Compilation Cache", "Cache de compilação compartilhado");
        const char *cache_sub = UI_TR("· cache/objects · Reused automatically across Violet and Scarlet",
                                      "· cache/objects · Reutilizado automaticamente entre Violet e Scarlet");

        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float med = ui_design::sc(32.0f);
        dl->AddRectFilled(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_MD));
        dl->AddRect(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.border_subtle), ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
        ui_design::draw_icon(dl, ui_design::Icon::Layers,
                             ImVec2(p.x + med * 0.5f, p.y + med * 0.5f), ui_design::sc(16.0f),
                             ui_design::to_u32(t.cta_primary));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + med + ui_design::sc(ui_design::SP_3));
        ImGui::AlignTextToFramePadding();
        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
        ImGui::TextColored(t.text_primary, "%s", cache_title);
        const float title_w = ImGui::GetItemRectSize().x;
        if (fonts.body_bold) ImGui::PopFont();

        if (fonts.caption) ImGui::PushFont(fonts.caption);
        const float sub_w = ImGui::CalcTextSize(cache_sub).x;
        if (fonts.caption) ImGui::PopFont();

        const bool inline_all = (strip_w >= med + ui_design::sc(ui_design::SP_3) + title_w + ui_design::sc(ui_design::SP_2) + sub_w + ui_design::sc(ui_design::SP_4) + btn_w);
        if (inline_all) {
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.text_muted, "%s", cache_sub);
            if (fonts.caption) ImGui::PopFont();
            ui::align_right(btn_w);
            if (ui::button("##open_data_root", open_lbl, ui::ButtonVariant::Secondary, true,
                           ui_design::Icon::Folder, 0.0f, ui_design::sc(34.0f))) {
                ctrl.request_open_data_folder();
            }
        } else {
            ui::align_right(btn_w);
            if (ui::button("##open_data_root", open_lbl, ui::ButtonVariant::Secondary, true,
                           ui_design::Icon::Folder, 0.0f, ui_design::sc(34.0f))) {
                ctrl.request_open_data_folder();
            }
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
            ImGui::TextWrapped("%s", cache_sub);
            ImGui::PopStyleColor();
            if (fonts.caption) ImGui::PopFont();
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
    if (fonts.caption) ImGui::PushFont(fonts.caption);
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
    ImGui::TextWrapped("%s",
                       UI_TR("Game installations are managed independently of Gameplay Profiles (Vanilla / Complete Edition / Custom).",
                             "As instalações dos jogos são gerenciadas de forma independente dos Perfis de Jogo (Vanilla / Edição Completa / Personalizado)."));
    ImGui::PopStyleColor();
    if (fonts.caption) ImGui::PopFont();
}

}  // namespace launcher::views
