#include "games_view.h"

#include "saves_view.h"
#include "shared_assets_view.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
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

void render_game_card(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      GameSlot slot, float card_w, const GamesViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const auto &game = st.games[idx];
    const auto &sz = st.game_sizes[idx];
    const bool is_active = (st.active_game == slot);
    const bool this_busy = st.build.busy && st.build.target_slot == slot;
    const bool any_busy = st.build.busy || st.maintenance_busy || st.plugin_preparing;

    char card_id[32];
    std::snprintf(card_id, sizeof card_id, "##game_card_%s", slot_key(slot));

    if (ui::card_begin(card_id, ImVec2(card_w, 0.0f), ui_design::game_accent(is_scarlet),
                       ImGuiWindowFlags_NoScrollbar)) {
        // Header: Game title + Active badge + Status pill
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
        if (fonts.h2) ImGui::PopFont();

        if (is_active) {
            ImGui::SameLine(0.0f, ui_design::SP_2);
            ui::badge(UI_TR("Active", "Ativo"),
                      is_scarlet ? ui::SemanticTone::Scarlet : ui::SemanticTone::Violet);
        }

        // Right-aligned status badge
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
        } else if (game.readiness == GameReadiness::ResumableBuild) {
            status_lbl = UI_TR("Resumable", "Retomável");
            status_tone = ui::SemanticTone::Warning;
        } else if (game.readiness == GameReadiness::ForeignFiles) {
            status_lbl = UI_TR("Incompatible", "Incompatível");
            status_tone = ui::SemanticTone::Danger;
        } else {
            status_lbl = UI_TR("Not set up", "Não configurado");
            status_tone = ui::SemanticTone::Neutral;
        }

        ImGui::SameLine();
        const float badge_est = ImGui::CalcTextSize(status_lbl.c_str()).x + (status_icon ? 34.0f : 18.0f);
        const float avail = ImGui::GetContentRegionAvail().x;
        if (avail > badge_est) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - badge_est));
        ui::badge(status_lbl.c_str(), status_tone, status_icon);

        ui::divider(ui_design::SP_3);

        if (this_busy) {
            // Active compilation card (Concept D right card)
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

            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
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
            ui::divider(ui_design::SP_3);

            if (ui::button("##gc_cancel",
                           st.build.cancel_requested ? UI_TR("Cancelling...", "Cancelando...")
                                                     : UI_TR("Cancel Build", "Cancelar compilação"),
                           ui::ButtonVariant::Secondary, !st.build.cancel_requested)) {
                ctrl.request_cancel_build();
            }
            ImGui::Spacing();
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextWrapped("%s",
                               UI_TR("Completed objects are kept so you can resume anytime.",
                                     "Os objetos prontos são mantidos para retomar depois."));
            if (fonts.caption) ImGui::PopFont();
        } else {
            // Installation metadata key-value rows
            ui::kv_row(UI_TR("Version", "Versão"),
                       !game.version.empty() ? game.version.c_str() : "—");

            char dlc_buf[64];
            if (game.has_dlc && game.dlc_count > 0) {
                std::snprintf(dlc_buf, sizeof dlc_buf,
                              game.dlc_count == 1 ? UI_TR("1 package installed", "1 pacote instalado")
                                                  : UI_TR("%d packages installed", "%d pacotes instalados"),
                              game.dlc_count);
            } else if (game.has_dlc) {
                std::snprintf(dlc_buf, sizeof dlc_buf, "%s", UI_TR("Installed", "Instalada"));
            } else {
                std::snprintf(dlc_buf, sizeof dlc_buf, "%s", UI_TR("None", "Nenhuma"));
            }
            ui::kv_row("DLC", dlc_buf);

            ui::kv_row(UI_TR("Folder", "Pasta"),
                       !game.install_dir.empty() ? game.install_dir.c_str() : "—");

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
                       std::nullopt, false);

            // Inline error details if this slot failed setup/compile or holds foreign files
            if (game.readiness == GameReadiness::ForeignFiles) {
                ImGui::Spacing();
                ui::banner("##gc_foreign", ui::SemanticTone::Danger,
                           UI_TR("Foreign game files refused", "Arquivos de outro jogo recusados"),
                           !game.foreign_description.empty()
                               ? game.foreign_description.c_str()
                               : UI_TR("This folder belongs to another game and was not touched.",
                                       "Esta pasta pertence a outro jogo e não foi alterada."));
            } else if (st.build.failed && st.build.target_slot == slot) {
                ImGui::Spacing();
                ui::banner("##gc_err", ui::SemanticTone::Danger,
                           UI_TR("Setup failed", "Falha na preparação"),
                           !st.build.failure_detail.empty()
                               ? st.build.failure_detail.c_str()
                               : UI_TR("Verify your 4.0.0 dump and prod.keys, then try again.",
                                       "Verifique seu dump 4.0.0 e prod.keys e tente novamente."));
            }

            ui::divider(ui_design::SP_3);

            // Action row 1
            if (game.readiness == GameReadiness::Ready) {
                if (ui::button("##gc_play", UI_TR("Play", "Jogar"), ui::ButtonVariant::Primary,
                               ctrl.can_play(slot), ui_design::Icon::Play)) {
                    if (ctrl.switch_active_game(slot) && !ctrl.state().restart_requested && cb.on_play_slot) {
                        cb.on_play_slot(slot);
                    }
                }
                ImGui::SameLine(0.0f, ui_design::SP_2);
                if (ui::button("##gc_recompile", UI_TR("Recompile", "Recompilar"),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Refresh)) {
                    ctrl.request_recompile(slot);
                }
                if (!is_active) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                    if (ui::button("##gc_activate", UI_TR("Set Active", "Definir ativo"),
                                   ui::ButtonVariant::Ghost, !any_busy)) {
                        ctrl.switch_active_game(slot);
                    }
                }
            } else if (game.readiness == GameReadiness::NeedsRebuild ||
                       game.readiness == GameReadiness::ResumableBuild) {
                const char *cta = (game.readiness == GameReadiness::ResumableBuild)
                                      ? UI_TR("Resume build", "Retomar compilação")
                                      : UI_TR("Compile now", "Compilar agora");
                if (ui::button("##gc_compile", cta, ui::ButtonVariant::Primary, !any_busy, ui_design::Icon::Play)) {
                    ctrl.request_compile_only(slot);
                }
                if (!is_active) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                    if (ui::button("##gc_activate_r", UI_TR("Set Active", "Definir ativo"),
                                   ui::ButtonVariant::Secondary, !any_busy)) {
                        ctrl.switch_active_game(slot);
                    }
                }
            } else {
                if (!st.setup_source_dir.empty() && is_active) {
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::TextColored(t.status_info, "%s", st.setup_source_dir.c_str());
                    if (fonts.caption) ImGui::PopFont();
                    ImGui::Spacing();
                }
                if (ui::button("##gc_choose", UI_TR("Choose...", "Escolher..."),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Folder)) {
                    if (ctrl.switch_active_game(slot) && !ctrl.state().restart_requested) {
                        ctrl.request_choose_folder();
                    }
                }
                ImGui::SameLine(0.0f, ui_design::SP_2);
                if (ui::button("##gc_setup", UI_TR("Set up the game", "Preparar o jogo"),
                               ui::ButtonVariant::Primary,
                               !any_busy && is_active && !st.setup_source_dir.empty(),
                               ui_design::Icon::Play)) {
                    ctrl.request_setup(slot);
                }
            }

            // Action row 2: maintenance & destructive controls
            if (game.readiness != GameReadiness::NotInstalled) {
                ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
                if (ui::button("##gc_clear_cache", UI_TR("Clear Cache", "Limpar cache"),
                               ui::ButtonVariant::Secondary, !any_busy && game.build_cache_present)) {
                    ctrl.open_confirm_clear_cache(slot);
                }
                ImGui::SameLine(0.0f, ui_design::SP_2);
                if (ui::button("##gc_open_dir", UI_TR("Open Folder", "Abrir pasta"),
                               ui::ButtonVariant::Secondary, !game.install_dir.empty(),
                               ui_design::Icon::Folder)) {
                    ctrl.request_open_game_folder(slot);
                }

                // Right-aligned destructive Delete Files (wraps onto next line on narrow cards)
                const char *del_lbl = UI_TR("Delete Files", "Apagar arquivos");
                const float del_w = ImGui::CalcTextSize(del_lbl).x + 28.0f;
                const float rem_after = ImGui::GetContentRegionAvail().x - (ImGui::GetCursorPosX() + ImGui::GetItemRectSize().x);
                (void)rem_after;
                ImGui::SameLine(0.0f, ui_design::SP_2);
                const float rem = ImGui::GetContentRegionAvail().x;
                if (rem >= del_w) {
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - del_w));
                } else {
                    ImGui::NewLine();
                }
                if (ui::button("##gc_delete", del_lbl, ui::ButtonVariant::Danger,
                               !any_busy && game.readiness != GameReadiness::ForeignFiles)) {
                    ctrl.open_confirm_delete_files(slot);
                }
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
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    const char *subtabs[3] = {
        UI_TR("Installations", "Instalações"),
        UI_TR("Saves & Backups", "Saves e Backups"),
        UI_TR("Shared Assets", "Recursos compartilhados"),
    };
    int cur_tab = static_cast<int>(st.games_tab);
    if (ui::subtab_bar("##games_subtabs", subtabs, 3, &cur_tab, is_scarlet)) {
        ctrl.set_games_subtab(static_cast<GamesSubTab>(cur_tab));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    if (st.games_tab == GamesSubTab::Saves) {
        render_saves_view(ctrl, fonts);
        return;
    }
    if (st.games_tab == GamesSubTab::SharedAssets) {
        render_shared_assets_view(ctrl, fonts);
        return;
    }

    // ---- Installations Sub-tab (Concept D)
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool side_by_side = avail_w >= 860.0f;
    const float card_w = side_by_side ? std::floor((avail_w - ui_design::SP_4) * 0.5f) : avail_w;

    render_game_card(ctrl, fonts, GameSlot::Violet, card_w, cb);
    if (side_by_side) {
        ImGui::SameLine(0.0f, ui_design::SP_4);
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));
    }
    render_game_card(ctrl, fonts, GameSlot::Scarlet, card_w, cb);

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // Shared Compilation Cache footer strip (Concept D)
    if (ui::card_begin("##shared_cache_strip", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        const float strip_w = ImGui::GetContentRegionAvail().x;
        const char *open_lbl = UI_TR("Open Data Folder", "Abrir pasta de dados");
        const float btn_w = ImGui::CalcTextSize(open_lbl).x + 28.0f;
        const char *cache_title = UI_TR("Shared Compilation Cache", "Cache de compilação compartilhado");
        const char *cache_sub = UI_TR("· cache/objects · Reused automatically across Violet and Scarlet",
                                      "· cache/objects · Reutilizado automaticamente entre Violet e Scarlet");

        ImVec2 p = ImGui::GetCursorScreenPos();
        const float row_h = 34.0f;
        ui_design::draw_icon(ImGui::GetWindowDrawList(), ui_design::Icon::Layers,
                             ImVec2(p.x + 10.0f, p.y + row_h * 0.5f), 16.0f,
                             ui_design::to_u32(t.text_secondary));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 28.0f);
        ImGui::AlignTextToFramePadding();
        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
        ImGui::TextColored(t.text_primary, "%s", cache_title);
        const float title_w = ImGui::GetItemRectSize().x;
        if (fonts.body_bold) ImGui::PopFont();

        if (fonts.caption) ImGui::PushFont(fonts.caption);
        const float sub_w = ImGui::CalcTextSize(cache_sub).x;
        if (fonts.caption) ImGui::PopFont();

        const bool inline_all = (strip_w >= 28.0f + title_w + ui_design::SP_2 + sub_w + ui_design::SP_4 + btn_w);
        if (inline_all) {
            ImGui::SameLine(0.0f, ui_design::SP_2);
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.text_muted, "%s", cache_sub);
            if (fonts.caption) ImGui::PopFont();
            ImGui::SameLine();
            const float rem = ImGui::GetContentRegionAvail().x;
            if (rem > btn_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - btn_w));
            if (ui::button("##open_data_root", open_lbl, ui::ButtonVariant::Secondary)) {
                ctrl.request_open_data_folder();
            }
        } else {
            ImGui::SameLine();
            const float rem = ImGui::GetContentRegionAvail().x;
            if (rem >= btn_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - btn_w));
            if (ui::button("##open_data_root", open_lbl, ui::ButtonVariant::Secondary)) {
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

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
    if (fonts.caption) ImGui::PushFont(fonts.caption);
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
    ImGui::TextWrapped("%s",
                       UI_TR("Game installations are managed independently of Gameplay Profiles (Vanilla / Complete Edition / Custom).",
                             "As instalações dos jogos são gerenciadas de forma independente dos Perfis de Jogo (Vanilla / Edição Completa / Personalizado)."));
    ImGui::PopStyleColor();
    if (fonts.caption) ImGui::PopFont();
}

}  // namespace launcher::views
