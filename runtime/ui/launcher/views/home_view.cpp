#include "home_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../components/primitives.h"
#include "../components/progress.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

namespace {

std::string format_timestamp(time_t t) {
    if (t <= 0) return {};
    struct tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char buf[64];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d",
                  lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    return buf;
}

const char *readiness_label(GameReadiness r, bool busy) {
    if (busy) return UI_TR("Building...", "Compilando...");
    switch (r) {
        case GameReadiness::Ready:          return UI_TR("Ready", "Pronto");
        case GameReadiness::NeedsRebuild:   return UI_TR("Rebuild needed", "Recompilar");
        case GameReadiness::ResumableBuild: return UI_TR("Resume build", "Retomar compilação");
        case GameReadiness::ForeignFiles:   return UI_TR("Incompatible files", "Arquivos incompatíveis");
        case GameReadiness::NotInstalled:
        default:                            return UI_TR("Not set up", "Não configurado");
    }
}

ui::SemanticTone readiness_tone(GameReadiness r, bool busy) {
    if (busy) return ui::SemanticTone::Info;
    switch (r) {
        case GameReadiness::Ready:          return ui::SemanticTone::Success;
        case GameReadiness::NeedsRebuild:
        case GameReadiness::ResumableBuild: return ui::SemanticTone::Warning;
        case GameReadiness::ForeignFiles:   return ui::SemanticTone::Danger;
        case GameReadiness::NotInstalled:
        default:                            return ui::SemanticTone::Neutral;
    }
}

ui::SemanticTone profile_tone(const ResolvedGameplayProfile &profile) {
    if (profile.active_profile == GameplayProfileKind::Vanilla) return ui::SemanticTone::Success;
    if (profile.effective_count == 0) return ui::SemanticTone::Neutral;
    switch (profile.active_profile) {
        case GameplayProfileKind::CompleteEdition: return ui::SemanticTone::Info;
        case GameplayProfileKind::Custom:          return ui::SemanticTone::Warning;
        case GameplayProfileKind::Vanilla:
        default:                                   return ui::SemanticTone::Success;
    }
}

const char *localized_profile_name(GameplayProfileKind kind) {
    switch (kind) {
        case GameplayProfileKind::CompleteEdition: return UI_TR("Complete Edition", "Edição Completa");
        case GameplayProfileKind::Custom:          return UI_TR("Custom", "Personalizado");
        case GameplayProfileKind::Vanilla:
        default:                                   return UI_TR("Vanilla", "Vanilla");
    }
}

std::string format_profile_badge(const ResolvedGameplayProfile &profile) {
    std::string out = localized_profile_name(profile.active_profile);
    if (profile.active_profile != GameplayProfileKind::Vanilla) {
        char extra[48];
        std::snprintf(extra, sizeof extra,
                      UI_TR(" (%zu active)", " (%zu ativos)"),
                      profile.effective_count);
        out += extra;
    }
    return out;
}

bool quick_action_row(const char *id, ui_design::Icon icon, const char *label, const char *right_hint = nullptr) {
    const auto &t = ui_design::tokens();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 40.0f;

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool focused = ImGui::IsItemFocused();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
    if (active) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_active), ui_design::RAD_MD);
    } else if (hovered) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_hover), ui_design::RAD_MD);
    }
    if (focused) {
        dl->AddRect(ImVec2(pos.x - 1.0f, pos.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                    ui_design::to_u32(t.focus_ring), ui_design::RAD_MD + 1.0f, 0, 2.0f);
    }

    const float cy = pos.y + h * 0.5f;
    ui_design::draw_icon(dl, icon, ImVec2(pos.x + 16.0f, cy), 16.0f,
                         ui_design::to_u32(hovered ? t.text_primary : t.text_secondary));

    const char *arrow = "\xe2\x86\x92";  // →
    ImVec2 asz = ImGui::CalcTextSize(arrow);
    float rx = b.x - 10.0f - asz.x;
    dl->AddText(ImVec2(rx, cy - asz.y * 0.5f), ui_design::to_u32(t.text_muted), arrow);

    float label_max_x = rx - 8.0f;
    if (right_hint && *right_hint) {
        ImVec2 hsz = ImGui::CalcTextSize(right_hint);
        const float hx = std::max(pos.x + 120.0f, rx - 10.0f - hsz.x);
        dl->PushClipRect(ImVec2(hx, pos.y), ImVec2(rx - 6.0f, b.y), true);
        dl->AddText(ImVec2(hx, cy - hsz.y * 0.5f), ui_design::to_u32(t.text_muted), right_hint);
        dl->PopClipRect();
        label_max_x = hx - 8.0f;
    }

    ImVec2 lsz = ImGui::CalcTextSize(label);
    const float lx = pos.x + 34.0f;
    dl->PushClipRect(ImVec2(lx, pos.y), ImVec2(std::max(lx + 40.0f, label_max_x), b.y), true);
    dl->AddText(ImVec2(lx, cy - lsz.y * 0.5f),
                ui_design::to_u32(hovered ? t.text_primary : t.text_secondary), label);
    dl->PopClipRect();
    if (hovered && lx + lsz.x > label_max_x) {
        ImGui::SetTooltip("%s", label);
    }
    return clicked;
}

void render_build_progress_block(LauncherController &ctrl, const BuildStateSnapshot &b,
                                 const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    char pct_buf[32];
    int pct = static_cast<int>(std::clamp(b.progress, 0.0f, 1.0f) * 100.0f + 0.5f);
    std::snprintf(pct_buf, sizeof pct_buf, "%d%%", pct);

    const char *step_label =
        b.step == BuildStep::PreparingPrompts
            ? UI_TR("Preparing controller button icons...", "Preparando os ícones dos botões...")
        : b.step == BuildStep::CompilingCode
            ? UI_TR("Compiling native game code...", "Compilando o código nativo do jogo...")
            : UI_TR("Reading and verifying game files...", "Lendo e verificando os arquivos do jogo...");

    if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
    ImGui::TextColored(t.text_primary, "%s", step_label);
    if (fonts.body_bold) ImGui::PopFont();

    ImGui::Spacing();
    ui::progress_bar(b.progress, pct_buf, 8.0f);
    ImGui::Spacing();

    auto step_state = [&](BuildStep target) -> ui::StepState {
        if (static_cast<int>(b.step) > static_cast<int>(target)) return ui::StepState::Done;
        if (b.step == target) return ui::StepState::Active;
        return ui::StepState::Pending;
    };

    const ui::ChecklistStep steps[3] = {
        {UI_TR("Read & verify game files", "Ler e verificar arquivos do jogo"), step_state(BuildStep::ReadingFiles)},
        {UI_TR("Compile native game code", "Compilar código nativo do jogo"), step_state(BuildStep::CompilingCode)},
        {UI_TR("Prepare controller button prompts", "Preparar ícones dos botões"), step_state(BuildStep::PreparingPrompts)},
    };
    ui::step_checklist(steps, 3);
    ImGui::Spacing();

    if (ui::button("##home_cancel_build",
                   b.cancel_requested ? UI_TR("Cancelling...", "Cancelando...") : UI_TR("Cancel Build", "Cancelar compilação"),
                   ui::ButtonVariant::Secondary, !b.cancel_requested)) {
        ctrl.request_cancel_build();
    }
    const char *keep_note = UI_TR("Completed objects are kept so you can resume anytime.",
                                  "Os objetos prontos são mantidos para retomar depois.");
    if (fonts.caption) ImGui::PushFont(fonts.caption);
    const float note_w = ImGui::CalcTextSize(keep_note).x;
    const float rem_after_btn = ImGui::GetContentRegionAvail().x - (ImGui::GetItemRectSize().x + ui_design::SP_3);
    if (rem_after_btn >= note_w) {
        ImGui::SameLine(0.0f, ui_design::SP_3);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(t.text_muted, "%s", keep_note);
    } else {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s", keep_note);
        ImGui::PopStyleColor();
    }
    if (fonts.caption) ImGui::PopFont();
}

}  // namespace

void render_home_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const HomeViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.active_game;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const auto &game = st.games[idx];
    const auto &save = st.saves[idx];
    const auto &party = st.party[idx];
    const auto &profile = st.resolved_profile[idx];
    const bool this_busy = st.build.busy && st.build.target_slot == slot;
    const bool any_busy = st.build.busy || st.maintenance_busy;

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool split_hero = avail_w >= 760.0f;

    // ------------------------------------------------------------------ 1. Split Hero Card (Hybrid B + A)
    if (ui::card_begin("##home_hero", ImVec2(0, 0), ui_design::game_accent(is_scarlet),
                       ImGuiWindowFlags_NoScrollbar)) {
        // Subtle atmospheric corner wash (~6% game accent in upper-right, Concept B signature)
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImU32 wash_hi = ui_design::to_u32(ui_design::with_alpha(ui_design::game_accent(is_scarlet), 0.08f));
        const ImU32 wash_lo = ui_design::to_u32(ui_design::with_alpha(ui_design::game_accent(is_scarlet), 0.0f));
        dl->AddRectFilledMultiColor(ImVec2(wp.x + ws.x * 0.42f, wp.y),
                                    ImVec2(wp.x + ws.x, wp.y + ws.y * 0.72f),
                                    wash_lo, wash_hi, wash_lo, wash_lo);

        auto render_hero_left = [&]() {
            if (fonts.kicker) ImGui::PushFont(fonts.kicker);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("ACTIVE GAME", "JOGO ATIVO"));
            if (fonts.kicker) ImGui::PopFont();

            if (fonts.display) ImGui::PushFont(fonts.display);
            ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
            if (fonts.display) ImGui::PopFont();

            ImGui::Spacing();
            if (!game.version.empty()) {
                std::string vtag = "v" + game.version;
                ui::badge(vtag.c_str(), ui::SemanticTone::Neutral);
                ImGui::SameLine(0.0f, ui_design::SP_2);
            }
            if (game.readiness == GameReadiness::Ready || game.readiness == GameReadiness::NeedsRebuild ||
                game.readiness == GameReadiness::ResumableBuild) {
                ui::badge(game.has_dlc ? UI_TR("DLC Installed", "DLC Instalada")
                                       : UI_TR("Base Game", "Jogo Base"),
                          ui::SemanticTone::Neutral);
                ImGui::SameLine(0.0f, ui_design::SP_2);
            }
            ui::badge(readiness_label(game.readiness, this_busy),
                      readiness_tone(game.readiness, this_busy),
                      (game.readiness == GameReadiness::Ready && !this_busy)
                          ? std::optional<ui_design::Icon>(ui_design::Icon::Check)
                          : std::nullopt);

            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

            if (this_busy) {
                render_build_progress_block(ctrl, st.build, fonts);
            } else if (game.readiness == GameReadiness::Ready && !st.changing_game_folder) {
                const bool can_launch = ctrl.can_play(slot);
                const float btn_h = 42.0f;
                const float play_w = 152.0f;
                const char *rec_lbl = UI_TR("Recompile", "Recompilar");
                const char *fld_lbl = UI_TR("Game Folder", "Pasta do jogo");
                const float rec_w = ImGui::CalcTextSize(rec_lbl, nullptr, true).x + 51.0f;
                const float fld_w = ImGui::CalcTextSize(fld_lbl, nullptr, true).x + 51.0f;
                const float row_avail = ImGui::GetContentRegionAvail().x;

                if (st.focus_play_requested && can_launch) {
                    ImGui::SetKeyboardFocusHere();
                    ctrl.consume_focus_play_request();
                }
                if (ui::button("##home_play", UI_TR("Play", "Jogar"), ui::ButtonVariant::HeroPlay,
                               can_launch, ui_design::Icon::Play, play_w, btn_h)) {
                    if (ctrl.request_play() && cb.on_play_triggered) {
                        cb.on_play_triggered();
                    }
                }
                const float after_play = play_w + ui_design::SP_2;
                if (after_play + rec_w <= row_avail) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                } else {
                    ImGui::Spacing();
                }
                if (ui::button("##home_recompile", rec_lbl, ui::ButtonVariant::Secondary,
                               !any_busy, ui_design::Icon::Refresh, 0.0f, btn_h)) {
                    ctrl.request_recompile(slot);
                }
                const float after_rec = after_play + rec_w + ui_design::SP_2;
                if (after_rec + fld_w <= row_avail) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                } else if (after_play + rec_w > row_avail && rec_w + ui_design::SP_2 + fld_w <= row_avail) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                } else {
                    ImGui::Spacing();
                }
                if (ui::button("##home_folder", fld_lbl, ui::ButtonVariant::Secondary,
                               !game.install_dir.empty(), ui_design::Icon::Folder, 0.0f, btn_h)) {
                    ctrl.request_open_game_folder(slot);
                }
            } else if (game.readiness == GameReadiness::NeedsRebuild || game.readiness == GameReadiness::ResumableBuild) {
                const float btn_h = 42.0f;
                const char *cta = (game.readiness == GameReadiness::ResumableBuild)
                                      ? UI_TR("Resume build", "Retomar compilação")
                                      : UI_TR("Compile now", "Compilar agora");
                if (ui::button("##home_compile", cta, ui::ButtonVariant::HeroPlay, !any_busy,
                               ui_design::Icon::Play, 0.0f, btn_h)) {
                    ctrl.request_compile_only(slot);
                }
                ImGui::SameLine(0.0f, ui_design::SP_2);
                if (ui::button("##home_manage", UI_TR("Manage Game", "Gerenciar jogo"),
                               ui::ButtonVariant::Secondary, true, std::nullopt, 0.0f, btn_h)) {
                    ctrl.set_games_subtab(GamesSubTab::Installations);
                    ctrl.navigate_to(NavSection::Games);
                }
            } else {
                // Not installed or changing folder
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                ImGui::TextWrapped("%s",
                                   UI_TR("Select a folder with your .nup, extracted exefs/romfs, or .xci/.nsp dump + prod.keys (or drop it on this window).",
                                         "Escolha uma pasta com seu .nup, exefs/romfs extraído ou dump .xci/.nsp + prod.keys (ou arraste para esta janela)."));
                ImGui::PopStyleColor();
                if (fonts.caption) ImGui::PopFont();
                ImGui::Spacing();

                if (!st.setup_source_dir.empty()) {
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::PushStyleColor(ImGuiCol_Text, t.status_info);
                    ImGui::TextWrapped("%s", st.setup_source_dir.c_str());
                    ImGui::PopStyleColor();
                    if (fonts.caption) ImGui::PopFont();
                    ImGui::Spacing();
                }

                if (ui::button("##home_choose_folder", UI_TR("Choose...", "Escolher..."),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Folder)) {
                    ctrl.request_choose_folder();
                }
                ImGui::SameLine(0.0f, ui_design::SP_2);
                if (ui::button("##home_setup", UI_TR("Set up the game", "Preparar o jogo"),
                               ui::ButtonVariant::Primary, !any_busy && !st.setup_source_dir.empty(),
                               ui_design::Icon::Play)) {
                    ctrl.request_setup(slot);
                }
                if (st.changing_game_folder && game.readiness == GameReadiness::Ready) {
                    ImGui::SameLine(0.0f, ui_design::SP_2);
                    if (ui::button("##home_cancel_chg", UI_TR("Cancel", "Cancelar"), ui::ButtonVariant::Ghost)) {
                        ctrl.set_changing_game_folder(false);
                    }
                }
            }
        };

        auto render_hero_right = [&]() {
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Session Summary", "Resumo da sessão"));
            if (fonts.h2) ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_1));

            std::string save_str = save.exists && save.mtime > 0
                                       ? format_timestamp(save.mtime)
                                       : std::string(UI_TR("No save yet", "Sem save ainda"));
            ui::kv_row(UI_TR("Last Save", "Último save"), save_str.c_str());

            char mods_buf[64];
            std::snprintf(mods_buf, sizeof mods_buf,
                          st.active_mods_count[idx] == 1 ? UI_TR("1 enabled", "1 ativo")
                                                         : UI_TR("%d enabled", "%d ativos"),
                          st.active_mods_count[idx]);
            ui::kv_row(UI_TR("Active Mods", "Mods ativos"), mods_buf);

            char mode_buf[64];
            std::snprintf(mode_buf, sizeof mode_buf, "%s · %s",
                          st.fps60_enabled ? "60 fps" : "30 fps",
                          st.backend_name.empty() ? "Vulkan" : st.backend_name.c_str());
            ui::kv_row(UI_TR("Graphics", "Gráficos"), mode_buf);

            // Clearly visible Active Gameplay Profile row (with one-click link to Enhancements)
            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
            ImGui::AlignTextToFramePadding();
            const char *gp_lbl = UI_TR("Gameplay Profile", "Perfil de jogo");
            ImGui::TextColored(t.text_muted, "%s", gp_lbl);

            std::string pbadge = format_profile_badge(profile);
            const char *chg_lbl = UI_TR("Change", "Alterar");
            const float change_w = ImGui::CalcTextSize(chg_lbl).x + 22.0f;
            const float badge_w = ImGui::CalcTextSize(pbadge.c_str()).x + 20.0f;
            const float controls_w = badge_w + ui_design::SP_2 + change_w;
            const float label_w = ImGui::CalcTextSize(gp_lbl).x;
            const float avail_row = ImGui::GetContentRegionAvail().x;
            if (avail_row >= label_w + ui_design::SP_3 + controls_w) {
                ImGui::SameLine();
                const float rem_w = ImGui::GetContentRegionAvail().x;
                if (rem_w > controls_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem_w - controls_w));
            }

            ui::badge(pbadge.c_str(), profile_tone(profile));
            ImGui::SameLine(0.0f, ui_design::SP_2);
            if (ui::button("##home_profile_btn", chg_lbl, ui::ButtonVariant::Ghost,
                           true, std::nullopt, 0.0f, 24.0f)) {
                ctrl.navigate_to(NavSection::GameplayEnhancements);
            }
        };

        if (split_hero) {
            ImGui::PushStyleColor(ImGuiCol_TableBorderLight, t.border_subtle);
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ui_design::SP_4, 0.0f));
            if (ImGui::BeginTable("##home_hero_tbl", 2,
                                  ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoPadOuterX |
                                      ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("##hero_l", ImGuiTableColumnFlags_WidthStretch, 0.58f);
                ImGui::TableSetupColumn("##hero_r", ImGuiTableColumnFlags_WidthStretch, 0.42f);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                render_hero_left();
                ImGui::TableSetColumnIndex(1);
                render_hero_right();
                ImGui::EndTable();
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        } else {
            render_hero_left();
            ui::divider(ui_design::SP_4);
            render_hero_right();
        }
    }
    ui::card_end();

    // ------------------------------------------------------------------ 2. Contextual Alerts (Real States Only)
    if (st.update_recovery_blocked) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
        const char *msg = !st.update_recovery_error.empty()
                              ? st.update_recovery_error.c_str()
                              : UI_TR("An interrupted update left this installation incomplete. Restore the backup or reinstall before playing.",
                                      "Uma atualização interrompida deixou esta instalação incompleta. Restaure o backup ou reinstale antes de jogar.");
        if (ui::banner("##home_upd_recovery", ui::SemanticTone::Danger,
                       UI_TR("Update recovery required — Play disabled",
                             "Recuperação de atualização necessária — Jogar desativado"),
                       msg, UI_TR("Restore previous version", "Restaurar versão anterior"))) {
            ctrl.request_update_recovery();
        }
    } else if (st.build.failed && st.build.target_slot == slot) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
        if (ui::banner("##home_build_fail", ui::SemanticTone::Danger,
                       UI_TR("Game setup failed", "Falha na preparação do jogo"),
                       !st.build.failure_detail.empty()
                           ? st.build.failure_detail.c_str()
                           : UI_TR("Open Games to review the error details and try again.",
                                   "Abra Jogos para revisar os detalhes do erro e tentar novamente."),
                       UI_TR("Open Games", "Abrir Jogos"))) {
            ctrl.set_games_subtab(GamesSubTab::Installations);
            ctrl.navigate_to(NavSection::Games);
        }
    } else if (game.readiness == GameReadiness::ForeignFiles) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
        ui::banner("##home_foreign", ui::SemanticTone::Danger,
                   UI_TR("Incompatible game files detected", "Arquivos de jogo incompatíveis detectados"),
                   !game.foreign_description.empty()
                       ? game.foreign_description.c_str()
                       : UI_TR("The installation folder contains files from another game and was not modified.",
                               "A pasta de instalação contém arquivos de outro jogo e não foi modificada."));
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // ------------------------------------------------------------------ 3. Lower 65 / 35 Workspace (Concept B)
    const bool two_col = avail_w >= 760.0f;

    auto render_party_card = [&]() {
        if (ui::card_begin("##home_party_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Active Party", "Equipe ativa"));
            if (fonts.h2) ImGui::PopFont();

            const char *manage_lbl = UI_TR("Manage Party & Boxes", "Gerenciar Equipe e Caixas");
            const float btn_w = ImGui::CalcTextSize(manage_lbl).x + 28.0f;
            ImGui::SameLine();
            const float cur_avail = ImGui::GetContentRegionAvail().x;
            if (cur_avail > btn_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (cur_avail - btn_w));
            if (ui::button("##home_open_pokemon", manage_lbl, ui::ButtonVariant::Secondary, !any_busy,
                           std::nullopt, 0.0f, 28.0f)) {
                ctrl.navigate_to(NavSection::Pokemon);
            }

            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));

            if (party.empty()) {
                const char *empty_body =
                    save.exists ? UI_TR("Your save file has no party Pokémon yet. Launch the game or manage saves.",
                                        "Seu save ainda não tem Pokémon na equipe. Inicie o jogo ou gerencie seus saves.")
                                : UI_TR("No save file found for this game yet. Start playing or import an existing save.",
                                        "Nenhum save encontrado para este jogo ainda. Comece a jogar ou importe um save.");
                if (fonts.body) ImGui::PushFont(fonts.body);
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                ImGui::TextWrapped("%s", empty_body);
                ImGui::PopStyleColor();
                if (fonts.body) ImGui::PopFont();
                ImGui::Spacing();
                if (ui::button("##home_empty_saves", UI_TR("Saves & Backups", "Saves e Backups"),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Restore)) {
                    ctrl.set_games_subtab(GamesSubTab::Saves);
                    ctrl.navigate_to(NavSection::Games);
                }
            } else {
                const float grid_w = ImGui::GetContentRegionAvail().x;
                const int cols = (grid_w >= 460.0f) ? 3 : 2;
                const float gap = ui_design::SP_3;
                const float tile_w = std::floor((grid_w - gap * (cols - 1)) / cols);
                const float tile_h = 68.0f;
                ImDrawList *dl = ImGui::GetWindowDrawList();

                for (int i = 0; i < 6; i++) {
                    if (i % cols != 0) ImGui::SameLine(0.0f, gap);
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    ImVec2 b(p.x + tile_w, p.y + tile_h);
                    ImGui::Dummy(ImVec2(tile_w, tile_h));

                    const bool filled = (i < static_cast<int>(party.size()));
                    dl->AddRectFilled(p, b, ui_design::to_u32(filled ? t.surface_2 : t.bg_canvas), ui_design::RAD_MD);
                    dl->AddRect(p, b, ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);

                    if (filled) {
                        const auto &mon = party[static_cast<size_t>(i)];
                        const float spr = 44.0f;
                        const ImVec2 spr_a(p.x + 10.0f, p.y + (tile_h - spr) * 0.5f);
                        const ImVec2 spr_b(spr_a.x + spr, spr_a.y + spr);
                        uint64_t tid = cb.lookup_party_icon
                                           ? cb.lookup_party_icon(mon.species, mon.form, mon.shiny, mon.egg)
                                           : 0;
                        if (tid != 0) {
                            dl->AddImage(static_cast<ImTextureID>(tid), spr_a, spr_b);
                        } else {
                            ui_design::draw_pokeball_fallback(
                                dl, ImVec2(spr_a.x + spr * 0.5f, spr_a.y + spr * 0.5f), 15.0f);
                        }

                        const float tx = spr_b.x + 10.0f;
                        const float text_max_x = b.x - (mon.shiny ? 24.0f : 8.0f);
                        dl->PushClipRect(ImVec2(tx, p.y), ImVec2(text_max_x, b.y), true);
                        if (fonts.body_bold) {
                            dl->AddText(fonts.body_bold, fonts.body_bold->FontSize * ImGui::GetIO().FontGlobalScale,
                                        ImVec2(tx, p.y + 16.0f), ui_design::to_u32(t.text_primary), mon.name.c_str());
                        } else {
                            dl->AddText(ImVec2(tx, p.y + 16.0f), ui_design::to_u32(t.text_primary), mon.name.c_str());
                        }
                        char lvl_buf[24];
                        std::snprintf(lvl_buf, sizeof lvl_buf, "%s %d", UI_TR("Lv.", "Nv."), mon.level);
                        dl->AddText(ImVec2(tx, p.y + 38.0f), ui_design::to_u32(t.text_muted), lvl_buf);
                        dl->PopClipRect();

                        if (mon.shiny) {
                            ui_design::draw_shiny_sparkles(dl, ImVec2(b.x - 18.0f, p.y + 10.0f), 1.0f,
                                                           ui_design::to_u32(t.cta_primary));
                        }
                    } else {
                        const char *empty_lbl = UI_TR("Empty", "Vazio");
                        ImVec2 esz = ImGui::CalcTextSize(empty_lbl);
                        dl->AddText(ImVec2(p.x + (tile_w - esz.x) * 0.5f, p.y + (tile_h - esz.y) * 0.5f),
                                    ui_design::to_u32(t.text_disabled), empty_lbl);
                    }
                }
            }
        }
        ui::card_end();
    };

    auto render_actions_card = [&]() {
        if (ui::card_begin("##home_actions_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Status & Quick Actions", "Status e Ações Rápidas"));
            if (fonts.h2) ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

            if (quick_action_row("##qa_saves", ui_design::Icon::Restore,
                                 UI_TR("Saves & Backups", "Saves e Backups"))) {
                ctrl.set_games_subtab(GamesSubTab::Saves);
                ctrl.navigate_to(NavSection::Games);
            }
            const char *profile_hint = localized_profile_name(profile.active_profile);
            if (quick_action_row("##qa_profile", ui_design::Icon::Enhancements,
                                 UI_TR("Enhancements", "Aprimoramentos"),
                                 profile_hint)) {
                ctrl.navigate_to(NavSection::GameplayEnhancements);
            }
            char mod_hint[32];
            std::snprintf(mod_hint, sizeof mod_hint, "%d", st.active_mods_count[idx]);
            if (quick_action_row("##qa_mods", ui_design::Icon::Layers, UI_TR("Mods", "Mods"), mod_hint)) {
                ctrl.set_tools_subtab(ToolsSubTab::Mods);
                ctrl.navigate_to(NavSection::Tools);
            }
            if (quick_action_row("##qa_cheats", ui_design::Icon::Tools, UI_TR("Cheats", "Cheats"))) {
                ctrl.set_tools_subtab(ToolsSubTab::Cheats);
                ctrl.navigate_to(NavSection::Tools);
            }
            if (quick_action_row("##qa_settings", ui_design::Icon::Settings, UI_TR("Settings", "Configurações"))) {
                ctrl.navigate_to(NavSection::Settings);
            }

            ui::divider(ui_design::SP_3);

            // Concise health / update indicator footer (real state only)
            ImVec4 dot_col = t.status_success;
            std::string status_txt = UI_TR("No alerts · Up to date", "Sem alertas · Atualizado");
            if (st.update_recovery_blocked) {
                dot_col = t.status_danger;
                status_txt = UI_TR("Update recovery required", "Recuperação necessária");
            } else if (st.update_available) {
                dot_col = t.status_warning;
                status_txt = std::string(UI_TR("Update available: ", "Atualização disponível: ")) + st.update_latest_tag;
            } else if (game.readiness != GameReadiness::Ready) {
                dot_col = t.status_info;
                status_txt = readiness_label(game.readiness, this_busy);
            }

            ImVec2 dp = ImGui::GetCursorScreenPos();
            float lh = ImGui::GetTextLineHeight();
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(dp.x + 5.0f, dp.y + lh * 0.5f), 4.0f,
                                                        ui_design::to_u32(dot_col), 12);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16.0f);
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.text_secondary, "%s", status_txt.c_str());
            if (fonts.caption) ImGui::PopFont();
        }
        ui::card_end();
    };

    if (two_col) {
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ui_design::SP_2, 0.0f));
        if (ImGui::BeginTable("##home_lower_tbl", 2,
                              ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##lower_party", ImGuiTableColumnFlags_WidthStretch, 0.65f);
            ImGui::TableSetupColumn("##lower_actions", ImGuiTableColumnFlags_WidthStretch, 0.35f);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            render_party_card();
            ImGui::TableSetColumnIndex(1);
            render_actions_card();
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
    } else {
        render_party_card();
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));
        render_actions_card();
    }
}

}  // namespace launcher::views
