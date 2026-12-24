#include "app_shell.h"

#include "enhancements_view.h"
#include "settings_view.h"
#include "updates_view.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../components/dialogs.h"
#include "../components/game_switcher.h"
#include "../components/primitives.h"
#include "../components/toast_overlay.h"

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

struct NavSpec {
    NavSection section;
    ui_design::Icon icon;
    const char *label_en;
    const char *label_pt;
    const char *id;
};

bool nav_item_row(const NavSpec &spec, bool active, bool enabled, bool collapsed,
                  bool is_scarlet, bool show_dot, const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 38.0f;

    ImGui::BeginDisabled(!enabled);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(spec.id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool focused = ImGui::IsItemFocused();
    ImGui::EndDisabled();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    if (active) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_2), ui_design::RAD_MD);
        // Concept A signature: crisp 3 px left Scarlet/Violet active indicator bar
        dl->AddRectFilled(ImVec2(pos.x, pos.y + 4.0f), ImVec2(pos.x + 3.0f, b.y - 4.0f),
                          ui_design::game_accent_u32(is_scarlet), 2.0f);
    } else if (hovered && enabled) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_hover), ui_design::RAD_MD);
    }
    if (focused && enabled) {
        dl->AddRect(ImVec2(pos.x - 1.0f, pos.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                    ui_design::to_u32(t.focus_ring), ui_design::RAD_MD + 1.0f, 0, 2.0f);
    }

    ImVec4 icon_col = active ? t.text_primary : (hovered ? t.text_primary : t.text_secondary);
    ImVec4 text_col = active ? t.text_primary : (hovered ? t.text_primary : t.text_secondary);
    if (!enabled) {
        icon_col.w *= 0.4f;
        text_col.w *= 0.4f;
    }

    const float cy = pos.y + h * 0.5f;
    const float icon_cx = collapsed ? (pos.x + w * 0.5f) : (pos.x + 22.0f);
    ui_design::draw_icon(dl, spec.icon, ImVec2(icon_cx, cy), 17.0f, ui_design::to_u32(icon_col));

    const char *label = UI_TR(spec.label_en, spec.label_pt);
    if (!collapsed) {
        ImFont *f = (active && fonts.body_bold) ? fonts.body_bold : ImGui::GetFont();
        const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
        ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, label);
        dl->PushClipRect(ImVec2(pos.x + 38.0f, pos.y), ImVec2(b.x - (show_dot ? 20.0f : 8.0f), b.y), true);
        dl->AddText(f, fsz, ImVec2(pos.x + 40.0f, cy - tsz.y * 0.5f), ui_design::to_u32(text_col), label);
        dl->PopClipRect();
    } else if (hovered) {
        ImGui::SetTooltip("%s", label);
    }

    if (show_dot) {
        const ImVec2 dot_c = collapsed ? ImVec2(b.x - 10.0f, pos.y + 10.0f)
                                       : ImVec2(b.x - 12.0f, cy);
        dl->AddCircleFilled(dot_c, 4.0f, ui_design::to_u32(t.status_warning), 10);
    }

    return enabled && clicked;
}

void render_language_switcher(LauncherController &ctrl, bool collapsed, const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    const int cur = ctrl.state().ui_lang;
    static const struct { const char *code; int lang; } kLangs[4] = {
        {"EN", UI_LANG_EN},
        {"PT", UI_LANG_PT},
        {"ES", UI_LANG_ES},
        {"\xe4\xb8\xad\xe6\x96\x87", UI_LANG_ZH},
    };

    const char *cur_code = "EN";
    int cur_idx = 0;
    for (int i = 0; i < 4; i++) {
        if (kLangs[i].lang == cur) {
            cur_code = kLangs[i].code;
            cur_idx = i;
            break;
        }
    }

    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 32.0f;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    if (collapsed) {
        bool clicked = ui_invisible_button("##lang_cycle", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
        bool hovered = ImGui::IsItemHovered();
        bool focused = ImGui::IsItemFocused();
        ImVec2 b(pos.x + w, pos.y + h);
        dl->AddRectFilled(pos, b, ui_design::to_u32(hovered ? t.surface_hover : t.surface_2), ui_design::RAD_MD);
        dl->AddRect(pos, b, ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);
        if (focused) {
            dl->AddRect(ImVec2(pos.x - 1.0f, pos.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                        ui_design::to_u32(t.focus_ring), ui_design::RAD_MD + 1.0f, 0, 2.0f);
        }
        ImFont *f = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
        ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cur_code);
        dl->AddText(f, fsz, ImVec2(pos.x + (w - tsz.x) * 0.5f, pos.y + (h - tsz.y) * 0.5f),
                    ui_design::to_u32(t.text_primary), cur_code);
        if (hovered) ImGui::SetTooltip("%s", UI_TR("Switch language", "Trocar idioma"));
        if (clicked) ctrl.set_ui_language(kLangs[(cur_idx + 1) % 4].lang);
        return;
    }

    // Expanded segmented pill (EN | PT | ES | 中文)
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ui_design::to_u32(t.surface_2), ui_design::RAD_MD);
    dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), ui_design::to_u32(t.border_subtle), ui_design::RAD_MD, 0, 1.0f);

    const float pad = 3.0f;
    const float seg_w = (w - pad * 2.0f) * 0.25f;
    ImFont *f = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;

    for (int i = 0; i < 4; i++) {
        ImVec2 a(pos.x + pad + i * seg_w, pos.y + pad);
        ImVec2 b(a.x + seg_w, pos.y + h - pad);
        const bool on = (kLangs[i].lang == cur);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(400 + i);
        bool clicked = ui_invisible_button("##lang_opt", ImVec2(seg_w, h - pad * 2.0f), ImGuiButtonFlags_EnableNav);
        bool hovered = ImGui::IsItemHovered();
        bool focused = ImGui::IsItemFocused();
        ImGui::PopID();

        if (on) {
            dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_active), ui_design::RAD_SM);
            dl->AddRect(a, b, ui_design::to_u32(t.border_strong), ui_design::RAD_SM, 0, 1.0f);
        } else if (hovered) {
            dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_hover), ui_design::RAD_SM);
        }
        if (focused) {
            dl->AddRect(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                        ui_design::to_u32(t.focus_ring), ui_design::RAD_SM + 1.0f, 0, 2.0f);
        }

        ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, kLangs[i].code);
        dl->AddText(f, fsz, ImVec2(a.x + (seg_w - tsz.x) * 0.5f, a.y + (b.y - a.y - tsz.y) * 0.5f),
                    ui_design::to_u32(on ? t.text_primary : t.text_muted), kLangs[i].code);
        if (clicked && !on) {
            ctrl.set_ui_language(kLangs[i].lang);
        }
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(w, h));
}

void handle_shell_shortcuts(LauncherController &ctrl, bool input_captured) {
    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (input_captured || popup_open) return;

    const auto &st = ctrl.state();
    const ImGuiIO &io = ImGui::GetIO();

    // Ctrl+1..7 jumps directly to top-level sections
    if (io.KeyCtrl) {
        const ImGuiKey keys[7] = {
            ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4,
            ImGuiKey_5, ImGuiKey_6, ImGuiKey_7,
        };
        for (int i = 0; i < 7; i++) {
            if (ImGui::IsKeyPressed(keys[i], false)) {
                ctrl.navigate_to(static_cast<NavSection>(i));
                return;
            }
        }
    }

    // L1 / R1 and Q / E cycle top-level sections (Settings keeps L1/R1 for its own sub-tabs)
    if (st.active_section != NavSection::Settings) {
        int step = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false)) step = 1;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false)) step = -1;
        if (step != 0) {
            const int n = static_cast<int>(NavSection::Count);
            int cur = static_cast<int>(st.active_section);
            for (int tries = 0; tries < n; tries++) {
                cur = (cur + step + n) % n;
                if (ctrl.navigate_to(static_cast<NavSection>(cur))) break;
            }
            return;
        }
    }

    // Esc / Gamepad B returns to Home from native sections (except Settings, which may consume
    // Back inside Controls -> Configure inputs; handle_shell_back_shortcut() runs after rendering).
    const bool immediate_back_section =
        st.active_section == NavSection::Games ||
        st.active_section == NavSection::GameplayEnhancements ||
        st.active_section == NavSection::UpdatesDiagnostics;
    if (immediate_back_section &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
        ctrl.navigate_to(NavSection::Home);
    }
}

void render_confirm_modal_host(LauncherController &ctrl) {
    const auto &cm = ctrl.state().confirm_modal;
    if (cm.kind == PendingConfirmKind::None) return;

    const char *popup_id = (cm.kind == PendingConfirmKind::DeleteGameFiles) ? "##shell_confirm_delete"
                         : (cm.kind == PendingConfirmKind::RestoreBackup)   ? "##shell_confirm_restore"
                         : (cm.kind == PendingConfirmKind::InstallUpdate)   ? "##shell_confirm_install_update"
                                                                            : "##shell_confirm_clear_cache";
    if (cm.open_requested) {
        ImGui::OpenPopup(popup_id);
        ctrl.clear_confirm_open_flag();
    }

    ui::ConfirmResult res = ui::ConfirmResult::Open;
    if (cm.kind == PendingConfirmKind::DeleteGameFiles) {
        std::string title = std::string(UI_TR("Delete ", "Apagar ")) +
                            slot_display_name(cm.target_slot) +
                            UI_TR(" game files?", " arquivos do jogo?");
        std::string body = std::string(UI_TR("Removes extracted game files and compiled code from ",
                                             "Remove os arquivos extraídos e o código compilado de ")) +
                           ctrl.state().games[slot_index(cm.target_slot)].install_dir + ".";
        res = ui::confirm_modal(popup_id, title.c_str(), body.c_str(),
                                UI_TR("Delete Files", "Apagar arquivos"),
                                UI_TR("Cancel", "Cancelar"), true,
                                UI_TR("Your saves, mods, settings, and Gameplay Profile will not be touched.",
                                      "Seus saves, mods, configurações e Perfil de Jogo não serão alterados."));
    } else if (cm.kind == PendingConfirmKind::ClearBuildCache) {
        res = ui::confirm_modal(popup_id,
                                UI_TR("Clear shared build cache?", "Limpar cache de compilação compartilhado?"),
                                UI_TR("Deletes cached compiled object files so the next build compiles from scratch.",
                                      "Apaga os arquivos objeto em cache para que a próxima compilação comece do zero."),
                                UI_TR("Clear Cache", "Limpar cache"),
                                UI_TR("Cancel", "Cancelar"), true,
                                UI_TR("Your saves, mods, and extracted game files will not be touched.",
                                      "Seus saves, mods e arquivos extraídos do jogo não serão alterados."));
    } else if (cm.kind == PendingConfirmKind::RestoreBackup) {
        std::string body = std::string(UI_TR("Restores the backup from ", "Restaura o backup de ")) +
                           cm.target_label + " (" + slot_display_name(cm.target_slot) + ").";
        res = ui::confirm_modal(popup_id,
                                UI_TR("Restore this backup?", "Restaurar este backup?"),
                                body.c_str(),
                                UI_TR("Restore", "Restaurar"),
                                UI_TR("Cancel", "Cancelar"), false,
                                UI_TR("The save you have now becomes a backup too.",
                                      "O save que você tem agora também vira um backup."));
    } else if (cm.kind == PendingConfirmKind::InstallUpdate) {
        const auto &us = ctrl.state().updater_snapshot;
        const bool is_win = (us.install_kind == UPD_INSTALL_WINDOWS_ZIP);
        const uint64_t bytes = is_win ? us.windows_asset_size : us.linux_asset_size;
        char mb_buf[32];
        if (bytes > 0) std::snprintf(mb_buf, sizeof mb_buf, "%.1f MB", static_cast<double>(bytes) / 1e6);
        else std::snprintf(mb_buf, sizeof mb_buf, "—");
        std::string title = std::string(UI_TR("Download & install ", "Baixar e instalar ")) +
                            (!cm.target_label.empty() ? cm.target_label : us.latest_tag) + "?";
        std::string body = is_win
                               ? (std::string(UI_TR("Downloads the Windows update archive (",
                                                    "Baixa o pacote de atualização do Windows (")) +
                                  mb_buf +
                                  UI_TR("), verifies its SHA-256 checksum, and stages it for restart.",
                                        "), verifica o checksum SHA-256 e prepara para reiniciar."))
                               : (std::string(UI_TR("Downloads the Linux AppImage (",
                                                    "Baixa o AppImage do Linux (")) +
                                  mb_buf +
                                  UI_TR("), verifies its SHA-256 checksum, and stages it for restart.",
                                        "), verifica o checksum SHA-256 e prepara para reiniciar."));
        res = ui::confirm_modal(popup_id, title.c_str(), body.c_str(),
                                UI_TR("Download", "Baixar"),
                                UI_TR("Cancel", "Cancelar"), false,
                                UI_TR("Saves, settings, mods and compiled game data are never modified.",
                                      "Saves, configurações, mods e dados compilados do jogo nunca são modificados."));
    }

    if (res == ui::ConfirmResult::Confirmed) {
        ctrl.confirm_pending_modal();
    } else if (res == ui::ConfirmResult::Cancelled) {
        ctrl.cancel_pending_modal();
    }
}

}  // namespace

void render_app_shell(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const AppShellCallbacks &cb, bool draw_toasts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);
    const bool shell_busy = st.build.busy || st.maintenance_busy || st.save_op_busy;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;

    const bool input_captured = cb.is_input_captured ? cb.is_input_captured() : false;
    handle_shell_shortcuts(ctrl, input_captured);

    const bool collapsed = ds.x < ui_design::SIDEBAR_COLLAPSE_BREAKPOINT;
    const float sidebar_w = collapsed ? ui_design::SIDEBAR_COLLAPSED_WIDTH : ui_design::SIDEBAR_WIDTH;
    const float status_h = ui_design::STATUS_BAR_HEIGHT;
    const float main_h = std::max(100.0f, ds.y - status_h);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ds);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, t.bg_canvas);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);

    const ImGuiWindowFlags root_flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoScrollbar;

    if (ImGui::Begin("##pokev_app_shell", nullptr, root_flags)) {
        ImDrawList *root_dl = ImGui::GetWindowDrawList();

        // ---------------------------------------------------------- 1. Left Navigation Rail
        ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(collapsed ? 10.0f : 14.0f, 16.0f));
        if (ImGui::BeginChild("##shell_sidebar", ImVec2(sidebar_w, main_h), false,
                              ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar |
                                  ImGuiWindowFlags_NoScrollWithMouse)) {
            ImDrawList *sdl = ImGui::GetWindowDrawList();

            // Brand header (split Scarlet/Violet V mark)
            ImVec2 bp = ImGui::GetCursorScreenPos();
            const float icon_sz = 30.0f;
            if (collapsed) {
                const float avail = ImGui::GetContentRegionAvail().x;
                ui_design::draw_brand_v_icon(sdl, ImVec2(bp.x + avail * 0.5f, bp.y + icon_sz * 0.5f), icon_sz);
                ImGui::Dummy(ImVec2(avail, icon_sz + 6.0f));
            } else {
                ui_design::draw_brand_v_icon(sdl, ImVec2(bp.x + icon_sz * 0.5f, bp.y + icon_sz * 0.5f), icon_sz);
                ImGui::Dummy(ImVec2(icon_sz + 10.0f, icon_sz));
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::BeginGroup();
                if (fonts.h2) ImGui::PushFont(fonts.h2);
                ImGui::TextColored(t.text_primary, "PokeV-Recomp");
                if (fonts.h2) ImGui::PopFont();
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                ImGui::TextColored(t.text_muted, "%s", st.current_version.c_str());
                if (fonts.caption) ImGui::PopFont();
                ImGui::EndGroup();
                ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));
            }

            // Persistent Scarlet/Violet Game Context Switcher
            if (collapsed) {
                const float aw = ImGui::GetContentRegionAvail().x;
                ImVec2 sp = ImGui::GetCursorScreenPos();
                ImGui::BeginDisabled(shell_busy);
                bool tog = ui_invisible_button("##rail_slot_toggle", ImVec2(aw, 32.0f),
                                               ImGuiButtonFlags_EnableNav);
                bool hov = ImGui::IsItemHovered();
                ImGui::EndDisabled();
                sdl->AddRectFilled(sp, ImVec2(sp.x + aw, sp.y + 32.0f),
                                   ui_design::game_tint_u32(is_scarlet), ui_design::RAD_MD);
                sdl->AddRect(sp, ImVec2(sp.x + aw, sp.y + 32.0f),
                             ui_design::game_accent_u32(is_scarlet), ui_design::RAD_MD, 0, 1.0f);
                const char *ch = is_scarlet ? "S" : "V";
                ImVec2 csz = ImGui::CalcTextSize(ch);
                sdl->AddText(ImVec2(sp.x + (aw - csz.x) * 0.5f, sp.y + (32.0f - csz.y) * 0.5f),
                             ui_design::to_u32(t.text_primary), ch);
                if (hov) ImGui::SetTooltip("%s", slot_display_name(st.active_game));
                if (tog && !shell_busy) {
                    ctrl.switch_active_game(is_scarlet ? GameSlot::Violet : GameSlot::Scarlet);
                }
            } else {
                GameSlot cur_slot = st.active_game;
                if (ui::game_switcher("##rail_switcher", &cur_slot, !shell_busy, true)) {
                    ctrl.switch_active_game(cur_slot);
                }
            }

            ui::divider(ui_design::SP_3);

            // 7 Primary Navigation Sections
            static const NavSpec kNav[7] = {
                {NavSection::Home, ui_design::Icon::Home, "Home", "Início", "##nav_home"},
                {NavSection::Games, ui_design::Icon::Games, "Games", "Jogos", "##nav_games"},
                {NavSection::Pokemon, ui_design::Icon::Pokemon, "Pokémon", "Pokémon", "##nav_pokemon"},
                {NavSection::GameplayEnhancements, ui_design::Icon::Enhancements, "Enhancements", "Aprimoramentos",
                 "##nav_enhancements"},
                {NavSection::Tools, ui_design::Icon::Tools, "Tools", "Ferramentas", "##nav_tools"},
                {NavSection::Settings, ui_design::Icon::Settings, "Settings", "Configurações", "##nav_settings"},
                {NavSection::UpdatesDiagnostics, ui_design::Icon::Updates, "Updates",
                 "Atualizações", "##nav_updates"},
            };

            for (const auto &spec : kNav) {
                const bool active = (st.active_section == spec.section);
                const bool enabled =
                    !st.build.busy || (spec.section != NavSection::Pokemon && spec.section != NavSection::Settings);
                const bool dot = (spec.section == NavSection::UpdatesDiagnostics && st.update_available);
                if (nav_item_row(spec, active, enabled, collapsed, is_scarlet, dot, fonts)) {
                    ctrl.navigate_to(spec.section);
                }
                ImGui::Dummy(ImVec2(0.0f, 2.0f));
            }

            // Bottom-left Language Switcher (Concept A signature)
            const float footer_y = main_h - 48.0f;
            if (ImGui::GetCursorPosY() < footer_y) {
                ImGui::SetCursorPosY(footer_y);
            }
            render_language_switcher(ctrl, collapsed, fonts);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        // Sidebar right border hairline
        root_dl->AddLine(ImVec2(sidebar_w, 0.0f), ImVec2(sidebar_w, main_h),
                         ui_design::to_u32(t.border_subtle), 1.0f);

        // ---------------------------------------------------------- 2. Main Content Workspace
        const float content_w = std::max(200.0f, ds.x - sidebar_w);
        const bool is_native_view =
            st.active_section == NavSection::Home ||
            st.active_section == NavSection::Games ||
            st.active_section == NavSection::GameplayEnhancements ||
            st.active_section == NavSection::Settings ||
            st.active_section == NavSection::UpdatesDiagnostics;

        ImGui::SetCursorPos(ImVec2(sidebar_w, 0.0f));
        if (is_native_view) {
            const bool fill_height_view = (st.active_section == NavSection::Settings);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::SP_6, ui_design::SP_6));
            if (ImGui::BeginChild("##shell_content", ImVec2(content_w, main_h), false,
                                  ImGuiWindowFlags_AlwaysUseWindowPadding |
                                      (fill_height_view ? (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse) : 0))) {
                const float inner_w = ImGui::GetContentRegionAvail().x;
                const float inner_h = ImGui::GetContentRegionAvail().y;
                const float clamped_w = std::min(inner_w, ui_design::CONTENT_MAX_WIDTH);
                const float side_pad = std::max(0.0f, std::floor((inner_w - clamped_w) * 0.5f));
                if (side_pad > 0.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + side_pad);

                if (fill_height_view) {
                    ImGui::BeginChild("##shell_fill_col", ImVec2(clamped_w, std::max(360.0f, inner_h)),
                                      false,
                                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                          ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NavFlattened);
                    render_settings_view(ctrl, fonts, input_captured);
                    ImGui::EndChild();
                } else {
                    ImGui::BeginChild("##shell_center_col", ImVec2(clamped_w, 0.0f),
                                      ImGuiChildFlags_AutoResizeY,
                                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
                    if (st.active_section == NavSection::Home) {
                        render_home_view(ctrl, fonts, cb.home);
                    } else if (st.active_section == NavSection::Games) {
                        render_games_view(ctrl, fonts, cb.games);
                    } else if (st.active_section == NavSection::GameplayEnhancements) {
                        render_enhancements_view(ctrl, fonts);
                    } else if (st.active_section == NavSection::UpdatesDiagnostics) {
                        render_updates_view(ctrl, fonts);
                    }
                    ImGui::EndChild();
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        } else {
            // Host for M3-pending legacy views (Pokémon, Tools, Settings, Updates & Diagnostics)
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            if (ImGui::BeginChild("##shell_legacy_host", ImVec2(content_w, main_h), false,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                float top_used = 0.0f;
                if (st.active_section == NavSection::Tools) {
                    ImGui::SetCursorPos(ImVec2(ui_design::SP_6, ui_design::SP_5));
                    ImGui::BeginChild("##tools_hdr", ImVec2(content_w - ui_design::SP_6 * 2.0f, 76.0f), false,
                                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
                    if (fonts.h1) ImGui::PushFont(fonts.h1);
                    ImGui::TextColored(t.text_primary, "%s", UI_TR("Tools", "Ferramentas"));
                    if (fonts.h1) ImGui::PopFont();
                    const char *subtabs[3] = {
                        UI_TR("Mods", "Mods"),
                        UI_TR("Cheats", "Cheats"),
                        UI_TR("HD Textures & Files", "Texturas HD e Arquivos"),
                    };
                    int cur_tab = (st.tools_tab == ToolsSubTab::Cheats) ? 1
                                : (st.tools_tab == ToolsSubTab::HdTextures) ? 2 : 0;
                    if (ui::subtab_bar("##tools_subtabs", subtabs, 3, &cur_tab, is_scarlet)) {
                        ctrl.set_tools_subtab(cur_tab == 1 ? ToolsSubTab::Cheats
                                            : cur_tab == 2 ? ToolsSubTab::HdTextures
                                                           : ToolsSubTab::Mods);
                    }
                    ImGui::EndChild();
                    top_used = 92.0f;
                }

                if (cb.render_legacy_section) {
                    cb.render_legacy_section(st.active_section,
                                             ImVec2(sidebar_w, top_used),
                                             ImVec2(content_w, std::max(100.0f, main_h - top_used)));
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }

        // ---------------------------------------------------------- 3. Bottom Status / Task Bar (36 px)
        const ImVec2 bar_a(0.0f, main_h);
        const ImVec2 bar_b(ds.x, ds.y);
        root_dl->AddRectFilled(bar_a, bar_b, ui_design::to_u32(t.bg_sidebar));
        root_dl->AddLine(bar_a, ImVec2(ds.x, main_h), ui_design::to_u32(t.border_subtle), 1.0f);

        const auto &active_game = st.games[slot_index(st.active_game)];
        ImVec4 dot_col = t.status_success;
        std::string left_msg;
        if (st.build.busy) {
            dot_col = t.status_info;
            char bbuf[128];
            int pct = static_cast<int>(std::clamp(st.build.progress, 0.0f, 1.0f) * 100.0f + 0.5f);
            std::snprintf(bbuf, sizeof bbuf, "%s %s (%d%%)...",
                          UI_TR("Compiling", "Compilando"),
                          slot_display_name(st.build.target_slot), pct);
            left_msg = bbuf;
        } else if (st.save_op_busy) {
            dot_col = t.status_info;
            left_msg = UI_TR("Save operation in progress...", "Operação de save em andamento...");
        } else if (st.maintenance_busy) {
            dot_col = t.status_info;
            left_msg = UI_TR("Updating game files...", "Atualizando arquivos do jogo...");
        } else if (st.update_recovery_blocked) {
            dot_col = t.status_danger;
            left_msg = UI_TR("Update recovery required — Play disabled",
                             "Recuperação de atualização necessária — Jogar desativado");
        } else if (active_game.readiness == GameReadiness::Ready) {
            dot_col = t.status_success;
            left_msg = std::string(UI_TR("Ready", "Pronto")) + " · " +
                       slot_display_name(st.active_game) + " (" +
                       (st.backend_name.empty() ? "Vulkan" : st.backend_name) + ")";
        } else {
            dot_col = t.status_warning;
            left_msg = std::string(slot_display_name(st.active_game)) + " · " +
                       UI_TR("Setup required", "Configuração necessária");
        }

        const float bar_cy = main_h + status_h * 0.5f;
        root_dl->AddCircleFilled(ImVec2(16.0f, bar_cy), 4.0f, ui_design::to_u32(dot_col), 12);
        ImFont *cap = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float cap_sz = cap->FontSize * ImGui::GetIO().FontGlobalScale;
        ImVec2 lsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, left_msg.c_str());
        root_dl->AddText(cap, cap_sz, ImVec2(28.0f, bar_cy - lsz.y * 0.5f),
                         ui_design::to_u32(t.text_secondary), left_msg.c_str());

        // Right-aligned update status (clickable to open Updates notes/install modal)
        std::string right_msg;
        ImVec4 right_col = t.text_muted;
        if (st.update_suppressed) {
            right_msg = st.current_version;
        } else if (st.update_available) {
            right_msg = std::string(UI_TR("Update available: ", "Atualização disponível: ")) + st.update_latest_tag;
            right_col = t.status_warning;
        } else if (st.update_checking) {
            right_msg = UI_TR("Checking for updates...", "Verificando atualizações...");
        } else {
            right_msg = st.current_version + " · " + UI_TR("Up to date", "Atualizado");
        }

        ImVec2 rsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, right_msg.c_str());
        const float rx = ds.x - 16.0f - rsz.x;
        ImGui::SetCursorScreenPos(ImVec2(rx - 4.0f, main_h + 4.0f));
        if (ui_invisible_button("##status_upd_btn", ImVec2(rsz.x + 8.0f, status_h - 8.0f),
                                ImGuiButtonFlags_EnableNav)) {
            if (!st.update_suppressed) {
                ctrl.set_updates_subtab(UpdatesSubTab::Updates);
                ctrl.navigate_to(NavSection::UpdatesDiagnostics);
            }
        }
        const bool upd_hov = ImGui::IsItemHovered() && !st.update_suppressed;
        root_dl->AddText(cap, cap_sz, ImVec2(rx, bar_cy - rsz.y * 0.5f),
                         ui_design::to_u32(upd_hov ? t.text_primary : right_col), right_msg.c_str());

        // Centralized confirmation dialogs
        render_confirm_modal_host(ctrl);
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();

    // Non-blocking toast overlay above bottom status bar
    if (draw_toasts) {
        render_app_shell_toasts(ctrl);
    }
}

void render_app_shell_toasts(LauncherController &ctrl) {
    ui::draw_toast_overlay(ctrl.notifications(), ui_design::STATUS_BAR_HEIGHT);
}

void handle_shell_back_shortcut(LauncherController &ctrl, bool input_captured) {
    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (input_captured || popup_open) return;

    const auto &st = ctrl.state();
    const bool immediate_back_section =
        st.active_section == NavSection::Home ||
        st.active_section == NavSection::Games ||
        st.active_section == NavSection::GameplayEnhancements ||
        st.active_section == NavSection::UpdatesDiagnostics;
    if (immediate_back_section) return;

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
        ctrl.navigate_to(NavSection::Home);
    }
}

}  // namespace launcher::views
