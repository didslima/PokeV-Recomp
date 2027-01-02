#include "home_view.h"
#include "dlc_panel.h"
#include "install_folder.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../components/game_switcher.h"
#include "../components/primitives.h"
#include "../components/progress.h"

#include "imgui.h"
#include "imgui_internal.h"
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

void draw_summary_bars_icon(ImDrawList *dl, ImVec2 center, float size, ImU32 col) {
    if (!dl || size <= 0.0f) return;
    const float w = std::max(ui_design::sc(2.0f), size * 0.16f);
    const float gap = size * 0.24f;
    const float base = center.y + size * 0.42f;
    const float h1 = size * 0.46f;
    const float h2 = size * 0.78f;
    const float h3 = size * 0.60f;
    dl->AddRectFilled(ImVec2(center.x - gap - w * 0.5f, base - h1),
                      ImVec2(center.x - gap + w * 0.5f, base), col, 1.0f);
    dl->AddRectFilled(ImVec2(center.x - w * 0.5f, base - h2),
                      ImVec2(center.x + w * 0.5f, base), col, 1.0f);
    dl->AddRectFilled(ImVec2(center.x + gap - w * 0.5f, base - h3),
                      ImVec2(center.x + gap + w * 0.5f, base), col, 1.0f);
}

void draw_pulse_icon(ImDrawList *dl, ImVec2 center, float size, ImU32 col) {
    if (!dl || size <= 0.0f) return;
    const float r = size * 0.48f;
    const float sw = std::max(1.4f, size * 0.10f);
    ImVec2 pts[6] = {
        {center.x - r, center.y},
        {center.x - r * 0.48f, center.y},
        {center.x - r * 0.20f, center.y - r * 0.75f},
        {center.x + r * 0.16f, center.y + r * 0.75f},
        {center.x + r * 0.44f, center.y},
        {center.x + r, center.y},
    };
    dl->AddPolyline(pts, 6, col, 0, sw);
}

bool quick_action_row(const char *id, ui_design::Icon icon, const char *label, const char *right_hint = nullptr) {
    const auto &t = ui_design::tokens();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = ui_design::sc(44.0f);
    const float rad = ui_design::sc(ui_design::RAD_MD);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool focused = ImGui::IsItemFocused();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
    const ImVec4 fill = active ? t.surface_active : (hovered ? t.surface_hover : t.surface_2);
    const ImVec4 border = (active || hovered) ? t.border_accent : t.border_subtle;
    dl->AddRectFilled(pos, b, ui_design::to_u32(fill), rad);
    if (w > rad * 2.0f) {
        dl->AddLine(ImVec2(pos.x + rad, pos.y + 1.0f),
                    ImVec2(b.x - rad, pos.y + 1.0f),
                    ui_design::to_u32(t.surface_sheen), 1.0f);
    }
    dl->AddRect(pos, b, ui_design::to_u32(border), rad, 0, 1.0f);
    if (focused) {
        ui::draw_focus_ring(dl, pos, b, rad);
    }

    const float cy = pos.y + h * 0.5f;
    ui_design::draw_icon(dl, icon, ImVec2(pos.x + ui_design::sc(20.0f), cy), ui_design::sc(16.0f),
                         ui_design::to_u32(hovered ? t.focus_ring : t.text_secondary));

    const char *arrow = "\xe2\x86\x92";  // →
    ImVec2 asz = ImGui::CalcTextSize(arrow);
    float rx = b.x - ui_design::sc(14.0f) - asz.x;
    dl->AddText(ImVec2(rx, cy - asz.y * 0.5f),
                ui_design::to_u32(hovered ? t.focus_ring : t.text_muted), arrow);

    float label_max_x = rx - ui_design::sc(10.0f);
    if (right_hint && *right_hint) {
        ImVec2 hsz = ImGui::CalcTextSize(right_hint);
        const float hx = std::max(pos.x + ui_design::sc(120.0f), rx - ui_design::sc(12.0f) - hsz.x);
        dl->PushClipRect(ImVec2(hx, pos.y), ImVec2(rx - ui_design::sc(6.0f), b.y), true);
        dl->AddText(ImVec2(hx, cy - hsz.y * 0.5f),
                    ui_design::to_u32(hovered ? t.text_secondary : t.text_muted), right_hint);
        dl->PopClipRect();
        label_max_x = hx - ui_design::sc(10.0f);
    }

    ImVec2 lsz = ImGui::CalcTextSize(label);
    const float lx = pos.x + ui_design::sc(40.0f);
    dl->PushClipRect(ImVec2(lx, pos.y), ImVec2(std::max(lx + ui_design::sc(40.0f), label_max_x), b.y), true);
    dl->AddText(ImVec2(lx, cy - lsz.y * 0.5f),
                ui_design::to_u32(t.text_primary), label);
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
    const float rem_after_btn = ImGui::GetContentRegionAvail().x - (ImGui::GetItemRectSize().x + ui_design::sc(ui_design::SP_3));
    if (rem_after_btn >= note_w) {
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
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

// The height the card being drawn needs for what is in it, whatever height it was given (called before its card_end()).
float card_content_height() {
    const ImGuiWindow *w = ImGui::GetCurrentWindow();
    return std::ceil(w->DC.CursorMaxPos.y - w->DC.CursorStartPos.y) + w->WindowPadding.y * 2.0f;
}

}  // namespace

void render_home_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const HomeViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.active_game;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const ui::GameCta cta(is_scarlet);
    const auto &game = st.games[idx];
    const auto &save = st.saves[idx];
    const auto &party = st.party[idx];
    const auto &profile = st.resolved_profile[idx];
    const bool this_busy = st.build.busy && st.build.target_slot == slot;
    const bool any_busy = st.build.busy || st.maintenance_busy || st.plugin_preparing;

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool split_top = avail_w >= ui_design::sc(760.0f);
    // Cards side by side end on the same line: each one is at least as tall as what the other had to show a frame ago.
    ImGuiStorage *mem = ImGui::GetStateStorage();
    const ImGuiID hero_h = ImGui::GetID("##hero_h"), summary_h = ImGui::GetID("##summary_h");
    const ImGuiID party_h = ImGui::GetID("##party_h"), actions_h = ImGui::GetID("##actions_h");
    const float top_min_h = split_top ? std::max({this_busy ? 0.0f : ui_design::sc(212.0f), mem->GetFloat(hero_h), mem->GetFloat(summary_h)}) : 0.0f;

    // ------------------------------------------------------------------ 1. Independent Active Game & Session Summary Cards
    auto render_active_game_card = [&]() {
        if (top_min_h > 0.0f) {
            ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, top_min_h), ImVec2(FLT_MAX, FLT_MAX));
        }
        if (ui::card_begin("##home_hero", ImVec2(0, 0), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            ImVec2 wp = ImGui::GetWindowPos();
            ImVec2 ws = ImGui::GetWindowSize();
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const ImVec4 gacc = ui_design::game_accent(is_scarlet);

            // Subtle architectural micro-grid + game-accent atmospheric wash inset cleanly inside rounded corners
            const ImVec2 inner_a(wp.x + ui_design::sc(3.0f), wp.y + ui_design::sc(3.0f));
            const ImVec2 inner_b(wp.x + ws.x - ui_design::sc(3.0f), wp.y + ws.y - ui_design::sc(3.0f));
            const ImU32 wash_hi = ui_design::to_u32(ui_design::with_alpha(gacc, 0.13f));
            const ImU32 wash_mid = ui_design::to_u32(ui_design::with_alpha(gacc, 0.04f));
            const ImU32 wash_lo = ui_design::to_u32(ui_design::with_alpha(gacc, 0.0f));
            dl->AddRectFilledMultiColor(ImVec2(wp.x + ws.x * 0.28f, inner_a.y),
                                        ImVec2(inner_b.x, inner_b.y),
                                        wash_lo, wash_hi, wash_mid, wash_lo);
            const ImU32 grid_col = ui_design::to_u32(ui_design::with_alpha(gacc, 0.045f));
            const float step = ui_design::sc(28.0f);
            for (float gx = wp.x + step; gx < inner_b.x; gx += step) {
                dl->AddLine(ImVec2(gx, inner_a.y), ImVec2(gx, inner_b.y), grid_col, 1.0f);
            }
            for (float gy = wp.y + step; gy < inner_b.y; gy += step) {
                dl->AddLine(ImVec2(inner_a.x, gy), ImVec2(inner_b.x, gy), grid_col, 1.0f);
            }
            // Subtle full game-accent border distinguishing the primary Active Game hero card
            dl->AddRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                        ui_design::to_u32(ui_design::with_alpha(gacc, 0.42f)), ui_design::sc(ui_design::RAD_LG), 0, 1.0f);

            if (fonts.kicker) ImGui::PushFont(fonts.kicker);
            ImGui::TextColored(gacc, "%s", UI_TR("ACTIVE GAME", "JOGO ATIVO"));
            if (fonts.kicker) ImGui::PopFont();

            if (fonts.display) ImGui::PushFont(fonts.display);
            ImGui::TextColored(t.text_primary, "%s", slot_display_name(slot));
            if (fonts.display) ImGui::PopFont();

            ImGui::Spacing();
            if (!game.version.empty()) {
                std::string vtag = "v" + game.version;
                ui::badge(vtag.c_str(), ui::SemanticTone::Neutral);
                ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            }
            if (game.readiness == GameReadiness::Ready || game.readiness == GameReadiness::NeedsRebuild ||
                game.readiness == GameReadiness::ResumableBuild) {
                const ui::SemanticTone dlc_tone =
                    game.has_dlc ? (is_scarlet ? ui::SemanticTone::Scarlet : ui::SemanticTone::Violet)
                                 : ui::SemanticTone::Neutral;
                ui::badge(game.has_dlc ? UI_TR("DLC Installed", "DLC Instalada")
                                       : UI_TR("Base Game", "Jogo Base"),
                          dlc_tone);
                ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            }
            std::optional<ui_design::Icon> ready_ic = std::nullopt;
            if (!this_busy) {
                if (game.readiness == GameReadiness::Ready) ready_ic = ui_design::Icon::Check;
                else if (game.readiness == GameReadiness::NeedsRebuild ||
                         game.readiness == GameReadiness::ResumableBuild) ready_ic = ui_design::Icon::Warning;
                else if (game.readiness == GameReadiness::ForeignFiles) ready_ic = ui_design::Icon::Error;
            }
            ui::badge(readiness_label(game.readiness, this_busy),
                      readiness_tone(game.readiness, this_busy), ready_ic);

            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

            if (this_busy) {
                render_build_progress_block(ctrl, st.build, fonts);
            } else if (game.readiness == GameReadiness::Ready && !st.changing_game_folder) {
                const bool can_launch = ctrl.can_play(slot);
                const float btn_h = ui_design::sc(42.0f);
                const float play_w = ui_design::sc(152.0f);
                const char *rec_lbl = UI_TR("Recompile", "Recompilar");
                const char *fld_lbl = UI_TR("Game Folder", "Pasta do jogo");
                const float pad_btn = ui_design::sc(51.0f);
                const float gap_sp = ui_design::sc(ui_design::SP_2);
                const float rec_w = ImGui::CalcTextSize(rec_lbl, nullptr, true).x + pad_btn;
                const float fld_w = ImGui::CalcTextSize(fld_lbl, nullptr, true).x + pad_btn;
                const float row_avail = ImGui::GetContentRegionAvail().x;

                if (st.focus_play_requested && can_launch) {
                    ImGui::SetKeyboardFocusHere();
                    ctrl.consume_focus_play_request();
                }
                if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                const char *play_lbl = st.plugin_preparing
                                           ? UI_TR("Preparing...", "Preparando...")
                                           : UI_TR("Play", "Jogar");
                const bool play_clicked = ui::button("##home_play", play_lbl, ui::ButtonVariant::HeroPlay,
                                                     can_launch, ui_design::Icon::Play, play_w, btn_h);
                if (ui::play_animation(play_clicked && ctrl.request_play(), slot)) {
                    if (ctrl.request_play() && cb.on_play_triggered) {
                        cb.on_play_triggered();
                    }
                }
                if (fonts.body_bold) ImGui::PopFont();
                const float after_play = play_w + gap_sp;
                if (after_play + rec_w <= row_avail) {
                    ImGui::SameLine(0.0f, gap_sp);
                } else {
                    ImGui::Spacing();
                }
                if (ui::button("##home_recompile", rec_lbl, ui::ButtonVariant::Secondary,
                               !any_busy, ui_design::Icon::Refresh, 0.0f, btn_h)) {
                    ctrl.request_recompile(slot);
                }
                const float after_rec = after_play + rec_w + gap_sp;
                if (after_rec + fld_w <= row_avail) {
                    ImGui::SameLine(0.0f, gap_sp);
                } else if (after_play + rec_w > row_avail && rec_w + gap_sp + fld_w <= row_avail) {
                    ImGui::SameLine(0.0f, gap_sp);
                } else {
                    ImGui::Spacing();
                }
                if (ui::button("##home_folder", fld_lbl, ui::ButtonVariant::Secondary,
                               !game.install_dir.empty(), ui_design::Icon::Folder, 0.0f, btn_h)) {
                    ctrl.request_open_game_folder(slot);
                }
                if (dlc_panel_visible(ctrl, slot, DlcPanelPlace::Home)) {  // (offered where the game is about to be played without it)
                    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                    render_dlc_panel(ctrl, fonts, slot, DlcPanelPlace::Home);
                }
            } else if (game.readiness == GameReadiness::NeedsRebuild || game.readiness == GameReadiness::ResumableBuild) {
                const float btn_h = ui_design::sc(42.0f);
                const float gap_sp = ui_design::sc(ui_design::SP_2);
                const float row_avail = ImGui::GetContentRegionAvail().x;
                const char *cta = (game.readiness == GameReadiness::ResumableBuild)
                                      ? UI_TR("Resume build", "Retomar compilação")
                                      : UI_TR("Compile now", "Compilar agora");
                const char *mgr_lbl = UI_TR("Manage Game", "Gerenciar jogo");
                if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                const float cta_w = ImGui::CalcTextSize(cta, nullptr, true).x + ui_design::sc(70.0f);
                if (ui::button("##home_compile", cta, ui::ButtonVariant::HeroPlay, !any_busy,
                               ui_design::Icon::Play, 0.0f, btn_h)) {
                    ctrl.request_compile_only(slot);
                }
                if (fonts.body_bold) ImGui::PopFont();
                const float mgr_w = ImGui::CalcTextSize(mgr_lbl, nullptr, true).x + ui_design::sc(28.0f);
                if (cta_w + gap_sp + mgr_w <= row_avail) {
                    ImGui::SameLine(0.0f, gap_sp);
                } else {
                    ImGui::Spacing();
                }
                if (ui::button("##home_manage", mgr_lbl,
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

                install_folder(ctrl, game, any_busy);
                if (!st.setup_source_dir.empty()) {
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::PushStyleColor(ImGuiCol_Text, t.status_info);
                    ImGui::TextWrapped("%s", st.setup_source_dir.c_str());
                    ImGui::PopStyleColor();
                    if (fonts.caption) ImGui::PopFont();
                    ImGui::Spacing();
                }

                if (ui::button("##home_choose_folder", UI_TR("Choose source", "Escolher origem"),
                               ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Folder)) {
                    ctrl.request_choose_folder();
                }
                ui::same_row(ui::button_width(UI_TR("Set up the game", "Preparar o jogo"), true), ui_design::sc(ui_design::SP_2));
                if (ui::button("##home_setup", UI_TR("Set up the game", "Preparar o jogo"),
                               ui::ButtonVariant::Primary, !any_busy && !game.unavailable && !st.setup_source_dir.empty(),
                               ui_design::Icon::Play)) {
                    ctrl.request_setup(slot);
                }
                if (st.changing_game_folder && game.readiness == GameReadiness::Ready) {
                    ui::same_row(ui::button_width(UI_TR("Cancel", "Cancelar"), false), ui_design::sc(ui_design::SP_2));
                    if (ui::button("##home_cancel_chg", UI_TR("Cancel", "Cancelar"), ui::ButtonVariant::Ghost)) {
                        ctrl.set_changing_game_folder(false);
                    }
                }
            }
            mem->SetFloat(hero_h, card_content_height());
        }
        ui::card_end();
    };

    auto render_session_summary_card = [&]() {
        if (top_min_h > 0.0f) {
            ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, top_min_h), ImVec2(FLT_MAX, FLT_MAX));
        }
        if (ui::card_begin("##home_summary_card", ImVec2(0, 0), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            ImVec2 hp = ImGui::GetCursorScreenPos();
            draw_summary_bars_icon(ImGui::GetWindowDrawList(), ImVec2(hp.x + ui_design::sc(8.0f), hp.y + ui_design::sc(9.0f)), ui_design::sc(14.0f),
                                   ui_design::to_u32(t.text_secondary));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(22.0f));
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Session Summary", "Resumo da sessão"));
            if (fonts.h2) ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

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

            // Clearly visible Active Gameplay Profile row (with one-click link to Enhancements)
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
            ImGui::AlignTextToFramePadding();
            const char *gp_lbl = UI_TR("Gameplay Profile", "Perfil de jogo");
            const float avail_row = ImGui::GetContentRegionAvail().x;
            ImGui::TextColored(t.text_muted, "%s", gp_lbl);

            std::string pbadge = format_profile_badge(profile);
            const char *chg_lbl = UI_TR("Change", "Alterar");
            const float chg_h = std::max(ui_design::sc(24.0f), ImGui::GetTextLineHeight() + ui_design::sc(8.0f));
            const float change_w = std::max(chg_h, ImGui::CalcTextSize(chg_lbl, nullptr, true).x + ui_design::sc(28.0f));
            const float badge_w = ImGui::CalcTextSize(pbadge.c_str(), nullptr, true).x + ui_design::sc(16.0f);
            const float gap_sp = ui_design::sc(ui_design::SP_2);
            const float controls_w = badge_w + gap_sp + change_w;
            const float label_w = ImGui::CalcTextSize(gp_lbl, nullptr, true).x;
            const float item_gap = std::max(ui_design::sc(ui_design::SP_3), ImGui::GetStyle().ItemSpacing.x);
            if (avail_row >= label_w + item_gap + controls_w) {
                ui::align_right(controls_w);
            }

            ui::badge(pbadge.c_str(), profile_tone(profile));
            if (badge_w + gap_sp + change_w <= avail_row) {
                ImGui::SameLine(0.0f, gap_sp);
            } else {
                ImGui::Spacing();
            }
            if (ui::button("##home_profile_btn", chg_lbl, ui::ButtonVariant::Ghost,
                           true, std::nullopt, change_w, chg_h)) {
                ctrl.navigate_to(NavSection::GameplayEnhancements);
            }
            mem->SetFloat(summary_h, card_content_height());
        }
        ui::card_end();
    };

    if (split_top) {
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ui_design::sc(ui_design::SP_2), 0.0f));
        if (ImGui::BeginTable("##home_top_tbl", 2,
                              ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##top_hero", ImGuiTableColumnFlags_WidthStretch, 0.64f);
            ImGui::TableSetupColumn("##top_summary", ImGuiTableColumnFlags_WidthStretch, 0.36f);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            render_active_game_card();
            ImGui::TableSetColumnIndex(1);
            render_session_summary_card();
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
    } else {
        render_active_game_card();
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
        render_session_summary_card();
    }

    // ------------------------------------------------------------------ 2. Contextual Alerts (Real States Only)
    if (st.update_recovery_blocked) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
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
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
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
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        ui::banner("##home_foreign", ui::SemanticTone::Danger,
                   UI_TR("Incompatible game files detected", "Arquivos de jogo incompatíveis detectados"),
                   !game.foreign_description.empty()
                       ? game.foreign_description.c_str()
                       : UI_TR("The installation folder contains files from another game and was not modified.",
                               "A pasta de instalação contém arquivos de outro jogo e não foi modificada."));
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // ------------------------------------------------------------------ 3. Lower 65 / 35 Workspace (Concept B)
    const bool two_col = avail_w >= ui_design::sc(760.0f);
    const float low_min_h = two_col ? std::max(mem->GetFloat(party_h), mem->GetFloat(actions_h)) : 0.0f;

    auto render_party_card = [&]() {
        float grown = 0.0f;  // (what the tiles took of the room beside the quick actions: not the party's own height)
        if (low_min_h > 0.0f) ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, low_min_h), ImVec2(FLT_MAX, FLT_MAX));
        if (ui::card_begin("##home_party_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Active Party", "Equipe ativa"));
            if (fonts.h2) ImGui::PopFont();

            const char *manage_lbl = UI_TR("Manage Party & Boxes", "Gerenciar Equipe e Caixas");
            const float btn_w = ImGui::CalcTextSize(manage_lbl).x + ui_design::sc(28.0f);
            ui::align_right(btn_w);
            if (ui::button("##home_open_pokemon", manage_lbl, ui::ButtonVariant::Secondary, !any_busy,
                           std::nullopt, 0.0f, ui_design::sc(28.0f))) {
                ctrl.navigate_to(NavSection::Pokemon);
            }

            if (save.exists && save.adventure.valid) {
                const auto &adv = save.adventure;
                std::string meta_line;
                auto append_part = [&](const std::string &part) {
                    if (part.empty()) return;
                    if (!meta_line.empty()) meta_line += "  ·  ";
                    meta_line += part;
                };
                if (!adv.trainer_name.empty()) append_part(adv.trainer_name);
                if (adv.has_playtime) {
                    char pt_buf[32];
                    std::snprintf(pt_buf, sizeof pt_buf, "%dh %02dm", adv.play_hours, adv.play_minutes);
                    append_part(pt_buf);
                }
                if (adv.has_pokedex) {
                    char dex_buf[64];
                    std::snprintf(dex_buf, sizeof dex_buf, "Pokédex %d/%d", adv.dex_caught, adv.dex_seen);
                    append_part(dex_buf);
                }
                if (adv.has_badges) {
                    char bdg_buf[48];
                    if (adv.titan_badges > 0 || adv.star_badges > 0) {
                        std::snprintf(bdg_buf, sizeof bdg_buf, "%s %d/8 (%d/18)",
                                      UI_TR("Badges", "Insígnias"), adv.gym_badges, adv.total_badges());
                    } else {
                        std::snprintf(bdg_buf, sizeof bdg_buf, "%s %d/8",
                                      UI_TR("Badges", "Insígnias"), adv.gym_badges);
                    }
                    append_part(bdg_buf);
                }
                if (!meta_line.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_1)));
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::TextColored(t.text_secondary, "%s", meta_line.c_str());
                    if (adv.has_badges && ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(UI_TR("Pokédex: %d caught / %d seen · Gyms: %d/8 · Titans: %d/5 · Team Star: %d/5",
                                                "Pokédex: %d capturados / %d vistos · Ginásios: %d/8 · Titãs: %d/5 · Team Star: %d/5"),
                                          adv.dex_caught, adv.dex_seen, adv.gym_badges, adv.titan_badges, adv.star_badges);
                    }
                    if (fonts.caption) ImGui::PopFont();
                }
            }

            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));

            if (party.empty()) {
                const char *empty_body =
                    save.exists ? UI_TR("Your save file has no party Pokémon yet. Launch the game or manage saves.",
                                        "Seu save ainda não tem Pokémon na equipe. Inicie o jogo ou gerencie seus saves.")
                                : UI_TR("No save file found for this game yet. Start playing or import an existing save.",
                                        "Nenhum save encontrado para este jogo ainda. Comece a jogar ou importe um save.");
                ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_canvas);
                ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_5), ui_design::sc(ui_design::SP_5)));
                if (ImGui::BeginChild("##home_party_empty_well", ImVec2(0.0f, 0.0f),
                                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                      ImGuiWindowFlags_NoScrollbar)) {
                    ImVec2 ep = ImGui::GetCursorScreenPos();
                    ui_design::draw_pokeball_fallback(ImGui::GetWindowDrawList(),
                                                      ImVec2(ep.x + ui_design::sc(14.0f), ep.y + ui_design::sc(14.0f)), ui_design::sc(12.0f));
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(36.0f));
                    ImGui::BeginGroup();
                    if (fonts.body) ImGui::PushFont(fonts.body);
                    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                    ImGui::TextWrapped("%s", empty_body);
                    ImGui::PopStyleColor();
                    if (fonts.body) ImGui::PopFont();
                    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                    if (ui::button("##home_empty_saves", UI_TR("Saves & Backups", "Saves e Backups"),
                                   ui::ButtonVariant::Secondary, !any_busy, ui_design::Icon::Restore)) {
                        ctrl.set_games_subtab(GamesSubTab::Saves);
                        ctrl.navigate_to(NavSection::Games);
                    }
                    ImGui::EndGroup();
                }
                ImGui::EndChild();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(2);
            } else {
                if (const PartyIconsNote note = cb.party_icons_note ? cb.party_icons_note() : PartyIconsNote{}; note.text) {
                    std::string msg = note.text;
                    if (note.exit_code) msg += " (" + std::to_string(note.exit_code) + ")";
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::PushStyleColor(ImGuiCol_Text, note.failed ? t.status_warning : t.text_secondary);
                    ImGui::TextWrapped("%s", msg.c_str());
                    ImGui::PopStyleColor();
                    if (fonts.caption) ImGui::PopFont();
                    if (note.failed && cb.retry_party_icons &&
                        ui::button("##home_party_icons_retry", UI_TR("Try again", "Tentar de novo"), ui::ButtonVariant::Secondary,
                                   true, ui_design::Icon::Refresh, 0.0f, ui_design::sc(28.0f)))
                        cb.retry_party_icons();
                    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                }
                const float grid_w = ImGui::GetContentRegionAvail().x;
                const int cols = (grid_w >= ui_design::sc(540.0f)) ? 3 : 2;
                const float gap = ui_design::sc(ui_design::SP_3);
                const float tile_w = std::floor((grid_w - gap * (cols - 1)) / cols);
                // (as tall as the quick actions beside them: the picture above, its name and level under it)
                const float own_h = std::floor(std::clamp(tile_w * 0.62f, ui_design::sc(134.0f), ui_design::sc(168.0f)));
                const int rows = (6 + cols - 1) / cols;
                const float more = low_min_h > 0.0f && mem->GetFloat(party_h) > 0.0f
                                       ? std::floor(std::clamp((low_min_h - mem->GetFloat(party_h)) / rows, 0.0f, ui_design::sc(48.0f))) : 0.0f;
                const float tile_h = own_h + more;
                grown = more * rows;
                const float rad_md = ui_design::sc(ui_design::RAD_MD);
                ImDrawList *dl = ImGui::GetWindowDrawList();

                for (int i = 0; i < 6; i++) {
                    if (i % cols != 0) ImGui::SameLine(0.0f, gap);
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    ImVec2 b(p.x + tile_w, p.y + tile_h);
                    ImGui::Dummy(ImVec2(tile_w, tile_h));

                    const bool filled = (i < static_cast<int>(party.size()));
                    const bool is_shiny = filled && party[static_cast<size_t>(i)].shiny;
                    dl->AddRectFilled(p, b, ui_design::to_u32(filled ? t.surface_2 : t.bg_canvas), rad_md);
                    if (is_shiny) {
                        const ImU32 sw_hi = ui_design::to_u32(ui_design::with_alpha(t.status_warning, 0.11f));
                        const ImU32 sw_lo = ui_design::to_u32(ui_design::with_alpha(t.status_warning, 0.0f));
                        dl->AddRectFilledMultiColor(ImVec2(p.x + ui_design::sc(2.0f), p.y + ui_design::sc(2.0f)),
                                                    ImVec2(b.x - ui_design::sc(2.0f), b.y - ui_design::sc(2.0f)),
                                                    sw_lo, sw_hi, sw_lo, sw_lo);
                    }
                    if (filled) {
                        dl->AddLine(ImVec2(p.x + rad_md, p.y + 1.0f),
                                    ImVec2(b.x - rad_md, p.y + 1.0f),
                                    ui_design::to_u32(t.surface_sheen), 1.0f);
                    }
                    const ImVec4 tile_border = is_shiny ? ui_design::with_alpha(t.status_warning, 0.45f)
                                             : filled   ? t.border_strong
                                                        : t.border_subtle;
                    dl->AddRect(p, b, ui_design::to_u32(tile_border), rad_md, 0, 1.0f);

                    if (filled) {
                        const auto &mon = party[static_cast<size_t>(i)];
                        const float text_h = ui_design::sc(46.0f);
                        const float spr = std::min(tile_h - text_h, tile_w - ui_design::sc(16.0f));
                        const ImVec2 spr_a(std::floor(p.x + (tile_w - spr) * 0.5f), p.y + ui_design::sc(4.0f));
                        const ImVec2 spr_b(spr_a.x + spr, spr_a.y + spr);
                        uint64_t tid = cb.lookup_party_icon
                                           ? cb.lookup_party_icon(mon.species, mon.form, mon.shiny, mon.egg)
                                           : 0;
                        if (tid != 0) {
                            dl->AddImage(static_cast<ImTextureID>(tid), spr_a, spr_b);
                        } else {
                            ui_design::draw_pokeball_fallback(
                                dl, ImVec2(spr_a.x + spr * 0.5f, spr_a.y + spr * 0.5f), ui_design::sc(24.0f));
                        }

                        ImFont *nf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                        ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
                        const float nfsz = nf->FontSize * ImGui::GetIO().FontGlobalScale;
                        const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
                        const auto centred = [&](ImFont *f, float fsz, float y, ImVec4 col, const char *txt) {
                            const float room = tile_w - ui_design::sc(16.0f);
                            const float x = p.x + ui_design::sc(8.0f) + std::max(0.0f, (room - f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, txt).x) * 0.5f);
                            dl->PushClipRect(ImVec2(p.x + ui_design::sc(8.0f), p.y), ImVec2(b.x - ui_design::sc(8.0f), b.y), true);
                            dl->AddText(f, fsz, ImVec2(std::floor(x), y), ui_design::to_u32(col), txt);
                            dl->PopClipRect();
                        };
                        char lvl_buf[24];
                        std::snprintf(lvl_buf, sizeof lvl_buf, "%s %d", UI_TR("Lv.", "Nv."), mon.level);
                        centred(nf, nfsz, b.y - ui_design::sc(43.0f), t.text_primary, mon.name.c_str());
                        centred(cf, cfsz, b.y - ui_design::sc(22.0f), t.text_secondary, lvl_buf);

                        if (mon.shiny) {
                            ui_design::draw_shiny_sparkles(dl, ImVec2(b.x - ui_design::sc(18.0f), p.y + ui_design::sc(10.0f)),
                                                           ui_design::ui_scale(), ui_design::to_u32(t.status_warning));
                        }
                    } else {
                        const char *empty_lbl = UI_TR("Empty", "Vazio");
                        ImVec2 esz = ImGui::CalcTextSize(empty_lbl);
                        dl->AddText(ImVec2(p.x + (tile_w - esz.x) * 0.5f, p.y + (tile_h - esz.y) * 0.5f),
                                    ui_design::to_u32(t.text_disabled), empty_lbl);
                    }
                }
            }
            mem->SetFloat(party_h, card_content_height() - grown);
        }
        ui::card_end();
    };

    auto render_actions_card = [&]() {
        if (low_min_h > 0.0f) ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, low_min_h), ImVec2(FLT_MAX, FLT_MAX));
        if (ui::card_begin("##home_actions_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            ImVec2 hp = ImGui::GetCursorScreenPos();
            draw_pulse_icon(ImGui::GetWindowDrawList(), ImVec2(hp.x + ui_design::sc(8.0f), hp.y + ui_design::sc(9.0f)), ui_design::sc(14.0f),
                            ui_design::to_u32(t.focus_ring));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(22.0f));
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Status & Quick Actions", "Status e Ações Rápidas"));
            if (fonts.h2) ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));

            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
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
            ImGui::PopStyleVar();

            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));

            // Concise health / update indicator pill footer (real state only)
            ImVec4 dot_col = t.status_success;
            std::string status_txt = UI_TR("No alerts · Up to date", "Sem alertas · Atualizado");
            if (st.update_recovery_blocked) {
                dot_col = t.status_danger;
                status_txt = UI_TR("Update recovery required", "Recuperação necessária");
            } else if (st.update_available) {
                dot_col = t.status_warning;
                status_txt = std::string(UI_TR("Update available: ", "Atualização disponível: ")) + st.update_latest_tag;
            } else if (game.readiness != GameReadiness::Ready) {
                dot_col = (game.readiness == GameReadiness::NeedsRebuild ||
                           game.readiness == GameReadiness::ResumableBuild)
                              ? t.status_warning
                              : t.status_info;
                status_txt = readiness_label(game.readiness, this_busy);
            }

            ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
            const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
            const ImVec2 tsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, status_txt.c_str());
            const float pill_h = ui_design::sc(26.0f);
            const float avail_x = ImGui::GetContentRegionAvail().x;
            const float pill_w = std::min(avail_x, tsz.x + ui_design::sc(32.0f));
            ImVec2 pp = ImGui::GetCursorScreenPos();
            ImVec2 pb(pp.x + pill_w, pp.y + pill_h);
            ImGui::Dummy(ImVec2(pill_w, pill_h));
            ImDrawList *dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pp, pb, ui_design::to_u32(ui_design::with_alpha(dot_col, 0.14f)), ui_design::sc(ui_design::RAD_MD));
            dl->AddRect(pp, pb, ui_design::to_u32(ui_design::with_alpha(dot_col, 0.36f)), ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
            dl->AddCircleFilled(ImVec2(pp.x + ui_design::sc(12.0f), pp.y + pill_h * 0.5f), ui_design::scf(3.8f), ui_design::to_u32(dot_col), 12);
            dl->PushClipRect(ImVec2(pp.x + ui_design::sc(21.0f), pp.y), ImVec2(pb.x - ui_design::sc(8.0f), pb.y), true);
            dl->AddText(cf, cfsz, ImVec2(pp.x + ui_design::sc(22.0f), pp.y + (pill_h - tsz.y) * 0.5f),
                        ui_design::to_u32(dot_col), status_txt.c_str());
            dl->PopClipRect();
            mem->SetFloat(actions_h, card_content_height());
        }
        ui::card_end();
    };

    if (two_col) {
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ui_design::sc(ui_design::SP_2), 0.0f));
        if (ImGui::BeginTable("##home_lower_tbl", 2,
                              ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("##lower_party", ImGuiTableColumnFlags_WidthStretch, 0.64f);
            ImGui::TableSetupColumn("##lower_actions", ImGuiTableColumnFlags_WidthStretch, 0.36f);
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
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
        render_actions_card();
    }
}

}  // namespace launcher::views
