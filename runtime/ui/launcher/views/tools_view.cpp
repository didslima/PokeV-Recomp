#include "tools_view.h"

#include "../../cjk_font.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../menu.h"
#include "../../option_rows.h"
#include "../components/dialogs.h"
#include "../components/game_switcher.h"
#include "../components/inputs.h"
#include "../components/primitives.h"
#include "../components/progress.h"
#include "../components/toast_overlay.h"
#include "../infra/utf8_path.h"

#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "settings.h"
#include "../../nuzlocke_rules_text.h"
#include "../../../hle/sv_spawn_settings.h"
uint32_t rt_sv_shiny_tier_step(uint32_t rate, int dir);
int rt_sv_shiny_tier_label(char *out, size_t n, uint32_t rate);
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

// Reusable design-system per-game toggle pill for Mods rows (replaces raw ImGui::Button).
bool mod_game_pill(const char *id, const char *label, bool active, bool enabled, bool is_scarlet, float width) {
    const auto &t = ui_design::tokens();
    const float h = ui_design::sc(28.0f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ui_invisible_button(id, ImVec2(width, h), ImGuiButtonFlags_EnableNav);
    const bool hov = enabled && ImGui::IsItemHovered();
    const bool foc = enabled && ImGui::IsItemFocused();
    ImGui::EndDisabled();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 b(pos.x + width, pos.y + h);
    const ImVec4 acc = ui_design::game_accent(is_scarlet);
    if (active && enabled) {
        ui::draw_subtle_glow(dl, pos, b, acc, ui_design::sc(ui_design::RAD_SM), 0.55f);
    }
    const ImVec4 fill = !enabled ? t.bg_sidebar
                      : active   ? ui_design::with_alpha(acc, 0.20f)
                      : hov      ? t.surface_hover
                                 : t.bg_sidebar;
    const ImVec4 border = !enabled ? t.border_subtle
                        : active   ? ui_design::with_alpha(acc, 0.72f)
                        : hov      ? t.border_strong
                                   : t.border_subtle;
    dl->AddRectFilled(pos, b, ui_design::to_u32(fill), ui_design::sc(ui_design::RAD_SM));
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::sc(ui_design::RAD_SM), 0, active ? 1.2f : 1.0f);
    if (foc) ui::draw_focus_ring(dl, pos, b, ui_design::sc(ui_design::RAD_SM));

    const ImVec2 tsz = ImGui::CalcTextSize(label);
    const float dot_r = ui_design::sc(3.0f);
    const float content_w = dot_r * 2.0f + ui_design::sc(6.0f) + tsz.x;
    const float x0 = pos.x + (width - content_w) * 0.5f;
    const ImVec4 dot_col = (active && enabled) ? acc : t.text_muted;
    dl->AddCircleFilled(ImVec2(x0 + dot_r, pos.y + h * 0.5f), dot_r, ui_design::to_u32(dot_col), 12);
    const ImVec4 txt_col = !enabled ? t.text_muted : active ? t.text_primary : hov ? t.text_primary : t.text_secondary;
    dl->AddText(ImVec2(x0 + dot_r * 2.0f + ui_design::sc(6.0f), pos.y + (h - tsz.y) * 0.5f), ui_design::to_u32(txt_col), label);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

// ========================================================================= 1. Mods
void render_mods_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts,
                        const ToolsViewCallbacks &cb) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    std::vector<ModEntry> mods = cb.get_mods ? cb.get_mods() : std::vector<ModEntry>{};
    for (const auto &m : mods) cjk_want(m.name.c_str(), nullptr);  // (their characters, for the next frame)
    const bool have_ptbr = mods_has_ptbr_translation(mods);
    const bool mod_busy = cb.is_mod_install_busy ? cb.is_mod_install_busy() : false;
    const std::string mod_status = cb.mod_install_status ? cb.mod_install_status() : std::string{};

    // Featured PT-BR translation card (PKG Traduções attribution preserved)
    if (ui::card_begin("##tools_ptbr_card", ImVec2(0.0f, 0.0f), t.status_warning, ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        ui_design::draw_icon(ImGui::GetWindowDrawList(), ui_design::Icon::Globe,
                             ImVec2(tp.x + ui_design::sc(9.0f), tp.y + ui_design::sc(11.0f)), ui_design::sc(17.0f), ui_design::to_u32(t.status_warning));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(26.0f));
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.status_warning, "%s",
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
        ImGui::Dummy(ImVec2(1.0f, ui_design::sc(ui_design::SP_2)));

        if (!have_ptbr) {
            if (ui::button("##tools_ptbr_dl", UI_TR("Download", "Baixar"),
                           ui::ButtonVariant::Primary, true, ui_design::Icon::Import)) {
                if (cb.ptbr_download_url) ctrl.request_open_url(cb.ptbr_download_url());
            }
            ui::same_row(ui::button_width(UI_TR("PKG's site", "Site da PKG"), true), ui_design::sc(ui_design::SP_2));
        }
        if (ui::button("##tools_ptbr_site", UI_TR("PKG's site", "Site da PKG"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::ExternalLink)) {
            if (cb.ptbr_site_url) ctrl.request_open_url(cb.ptbr_site_url());
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // Action bar + install status
    if (ui::card_begin("##tools_mods_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Installed Mods", "Mods instalados"));
        if (fonts.h2) ImGui::PopFont();
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        char cbuf[32];
        std::snprintf(cbuf, sizeof cbuf, "%zu", mods.size());
        ui::badge(cbuf, mods.empty() ? ui::SemanticTone::Neutral : ui::SemanticTone::Violet);

        ImGui::Spacing();
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s",
                           UI_TR("Shared across Pokémon Violet and Pokémon Scarlet. Toggle per-game compatibility below, reorder priority with the arrows, or drop a .zip / .rar / .7z / folder anywhere on this window.",
                                 "Compartilhados entre Pokémon Violet e Pokémon Scarlet. Alterne a compatibilidade por jogo abaixo, reordene a prioridade com as setas ou arraste um .zip / .rar / .7z / pasta para esta janela."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Dummy(ImVec2(1.0f, ui_design::sc(ui_design::SP_2)));
        const bool mods_locked = mod_busy || st.plugin_preparing;
        if (ui::button("##tools_mod_arch", UI_TR("Install archive", "Instalar arquivo"),
                       ui::ButtonVariant::Primary, !mods_locked, ui_design::Icon::Import)) {
            if (cb.open_mod_file_picker) cb.open_mod_file_picker();
        }
        ui::same_row(ui::button_width(UI_TR("Install folder", "Instalar pasta"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##tools_mod_dir", UI_TR("Install folder", "Instalar pasta"),
                       ui::ButtonVariant::Secondary, !mods_locked, ui_design::Icon::Folder)) {
            if (cb.open_mod_folder_picker) cb.open_mod_folder_picker();
        }
        ui::same_row(ui::button_width(UI_TR("Open mods folder", "Abrir pasta de mods"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##tools_mod_open", UI_TR("Open mods folder", "Abrir pasta de mods"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::ExternalLink)) {
            if (cb.open_mods_folder) cb.open_mods_folder();
        }

        if (st.plugin_preparing) {
            ImGui::Spacing();
            std::string prep_detail = st.plugin_mod_name.empty()
                                          ? std::string(UI_TR("Wait for mod code preparation to finish before modifying mods.",
                                                              "Aguarde a preparação do código do mod terminar antes de alterar mods."))
                                          : (std::string(UI_TR("Preparing code for ", "Preparando código de ")) +
                                             st.plugin_mod_name + "...");
            ui::banner("##tools_plugin_prep", ui::SemanticTone::Info,
                       UI_TR("Preparing mod code...", "Preparando código do mod..."),
                       prep_detail.c_str());
        } else if (mod_busy || !mod_status.empty()) {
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
            ui::empty_state("##tools_mods_empty", ui_design::Icon::Layers,
                            UI_TR("No mods installed yet", "Nenhum mod instalado ainda"),
                            UI_TR("Install an archive or folder above, or drag and drop one onto this window.",
                                  "Instale um arquivo ou pasta acima, ou arraste e solte nesta janela."));
        } else {
            for (size_t i = 0; i < mods.size(); i++) {
                const auto &m = mods[i];
                ImGui::PushID(static_cast<int>(i));

                ImVec2 pos = ImGui::GetCursorScreenPos();
                const float rw = ImGui::GetContentRegionAvail().x;
                // Controls beside the text, or under it where the text would have no room left (200% on a 1280 window)
                const float controls_w = ui_design::sc(372.0f);
                const bool stacked = rw < controls_w + ui_design::sc(66.0f + 160.0f);
                const float rh = stacked ? ui_design::sc(104.0f) : ui_design::sc(66.0f);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                ImVec2 b(pos.x + rw, pos.y + rh);

                dl->AddRectFilled(pos, b, ui_design::to_u32(m.global_on ? t.bg_sidebar : t.surface_1), ui_design::sc(ui_design::RAD_MD));
                dl->AddRect(pos, b,
                            ui_design::to_u32(m.global_on ? t.border_strong : t.border_subtle),
                            ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
                if (m.global_on) {
                    dl->AddRectFilled(pos, ImVec2(pos.x + ui_design::sc(3.0f), b.y),
                                      ui_design::to_u32(t.cta_primary), ui_design::sc(ui_design::RAD_MD), ImDrawFlags_RoundCornersLeft);
                }

                // UTF-8 safe 2-codepoint avatar badge
                ImVec2 av_a(pos.x + ui_design::sc(14.0f), pos.y + ui_design::sc(13.0f));
                ImVec2 av_b(pos.x + ui_design::sc(54.0f), pos.y + ui_design::sc(53.0f));
                const ImVec4 av_bg = m.global_on ? ui_design::with_alpha(t.cta_primary, 0.16f) : t.surface_2;
                dl->AddRectFilled(av_a, av_b, ui_design::to_u32(av_bg), ui_design::sc(ui_design::RAD_SM));
                dl->AddRect(av_a, av_b,
                            ui_design::to_u32(m.global_on ? ui_design::with_alpha(t.cta_primary, 0.35f) : t.border_subtle),
                            ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
                const std::string ini = mod_badge_initials(m.name);
                ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
                ImVec2 isz = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, ini.c_str());
                dl->AddText(bf, bfsz,
                            ImVec2(av_a.x + (ui_design::sc(40.0f) - isz.x) * 0.5f, av_a.y + (ui_design::sc(40.0f) - isz.y) * 0.5f),
                            ui_design::to_u32(m.global_on ? t.violet_accent : t.text_muted), ini.c_str());

                // Mod title + metadata line (clipped cleanly before right-hand controls)
                const float text_x = pos.x + ui_design::sc(66.0f);
                const float text_max_x = std::max(text_x + ui_design::sc(80.0f), b.x - (stacked ? ui_design::sc(12.0f) : controls_w));
#ifdef POKEV_UI_TEST_RECORD_BUTTON
                pokev_ui_test_record_text("##mod_row_text", ui_design::sc(150.0f), text_max_x - text_x);
#endif
                dl->PushClipRect(ImVec2(text_x, pos.y), ImVec2(text_max_x, b.y), true);
                dl->AddText(bf, bfsz, ImVec2(text_x, pos.y + ui_design::sc(13.0f)),
                            ui_design::to_u32(m.global_on ? t.text_primary : t.text_muted), m.name.c_str());

                char sub[320];
                std::snprintf(sub, sizeof sub,
                              UI_TR("%d files · mods/%s · Violet: %s · Scarlet: %s",
                                    "%d arquivos · mods/%s · Violet: %s · Scarlet: %s"),
                              m.files, m.name.c_str(),
                              m.enabled_for(GameSlot::Violet) ? UI_TR("on", "sim") : UI_TR("off", "não"),
                              m.enabled_for(GameSlot::Scarlet) ? UI_TR("on", "sim") : UI_TR("off", "não"));
                const std::string sub_line =
                    m.has_unrun_code
                        ? (std::string(UI_TR("Its code doesn't run here · ", "O código dele não roda aqui · ")) + sub)
                        : std::string(sub);
                ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
                const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
                const ImVec4 sub_col = (m.has_unrun_code && m.global_on) ? t.status_warning : t.text_muted;
                dl->AddText(cf, cfsz, ImVec2(text_x, pos.y + ui_design::sc(37.0f)), ui_design::to_u32(sub_col), sub_line.c_str());
                dl->PopClipRect();

                // Right-side controls: Violet pill | Scarlet pill | Global toggle | Up | Down | Delete
                const float cx = b.x - ui_design::sc(356.0f);
                const float cy = stacked ? b.y - ui_design::sc(26.0f) : pos.y + ui_design::sc(33.0f);  // (their middle)
                ImGui::SetCursorScreenPos(ImVec2(cx, cy - ui_design::sc(14.0f)));
                if (mod_game_pill("##mv", "Violet", m.global_on && m.violet_on, m.global_on && !mods_locked, false, ui_design::sc(72.0f))) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, m.global_on, !m.violet_on, m.scarlet_on);
                }
                ImGui::SetCursorScreenPos(ImVec2(cx + ui_design::sc(78.0f), cy - ui_design::sc(14.0f)));
                if (mod_game_pill("##ms", "Scarlet", m.global_on && m.scarlet_on, m.global_on && !mods_locked, true, ui_design::sc(76.0f))) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, m.global_on, m.violet_on, !m.scarlet_on);
                }

                // Global ON/OFF toggle
                ImGui::SetCursorScreenPos(ImVec2(cx + ui_design::sc(166.0f), cy - ui_design::sc(10.0f)));
                bool g_on = m.global_on;
                if (ui::toggle_switch("##mgon", &g_on, !mods_locked)) {
                    if (cb.update_mod_toggles) cb.update_mod_toggles(i, g_on, m.violet_on, m.scarlet_on);
                }

                // Up / Down / Delete
                ImGui::SetCursorScreenPos(ImVec2(cx + ui_design::sc(216.0f), cy - ui_design::sc(16.0f)));
                if (ui::button("##mup", "", ui::ButtonVariant::Ghost, !mods_locked && i > 0, ui_design::Icon::ChevUp, ui_design::sc(36.0f), ui_design::sc(32.0f))) {
                    if (cb.move_mod) cb.move_mod(i, -1);
                }
                ImGui::SetCursorScreenPos(ImVec2(cx + ui_design::sc(256.0f), cy - ui_design::sc(16.0f)));
                if (ui::button("##mdn", "", ui::ButtonVariant::Ghost, !mods_locked && i + 1 < mods.size(), ui_design::Icon::ChevDown, ui_design::sc(36.0f), ui_design::sc(32.0f))) {
                    if (cb.move_mod) cb.move_mod(i, +1);
                }
                ImGui::SetCursorScreenPos(ImVec2(cx + ui_design::sc(298.0f), cy - ui_design::sc(16.0f)));
                if (ui::button("##mrm", "", ui::ButtonVariant::Ghost, !mods_locked, ui_design::Icon::Trash, ui_design::sc(42.0f), ui_design::sc(32.0f))) {
                    pending_delete_mod = m.name;
                    open_delete_modal = true;
                }

                ImGui::SetCursorScreenPos(ImVec2(pos.x, b.y + ui_design::sc(ui_design::SP_2)));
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

constexpr int kClothingTab = N_CHEAT_CATS;

// A "?" after a heading, with the explanation in its tooltip (pointed at, or reached with the gamepad).
void clothing_help(const char *id, const char *text) {
    const auto &t = ui_design::tokens();
    const float side = ImGui::GetFontSize() * 1.25f;
    ImGui::SameLine(0.0f, ui_design::sc(8.0f));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ui_invisible_button(id, ImVec2(side, side), ImGuiButtonFlags_EnableNav);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 m(p.x + side * 0.5f, p.y + side * 0.5f);
    const ImU32 col = ui_design::to_u32(hot ? t.text_primary : t.text_muted);
    dl->AddCircle(m, side * 0.5f, col, 0, ui_design::sc(1.5f));
    const ImVec2 q = ImGui::CalcTextSize("?");
    dl->AddText(ImVec2(m.x - q.x * 0.5f, m.y - q.y * 0.5f), col, "?");
    if (hot) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ui_design::sc(420.0f));
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// One of a colour tile's two marks, lit while it is the colour's taste; a second click goes back to neutral.
bool clothing_mark(const char *id, bool heart, bool lit, bool enabled, const char *tip) {
    const auto &t = ui_design::tokens();
    const float side = ui_design::sc(30.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ui_invisible_button(id, ImVec2(side, side), ImGuiButtonFlags_EnableNav);
    const bool hot = enabled && (ImGui::IsItemHovered() || ImGui::IsItemFocused());
    ImGui::EndDisabled();
    if (hot) ImGui::SetTooltip("%s", tip);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 m(p.x + side * 0.5f, p.y + side * 0.5f);
    const ImU32 on = heart ? IM_COL32(236, 84, 128, 255) : IM_COL32(232, 72, 72, 255);
    if (lit) dl->AddCircleFilled(m, side * 0.5f, (on & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 60));
    if (enabled && ImGui::GetIO().NavVisible && ImGui::IsItemFocused())  // (the gamepad's place; a click leaves no ring)
        dl->AddCircle(m, side * 0.5f, ui_design::to_u32(t.text_primary), 0, ui_design::sc(1.5f));
    const ImU32 col = lit ? on : ui_design::to_u32(t.text_muted);
    const float u = side / 30.0f;
    if (!heart) {
        const float a = 6.0f * u, w = 2.6f * u;
        dl->AddLine(ImVec2(m.x - a, m.y - a), ImVec2(m.x + a, m.y + a), col, w);
        dl->AddLine(ImVec2(m.x + a, m.y - a), ImVec2(m.x - a, m.y + a), col, w);
    } else {
        // From the point at the bottom up round each lobe to the dip between them; filled when lit, outlined when not.
        const ImVec2 bottom(m.x, m.y + 8.0f * u), dip(m.x, m.y - 3.5f * u);
        dl->PathClear();
        dl->PathLineTo(bottom);
        dl->PathBezierCubicCurveTo(ImVec2(m.x - 15.0f * u, m.y - 1.0f * u), ImVec2(m.x - 6.0f * u, m.y - 13.0f * u), dip);
        dl->PathBezierCubicCurveTo(ImVec2(m.x + 6.0f * u, m.y - 13.0f * u), ImVec2(m.x + 15.0f * u, m.y - 1.0f * u), bottom);
        if (lit) dl->PathFillConcave(col);
        else dl->_Path.pop_back(), dl->PathStroke(col, ImDrawFlags_Closed, 2.0f * u);  // (its end is its start)
    }
    return clicked;
}

void clothing_colour_tile(int colour, ClothingChoice &choice, float width, bool enabled) {
    const auto &t = ui_design::tokens();
    const ClothingTaste taste = choice.taste(colour);
    const float height = ui_design::sc(42.0f), pad = ui_design::sc(10.0f), side = ui_design::sc(30.0f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + width, p.y + height);
    const float round = ui_design::sc(ui_design::RAD_MD);
    const ImU32 edge = ui_design::to_u32(ImVec4(t.text_muted.x, t.text_muted.y, t.text_muted.z, 0.25f));
    dl->AddRect(p, q, edge, round, 0, ui_design::sc(1.5f));
    const float r = ui_design::sc(7.0f), mid = p.y + height * 0.5f;
    if (const unsigned rgb = kClothingColour[colour].rgb) {
        dl->AddCircleFilled(ImVec2(p.x + pad + r, mid), r, IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255));
        dl->AddCircle(ImVec2(p.x + pad + r, mid), r, ui_design::to_u32(t.text_muted));
    }
    const char *name = UI_TR(kClothingColour[colour].name_en, kClothingColour[colour].name_pt);
    const float text_x = p.x + pad + (kClothingColour[colour].rgb ? r * 2.0f + ui_design::sc(8.0f) : 0.0f);
    const float marks_x = q.x - side * 2.0f - ui_design::sc(8.0f);
    dl->PushClipRect(ImVec2(text_x, p.y), ImVec2(marks_x, q.y), true);
    dl->AddText(ImVec2(text_x, mid - ImGui::GetFontSize() * 0.5f),
                ui_design::to_u32(enabled && taste != ClothingTaste::No ? t.text_primary : t.text_muted), name);
    dl->PopClipRect();

    ImGui::SetCursorScreenPos(ImVec2(marks_x, mid - side * 0.5f));
    if (clothing_mark("##cloth_no", false, taste == ClothingTaste::No, enabled, UI_TR("No", "Não quero")))
        choice.set_taste(colour, taste == ClothingTaste::No ? ClothingTaste::Neutral : ClothingTaste::No);
    ImGui::SetCursorScreenPos(ImVec2(marks_x + side + ui_design::sc(4.0f), mid - side * 0.5f));
    if (clothing_mark("##cloth_want", true, taste == ClothingTaste::Want, enabled, UI_TR("Want", "Quero")))
        choice.set_taste(colour, taste == ClothingTaste::Want ? ClothingTaste::Neutral : ClothingTaste::Want);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(width, height));
    ImGui::EndGroup();
}

// The wardrobe: a box per category (ticked: its items are unlocked; unticked: what the cheat added is taken back out), and
// for each colour whether it is wanted, fine or never added. The counts follow the boxes before anything is written.
void render_clothing_card(const ui_design::FontSet &fonts, const ToolsViewCallbacks &cb, GameSlot slot,
                          const CheatWorkflowSnapshot &wf, bool has_save, bool busy) {
    const auto &t = ui_design::tokens();
    const int sidx = slot_index(slot);
    const ClothingState &st = wf.clothing[sidx];
    // The boxes follow the save until the player changes one; a save read again sets them again.
    static ClothingChoice choices[kGameSlotCount];
    static bool read[kGameSlotCount];
    if (!st.valid) {
        read[sidx] = false;
        choices[sidx] = ClothingChoice{};
    } else if (!read[sidx]) {
        read[sidx] = true;
        choices[sidx] = st.choice;
    }
    ClothingChoice &choice = choices[sidx];
    const bool en = has_save && !busy && st.valid && cb.cheat_workflow != nullptr;
    const auto text = [&](bool on, const char *s) {
        ImGui::TextColored(on ? t.text_primary : t.text_muted, "%s", s);
    };

    if (ui::card_begin("##tools_cheats_clothing", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        text(true, UI_TR("Unlock clothing", "Desbloquear roupas"));
        clothing_help("##cloth_help", UI_TR(
            "Tick the categories you want in your wardrobe and press Apply. Unticking one takes out only what this cheat "
            "added: what you bought or were given stays, and so does what you're wearing.",
            "Marque as categorias que quer no guarda-roupa e clique em Aplicar. Desmarcar tira só o que este cheat "
            "adicionou: o que você comprou ou ganhou continua, e o que está vestindo também."));
        ImGui::Spacing();

        // The colours first: the counts beside the categories below are what they leave. All of them: nothing to pick.
        const float x0 = ImGui::GetCursorPosX();
        const float avail = ImGui::GetContentRegionAvail().x;
        bool all_colours = !choice.one_colour;
        if (ui::toggle_switch("##cloth_all_colours", &all_colours, en)) choice.one_colour = !all_colours;
        ImGui::SameLine();
        text(en, UI_TR("All colours", "Todas as cores"));
        clothing_help("##all_help", UI_TR(
            "On: every colour of every model is added. Off: one colour of each model, from the colours chosen below.",
            "Ligado: entram todas as cores de todos os modelos. Desligado: uma cor de cada modelo, entre as escolhidas "
            "abaixo."));
        ImGui::Spacing();
        if (choice.one_colour) {
            text(true, UI_TR("Colours", "Cores"));
            clothing_help("##colour_help", UI_TR(
                "Heart: only the wanted colours come in.\n"
                "Cross: that colour never comes in, even beside a wanted one.\n"
                "Neither: it may come in.\n"
                "No heart at all: any colour but the crossed ones.",
                "Coração: só entram as cores desejadas.\n"
                "X: essa cor nunca entra, mesmo junto de uma desejada.\n"
                "Nenhum dos dois: pode entrar.\n"
                "Nenhum coração marcado: qualquer cor, menos as com X."));
            ImGui::Spacing();

            // A tile per colour: its dot and name, then a cross (never) and a heart (wanted); neither lit is neutral.
            // Five a row, fewer in a narrow window.
            const float gap = ui_design::sc(8.0f), tile_min = ui_design::sc(190.0f);
            const int colour_cols = std::clamp(static_cast<int>((avail + gap) / (tile_min + gap)), 1, 5);
            const float tile_w = (avail - gap * static_cast<float>(colour_cols - 1)) / static_cast<float>(colour_cols);
            for (int c = 0; c < kClothingColours; c++) {
                if (c % colour_cols) ImGui::SameLine(x0 + (tile_w + gap) * static_cast<float>(c % colour_cols));
                ImGui::PushID(100 + c);
                clothing_colour_tile(c, choice, tile_w, en);
                ImGui::PopID();
            }
        }
        ui::divider(ui_design::SP_3);
        const float cell = ui_design::sc(230.0f);
        const int cols = std::max(1, static_cast<int>(avail / cell));
        int total = 0;
        for (int i = 0; i < kClothingCats; i++) {
            if (i % cols) ImGui::SameLine(x0 + cell * static_cast<float>(i % cols));
            ImGui::PushID(i);
            bool on = (choice.cats >> i) & 1;
            if (ui::toggle_switch("##cloth_cat", &on, en)) choice.cats ^= 1 << i;
            ImGui::SameLine();
            const int n = st.valid ? clothing_count(st, choice, i) : 0;
            if (on) total += n;
            char label[96];
            std::snprintf(label, sizeof label, "%s  (%d)", UI_TR(kClothing[i].name_en, kClothing[i].name_pt), n);
            text(en && on, label);
            ImGui::PopID();
        }
        ImGui::Spacing();
        char total_lbl[128];
        std::snprintf(total_lbl, sizeof total_lbl,
                      UI_TR("Items from this cheat in the wardrobe: %d", "Itens deste cheat no guarda-roupa: %d"), total);
        text(true, total_lbl);
        ImGui::Spacing();
        const ui::GameCta cta(slot == GameSlot::Scarlet);
        if (ui::button("##cloth_apply", UI_TR("Apply", "Aplicar"), ui::ButtonVariant::Primary, en)) {
            read[sidx] = false;
            cb.cheat_workflow->apply_cheats(slot,
                                            {{kClothingId, clothing_spec(choice.cats, choice.one_colour)},
                                             {kClothingNoId, clothing_colour_spec(choice.one_colour ? choice.no : 0)},
                                             {kClothingWantId, clothing_colour_spec(choice.one_colour ? choice.want : 0)}},
                                            "");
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

    if (cb.kick_item_icons) cb.kick_item_icons();
    static std::vector<CheatEntry> catalog;
    if (catalog.empty()) catalog = default_cheat_catalog();
    static int active_cat = CHEAT_CAT_ALL;
    static char search_buf[128] = "";

    const bool has_save = cb.has_save_for_slot ? cb.has_save_for_slot(cheat_slot) : false;
    const int sidx = slot_index(cheat_slot);
    CheatWorkflowSnapshot wf_snap{};
    if (cb.cheat_workflow) {
        cb.cheat_workflow->refresh_shiny_charm(cheat_slot, false);
        cb.cheat_workflow->refresh_clothing(cheat_slot);
        wf_snap = cb.cheat_workflow->snapshot();
    }
    const bool busy = wf_snap.apply_running || wf_snap.query_running || st.build.busy || st.save_op_busy || st.maintenance_busy;

    // Header + Save selector card
    if (ui::card_begin("##tools_cheats_hdr", ImVec2(0.0f, 0.0f),
                       ui_design::game_accent(cheat_slot == GameSlot::Scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Save & Runtime Cheats", "Cheats de save e runtime"));
        if (fonts.h2) ImGui::PopFont();

        const float sw_w = ui_design::sc(240.0f);
        ui::align_right(sw_w);
        if (ui::game_switcher("##cheat_slot_sw", &cheat_slot, !busy, true, sw_w)) {
            if (cb.cheat_workflow) cb.cheat_workflow->refresh_shiny_charm(cheat_slot, true);
        }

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
                       ui::localize_toast_text(wf_snap.last_message[sidx]).c_str());
        }

        ui::divider(ui_design::SP_3);

        // Category pills + Search + Apply all in category
        const char *cats[N_CHEAT_CATS + 1] = {
            UI_TR("All", "Todos"),
            UI_TR("Items", "Itens"),
            UI_TR("Training", "Treino"),
            UI_TR("TMs", "TMs"),
            UI_TR("Shiny Cheats", "Cheats de Shiny"),
            UI_TR("Gameplay", "Jogabilidade"),
            UI_TR("Clothing", "Roupas"),  // (the wardrobe's card alone: kClothingTab)
        };
        ui::subtab_bar("##cheat_cats", cats, N_CHEAT_CATS + 1, &active_cat, cheat_slot == GameSlot::Scarlet);

        ImGui::Spacing();
        ui::search_bar("##cheat_search", search_buf, sizeof search_buf,
                       UI_TR("Search cheats...", "Buscar cheats..."), ui_design::sc(280.0f));

        std::vector<int> batch_idx;
        for (size_t i = 0; i < catalog.size(); i++) {
            const auto &e = catalog[i];
            if (!e.supported || e.toggle || e.runtime) continue;
            if (cheat_matches_localized(e, active_cat, search_buf)) batch_idx.push_back(static_cast<int>(i));
        }
        if (!batch_idx.empty()) {
            char batch_lbl[96];
            std::snprintf(batch_lbl, sizeof batch_lbl,
                          UI_TR("Apply all in category (%zu)", "Aplicar todos da categoria (%zu)"),
                          batch_idx.size());
            ui::same_row(ui::button_width(batch_lbl, false), ui_design::sc(ui_design::SP_3));
            const ui::GameCta cta(cheat_slot == GameSlot::Scarlet);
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

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // (not one of the catalog's rows: it has boxes of its own. The search box finds it by these words.)
    std::string needle = search_buf;
    for (char &ch : needle) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const bool clothing_searched = needle.empty() ||
        std::string("unlock clothing wardrobe fashion desbloquear roupas guarda-roupa").find(needle) != std::string::npos;
    const bool clothing_shown = 
        (active_cat == CHEAT_CAT_ALL && !needle.empty() && clothing_searched) || active_cat == kClothingTab;

    // Cheat entries list
    if (active_cat != kClothingTab) {
    if (ui::card_begin("##tools_cheats_list", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        static bool exp_candies_expanded = false;
        const bool force_expand_candies = (search_buf[0] != '\0');
        const bool candies_open = exp_candies_expanded || force_expand_candies;
        bool drew_candies_header = false;
        int matching_candies = 0;
        for (const auto &ce : catalog) {
            if (std::strncmp(ce.id, "exp_candy_", 10) == 0 && cheat_matches_localized(ce, active_cat, search_buf)) {
                matching_candies++;
            }
        }

        int shown = 0;
        for (size_t i = 0; i < catalog.size(); i++) {
            CheatEntry &c = catalog[i];
            if (!cheat_matches_localized(c, active_cat, search_buf)) continue;
            const bool is_exp_candy = (std::strncmp(c.id, "exp_candy_", 10) == 0);
            if (is_exp_candy) {
                if (!drew_candies_header) {
                    drew_candies_header = true;
                    shown++;
                    ImVec2 hp = ImGui::GetCursorScreenPos();
                    const float rw = ImGui::GetContentRegionAvail().x;
                    const float hh = ui_design::sc(62.0f);
                    const float rad_md = ui_design::sc(ui_design::RAD_MD);
                    const ImVec2 hb(hp.x + rw, hp.y + hh);
                    const bool clicked = ui_invisible_button("##cheat_exp_candies_hdr", ImVec2(rw, hh), ImGuiButtonFlags_EnableNav);
                    const bool hov = ImGui::IsItemHovered();
                    const bool foc = ImGui::IsItemFocused();
                    ImDrawList *dl = ImGui::GetWindowDrawList();
                    const ImVec4 slot_acc = ui_design::game_accent(cheat_slot == GameSlot::Scarlet);
                    dl->AddRectFilled(hp, hb, ui_design::to_u32(hov ? t.surface_hover : t.bg_sidebar), rad_md);
                    dl->AddRect(hp, hb, ui_design::to_u32(candies_open ? ui_design::with_alpha(slot_acc, 0.42f) : t.border_subtle), rad_md, 0, 1.0f);
                    if (foc) ui::draw_focus_ring(dl, hp, hb, rad_md);
                    const float icon_sz = ui_design::sc(38.0f);
                    const ImVec2 ia(hp.x + ui_design::sc(14.0f), hp.y + (hh - icon_sz) * 0.5f);
                    const ImVec2 ib(ia.x + icon_sz, ia.y + icon_sz);
                    const uint64_t tex = cb.lookup_item_icon ? cb.lookup_item_icon(1128) : 0;
                    if (tex) {
                        dl->AddImage(static_cast<ImTextureID>(tex), ia, ib);
                    } else {
                        dl->AddRectFilled(ia, ib, ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_SM));
                        ui_design::draw_icon(dl, ui_design::Icon::Enhancements,
                                             ImVec2((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f),
                                             ui_design::sc(18.0f), ui_design::to_u32(t.text_muted));
                    }
                    const float tx = hp.x + ui_design::sc(14.0f) + icon_sz + ui_design::sc(12.0f);
                    const float tx_max = hb.x - ui_design::sc(44.0f);
                    dl->PushClipRect(ImVec2(tx, hp.y), ImVec2(std::max(tx + ui_design::sc(60.0f), tx_max), hb.y), true);
                    ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                    const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
                    char hdr_title[96];
                    std::snprintf(hdr_title, sizeof hdr_title,
                                  UI_TR("Exp. Candies (XS / S / M / L / XL) · %d", "Exp. Candies (XS / S / M / L / XL) · %d"),
                                  matching_candies);
                    dl->AddText(bf, bfsz, ImVec2(tx, hp.y + ui_design::sc(10.0f)), ui_design::to_u32(t.text_primary), hdr_title);
                    ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
                    const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
                    dl->AddText(cf, cfsz, ImVec2(tx, hp.y + ui_design::sc(34.0f)), ui_design::to_u32(t.text_muted),
                                candies_open ? UI_TR("Click to collapse individual Exp. Candies.", "Clique para recolher os Exp. Candies.")
                                             : UI_TR("Click to expand XS, S, M, L and XL Exp. Candies.", "Clique para expandir os Exp. Candies XS, S, M, L e XL."));
                    dl->PopClipRect();
                    ui_design::draw_icon(dl, candies_open ? ui_design::Icon::ChevUp : ui_design::Icon::ChevDown,
                                         ImVec2(hb.x - ui_design::sc(22.0f), hp.y + hh * 0.5f),
                                         ui_design::sc(14.0f), ui_design::to_u32(hov ? t.text_primary : t.text_secondary));
                    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (clicked && !force_expand_candies) exp_candies_expanded = !exp_candies_expanded;
                    ImGui::Dummy(ImVec2(1.0f, ui_design::sc(ui_design::SP_2)));
                }
                if (!candies_open) continue;
            }
            shown++;
            ImGui::PushID(static_cast<int>(i));

            const auto &slot_applied = wf_snap.applied_ids[sidx];
            const bool was_applied =
                std::find(slot_applied.begin(), slot_applied.end(), c.id) != slot_applied.end();

            ImVec2 pos = ImGui::GetCursorScreenPos();
            const float rw = ImGui::GetContentRegionAvail().x;
            const float rad_md = ui_design::sc(ui_design::RAD_MD);
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const bool is_shiny_odds = c.runtime && (std::strcmp(c.id, "higher_shiny_rate") == 0);
            const uint32_t shiny_rate =
                is_shiny_odds ? (cb.get_shiny_rate
                                     ? cb.get_shiny_rate(cheat_slot)
                                     : (cb.get_runtime_cheat && cb.get_runtime_cheat(cheat_slot, c.id) ? 64u : 1u))
                              : 1u;
            const bool is_exp_mult = std::strcmp(c.id, "exp_multiplier") == 0;
            const int exp_mult = is_exp_mult && cb.get_exp_mult ? cb.get_exp_mult() : 100;
            const bool rt_on =
                is_shiny_odds ? (shiny_rate > 1u)
                : is_exp_mult ? (exp_mult != 100)
                              : (c.runtime && cb.get_runtime_cheat && cb.get_runtime_cheat(cheat_slot, c.id));
            const bool sc_on = c.toggle && wf_snap.shiny_charm_for(cheat_slot).valid &&
                               wf_snap.shiny_charm_for(cheat_slot).owned;
            const bool row_active = was_applied || rt_on || sc_on;
            const ImVec4 slot_acc = ui_design::game_accent(cheat_slot == GameSlot::Scarlet);
            // Measure right-hand controls dynamically so localized badges (e.g. Spanish "Tiempo real" / "De partida")
            // never overlap buttons or text at any viewport width or HiDPI scale.
            auto calc_badge_w = [](const char *lbl) -> float {
                return ImGui::CalcTextSize(lbl, nullptr, true).x + ui_design::sc(16.0f);
            };
            const float pad_r = ui_design::sc(16.0f);
            const float ctrl_gap = ui_design::sc(10.0f);
            const float badge_h = std::max(ui_design::sc(24.0f), ImGui::GetTextLineHeight() + ui_design::sc(8.0f));
            const float tog_w = ui_design::sc(38.0f);
            const float tog_h = ui_design::sc(20.0f);
            const float btn_h = ui_design::sc(32.0f);

            const char *rt_lbl = UI_TR("Runtime", "Runtime");
            const float rt_badge_w = calc_badge_w(rt_lbl);
            const float odds_bw = ui_design::sc(32.0f);
            const float odds_lw = ui_design::sc(84.0f);
            const float odds_gap = ui_design::sc(6.0f);
            const float odds_ctrl_w = odds_bw * 2.0f + odds_lw + odds_gap * 2.0f;

            const char *sc_lbl = sc_on ? UI_TR("Owned", "Possui") : UI_TR("Save toggle", "Save");
            const float sc_badge_w = calc_badge_w(sc_lbl);
            const char *app_lbl = UI_TR("Apply", "Aplicar");
            const float app_btn_w = std::max(ui_design::sc(80.0f), ImGui::CalcTextSize(app_lbl, nullptr, true).x + ui_design::sc(28.0f));
            const float stepper_w = ui_design::sc(30.0f) * 2.0f + ui_design::sc(64.0f) + ui_design::sc(4.0f) * 2.0f;
            const char *applied_lbl = UI_TR("Applied", "Aplicado");
            const float applied_badge_w = was_applied ? (calc_badge_w(applied_lbl) + ctrl_gap) : 0.0f;

            float right_w = pad_r * 2.0f;
            if (is_shiny_odds || is_exp_mult) {
                right_w += odds_ctrl_w + ctrl_gap + rt_badge_w;
            } else if (c.runtime) {
                right_w += tog_w + ctrl_gap + rt_badge_w;
            } else if (c.toggle) {
                right_w += tog_w + ctrl_gap + sc_badge_w;
            } else {
                right_w += app_btn_w + ctrl_gap + stepper_w + applied_badge_w;
            }

            // Under the text instead of beside it where they would leave it no room (narrow window or 175-200% scale)
            // (text_off: the text's left margin, after the icon)
            const bool is_trade_evo = (std::strcmp(c.id, "trade_evolution") == 0);
            static bool trade_guide_open = false;

            const float icon_sz = ui_design::sc(44.0f);
            const float text_off = ui_design::sc(14.0f) + icon_sz + ui_design::sc(12.0f);
            const float text_need = ui_design::sc(178.0f);
            const bool stacked = rw - right_w - text_off < text_need;
            const float base_rh = stacked ? ui_design::sc(108.0f) : ui_design::sc(72.0f);
            // For trade_evolution, reserve space inside the card for the guide toggle + optional National Dex table.
            const float guide_btn_h = ui_design::sc(26.0f);
            const float guide_row_h = ui_design::sc(20.0f);
            const bool guide_two_col = (rw >= ui_design::sc(620.0f));
            const float guide_body_h = trade_guide_open
                                           ? (ui_design::sc(44.0f) + (guide_two_col ? 9.0f : 17.0f) * guide_row_h + ui_design::sc(16.0f))
                                           : 0.0f;
            const float rh = is_trade_evo
                                 ? (base_rh + ui_design::sc(6.0f) + guide_btn_h + ui_design::sc(8.0f) + guide_body_h)
                                 : base_rh;
            const ImVec2 b(pos.x + rw, pos.y + rh);
            const float ctrl_cy = stacked ? (pos.y + base_rh - ui_design::sc(26.0f)) : (pos.y + base_rh * 0.5f);
            const float badge_y = ctrl_cy - badge_h * 0.5f;
            const float tog_y = ctrl_cy - tog_h * 0.5f;
            const float btn_y = ctrl_cy - btn_h * 0.5f;

            dl->AddRectFilled(pos, b, ui_design::to_u32(t.bg_sidebar), rad_md);
            dl->AddRect(pos, b,
                        ui_design::to_u32(row_active ? ui_design::with_alpha(slot_acc, 0.42f) : t.border_subtle),
                        rad_md, 0, 1.0f);
            if (row_active) {
                const ImVec4 strip_c = (was_applied || sc_on) ? t.status_success : slot_acc;
                dl->AddRectFilled(pos, ImVec2(pos.x + ui_design::sc(3.0f), b.y),
                                  ui_design::to_u32(strip_c), rad_md, ImDrawFlags_RoundCornersLeft);
            }

            // The item's own icon, from the player's game; until it is made, and for what isn't an item, a drawn one
            {
                const ImVec2 ia(pos.x + ui_design::sc(14.0f), pos.y + ui_design::sc(14.0f));
                const ImVec2 ib(ia.x + icon_sz, ia.y + icon_sz);
                const int item = cheat_icon_item(c.id);
                const uint64_t tex = item && cb.lookup_item_icon ? cb.lookup_item_icon(item) : 0;
                if (tex) {
                    dl->AddImage(static_cast<ImTextureID>(tex), ia, ib);
                } else {
                    dl->AddRectFilled(ia, ib, ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_SM));
                    const ImVec2 mid((ia.x + ib.x) * 0.5f, (ia.y + ib.y) * 0.5f);
                    ui_design::draw_icon(dl, ui_design::Icon::Enhancements, mid, ui_design::sc(20.0f),
                                         ui_design::to_u32(c.category == CHEAT_CAT_SHINY ? slot_acc : t.text_muted));
                }
            }

            const float text_x = pos.x + text_off;
            dl->PushClipRect(ImVec2(text_x, pos.y), ImVec2(std::max(text_x + ui_design::sc(80.0f), b.x - (stacked ? pad_r : right_w)), b.y), true);
#ifdef POKEV_UI_TEST_RECORD_BUTTON
            pokev_ui_test_record_text("##cheat_row_text", text_need, b.x - (stacked ? pad_r : right_w) - text_x);
#endif

            ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
            const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
            const char *name = UI_TR(c.name_en, c.name_pt);
            dl->AddText(bf, bfsz, ImVec2(text_x, pos.y + ui_design::sc(12.0f)), ui_design::to_u32(t.text_primary), name);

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
            dl->AddText(cf, cfsz, ImVec2(text_x, pos.y + ui_design::sc(38.0f)), ui_design::to_u32(t.text_muted), sub.c_str());
            dl->PopClipRect();

            // Right-hand controls per cheat type (positioned right-to-left from measured widths)
            if (is_shiny_odds) {
                // Upstream PR #189 + per-game isolation: 5 selectable base odds tiers (1/4096 off .. 1/64, or custom Nx)
                const uint32_t less = rt_sv_shiny_tier_step(shiny_rate, -1);
                const uint32_t more = rt_sv_shiny_tier_step(shiny_rate, +1);
                uint32_t want = shiny_rate;
                const float sx = b.x - pad_r - odds_ctrl_w;
                ImGui::SetCursorScreenPos(ImVec2(sx - ctrl_gap - rt_badge_w, badge_y));
                ui::badge(rt_lbl, ui::SemanticTone::Info);

                ImGui::SetCursorScreenPos(ImVec2(sx, btn_y));
                if (ui::button("##odds_less", "-", ui::ButtonVariant::Secondary, less != shiny_rate, std::nullopt, odds_bw, btn_h)) {
                    want = less;
                }
                const ImVec2 box_a(sx + odds_bw + odds_gap, btn_y);
                const ImVec2 box_b(box_a.x + odds_lw, box_a.y + btn_h);
                const float rad_sm = ui_design::sc(ui_design::RAD_SM);
                dl->AddRectFilled(box_a, box_b, ui_design::to_u32(t.surface_1), rad_sm);
                dl->AddRect(box_a, box_b,
                            ui_design::to_u32(shiny_rate > 1u ? ui_design::with_alpha(t.status_success, 0.55f) : t.border_subtle),
                            rad_sm, 0, 1.0f);
                char odds_buf[24];
                rt_sv_shiny_tier_label(odds_buf, sizeof odds_buf, shiny_rate);
                const ImVec2 osz = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, odds_buf);
                dl->AddText(bf, bfsz,
                            ImVec2(box_a.x + (odds_lw - osz.x) * 0.5f, box_a.y + (btn_h - osz.y) * 0.5f),
                            ui_design::to_u32(shiny_rate > 1u ? t.status_success : t.text_secondary), odds_buf);

                ImGui::SetCursorScreenPos(ImVec2(box_b.x + odds_gap, btn_y));
                if (ui::button("##odds_more", "+", ui::ButtonVariant::Secondary, more != shiny_rate, std::nullopt, odds_bw, btn_h)) {
                    want = more;
                }
                if (want != shiny_rate) {
                    if (cb.set_shiny_rate) {
                        cb.set_shiny_rate(cheat_slot, want);
                    } else if (cb.set_runtime_cheat) {
                        cb.set_runtime_cheat(cheat_slot, c.id, want > 1u);
                    }
                }
            } else if (is_exp_mult) {  // 0.50x to 2.00x in steps of 0.05, as wide as the stepper
                const float sx = b.x - pad_r - odds_ctrl_w;
                ImGui::SetCursorScreenPos(ImVec2(sx - ctrl_gap - rt_badge_w, badge_y));
                ui::badge(rt_lbl, ui::SemanticTone::Info);
                ImGui::SetCursorScreenPos(ImVec2(sx, ctrl_cy - ImGui::GetFrameHeight() * 0.5f));
                int step = std::clamp(exp_mult, 50, 200) / 5;
                char mult_lbl[16];  // (no conversion in it: ImGui shows it as it is)
                std::snprintf(mult_lbl, sizeof mult_lbl, "%.2fx", step * 0.05);
                ImGui::SetNextItemWidth(odds_ctrl_w);
                if (ImGui::SliderInt("##exp_mult", &step, 10, 40, mult_lbl, ImGuiSliderFlags_NoInput) && cb.set_exp_mult)
                    cb.set_exp_mult(step * 5);
            } else if (c.runtime) {
                const float tx = b.x - pad_r - tog_w;
                ImGui::SetCursorScreenPos(ImVec2(tx - ctrl_gap - rt_badge_w, badge_y));
                ui::badge(rt_lbl, ui::SemanticTone::Info);
                ImGui::SetCursorScreenPos(ImVec2(tx, tog_y));
                bool on = cb.get_runtime_cheat ? cb.get_runtime_cheat(cheat_slot, c.id) : false;
                if (ui::toggle_switch("##rt_tog", &on, true)) {
                    if (cb.set_runtime_cheat) cb.set_runtime_cheat(cheat_slot, c.id, on);
                }
            } else if (c.toggle) {
                const auto &sc = wf_snap.shiny_charm_for(cheat_slot);
                const bool en = !busy && cb.cheat_workflow != nullptr &&
                                cheat_shiny_charm_enabled(has_save, c.supported, sc);
                const float tx = b.x - pad_r - tog_w;
                ImGui::SetCursorScreenPos(ImVec2(tx - ctrl_gap - sc_badge_w, badge_y));
                ui::badge(sc_lbl, sc.owned ? ui::SemanticTone::Success : ui::SemanticTone::Neutral);
                ImGui::SetCursorScreenPos(ImVec2(tx, tog_y));
                bool on = sc.valid && sc.owned;
                if (ui::toggle_switch("##sc_tog", &on, en)) {
                    if (on) {
                        cb.cheat_workflow->apply_cheats(cheat_slot, {{c.id, 1}}, "");
                    } else {
                        cb.cheat_workflow->apply_cheats(cheat_slot, {}, c.id);
                    }
                }
            } else {
                const float ax = b.x - pad_r - app_btn_w;
                const float stx = ax - ctrl_gap - stepper_w;
                if (was_applied) {
                    ImGui::SetCursorScreenPos(ImVec2(stx - applied_badge_w, badge_y));
                    ui::badge(applied_lbl, ui::SemanticTone::Success);
                }
                ImGui::SetCursorScreenPos(ImVec2(stx, btn_y));
                ui::numeric_stepper("##cqty", &c.qty, 1, c.max_qty, 10, has_save && !busy);
                ImGui::SetCursorScreenPos(ImVec2(ax, btn_y));
                if (ui::button("##capply", app_lbl, ui::ButtonVariant::Secondary,
                               has_save && !busy && c.supported && cb.cheat_workflow != nullptr,
                               std::nullopt, app_btn_w, btn_h)) {
                    cb.cheat_workflow->apply_cheats(cheat_slot, {{c.id, c.qty}}, "");
                }
            }

            if (is_trade_evo) {
                const float gx = pos.x + ui_design::sc(14.0f);
                const float gw = std::max(ui_design::sc(120.0f), rw - ui_design::sc(28.0f));
                const float gy = pos.y + base_rh + ui_design::sc(2.0f);
                dl->AddLine(ImVec2(gx, gy - ui_design::sc(2.0f)), ImVec2(gx + gw, gy - ui_design::sc(2.0f)),
                            ui_design::to_u32(t.border_subtle), 1.0f);
                ImGui::SetCursorScreenPos(ImVec2(gx, gy + ui_design::sc(4.0f)));
                const char *guide_lbl = trade_guide_open
                                            ? UI_TR("Hide evolution guide", "Ocultar guia de evoluções")
                                            : UI_TR("How it works & evolution list (National Dex order)", "Como funciona e lista de evoluções (ordem National Dex)");
                if (ui::button("##trade_evo_guide_btn", guide_lbl, ui::ButtonVariant::Ghost, true,
                               trade_guide_open ? ui_design::Icon::ChevUp : ui_design::Icon::ChevDown,
                               0.0f, guide_btn_h)) {
                    trade_guide_open = !trade_guide_open;
                }
                if (trade_guide_open) {
                    const float body_y = gy + ui_design::sc(4.0f) + guide_btn_h + ui_design::sc(6.0f);
                    const char *how = UI_TR("Level up the Pokémon at or above the level listed (battle or Rare/Exp. Candy). When an item is listed, it must be holding that item.",
                                            "Suba o Pokémon de nível no nível listado ou acima (batalha ou Rare/Exp. Candy). Quando houver item listado, ele precisa estar segurando esse item.");
                    dl->AddText(cf, cfsz, ImVec2(gx, body_y), ui_design::to_u32(t.text_secondary), how, nullptr, gw);

                    // All 17 entries (18 rules including Alolan Graveler) strictly ordered by National Dex number.
                    static const struct {
                        const char *dex;
                        const char *evo;
                        int lvl;
                        const char *item;
                    } kRows[17] = {
                        {"#061", "Poliwhirl -> Politoed",        37, "King's Rock"},
                        {"#075", "Graveler (Kanto/Alola) -> Golem", 36, nullptr},
                        {"#079", "Slowpoke -> Slowking",         37, "King's Rock"},
                        {"#093", "Haunter -> Gengar",            36, nullptr},
                        {"#112", "Rhydon -> Rhyperior",          48, "Protector"},
                        {"#117", "Seadra -> Kingdra",            40, "Dragon Scale"},
                        {"#123", "Scyther -> Scizor",            35, "Metal Coat"},
                        {"#125", "Electabuzz -> Electivire",     40, "Electirizer"},
                        {"#126", "Magmar -> Magmortar",          40, "Magmarizer"},
                        {"#137", "Porygon -> Porygon2",          20, "Up-Grade"},
                        {"#233", "Porygon2 -> Porygon-Z",        32, "Dubious Disc"},
                        {"#349", "Feebas -> Milotic",            32, "Prism Scale"},
                        {"#356", "Dusclops -> Dusknoir",         42, "Reaper Cloth"},
                        {"#533", "Gurdurr -> Conkeldurr",        36, nullptr},
                        {"#686", "Inkay -> Malamar",             30, nullptr},
                        {"#708", "Phantump -> Trevenant",        32, nullptr},
                        {"#963", "Finizen -> Palafin",           38, nullptr},
                    };
                    const float tbl_y0 = body_y + ui_design::sc(36.0f);
                    const float col_gap_g = ui_design::sc(18.0f);
                    const float col_w = guide_two_col ? (gw - col_gap_g) * 0.5f : gw;
                    const int per_col = guide_two_col ? 9 : 17;
                    for (int ri = 0; ri < 17; ri++) {
                        const int col_idx = guide_two_col ? (ri / per_col) : 0;
                        const int row_idx = guide_two_col ? (ri % per_col) : ri;
                        const float rx = gx + col_idx * (col_w + col_gap_g);
                        const float ry = tbl_y0 + row_idx * guide_row_h;
                        char req[64];
                        if (kRows[ri].item) {
                            std::snprintf(req, sizeof req, "%s %d + %s", UI_TR("Lv.", "Nv."), kRows[ri].lvl,
                                          UI_TR(kRows[ri].item, kRows[ri].item));
                        } else {
                            std::snprintf(req, sizeof req, "%s %d", UI_TR("Lv.", "Nv."), kRows[ri].lvl);
                        }
                        const ImVec2 req_sz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, req);
                        const float req_x = rx + col_w - req_sz.x;
                        dl->PushClipRect(ImVec2(rx, ry), ImVec2(std::max(rx + ui_design::sc(40.0f), req_x - ui_design::sc(6.0f)), ry + guide_row_h), true);
                        dl->AddText(cf, cfsz, ImVec2(rx, ry + ui_design::sc(2.0f)), ui_design::to_u32(t.text_muted), kRows[ri].dex);
                        dl->AddText(cf, cfsz, ImVec2(rx + ui_design::sc(36.0f), ry + ui_design::sc(2.0f)), ui_design::to_u32(t.text_primary), UI_TR(kRows[ri].evo, kRows[ri].evo));
                        dl->PopClipRect();
                        dl->AddText(cf, cfsz, ImVec2(req_x, ry + ui_design::sc(2.0f)),
                                    ui_design::to_u32(kRows[ri].item ? slot_acc : t.status_success), req);
                    }
                }
            }

            ImGui::SetCursorScreenPos(ImVec2(pos.x, b.y + ui_design::sc(ui_design::SP_2)));
            ImGui::Dummy(ImVec2(1.0f, 0.0f));
            ImGui::PopID();
        }
        if (shown == 0 && !clothing_shown) {
            ui::empty_state("##tools_cheats_empty", ui_design::Icon::Search,
                            UI_TR("No matching cheats", "Nenhum cheat encontrado"),
                            UI_TR("Try clearing the search box or switching to the All category.",
                                  "Tente limpar a busca ou selecionar a categoria Todos."));
        }
    }
    ui::card_end();
    }
    if (clothing_shown) {
        if (active_cat != kClothingTab) ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
        render_clothing_card(fonts, cb, cheat_slot, wf_snap, has_save, busy);
    }
}

// ========================================================================= 3. Battle Tower
void render_battle_tower_subtab(const ui_design::FontSet &fonts, bool is_scarlet) {
    const auto &t = ui_design::tokens();
    if (ui::card_begin("##tools_tower_card", ImVec2(0.0f, 0.0f), ui_design::game_accent(is_scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Battle Tower", "Torre de Batalha"));
        if (fonts.h2) ImGui::PopFont();
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        ui::badge(UI_TR("F1 menu sync", "Sinc. menu F1"), ui::SemanticTone::Info);

        ImGui::Spacing();
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s",
                           UI_TR("Shared with the in-game F1 menu · saved automatically",
                                 "Compartilhado com o menu F1 do jogo · salvo automaticamente"));
        if (fonts.caption) ImGui::PopFont();
        ui::divider(ui_design::SP_3);

        // Single-source-of-truth Battle Tower panel (tab_tower(false) in menu.mm, category 13)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_4)));
        ImGui::BeginChild("##tools_tower_body", ImVec2(0.0f, ui_design::sc(520.0f)), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NavFlattened);
        const float scale = 1.0f;
        ImFont *f_body = fonts.body ? fonts.body : ImGui::GetFont();
        ImFont *f_h2 = fonts.h2 ? fonts.h2 : f_body;
        menu_draw_category_content(13, scale, f_body, f_h2);
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }
    ui::card_end();
}

// ========================================================================= 3b. Link Play
void render_link_play_subtab(const ui_design::FontSet &fonts, bool is_scarlet) {
    const auto &t = ui_design::tokens();
    if (ui::card_begin("##tools_linkplay_card", ImVec2(0.0f, 0.0f), ui_design::game_accent(is_scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Link Play", "Link Play"));
        if (fonts.h2) ImGui::PopFont();
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        ui::badge(UI_TR("F1 menu sync", "Sinc. menu F1"), ui::SemanticTone::Info);

        ImGui::Spacing();
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s",
                           UI_TR("Shared with Settings and the in-game F1 menu · saved automatically",
                                 "Compartilhado com Configurações e o menu F1 do jogo · salvo automaticamente"));
        if (fonts.caption) ImGui::PopFont();
        ui::divider(ui_design::SP_3);

        // Single-source-of-truth Link Play panel (tab_linkplay in menu.mm, category 12)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_4)));
        ImGui::BeginChild("##tools_linkplay_body", ImVec2(0.0f, ui_design::sc(520.0f)), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NavFlattened);
        const float scale = 1.0f;
        ImFont *f_body = fonts.body ? fonts.body : ImGui::GetFont();
        ImFont *f_h2 = fonts.h2 ? fonts.h2 : f_body;
        menu_draw_category_content(12, scale, f_body, f_h2);
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }
    ui::card_end();
}

// ========================================================================= 3c. Randomizer (runtime/hle/sv_spawn_random.c)
void render_randomizer_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts, bool is_scarlet) {
    const auto &t = ui_design::tokens();
    const auto prep = ctrl.state().spawn_data[slot_index(ctrl.state().active_game)];
    static SvSpawnSettings s;
    static char text[10];
    static int shown = -1;  // (the last frame this was drawn: the file is read again on coming back)
    if (ImGui::GetFrameCount() != shown + 1) {
        s = sv_spawn_saved();
        std::snprintf(text, sizeof text, s.seed ? "%u" : "", s.seed);
    }
    shown = ImGui::GetFrameCount();

    if (ui::card_begin("##tools_random_card", ImVec2(0.0f, 0.0f), ui_design::game_accent(is_scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Wild Pokémon randomizer", "Randomizer de Pokémon selvagens"));
        if (fonts.h2) ImGui::PopFont();
        ui::align_right(ui_design::sc(44.0f));
        bool on = s.on;
        if (ui::toggle_switch("##random_on", &on, true)) {
            s.on = on;
            if (on && !s.seed) s.seed = sv_spawn_seed_new(), std::snprintf(text, sizeof text, "%u", s.seed);
            sv_spawn_save(s);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", UI_TR("Each wild species becomes another one of similar strength that lives on the same things (land, water or air), in Paldea, Kitakami and the Blueberry Academy. All of them can still be caught, and no story legendary appears. Nothing is written to your save: turn it off and the wild is the original again.",
                                       "Cada espécie selvagem vira outra de força parecida que vive no mesmo ambiente (terra, água ou ar), em Paldea, Kitakami e na Blueberry Academy. Todas continuam capturáveis, e nenhum lendário da história aparece. Nada é gravado no seu save: desligando, o mundo volta ao original."));
        ImGui::PopStyleColor();
        ui::divider(ui_design::SP_3);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(UI_TR("Seed", "Seed"));
        ImGui::SameLine();
        if (ui::text_field("##random_seed", text, sizeof text, "", ui_design::sc(140.0f), ImGuiInputTextFlags_CharsDecimal)) {
            const unsigned long v = std::strtoul(text, nullptr, 10);
            if (v >= 1 && v <= SV_SPAWN_SEED_MAX) s.seed = static_cast<uint32_t>(v), sv_spawn_save(s);
        }
        ImGui::SameLine();
        if (ui::button("##random_seed_new", UI_TR("New seed", "Nova seed"), ui::ButtonVariant::Secondary, true,
                       ui_design::Icon::Updates, 0.0f, ui_design::sc(28.0f))) {
            s.seed = sv_spawn_seed_new();
            std::snprintf(text, sizeof text, "%u", s.seed);
            sv_spawn_save(s);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextWrapped("%s", UI_TR("The same seed, with the same encounter options, makes the same world. It applies to both games, from the next time you press Play.",
                                       "A mesma seed, com as mesmas opções de encontros, gera o mesmo mundo. Vale para os dois jogos, a partir da próxima vez que você apertar Play."));
        ImGui::PopStyleColor();
        using Prep = LauncherAppState::ScenePrep;
        if (s.on && (prep == Prep::Making || prep == Prep::Failed)) {
            ImGui::PushStyleColor(ImGuiCol_Text, prep == Prep::Making ? t.status_info : t.status_warning);
            ImGui::TextWrapped("%s", prep == Prep::Making
                ? UI_TR("Preparing it from your game files… this takes a few seconds.",
                        "Preparando a partir dos seus arquivos do jogo… leva alguns segundos.")
                : UI_TR("It couldn't be prepared from your game files, so it stays off. It is tried again the next time you open this program.",
                        "Não foi possível preparar a partir dos seus arquivos do jogo, então fica desativado. Uma nova tentativa é feita na próxima vez que você abrir este programa."));
            ImGui::PopStyleColor();
        }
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

        const float bw = ImGui::CalcTextSize(badge_lbl).x + ui_design::sc(22.0f);
        ui::align_right(bw);
        ui::badge(badge_lbl, tone);

        ui::divider(ui_design::SP_3);

        // Exact legacy status line coverage
        char status_line[320];
        if (!hd.have_tool) {
            // (only the Windows release ships zahd: elsewhere its absence is expected, not a broken install)
#ifdef _WIN32
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Not in this build (zahd missing)", "Não incluído nesta versão (falta o zahd)"));
#else
            std::snprintf(status_line, sizeof status_line, "%s",
                          UI_TR("Creating HD textures is only available in the Windows version",
                                "Criar texturas HD só está disponível na versão para Windows"));
#endif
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

        // Status summary well (recessed dark graphite container)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));
        if (ImGui::BeginChild("##tools_hd_status_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar)) {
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
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Scales the game's textures to twice their size with Real-ESRGAN on your graphics card, from your own game files. The whole game takes hours and ~30 GB (Violet on an RTX 4060: ~12 h); small textures go first. It pauses while you play and goes on when this screen opens. Textures already made are used at the next start. Switch them in Settings > Video > Textures (F1 in game).",
                                 "Amplia as texturas do jogo para o dobro do tamanho com o Real-ESRGAN na sua placa de vídeo, a partir dos seus arquivos do jogo. O jogo inteiro leva horas e ~30 GB (Violet numa RTX 4060: ~12 h); as texturas pequenas vêm primeiro. Pausa enquanto você joga e continua quando esta tela abre. As texturas já feitas valem no próximo início. Troque em Configurações > Vídeo > Texturas (F1 no jogo)."));
        ImGui::PopStyleColor();

        ui::divider(ui_design::SP_3);

        const bool busy = ctrl.is_globally_busy();
        // Query free disk space strictly on modal open (not every 60fps frame) against st.data_root.
        static double cached_hd_avail = -1.0;
        static const ImGuiContext *cached_hd_ctx = nullptr;
        if (ImGui::GetCurrentContext() != cached_hd_ctx) {
            cached_hd_ctx = ImGui::GetCurrentContext();
            cached_hd_avail = -1.0;
        }
        if (!hd.running) {
            const bool is_resume = hd.has_progress && !hd.ready;
            const char *btn_lbl = is_resume
                                      ? UI_TR("Continue", "Continuar")
                                      : UI_TR("Create HD textures", "Criar texturas HD");
            const bool can_start = hd.have_tool && hd.have_game && !busy && !hd.ready && hd.usable;
            if (ui::button("##tools_hd_start", btn_lbl, ui::ButtonVariant::Primary, can_start, ui_design::Icon::Play)) {
                cached_hd_avail = query_hd_free_disk_bytes(st.data_root);
                ImGui::OpenPopup("##tools_confirm_hdmake");
            }
        } else {
            if (ui::button("##tools_hd_pause", UI_TR("Pause", "Pausar"), ui::ButtonVariant::Secondary)) {
                if (cb.pause_hd_textures) cb.pause_hd_textures();
                force_hd_probe = true;
            }
        }
        ui::same_row(ui::button_width(UI_TR("Delete HD textures", "Apagar texturas HD"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##tools_hd_del", UI_TR("Delete HD textures", "Apagar texturas HD"),
                       ui::ButtonVariant::Danger, (hd.has_progress || hd.dir_exists) && !busy, ui_design::Icon::Trash)) {
            ImGui::OpenPopup("##tools_confirm_hddel");
        }

        // Disk-space checked Create / Continue confirmation modal (uses cached_hd_avail captured on modal open)
        if (ImGui::IsPopupOpen("##tools_confirm_hdmake")) {
            const double need = (hd.left_bytes >= 0.0 ? hd.left_bytes : 30e9) + 5e9;
            const double have = cached_hd_avail;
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
    for (const auto &d : nuz.dead) cjk_want(d.name.c_str(), nullptr);
    for (const auto &e : nuz.recent_events) cjk_want(e.text.c_str(), nullptr);

    // Run status card (of nuzlocke.txt, only the rules turned off are written)
    if (ui::card_begin("##tools_nuz_card", ImVec2(0.0f, 0.0f),
                       ui_design::game_accent(nuz_slot == GameSlot::Scarlet), ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Nuzlocke Run Inspector", "Inspetor de Nuzlocke"));
        if (fonts.h2) ImGui::PopFont();

        const float sw_w = ui_design::sc(240.0f);
        ui::align_right(sw_w);
        ui::game_switcher("##nuz_slot_sw", &nuz_slot, true, true, sw_w);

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
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            ui::badge(nuz.checksum_valid ? UI_TR("Integrity OK", "Integridade OK")
                                         : UI_TR("Modified outside game", "Modificado fora do jogo"),
                      nuz.checksum_valid ? ui::SemanticTone::Info : ui::SemanticTone::Warning);
        }

        ImGui::Spacing();
        if (nuz.state == NuzlockeState::None) {
            ui::empty_state("##tools_nuz_empty", ui_design::Icon::Tools,
                            UI_TR("No Nuzlocke run found for this game", "Nenhuma run de Nuzlocke encontrada"),
                            UI_TR("Pick Nuzlocke when you enroll in a new adventure. Its rules can be changed here afterwards.",
                                  "Escolha Nuzlocke ao se matricular numa nova aventura. Depois as regras podem ser mudadas aqui."));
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
                ImGui::BeginChild("##nuz_ev_scroll", ImVec2(0.0f, ui_design::sc(160.0f)), false, ImGuiWindowFlags_NoBackground);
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

        // The rules: the toggles of the run under way, or with none, those a new run starts with. How they work together
        // is behind a show / hide button, as the trade evolutions' guide.
        const bool of_run = nuz.state == NuzlockeState::Active;
        const bool editable = !of_run || (nuz.format_version == 2 && nuz.checksum_valid);
        const unsigned off = of_run ? nuz.rules_off : cb.get_nuzlocke_rules_off ? cb.get_nuzlocke_rules_off() : 0;
        const auto heading = [&](const char *text) {
            if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
            ImGui::TextColored(t.text_primary, "%s", text);
            if (fonts.body_bold) ImGui::PopFont();
            ImGui::Spacing();
        };
        heading(of_run ? UI_TR("Rules of this run", "Regras desta run") : UI_TR("Rules for new runs", "Regras das próximas runs"));

        static bool guide_open = false;
        if (ui::button("##nuz_guide_btn",
                       guide_open ? UI_TR("Hide how the rules work", "Ocultar como as regras funcionam")
                                  : UI_TR("Show how the rules work", "Mostrar como as regras funcionam"),
                       ui::ButtonVariant::Ghost, true, guide_open ? ui_design::Icon::ChevUp : ui_design::Icon::ChevDown,
                       0.0f, ui_design::sc(26.0f)))
            guide_open = !guide_open;
        if (guide_open) {
            const auto explain = [&](const NuzlockeText &text) {
                ImGui::TextColored(t.text_primary, "%s", text.label);
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                ImGui::TextWrapped("%s", text.desc);
                ImGui::PopStyleColor();
                ImGui::Spacing();
            };
            ImGui::Spacing();
            for (int i = 0; i < NUZLOCKE_HOW; i++) explain(nuzlocke_how_text(i));
        }

        ImGui::Spacing();

        // A card each, the two locked ones first, then the rest by their names in the language shown. Its (i) says what
        // the rule does: under the mouse as a tooltip, and on A / click as one that stays until B / a click elsewhere.
        struct Card { NuzlockeText text; int rule; };  // rule -1: locked, -2: the watermark (larecomp.ini)
        constexpr int kCards = NUZ_RULES + 3;
        Card cards[kCards] = {{nuzlocke_death_text(), -1}, {nuzlocke_solo_text(), -1}};
        cards[kCards - 1] = {{UI_TR("Show Nuzlocke watermark in-game", "Mostrar marca d'água Nuzlocke no jogo"),
                              UI_TR("A small mark in the bottom left corner while you play. Only to be seen: the rules are the same without it.",
                                    "Uma pequena marca no canto inferior esquerdo enquanto você joga. É só visual: sem ela as regras são as mesmas.")},
                             -2};
        for (int r = 0; r < NUZ_RULES; r++) cards[r + 2] = {nuzlocke_rule_text(r), r};
        std::sort(cards + 2, cards + NUZ_RULES + 2,
                  [](const Card &x, const Card &y) { return std::strcmp(x.text.label, y.text.label) < 0; });

        const float room = ImGui::GetContentRegionAvail().x;
        const int cols = room >= ui_design::sc(840.0f) ? 3 : room >= ui_design::sc(540.0f) ? 2 : 1;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ui_design::sc(4.0f), ui_design::sc(4.0f)));
        if (ImGui::BeginTable("##nuz_rules", cols, ImGuiTableFlags_SizingStretchSame)) {
            for (int i = 0; i < kCards; i++) {
                const Card &c = cards[i];
                ImGui::TableNextColumn();
                ImGui::PushID(i);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const float w = ImGui::GetContentRegionAvail().x, h = ui_design::sc(60.0f);
                const float pad = ui_design::sc(12.0f), info = ui_design::sc(28.0f), tog_w = ui_design::sc(38.0f);
                const float right_w = c.rule == -1 ? ImGui::CalcTextSize(UI_TR("always", "sempre")).x : tog_w;
                const float right_x = pos.x + w - pad - right_w, info_x = right_x - ui_design::sc(8.0f) - info;
                dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), ui_design::to_u32(t.bg_sidebar), ui_design::sc(ui_design::RAD_MD));
                dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), ui_design::to_u32(t.border_subtle), ui_design::sc(ui_design::RAD_MD));

                const float text_w = std::max(ui_design::sc(40.0f), info_x - pos.x - pad - ui_design::sc(6.0f));
                const ImVec2 label_size = ImGui::CalcTextSize(c.text.label, nullptr, false, text_w);
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(pos.x + pad, pos.y + (h - label_size.y) * 0.5f),
                            ui_design::to_u32(t.text_primary), c.text.label, nullptr, text_w);

                ImGui::SetCursorScreenPos(ImVec2(info_x, pos.y + (h - info) * 0.5f));
                if (ui::button("##info", "", ui::ButtonVariant::Ghost, true, std::nullopt, info, info))
                    ImGui::OpenPopup("##info_tip");
                const bool hovered = ImGui::IsItemHovered();
                ui_design::draw_icon(dl, ui_design::Icon::Info, ImVec2(info_x + info * 0.5f, pos.y + h * 0.5f),
                                     ui_design::sc(16.0f), ui_design::to_u32(t.text_secondary));
                const auto tip = [&]() {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_design::sc(320.0f));
                    ImGui::TextUnformatted(c.text.desc);
                    ImGui::PopTextWrapPos();
                };
                if (ImGui::BeginPopup("##info_tip")) {
                    tip();
                    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                        ImGui::CloseCurrentPopup();  // (as the launcher's dialogs: B / Escape)
                    ImGui::EndPopup();
                } else if (hovered) {
                    ImGui::BeginTooltip();
                    tip();
                    ImGui::EndTooltip();
                }

                if (c.rule == -1) {
                    dl->AddText(ImVec2(right_x, pos.y + (h - ImGui::GetFontSize()) * 0.5f), ui_design::to_u32(t.text_muted),
                                UI_TR("always", "sempre"));
                } else if (c.rule == -2) {
                    bool wm = cb.get_nuzlocke_watermark ? cb.get_nuzlocke_watermark() : false;
                    ImGui::SetCursorScreenPos(ImVec2(right_x, pos.y + (h - ui_design::sc(20.0f)) * 0.5f));
                    if (ui::toggle_switch("##nuz_wm_tog", &wm, true) && cb.set_nuzlocke_watermark) cb.set_nuzlocke_watermark(wm);
                } else {
                    bool on = !(off >> c.rule & 1);
                    ImGui::SetCursorScreenPos(ImVec2(right_x, pos.y + (h - ui_design::sc(20.0f)) * 0.5f));
                    if (ui::toggle_switch("##nuz_rule", &on, editable)) {
                        if (!of_run) {
                            if (cb.set_nuzlocke_new_rule) cb.set_nuzlocke_new_rule(c.rule, on);
                        } else if (cb.set_nuzlocke_rule && cb.set_nuzlocke_rule(nuz_slot, c.rule, on))
                            last_nuz_frame = -100;  // (read again on the next frame)
                    }
                }
                ImGui::SetCursorScreenPos(pos);
                ImGui::Dummy(ImVec2(w, h));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        ImGui::Spacing();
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
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    const char *subtabs[7] = {
        UI_TR("Mods", "Mods"),
        UI_TR("Cheats", "Cheats"),
        UI_TR("Battle Tower", "Torre de Batalha"),
        UI_TR("HD Textures", "Texturas HD"),
        UI_TR("Nuzlocke", "Nuzlocke"),
        UI_TR("Link Play", "Link Play"),
        UI_TR("Randomizer", "Randomizer"),
    };
    const ui_design::Icon subtab_icons[7] = {
        ui_design::Icon::Layers,
        ui_design::Icon::Enhancements,
        ui_design::Icon::Games,
        ui_design::Icon::Folder,
        ui_design::Icon::Warning,
        ui_design::Icon::Globe,
        ui_design::Icon::Updates,
    };
    int cur_tab = static_cast<int>(st.tools_tab);
    if (cur_tab < 0 || cur_tab > 6) cur_tab = 0;
    if (ui::subtab_bar("##tools_native_subtabs", subtabs, 7, &cur_tab, is_scarlet, subtab_icons)) {
        ctrl.set_tools_subtab(static_cast<ToolsSubTab>(cur_tab));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    switch (st.tools_tab) {
        case ToolsSubTab::Mods:
            render_mods_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::Cheats:
            render_cheats_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::BattleTower:
            render_battle_tower_subtab(fonts, is_scarlet);
            break;
        case ToolsSubTab::HdTextures:
            render_hd_textures_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::Nuzlocke:
            render_nuzlocke_subtab(ctrl, fonts, cb);
            break;
        case ToolsSubTab::LinkPlay:
            render_link_play_subtab(fonts, is_scarlet);
            break;
        case ToolsSubTab::Randomizer:
            render_randomizer_subtab(ctrl, fonts, is_scarlet);
            break;
    }
}

double query_hd_free_disk_bytes(const std::string &data_root) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path target = data_root.empty() ? fs::current_path(ec) : utf8_path(data_root);
    if (ec || target.empty()) return -1.0;
    // Walk up if data_root hasn't been created yet so std::filesystem::space succeeds on its parent volume.
    while (!target.empty() && !fs::exists(target, ec)) {
        fs::path parent = target.parent_path();
        if (parent == target) break;
        target = parent;
    }
    ec.clear();
    const fs::space_info sp = fs::space(target, ec);
    if (ec || sp.available == static_cast<std::uintmax_t>(-1)) return -1.0;
    return static_cast<double>(sp.available);
}

}  // namespace launcher::views
