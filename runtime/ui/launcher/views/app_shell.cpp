#include "app_shell.h"

#include "enhancements_view.h"
#include "pokemon_view.h"
#include "settings_view.h"
#include "tools_view.h"
#include "updates_view.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../cjk_font.h"
#include "../../online_presence.h"
#include "battle_view.h"
#include "../../option_rows.h"
#include "../../osk.h"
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
                  bool is_scarlet, bool show_dot, const ui_design::FontSet &fonts, float row_h) {
    const auto &t = ui_design::tokens();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = row_h;
    const float rad = ui_design::sc(ui_design::RAD_MD);

    ImGui::BeginDisabled(!enabled);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(spec.id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool focused = ImGui::IsItemFocused();
    ImGui::EndDisabled();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    if (active) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_2), rad);
        dl->AddRectFilled(pos, b, ui_design::game_glow_u32(is_scarlet, 0.08f), rad);
        dl->AddRect(pos, b, ui_design::game_glow_u32(is_scarlet, 0.24f), rad, 0, 1.0f);
        // Signature crisp left Scarlet/Violet active indicator bar with subtle glow
        const float bar_pad = ui_design::sc(4.0f);
        dl->AddRectFilled(ImVec2(pos.x, pos.y + bar_pad), ImVec2(pos.x + ui_design::sc(6.0f), b.y - bar_pad),
                          ui_design::game_glow_u32(is_scarlet, 0.22f), ui_design::sc(3.0f));
        dl->AddRectFilled(ImVec2(pos.x, pos.y + bar_pad), ImVec2(pos.x + ui_design::sc(3.0f), b.y - bar_pad),
                          ui_design::game_accent_u32(is_scarlet), ui_design::sc(2.0f));
    } else if (hovered && enabled) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_hover), rad);
        dl->AddRect(pos, b, ui_design::to_u32(t.border_subtle), rad, 0, 1.0f);
    }
    if (focused && enabled) {
        ui::draw_focus_ring(dl, pos, b, rad);
    }

    ImVec4 icon_col = active ? ui_design::game_accent(is_scarlet) : (hovered ? t.text_primary : t.text_secondary);
    ImVec4 text_col = active ? t.text_primary : (hovered ? t.text_primary : t.text_secondary);
    if (!enabled) {
        icon_col.w *= 0.4f;
        text_col.w *= 0.4f;
    }

    const float cy = pos.y + h * 0.5f;
    const float icon_cx = collapsed ? (pos.x + w * 0.5f) : (pos.x + ui_design::sc(22.0f));
    ui_design::draw_icon(dl, spec.icon, ImVec2(icon_cx, cy), ui_design::sc(17.0f), ui_design::to_u32(icon_col));

    const char *label = UI_TR(spec.label_en, spec.label_pt);
    if (!collapsed) {
        ImFont *f = (active && fonts.body_bold) ? fonts.body_bold : ImGui::GetFont();
        const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
        ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, label);
        dl->PushClipRect(ImVec2(pos.x + ui_design::sc(38.0f), pos.y),
                         ImVec2(b.x - (show_dot ? ui_design::sc(20.0f) : ui_design::sc(8.0f)), b.y), true);
        dl->AddText(f, fsz, ImVec2(pos.x + ui_design::sc(40.0f), cy - tsz.y * 0.5f), ui_design::to_u32(text_col), label);
        dl->PopClipRect();
    } else if (hovered) {
        ImGui::SetTooltip("%s", label);
    }

    if (show_dot) {
        const ImVec2 dot_c = collapsed ? ImVec2(b.x - ui_design::sc(10.0f), pos.y + ui_design::sc(10.0f))
                                       : ImVec2(b.x - ui_design::sc(12.0f), cy);
        dl->AddCircleFilled(dot_c, ui_design::scf(4.0f), ui_design::to_u32(t.status_warning), 10);
    }

    return enabled && clicked;
}

struct ShellFrameState {
    ImGuiContext *ctx = nullptr;
    bool popup_open_prev_frame = false;
    bool popup_closed_this_frame = false;
    NavSection prev_section = NavSection::Home;
    bool has_prev_section = false;
};

ShellFrameState &shell_frame_state() {
    static ShellFrameState s_state;
    ImGuiContext *cur = ImGui::GetCurrentContext();
    if (s_state.ctx != cur) {
        s_state = ShellFrameState{};
        s_state.ctx = cur;
    }
    return s_state;
}

const char *section_content_id(NavSection sec) {
    switch (sec) {
        case NavSection::Home:                 return "##shell_content_home";
        case NavSection::Games:                return "##shell_content_games";
        case NavSection::Pokemon:              return "##shell_content_pokemon";
        case NavSection::GameplayEnhancements: return "##shell_content_enhancements";
        case NavSection::Tools:                return "##shell_content_tools";
        case NavSection::Settings:             return "##shell_content_settings";
        case NavSection::UpdatesDiagnostics:   return "##shell_content_updates";
        case NavSection::Count:
        default:                               return "##shell_content_home";
    }
}

void render_language_switcher(LauncherController &ctrl, bool collapsed, bool is_scarlet,
                              const ui_design::FontSet &fonts, float btn_h) {
    const auto &t = ui_design::tokens();
    int cur = ctrl.state().ui_lang;
    if (cur == UI_LANG_AUTO) cur = settings_ui_language();

    static const struct { const char *name; int lang; } kLangs[4] = {
        {"English", UI_LANG_EN},
        {"Portugu\xc3\xaas", UI_LANG_PT},
        {"Espa\xc3\xb1ol", UI_LANG_ES},
        {"\xe4\xb8\xad\xe6\x96\x87", UI_LANG_ZH},
    };

    int cur_idx = 0;
    for (int i = 0; i < 4; i++) {
        if (kLangs[i].lang == cur) {
            cur_idx = i;
            break;
        }
    }

    const float w = ImGui::GetContentRegionAvail().x;
    const float h = btn_h;
    const float rad_md = ui_design::sc(ui_design::RAD_MD);
    const float rad_sm = ui_design::sc(ui_design::RAD_SM);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    const bool popup_open = ImGui::IsPopupOpen("##lang_dropdown");
    const bool clicked = ui_invisible_button("##lang_trigger", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    const bool focused = ImGui::IsItemFocused();

    const ImVec4 bg = popup_open ? t.surface_active : (hovered ? t.surface_hover : t.surface_2);
    const ImVec4 border = (popup_open || hovered) ? t.border_accent : t.border_subtle;
    dl->AddRectFilled(pos, b, ui_design::to_u32(bg), rad_md);
    dl->AddRect(pos, b, ui_design::to_u32(border), rad_md, 0, 1.0f);
    if (focused) {
        ui::draw_focus_ring(dl, pos, b, rad_md);
    }

    const float cy = pos.y + h * 0.5f;
    const ImU32 ic_col = ui_design::to_u32((hovered || popup_open) ? t.text_primary : t.text_secondary);
    if (collapsed) {
        ui_design::draw_icon(dl, ui_design::Icon::Globe, ImVec2(pos.x + w * 0.5f, cy), ui_design::sc(17.0f), ic_col);
        if (hovered) {
            ImGui::SetTooltip("%s: %s", UI_TR("Switch language", "Trocar idioma"), kLangs[cur_idx].name);
        }
    } else {
        ui_design::draw_icon(dl, ui_design::Icon::Globe, ImVec2(pos.x + ui_design::sc(18.0f), cy), ui_design::sc(16.0f), ic_col);
        ImFont *f = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
        const char *label = kLangs[cur_idx].name;
        const ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, label);
        const float tx = pos.x + ui_design::sc(34.0f);
        const float max_x = b.x - ui_design::sc(24.0f);
        dl->PushClipRect(ImVec2(tx, pos.y), ImVec2(std::max(tx + ui_design::sc(24.0f), max_x), b.y), true);
        dl->AddText(f, fsz, ImVec2(tx, cy - tsz.y * 0.5f), ui_design::to_u32(t.text_primary), label);
        dl->PopClipRect();
        ui_design::draw_icon(dl, popup_open ? ui_design::Icon::ChevUp : ui_design::Icon::ChevDown,
                             ImVec2(b.x - ui_design::sc(14.0f), cy), ui_design::sc(12.0f), ui_design::to_u32(t.text_muted));
        if (hovered) {
            ImGui::SetTooltip("%s", UI_TR("Switch language", "Trocar idioma"));
        }
    }

    if (clicked) {
        ImGui::OpenPopup("##lang_dropdown");
    }

    const float popup_w = std::max(w, ui_design::sc(168.0f));
    ImGui::SetNextWindowPos(ImVec2(pos.x, std::max(ui_design::sc(148.0f), pos.y - ui_design::sc(4.0f))), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(popup_w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, t.surface_modal);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_accent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rad_md);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(6.0f), ui_design::sc(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, ui_design::sc(2.0f)));
    if (ImGui::BeginPopup("##lang_dropdown", ImGuiWindowFlags_NoMove)) {
        ImDrawList *pdl = ImGui::GetWindowDrawList();
        const float rw = ImGui::GetContentRegionAvail().x;
        const float rh = ui_design::sc(30.0f);
        for (int i = 0; i < 4; i++) {
            const bool selected = (i == cur_idx);
            ImGui::PushID(400 + i);
            ImVec2 rp = ImGui::GetCursorScreenPos();
            ImVec2 rb(rp.x + rw, rp.y + rh);
            const bool pick = ui_invisible_button("##lang_row", ImVec2(rw, rh), ImGuiButtonFlags_EnableNav);
            if (selected && ImGui::IsWindowAppearing()) {
                ImGui::SetItemDefaultFocus();
            }
            const bool rhov = ImGui::IsItemHovered();
            const bool rfoc = ImGui::IsItemFocused();
            ImGui::PopID();

            if (selected) {
                pdl->AddRectFilled(rp, rb, ui_design::to_u32(t.surface_active), rad_sm);
                pdl->AddRectFilled(ImVec2(rp.x, rp.y + ui_design::sc(4.0f)), ImVec2(rp.x + ui_design::sc(3.0f), rb.y - ui_design::sc(4.0f)),
                                   ui_design::game_accent_u32(is_scarlet), 1.5f);
            } else if (rhov) {
                pdl->AddRectFilled(rp, rb, ui_design::to_u32(t.surface_hover), rad_sm);
            }
            if (rfoc) {
                pdl->AddRect(ImVec2(rp.x - 1.0f, rp.y - 1.0f), ImVec2(rb.x + 1.0f, rb.y + 1.0f),
                             ui_design::to_u32(t.focus_ring), rad_sm + 1.0f, 0, ui_design::sc(2.0f));
            }

            ImFont *rf = (selected && fonts.body_bold) ? fonts.body_bold : (fonts.caption ? fonts.caption : ImGui::GetFont());
            const float rfsz = rf->FontSize * ImGui::GetIO().FontGlobalScale;
            const ImVec2 lsz = rf->CalcTextSizeA(rfsz, FLT_MAX, 0.0f, kLangs[i].name);
            const float rcy = rp.y + rh * 0.5f;
            pdl->AddText(rf, rfsz, ImVec2(rp.x + ui_design::sc(12.0f), rcy - lsz.y * 0.5f),
                         ui_design::to_u32(selected ? t.text_primary : t.text_secondary), kLangs[i].name);
            if (selected) {
                ui_design::draw_icon(pdl, ui_design::Icon::Check, ImVec2(rb.x - ui_design::sc(14.0f), rcy), ui_design::sc(13.0f),
                                     ui_design::game_accent_u32(is_scarlet));
            }
            if (pick) {
                if (!selected) ctrl.set_ui_language(kLangs[i].lang);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void handle_shell_shortcuts(LauncherController &ctrl, bool input_captured, bool popup_closed_this_frame) {
    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    const ImGuiIO &io = ImGui::GetIO();
    if (input_captured || popup_open || ui_text_busy() || io.WantTextInput) return;

    const auto &st = ctrl.state();

    // Ctrl+1..7 (and Cmd+1..7 on macOS) jumps directly to top-level sections
#ifdef __APPLE__
    const bool nav_mod = io.KeyCtrl || io.KeySuper;
#else
    const bool nav_mod = io.KeyCtrl;
#endif
    if (nav_mod) {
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

    // L1 / R1 and unmodified Q / E cycle top-level sections (Settings keeps L1/R1 for its own sub-tabs)
    const bool no_mods = !io.KeyCtrl && !io.KeyAlt && !io.KeySuper;
    if (st.active_section != NavSection::Settings) {
        int step = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || (no_mods && ImGui::IsKeyPressed(ImGuiKey_E, false))) step = 1;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (no_mods && ImGui::IsKeyPressed(ImGuiKey_Q, false))) step = -1;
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
    // Never treat the same Esc/B press that just closed a popup during NewFrame() as Back-to-Home.
    if (popup_closed_this_frame) return;
    const bool immediate_back_section =
        st.active_section == NavSection::Games ||
        st.active_section == NavSection::Pokemon ||
        st.active_section == NavSection::GameplayEnhancements ||
        st.active_section == NavSection::Tools ||
        st.active_section == NavSection::UpdatesDiagnostics;
    if (immediate_back_section &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
        ctrl.navigate_to(NavSection::Home);
    }
}

// A small four-pointed sparkle of our own (no picture of the game's).
void draw_sparkle(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {
    const float in = r * 0.22f;
    const ImVec2 p[8] = {{c.x, c.y - r}, {c.x + in, c.y - in}, {c.x + r, c.y}, {c.x + in, c.y + in},
                         {c.x, c.y + r}, {c.x - in, c.y + in}, {c.x - r, c.y}, {c.x - in, c.y - in}};
    for (int i = 0; i < 8; i++) dl->AddTriangleFilled(c, p[i], p[(i + 1) % 8], col);
}

// Once (settings shiny_intro_seen): what is new for shiny hunters (issue #205), on Home with a game set up and no other
// question open. The options are off; "Turn on all three" is the player's one press for all of them.
void render_shiny_intro(LauncherController &ctrl) {
    const auto &st = ctrl.state();
    if (!g_settings.shiny_intro_seen && st.active_section == NavSection::Home && ctrl.has_game_files(st.active_game) &&
        st.confirm_modal.kind == PendingConfirmKind::None && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
        ImGui::OpenPopup("##shiny_intro");
    if (!ui::modal_begin("##shiny_intro", 480.0f)) return;
    const auto &t = ui_design::tokens();

    const float w = ImGui::GetContentRegionAvail().x, h = ui_design::sc(56.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos(), c(p.x + w * 0.5f, p.y + h * 0.5f);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    draw_sparkle(dl, c, h * 0.5f, ui_design::to_u32(t.scarlet_accent));
    draw_sparkle(dl, ImVec2(c.x - h * 0.75f, c.y + h * 0.18f), h * 0.24f, ui_design::to_u32(t.violet_accent));
    draw_sparkle(dl, ImVec2(c.x + h * 0.72f, c.y - h * 0.24f), h * 0.30f, ui_design::to_u32(t.violet_accent));
    ImGui::Dummy(ImVec2(w, h));
    ImGui::Spacing();

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("New: don't miss a shiny", "Novo: não perca um shiny"));
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
    ImGui::TextWrapped("%s", UI_TR("Shiny sparkle: wild shiny Pokémon sparkle.", "Brilho no shiny: Pokémon selvagens shiny brilham."));
    ImGui::TextWrapped("%s", UI_TR("Shiny sound: a chime when one appears.", "Som de shiny: um toque quando um aparece."));
    ImGui::TextWrapped("%s", UI_TR("Shiny message: a notice in the corner of the screen.", "Aviso de shiny: uma mensagem no canto da tela."));
    ImGui::Spacing();
    ImGui::TextWrapped("%s", UI_TR("They are off now. Turn all three on here, or one at a time in Tools > Cheats or with F1 while playing.",
                                   "Eles estão desligados. Ligue os três aqui, ou um de cada vez em Ferramentas > Cheats ou com F1 durante o jogo."));
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ui::divider(ui_design::SP_3);

    bool done = false;
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    if (ui::button("##shiny_later", UI_TR("Not now", "Agora não"))) done = true;
    ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
    if (ui::button("##shiny_on", UI_TR("Turn on all three", "Ligar os três"), ui::ButtonVariant::Primary)) {
        g_settings.sv_shiny_sparkle = g_settings.sv_shiny_sound = g_settings.sv_shiny_notice = true;
        done = true;
    }
    if (done || ui::modal_cancel_requested()) {
        g_settings.shiny_intro_seen = true;
        settings_save();
        ImGui::CloseCurrentPopup();
    }
    ui::modal_end();
}

void render_confirm_modal_host(LauncherController &ctrl) {
    const auto &cm = ctrl.state().confirm_modal;
    if (cm.kind == PendingConfirmKind::None) return;

    const char *popup_id = (cm.kind == PendingConfirmKind::DeleteGameFiles) ? "##shell_confirm_delete"
                         : (cm.kind == PendingConfirmKind::RestoreBackup)   ? "##shell_confirm_restore"
                         : (cm.kind == PendingConfirmKind::NewGame)         ? "##shell_confirm_new_game"
                         : (cm.kind == PendingConfirmKind::InstallUpdate)   ? "##shell_confirm_install_update"
                         : (cm.kind == PendingConfirmKind::QuitLauncher)    ? "##shell_confirm_quit_launcher"
                         : (cm.kind == PendingConfirmKind::FirmwareTip)     ? "##shell_firmware_tip"
                                                                            : "##shell_confirm_clear_cache";
    const bool just_opened = cm.open_requested;
    if (cm.open_requested) {
        ImGui::OpenPopup(popup_id);
        ctrl.clear_confirm_open_flag();
    }

    ui::ConfirmResult res = ui::ConfirmResult::Open;
    if (cm.kind == PendingConfirmKind::DeleteGameFiles) {
        char title[128];
        std::snprintf(title, sizeof title,
                      UI_TR("Delete %s game files?", "Apagar arquivos de %s?"),
                      slot_display_name(cm.target_slot));
        std::string body = std::string(UI_TR("Removes extracted game files and compiled code from ",
                                             "Remove os arquivos extraídos e o código compilado de ")) +
                           ctrl.state().games[slot_index(cm.target_slot)].install_dir + ".";
        res = ui::confirm_modal(popup_id, title, body.c_str(),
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
    } else if (cm.kind == PendingConfirmKind::NewGame) {
        char title[128];
        std::snprintf(title, sizeof title, UI_TR("Start a new game in %s?", "Começar um novo jogo em %s?"),
                      slot_display_name(cm.target_slot));
        res = ui::confirm_modal(popup_id, title,
                                UI_TR("The next time you play, the adventure starts from the beginning.",
                                      "Na próxima vez que você jogar, a aventura começa do zero."),
                                UI_TR("New game", "Novo jogo"),
                                UI_TR("Cancel", "Cancelar"), false,
                                UI_TR("Your current save isn't deleted: it becomes a backup, and Restore brings it back.",
                                      "Seu save atual não é apagado: ele vira um backup, e Restaurar traz ele de volta."));
    } else if (cm.kind == PendingConfirmKind::InstallUpdate) {
        const auto &us = ctrl.state().updater_snapshot;
        const bool is_win = (us.install_kind == UPD_INSTALL_WINDOWS_ZIP);
        const uint64_t bytes = is_win ? us.windows_asset_size : us.linux_asset_size;
        char mb_buf[32];
        if (bytes > 0) std::snprintf(mb_buf, sizeof mb_buf, "%.1f MB", static_cast<double>(bytes) / 1e6);
        else std::snprintf(mb_buf, sizeof mb_buf, "—");
        char title[128];
        std::snprintf(title, sizeof title,
                      UI_TR("Download & install %s?", "Baixar e instalar %s?"),
                      (!cm.target_label.empty() ? cm.target_label : us.latest_tag).c_str());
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
        res = ui::confirm_modal(popup_id, title, body.c_str(),
                                UI_TR("Download", "Baixar"),
                                UI_TR("Cancel", "Cancelar"), false,
                                UI_TR("Saves, settings, mods and compiled game data are never modified.",
                                      "Saves, configurações, mods e dados compilados do jogo nunca são modificados."));
    } else if (cm.kind == PendingConfirmKind::FirmwareTip) {
        res = ui::confirm_modal(popup_id,
                                UI_TR("Add your firmware for Chinese text",
                                      "Adicione o firmware para o texto em chinês"),
                                UI_TR("Without the console's own fonts, the game can show missing characters in Chinese. Choose your Switch firmware (.zip) to add them.",
                                      "Sem as fontes do console, o jogo pode mostrar caracteres faltando em chinês. Escolha o firmware do seu Switch (.zip) para adicioná-las."),
                                UI_TR("Add Firmware", "Adicionar Firmware"),
                                UI_TR("Not now",
                                      "Agora não"), false,
                                UI_TR("This is not a broken install. You can also add it later under Games.",
                                      "A instalação não está com defeito. Você também pode adicionar depois, em Jogos."));
    } else if (cm.kind == PendingConfirmKind::QuitLauncher) {
        res = ui::confirm_modal(popup_id,
                                UI_TR("Close launcher?", "Fechar o launcher?"),
                                UI_TR("A background operation (build or save task) is still running. Closing now will cancel it.",
                                      "Uma operação em segundo plano (compilação ou save) ainda está em andamento. Fechar agora vai cancelá-la."),
                                UI_TR("Close", "Fechar"),
                                UI_TR("Cancel", "Cancelar"), true);
    }

    if (res == ui::ConfirmResult::Confirmed) {
        ctrl.confirm_pending_modal();
    } else if (res == ui::ConfirmResult::Cancelled) {
        ctrl.cancel_pending_modal();
    } else if (!just_opened && !ImGui::IsPopupOpen(popup_id) && cm.kind == PendingConfirmKind::FirmwareTip) {
        ImGui::OpenPopup(popup_id);  // (shown once ever: only the player's answer counts as having seen it)
    } else if (!just_opened && !ImGui::IsPopupOpen(popup_id)) {
        // Popup closed externally (e.g. window focus/reset); clear pending modal state so it cannot wedge.
        ctrl.cancel_pending_modal();
    }
}

}  // namespace

// The fonts hold the translation's Chinese and no other: what comes from the player (their party, mods, folders) is asked
// for here, before any page draws it (mods and Nuzlocke: tools_view.cpp, which has their lists), or it shows as "?" until some page that asks for it was opened (#165).
static void want_player_text(const LauncherAppState &st) {
    const auto want = [](const std::string &s) { cjk_want(s.c_str(), nullptr); };
    for (int i = 0; i < kGameSlotCount; i++) {
        for (const auto &m : st.party[i]) want(m.name);
        want(st.games[i].install_dir);
        want(st.games[i].foreign_description);
    }
    for (const std::string *s : {&st.data_root, &st.setup_source_dir, &st.plugin_mod_name, &st.build.failure_detail,
                                 &st.update_recovery_error, &st.confirm_modal.target_label, &st.confirm_modal.target_path}) want(*s);
}

void render_app_shell(LauncherController &ctrl, const ui_design::FontSet &fonts,
                      const AppShellCallbacks &cb, bool draw_toasts) {
    const auto &st = ctrl.state();
    want_player_text(st);
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);
    const bool shell_busy = st.build.busy || st.maintenance_busy || st.save_op_busy || st.plugin_preparing;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;

    auto &fs = shell_frame_state();
    const bool popup_now = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    fs.popup_closed_this_frame = fs.popup_open_prev_frame && !popup_now;

    const bool input_captured = cb.is_input_captured ? cb.is_input_captured() : false;
    handle_shell_shortcuts(ctrl, input_captured, fs.popup_closed_this_frame);

    const bool collapsed = ds.x < ui_design::sc(ui_design::SIDEBAR_COLLAPSE_BREAKPOINT);
    const float sidebar_w = ui_design::sc(collapsed ? ui_design::SIDEBAR_COLLAPSED_WIDTH : ui_design::SIDEBAR_WIDTH);
    const float status_h = ui_design::sc(ui_design::STATUS_BAR_HEIGHT);
    const float main_h = std::max(ui_design::sc(100.0f), ds.y - status_h);

    // A short window (1280x720 at 150% and up) has no room for the full rail: the brand goes, and the rows and gaps shrink
    // to what is left, so that all seven sections and the language selector stay on it.
    const bool short_rail = main_h < ui_design::sc(500.0f);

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
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                            ImVec2(ui_design::sc(collapsed ? 10.0f : 14.0f), ui_design::sc(short_rail ? 8.0f : 16.0f)));
        if (ImGui::BeginChild("##shell_sidebar", ImVec2(sidebar_w, main_h), false,
                              ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar |
                                  ImGuiWindowFlags_NoScrollWithMouse)) {
            ImDrawList *sdl = ImGui::GetWindowDrawList();

            // Brand header (split Scarlet/Violet V mark)
            ImVec2 bp = ImGui::GetCursorScreenPos();
            const float icon_sz = ui_design::sc(30.0f);
            if (short_rail) {
                // (no brand header)
            } else if (collapsed) {
                const float avail = ImGui::GetContentRegionAvail().x;
                ui_design::draw_brand_v_icon(sdl, ImVec2(bp.x + avail * 0.5f, bp.y + icon_sz * 0.5f), icon_sz);
                ImGui::Dummy(ImVec2(avail, icon_sz + ui_design::sc(6.0f)));
            } else {
                ui_design::draw_brand_v_icon(sdl, ImVec2(bp.x + icon_sz * 0.5f, bp.y + icon_sz * 0.5f), icon_sz);
                ImGui::Dummy(ImVec2(icon_sz + ui_design::sc(10.0f), icon_sz));
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::BeginGroup();
                if (fonts.h2) ImGui::PushFont(fonts.h2);
                ImGui::TextColored(t.text_primary, "PokeV-Recomp");
                if (fonts.h2) ImGui::PopFont();
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                ImGui::TextColored(t.text_muted, "%s", st.current_version.c_str());
                if (fonts.caption) ImGui::PopFont();
                ImGui::EndGroup();
                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
            }

            // Persistent Scarlet/Violet Game Context Switcher (click: switch; held: play)
            unsigned hold_mask = 0;
            for (GameSlot g : {GameSlot::Violet, GameSlot::Scarlet})
                if (ctrl.can_play(g)) hold_mask |= 1u << slot_index(g);
            std::optional<GameSlot> held_slot;
            if (collapsed) {
                const float aw = ImGui::GetContentRegionAvail().x;
                const float sw_h = ui_design::sc(32.0f);
                const float rad_md = ui_design::sc(ui_design::RAD_MD);
                ImVec2 sp = ImGui::GetCursorScreenPos();
                ImGui::BeginDisabled(shell_busy);
                bool tog = ui_invisible_button("##rail_slot_toggle", ImVec2(aw, sw_h),
                                               ImGuiButtonFlags_EnableNav);
                bool hov = ImGui::IsItemHovered();
                bool foc = ImGui::IsItemFocused();
                ImGui::EndDisabled();
                if (!shell_busy) {
                    ui::draw_subtle_glow(sdl, sp, ImVec2(sp.x + aw, sp.y + sw_h),
                                         ui_design::game_accent(is_scarlet), rad_md, 0.55f);
                }
                sdl->AddRectFilled(sp, ImVec2(sp.x + aw, sp.y + sw_h),
                                   ui_design::game_tint_u32(is_scarlet), rad_md);
                sdl->AddRect(sp, ImVec2(sp.x + aw, sp.y + sw_h),
                             ui_design::game_accent_u32(is_scarlet), rad_md, 0, 1.0f);
                if (foc && !shell_busy) {
                    ui::draw_focus_ring(sdl, sp, ImVec2(sp.x + aw, sp.y + sw_h), rad_md, ui_design::game_accent(is_scarlet));
                }
                ui::HoldPlay hold;
                if (!shell_busy && (hold_mask & (1u << slot_index(st.active_game)))) {
                    hold = ui::hold_to_play(sdl, sp, ImVec2(sp.x + aw, sp.y + sw_h), rad_md, st.active_game);
                    if (hold.fired) held_slot = st.active_game;
                }
                const char *ch = is_scarlet ? "S" : "V";
                ImVec2 csz = ImGui::CalcTextSize(ch);
                sdl->AddText(ImVec2(sp.x + (aw - csz.x) * 0.5f, sp.y + (sw_h - csz.y) * 0.5f),
                             ui_design::to_u32(t.text_primary), ch);
                if (hov && !hold.drawing && hold_mask)
                    ImGui::SetTooltip("%s - %s", slot_display_name(st.active_game), UI_TR("hold to play", "segure para jogar"));
                else if (hov && !hold.drawing)
                    ImGui::SetTooltip("%s", slot_display_name(st.active_game));
                if (tog && !shell_busy && !hold.consumed) {
                    ctrl.switch_active_game(is_scarlet ? GameSlot::Violet : GameSlot::Scarlet);
                }
            } else {
                GameSlot cur_slot = st.active_game;
                std::optional<GameSlot> held;
                if (ui::game_switcher("##rail_switcher", &cur_slot, !shell_busy, true, 0.0f, hold_mask, &held)) {
                    ctrl.switch_active_game(cur_slot);
                }
                if (held) held_slot = held;
            }
            if (held_slot) {
                // (playing closes the launcher: edits not applied yet would be lost without a word)
                if (cb.pokemon.workflow && cb.pokemon.workflow->has_unsaved_edits()) {
                    ctrl.notifications().push(ToastKind::Warning,
                                              UI_TR("Unsaved Pokémon changes", "Alterações de Pokémon não salvas"),
                                              UI_TR("Apply or undo them before playing.",
                                                    "Aplique ou desfaça antes de jogar."));
                } else if (ctrl.switch_active_game(*held_slot) && !ctrl.state().restart_requested && cb.games.on_play_slot) {
                    cb.games.on_play_slot(*held_slot);
                }
            }

            ui::divider(short_rail ? ui_design::SP_1 : ui_design::SP_3);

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

            // Compact vertical spacing keeps the footer language dropdown + exit button unclipped on short viewports.
            const float footer_btn_h = ui_design::sc(short_rail ? 24.0f : 34.0f);
            const float footer_gap = ui_design::sc(short_rail ? 4.0f : 6.0f);
            const float footer_y = main_h - (footer_btn_h * 2.0f + footer_gap + ui_design::sc(short_rail ? 8.0f : 14.0f));
            const float row_gap = ui_design::sc(short_rail ? 2.0f : 4.0f);
            const float nav_h = footer_y - ImGui::GetCursorPosY() - ui_design::sc(4.0f);
            const float row_h = std::clamp(std::floor(nav_h / 7.0f - row_gap), ui_design::sc(short_rail ? 21.0f : 26.0f), ui_design::sc(38.0f));
            // (shorter still: the sections scroll, above a language selector that stays put)
            const bool nav_scrolls = (row_h + row_gap) * 7.0f - row_gap > nav_h + 1.0f;
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, row_gap));
            if (nav_scrolls) {
                ImGui::BeginChild("##shell_nav", ImVec2(0.0f, std::max(row_h, nav_h)), ImGuiChildFlags_NavFlattened,
                                  ImGuiWindowFlags_NoBackground);
            }
            for (const auto &spec : kNav) {
                const bool active = (st.active_section == spec.section);
                const bool enabled =
                    !ctrl.is_globally_busy() || (spec.section != NavSection::Pokemon && spec.section != NavSection::Settings);
                const bool dot = (spec.section == NavSection::UpdatesDiagnostics && st.update_available);
                if (nav_item_row(spec, active, enabled, collapsed, is_scarlet, dot, fonts, row_h)) {
                    ctrl.navigate_to(spec.section);
                }
            }
            if (nav_scrolls) ImGui::EndChild();
            ImGui::PopStyleVar();

            // Bottom-left Language Switcher + Controller-friendly Exit button
            if (ImGui::GetCursorPosY() < footer_y) {
                ImGui::SetCursorPosY(footer_y);
            }
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, footer_gap));
            render_language_switcher(ctrl, collapsed, is_scarlet, fonts, footer_btn_h);
            {
                const float ew = ImGui::GetContentRegionAvail().x;
                const float rad_md = ui_design::sc(ui_design::RAD_MD);
                const ImVec2 ep = ImGui::GetCursorScreenPos();
                const ImVec2 eb(ep.x + ew, ep.y + footer_btn_h);
                const bool clicked = ui_invisible_button("##rail_exit_btn", ImVec2(ew, footer_btn_h), ImGuiButtonFlags_EnableNav);
                const bool hov = ImGui::IsItemHovered();
                const bool foc = ImGui::IsItemFocused();
                const ImVec4 bg = hov ? ui_design::with_alpha(t.status_danger, 0.16f) : t.surface_2;
                const ImVec4 bdr = hov ? ui_design::with_alpha(t.status_danger, 0.55f) : t.border_subtle;
                sdl->AddRectFilled(ep, eb, ui_design::to_u32(bg), rad_md);
                sdl->AddRect(ep, eb, ui_design::to_u32(bdr), rad_md, 0, 1.0f);
                if (foc) ui::draw_focus_ring(sdl, ep, eb, rad_md);
                const float ecy = ep.y + footer_btn_h * 0.5f;
                const ImU32 ic_col = ui_design::to_u32(hov ? t.status_danger : t.text_secondary);
                const char *exit_lbl = UI_TR("Exit", "Sair");
                if (collapsed) {
                    ui_design::draw_icon(sdl, ui_design::Icon::Close, ImVec2(ep.x + ew * 0.5f, ecy), ui_design::sc(15.0f), ic_col);
                    if (hov) ImGui::SetTooltip("%s", exit_lbl);
                } else {
                    ui_design::draw_icon(sdl, ui_design::Icon::Close, ImVec2(ep.x + ui_design::sc(18.0f), ecy), ui_design::sc(14.0f), ic_col);
                    ImFont *ef = fonts.caption ? fonts.caption : ImGui::GetFont();
                    const float efsz = ef->FontSize * ImGui::GetIO().FontGlobalScale;
                    const ImVec2 tsz = ef->CalcTextSizeA(efsz, FLT_MAX, 0.0f, exit_lbl);
                    sdl->AddText(ef, efsz, ImVec2(ep.x + ui_design::sc(34.0f), ecy - tsz.y * 0.5f),
                                 ui_design::to_u32(hov ? t.status_danger : t.text_primary), exit_lbl);
                }
                if (clicked) ctrl.request_quit();
            }
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        // Sidebar right border hairline
        root_dl->AddLine(ImVec2(sidebar_w, 0.0f), ImVec2(sidebar_w, main_h),
                         ui_design::to_u32(t.border_subtle), 1.0f);

        // ---------------------------------------------------------- 2. Main Content Workspace
        // Each section uses its own child ID and centers content via WindowPadding (eliminating
        // the shared ##shell_center_col AutoResizeY wrapper that caused stale height/clipping when
        // navigating back to Home from another section).
        const bool section_changed = !fs.has_prev_section || (fs.prev_section != st.active_section);
        fs.prev_section = st.active_section;
        fs.has_prev_section = true;

        const float content_w = std::max(ui_design::sc(200.0f), ds.x - sidebar_w);
        const float max_w = ui_design::sc((st.active_section == NavSection::Pokemon) ? 1320.0f : ui_design::CONTENT_MAX_WIDTH);
        const float base_pad = ui_design::sc(content_w < ui_design::sc(700.0f) ? ui_design::SP_3 : ui_design::SP_6);
        const float inner_avail = std::max(ui_design::sc(200.0f), content_w - base_pad * 2.0f);
        const float clamped_w = std::min(inner_avail, max_w);
        const float side_pad = std::max(0.0f, std::floor((inner_avail - clamped_w) * 0.5f));

        // These two fill the page and scroll inside it; where they can't fit, the page scrolls like the others.
        const bool fill_height_view =
            (st.active_section == NavSection::Settings && main_h >= ui_design::sc(480.0f)) ||
            (st.active_section == NavSection::Pokemon && pokemon_panes_fit(clamped_w));

        ImGui::SetCursorPos(ImVec2(sidebar_w, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(base_pad + side_pad, base_pad));
        ImGuiWindowFlags content_flags = ImGuiWindowFlags_AlwaysUseWindowPadding;
        if (fill_height_view) {
            content_flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NavFlattened;
        }
        if (section_changed) {
            ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
        }
        if (ImGui::BeginChild(section_content_id(st.active_section), ImVec2(content_w, main_h), false, content_flags)) {
            if (st.active_section == NavSection::Home) {
                render_home_view(ctrl, fonts, cb.home);
            } else if (st.active_section == NavSection::Games) {
                render_games_view(ctrl, fonts, cb.games);
            } else if (st.active_section == NavSection::Pokemon) {
                render_pokemon_view(ctrl, fonts, cb.pokemon);
            } else if (st.active_section == NavSection::GameplayEnhancements) {
                render_enhancements_view(ctrl, fonts);
            } else if (st.active_section == NavSection::Tools) {
                render_tools_view(ctrl, fonts, cb.tools);
            } else if (st.active_section == NavSection::Settings) {
                render_settings_view(ctrl, fonts, input_captured);
            } else if (st.active_section == NavSection::UpdatesDiagnostics) {
                render_updates_view(ctrl, fonts);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();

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
        } else if (st.dlc.busy) {
            dot_col = t.status_info;
            left_msg = std::string(UI_TR("Adding the DLC", "Adicionando a DLC")) + " · " + slot_display_name(st.dlc.target_slot);
        } else if (st.maintenance_busy) {
            dot_col = t.status_info;
            left_msg = UI_TR("Updating game files...", "Atualizando arquivos do jogo...");
        } else if (st.update_recovery_blocked) {
            dot_col = t.status_danger;
            left_msg = UI_TR("Update recovery required — Play disabled",
                             "Recuperação de atualização necessária — Jogar desativado");
        } else if (st.plugin_preparing) {
            dot_col = t.status_warning;
            left_msg = std::string(UI_TR("Preparing the code of ", "Preparando o código de ")) +
                       (st.plugin_mod_name.empty() ? "mod" : st.plugin_mod_name) + "...";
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

        const float bar_cy = main_h + status_h * 0.5f;
        ImFont *cap = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float cap_sz = cap->FontSize * ImGui::GetIO().FontGlobalScale;
        ImVec2 rsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, right_msg.c_str());
        const float rx = ds.x - ui_design::sc(16.0f) - rsz.x;

        // Online player counter (clickable to toggle g_settings.online_presence; hidden until configured)
        online_presence_set_state("launcher", is_scarlet ? "scarlet" : "violet");
        OnlinePresenceSnapshot pres{};
        online_presence_snapshot(&pres);
        float left_clip_end = rx - ui_design::sc(16.0f);
        float battle_right = rx - ui_design::sc(12.0f);
        if (pres.configured) {
            const float pad_x = ui_design::sc(8.0f);
            const float dot_r = ui_design::scf(4.5f);
            const float dot_gap = ui_design::sc(4.0f);
            const float seg_gap = ui_design::sc(8.0f);
            char total_buf[64], v_buf[32], s_buf[32];
            float content_w = 0.0f;
            if (!pres.enabled) {
                std::snprintf(total_buf, sizeof total_buf, "%s", UI_TR("Online: off", "Online: off"));
                content_w = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, total_buf).x;
            } else if (pres.has_stats) {
                std::snprintf(total_buf, sizeof total_buf, "Online: %d", pres.total);
                std::snprintf(v_buf, sizeof v_buf, "%d", pres.violet);
                std::snprintf(s_buf, sizeof s_buf, "%d", pres.scarlet);
                content_w = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, total_buf).x +
                            seg_gap + ui_design::sc(1.0f) + seg_gap +
                            dot_r * 2.0f + dot_gap + cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, v_buf).x +
                            seg_gap +
                            dot_r * 2.0f + dot_gap + cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, s_buf).x;
            } else {
                std::snprintf(total_buf, sizeof total_buf, "Online: --");
                content_w = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, total_buf).x;
            }

            const float pill_w = content_w + pad_x * 2.0f;
            const float sep_x = rx - ui_design::sc(12.0f);
            const float px = sep_x - ui_design::sc(12.0f) - pill_w;
            left_clip_end = px - ui_design::sc(12.0f);
            battle_right = px - ui_design::sc(8.0f);

            root_dl->AddLine(ImVec2(sep_x, main_h + ui_design::sc(10.0f)),
                             ImVec2(sep_x, ds.y - ui_design::sc(10.0f)),
                             ui_design::to_u32(t.border_subtle), 1.0f);

            ImGui::SetCursorScreenPos(ImVec2(px, main_h + ui_design::sc(4.0f)));
            if (ui_invisible_button("##status_online_btn",
                                    ImVec2(pill_w, status_h - ui_design::sc(8.0f)),
                                    ImGuiButtonFlags_EnableNav)) {
                g_settings.online_presence = !g_settings.online_presence;
                settings_save();
                online_presence_set_enabled(g_settings.online_presence);
            }
            const bool pres_hov = ImGui::IsItemHovered();
            const bool pres_foc = ImGui::IsItemFocused();
            if (pres_hov) {
                root_dl->AddRectFilled(ImVec2(px, main_h + ui_design::sc(5.0f)),
                                       ImVec2(px + pill_w, ds.y - ui_design::sc(5.0f)),
                                       ui_design::to_u32(t.surface_hover), ui_design::sc(ui_design::RAD_SM));
            }
            if (pres_foc) {
                root_dl->AddRect(ImVec2(px - 1.0f, main_h + ui_design::sc(4.0f)),
                                 ImVec2(px + pill_w + 1.0f, ds.y - ui_design::sc(4.0f)),
                                 ui_design::to_u32(t.focus_ring), ui_design::sc(ui_design::RAD_SM), 0, ui_design::sc(2.0f));
            }

            float cx = px + pad_x;
            const ImVec2 tsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, total_buf);
            const ImU32 txt_col = ui_design::to_u32(pres_hov ? t.text_primary
                                                             : (pres.enabled && pres.has_stats ? t.text_secondary : t.text_muted));
            root_dl->AddText(cap, cap_sz, ImVec2(cx, bar_cy - tsz.y * 0.5f), txt_col, total_buf);
            cx += tsz.x;

            if (pres.enabled && pres.has_stats) {
                cx += seg_gap;
                root_dl->AddLine(ImVec2(cx, main_h + ui_design::sc(11.0f)),
                                 ImVec2(cx, ds.y - ui_design::sc(11.0f)),
                                 ui_design::to_u32(t.border_subtle), 1.0f);
                cx += ui_design::sc(1.0f) + seg_gap;

                // Violet circle + count
                root_dl->AddCircleFilled(ImVec2(cx + dot_r, bar_cy), dot_r, ui_design::game_accent_u32(false), 12);
                cx += dot_r * 2.0f + dot_gap;
                const ImVec2 vsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, v_buf);
                root_dl->AddText(cap, cap_sz, ImVec2(cx, bar_cy - vsz.y * 0.5f), txt_col, v_buf);
                cx += vsz.x + seg_gap;

                // Scarlet circle + count
                root_dl->AddCircleFilled(ImVec2(cx + dot_r, bar_cy), dot_r, ui_design::game_accent_u32(true), 12);
                cx += dot_r * 2.0f + dot_gap;
                const ImVec2 ssz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, s_buf);
                root_dl->AddText(cap, cap_sz, ImVec2(cx, bar_cy - ssz.y * 0.5f), txt_col, s_buf);
            }

            if (pres_hov) {
                if (!pres.enabled) {
                    ImGui::SetTooltip("%s\n%s",
                                      UI_TR("Online counter is off.", "Contador online desligado."),
                                      UI_TR("Click to turn on", "Clique para ligar"));
                } else if (pres.has_stats) {
                    ImGui::SetTooltip(UI_TR("Online now: %d (in game: %d · launcher: %d)\nViolet: %d · Scarlet: %d\nClick to turn off",
                                            "Online agora: %d (no jogo: %d · launcher: %d)\nViolet: %d · Scarlet: %d\nClique para desligar"),
                                      pres.total, pres.in_game, pres.in_launcher, pres.violet, pres.scarlet);
                } else {
                    ImGui::SetTooltip("%s\n%s",
                                      UI_TR("Connecting to online counter...", "Conectando ao contador online..."),
                                      UI_TR("Click to turn off", "Clique para desligar"));
                }
            }
        }

        // The battle of the day, beside the counter (hidden while off or before the server answers)
        const float battle_left = render_battle_status(fonts, battle_right, main_h, status_h);
        if (battle_left < battle_right) left_clip_end = battle_left - ui_design::sc(12.0f);

        root_dl->AddCircleFilled(ImVec2(ui_design::sc(16.0f), bar_cy), ui_design::scf(4.0f), ui_design::to_u32(dot_col), 12);
        ImVec2 lsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, left_msg.c_str());
        root_dl->PushClipRect(ImVec2(ui_design::sc(28.0f), main_h), ImVec2(std::max(ui_design::sc(120.0f), left_clip_end), ds.y), true);
        root_dl->AddText(cap, cap_sz, ImVec2(ui_design::sc(28.0f), bar_cy - lsz.y * 0.5f),
                         ui_design::to_u32(t.text_secondary), left_msg.c_str());
        root_dl->PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(rx - ui_design::sc(4.0f), main_h + ui_design::sc(4.0f)));
        ImGui::BeginDisabled(st.update_suppressed);
        if (ui_invisible_button("##status_upd_btn", ImVec2(rsz.x + ui_design::sc(8.0f), status_h - ui_design::sc(8.0f)),
                                ImGuiButtonFlags_EnableNav)) {
            if (!st.update_suppressed) {
                ctrl.set_updates_subtab(UpdatesSubTab::Updates);
                ctrl.navigate_to(NavSection::UpdatesDiagnostics);
            }
        }
        const bool upd_hov = ImGui::IsItemHovered() && !st.update_suppressed;
        const bool upd_foc = ImGui::IsItemFocused() && !st.update_suppressed;
        ImGui::EndDisabled();
        if (upd_foc) {
            root_dl->AddRect(ImVec2(rx - ui_design::sc(5.0f), main_h + ui_design::sc(3.0f)),
                             ImVec2(rx + rsz.x + ui_design::sc(5.0f), ds.y - ui_design::sc(3.0f)),
                             ui_design::to_u32(t.focus_ring), ui_design::sc(ui_design::RAD_SM), 0, ui_design::sc(2.0f));
        }
        root_dl->AddText(cap, cap_sz, ImVec2(rx, bar_cy - rsz.y * 0.5f),
                         ui_design::to_u32(upd_hov ? t.text_primary : right_col), right_msg.c_str());

        // Centralized confirmation dialogs
        render_confirm_modal_host(ctrl);
        render_shiny_intro(ctrl);
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();

    // Record end-of-frame popup state so the next frame detects when ImGui::NewFrame()
    // dismissed a non-modal popup (e.g. ##lang_dropdown) via Esc / Gamepad B.
    fs.popup_open_prev_frame = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);

    // Non-blocking toast overlay above bottom status bar
    if (draw_toasts) {
        render_app_shell_toasts(ctrl);
    }
}

void render_app_shell_toasts(LauncherController &ctrl) {
    ui::draw_toast_overlay(ctrl.notifications(), ui_design::sc(ui_design::STATUS_BAR_HEIGHT));
}

void handle_shell_back_shortcut(LauncherController &ctrl, bool input_captured, bool popup_was_open) {
    const auto &fs = shell_frame_state();
    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (input_captured || popup_open || popup_was_open || fs.popup_closed_this_frame ||
        ui_text_busy() || ImGui::GetIO().WantTextInput) {
        return;
    }

    const auto &st = ctrl.state();
    const bool immediate_back_section =
        st.active_section == NavSection::Home ||
        st.active_section == NavSection::Games ||
        st.active_section == NavSection::Pokemon ||
        st.active_section == NavSection::GameplayEnhancements ||
        st.active_section == NavSection::Tools ||
        st.active_section == NavSection::UpdatesDiagnostics;
    if (immediate_back_section) return;

    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
        ctrl.navigate_to(NavSection::Home);
    }
}

}  // namespace launcher::views
