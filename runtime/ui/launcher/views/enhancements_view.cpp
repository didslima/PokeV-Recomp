#include "enhancements_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../components/inputs.h"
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

const char *localized_profile_title(GameplayProfileKind kind) {
    switch (kind) {
        case GameplayProfileKind::CompleteEdition: return UI_TR("Complete Edition", "Edição Completa");
        case GameplayProfileKind::Custom:          return UI_TR("Custom", "Personalizado");
        case GameplayProfileKind::Vanilla:
        default:                                   return UI_TR("Vanilla", "Vanilla");
    }
}

const char *localized_compat_label(GameCompatibility compat) {
    switch (compat) {
        case GameCompatibility::Violet:  return UI_TR("Violet only", "Somente Violet");
        case GameCompatibility::Scarlet: return UI_TR("Scarlet only", "Somente Scarlet");
        case GameCompatibility::Both:    return UI_TR("Both games", "Ambos os jogos");
        case GameCompatibility::None:
        default:                         return UI_TR("None", "Nenhum");
    }
}

float measure_profile_card_height(const ui_design::FontSet &fonts, const char *desc, float width) {
    const float pad_x = 16.0f;
    const float pad_y = 14.0f;
    const float wrap_w = std::max(60.0f, width - pad_x * 2.0f);
    ImFont *body_font = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float body_sz = body_font->FontSize * ImGui::GetIO().FontGlobalScale;
    ImVec2 dsz = body_font->CalcTextSizeA(body_sz, FLT_MAX, wrap_w, desc ? desc : "");
    return std::max(106.0f, pad_y + 30.0f + dsz.y + 14.0f);
}

bool profile_card(const char *id, const ui_design::FontSet &fonts,
                  const char *title, const char *desc,
                  bool selected, bool is_scarlet, float width, float height) {
    const auto &t = ui_design::tokens();
    const float h = height;

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(id, ImVec2(width, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool focused = ImGui::IsItemFocused();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + width, pos.y + h);

    ImVec4 bg = selected ? t.surface_2 : (hovered ? t.surface_hover : t.surface_1);
    ImVec4 border = selected ? ui_design::game_accent(is_scarlet)
                             : (hovered ? t.border_strong : t.border_subtle);

    dl->AddRectFilled(pos, b, ui_design::to_u32(bg), ui_design::RAD_LG);
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::RAD_LG, 0, selected ? 1.5f : 1.0f);
    if (selected) {
        dl->AddRectFilled(pos, ImVec2(pos.x + 3.0f, b.y),
                          ui_design::game_accent_u32(is_scarlet), ui_design::RAD_LG,
                          ImDrawFlags_RoundCornersLeft);
    }
    if (focused) {
        dl->AddRect(ImVec2(pos.x - 1.5f, pos.y - 1.5f), ImVec2(b.x + 1.5f, b.y + 1.5f),
                    ui_design::to_u32(t.focus_ring), ui_design::RAD_LG + 1.5f, 0, 2.0f);
    }

    const float pad_x = 16.0f;
    const float pad_y = 14.0f;
    const float title_max_x = b.x - (selected ? 36.0f : pad_x);
    dl->PushClipRect(ImVec2(pos.x + pad_x, pos.y + pad_y - 2.0f), ImVec2(title_max_x, pos.y + pad_y + 26.0f), true);
    if (fonts.h2) {
        dl->AddText(fonts.h2, fonts.h2->FontSize * ImGui::GetIO().FontGlobalScale,
                    ImVec2(pos.x + pad_x, pos.y + pad_y), ui_design::to_u32(t.text_primary), title);
    } else {
        dl->AddText(ImVec2(pos.x + pad_x, pos.y + pad_y), ui_design::to_u32(t.text_primary), title);
    }
    dl->PopClipRect();

    if (selected) {
        ui_design::draw_icon(dl, ui_design::Icon::Check,
                             ImVec2(b.x - 20.0f, pos.y + pad_y + 10.0f), 15.0f,
                             ui_design::game_accent_u32(is_scarlet));
    }

    const float wrap_w = std::max(60.0f, width - pad_x * 2.0f);
    ImFont *body_font = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float body_sz = body_font->FontSize * ImGui::GetIO().FontGlobalScale;
    dl->PushClipRect(ImVec2(pos.x + pad_x, pos.y + pad_y + 24.0f), ImVec2(b.x - pad_x, b.y - 8.0f), true);
    dl->AddText(body_font, body_sz, ImVec2(pos.x + pad_x, pos.y + pad_y + 28.0f),
                ui_design::to_u32(t.text_secondary), desc, nullptr, wrap_w);
    dl->PopClipRect();

    return clicked;
}

}  // namespace

void render_enhancements_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.active_game;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const auto &resolved = st.resolved_profile[idx];

    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Gameplay Enhancements", "Aprimoramentos de Jogo"));
    if (fonts.h1) ImGui::PopFont();

    if (fonts.body) ImGui::PushFont(fonts.body);
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
    ImGui::TextWrapped("%s",
                       UI_TR("Choose between unmodified Vanilla gameplay, the curated Complete Edition, or a Custom mix. Profiles never modify your save files and remain separate from Cheats.",
                             "Escolha entre a experiência original Vanilla, a Edição Completa curada ou uma combinação Personalizada. Perfis nunca alteram seus saves e ficam separados dos Cheats."));
    ImGui::PopStyleColor();
    if (fonts.body) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));

    // Active game & profile context banner (accurately distinguishes saved preference vs active modifications)
    std::string ctx_title = std::string(slot_display_name(slot)) + " · " +
                            localized_profile_title(resolved.active_profile);
    ui::SemanticTone ctx_tone = ui::SemanticTone::Success;
    std::string ctx_body;
    if (!resolved.is_non_vanilla) {
        ctx_tone = ui::SemanticTone::Success;
        ctx_body = UI_TR("Original Vanilla experience active — all gameplay enhancements are off.",
                         "Experiência original Vanilla ativa — todos os aprimoramentos de jogo estão desativados.");
    } else if (resolved.items.empty()) {
        ctx_tone = ui::SemanticTone::Info;
        ctx_body = UI_TR("Profile preference saved (0 enhancements registered in this build — gameplay remains Vanilla until enhancements are added).",
                         "Preferência de perfil salva (0 aprimoramentos registrados nesta versão — o jogo permanece Vanilla até que aprimoramentos sejam adicionados).");
    } else if (!resolved.is_modified) {
        ctx_tone = ui::SemanticTone::Info;
        ctx_body = UI_TR("Profile selected, but no compatible enhancements are currently active for this game.",
                         "Perfil selecionado, mas nenhum aprimoramento compatível está ativo para este jogo.");
    } else {
        ctx_tone = is_scarlet ? ui::SemanticTone::Scarlet : ui::SemanticTone::Violet;
        ctx_body = UI_TR("Modified gameplay profile active. Compatibility is checked independently for Violet and Scarlet.",
                         "Perfil de jogo modificado ativo. A compatibilidade é avaliada separadamente para Violet e Scarlet.");
    }
    ui::banner("##enh_ctx", ctx_tone, ctx_title.c_str(), ctx_body.c_str());

    if (resolved.incompatible_selected_count > 0) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        char inc_buf[192];
        std::snprintf(inc_buf, sizeof inc_buf,
                      UI_TR("%zu selected enhancement(s) are not compatible with %s and remain inactive while your saved choices are preserved.",
                            "%zu aprimoramento(s) selecionado(s) não são compatíveis com %s e permanecem inativos sem apagar suas escolhas salvas."),
                      resolved.incompatible_selected_count, slot_display_name(slot));
        ui::banner("##enh_incompat_notice", ui::SemanticTone::Warning,
                   UI_TR("Some saved enhancements are inactive for this game",
                         "Alguns aprimoramentos salvos estão inativos para este jogo"),
                   inc_buf);
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    if (fonts.kicker) ImGui::PushFont(fonts.kicker);
    ImGui::TextColored(t.text_muted, "%s", UI_TR("GAMEPLAY PROFILE", "PERFIL DE JOGO"));
    if (fonts.kicker) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    // 3 Profile selector cards (uniform measured height so longer PT/ES/ZH descriptions never clip)
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool three_col = avail_w >= 720.0f;
    const float card_w = three_col ? std::floor((avail_w - ui_design::SP_3 * 2.0f) / 3.0f) : avail_w;

    const char *desc_vanilla = UI_TR("Original Pokémon Scarlet & Violet gameplay with zero enhancements enabled.",
                                     "Jogabilidade original de Pokémon Scarlet & Violet sem aprimoramentos ativos.");
    const char *desc_complete = UI_TR("Curated collection of compatible enhancements for an expanded Paldea experience.",
                                      "Coleção curada de aprimoramentos compatíveis para uma experiência expandida em Paldea.");
    const char *desc_custom = UI_TR("Choose individual modular enhancements with explicit Violet/Scarlet compatibility.",
                                    "Escolha aprimoramentos modulares individuais com compatibilidade explícita para Violet/Scarlet.");
    const float h_van = measure_profile_card_height(fonts, desc_vanilla, card_w);
    const float h_com = measure_profile_card_height(fonts, desc_complete, card_w);
    const float h_cus = measure_profile_card_height(fonts, desc_custom, card_w);
    const float row_h = std::max({h_van, h_com, h_cus});

    if (profile_card("##prof_vanilla", fonts, UI_TR("Vanilla", "Vanilla"), desc_vanilla,
                     resolved.active_profile == GameplayProfileKind::Vanilla, is_scarlet, card_w,
                     three_col ? row_h : h_van)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::Vanilla);
    }
    if (three_col) ImGui::SameLine(0.0f, ui_design::SP_3);
    else ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    if (profile_card("##prof_complete", fonts, UI_TR("Complete Edition", "Edição Completa"), desc_complete,
                     resolved.active_profile == GameplayProfileKind::CompleteEdition, is_scarlet, card_w,
                     three_col ? row_h : h_com)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::CompleteEdition);
    }
    if (three_col) ImGui::SameLine(0.0f, ui_design::SP_3);
    else ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    if (profile_card("##prof_custom", fonts, UI_TR("Custom", "Personalizado"), desc_custom,
                     resolved.active_profile == GameplayProfileKind::Custom, is_scarlet, card_w,
                     three_col ? row_h : h_cus)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::Custom);
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_5));

    // Modular Enhancements registry list (honest empty state when 0 registered in M2)
    if (fonts.kicker) ImGui::PushFont(fonts.kicker);
    ImGui::TextColored(t.text_muted, "%s", UI_TR("MODULAR ENHANCEMENTS", "APRIMORAMENTOS MODULARES"));
    if (fonts.kicker) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

    if (resolved.items.empty()) {
        ui::empty_state("##enh_empty", ui_design::Icon::Enhancements,
                        UI_TR("No gameplay enhancements registered in this build",
                              "Nenhum aprimoramento de jogo registrado nesta versão"),
                        UI_TR("The Gameplay Profile system is ready and persists your Vanilla / Complete Edition / Custom choice. Individual modular enhancements (such as unified encounters, Paradox access, and trade evolution alternatives) will appear here as they are implemented in future updates.",
                              "O sistema de Perfis de Jogo está pronto e salva sua escolha entre Vanilla, Edição Completa e Personalizado. Aprimoramentos modulares individuais (como encontros unificados, acesso a Paradox e evoluções por troca) aparecerão aqui conforme forem implementados em futuras atualizações."));
    } else {
        if (ui::card_begin("##enh_list_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            for (size_t i = 0; i < resolved.items.size(); i++) {
                const auto &item = resolved.items[i];
                const auto &d = item.descriptor;

                ImGui::PushID(d.id.c_str());
                if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                ImGui::TextColored(item.compatible ? t.text_primary : t.text_disabled, "%s", d.name.c_str());
                if (fonts.body_bold) ImGui::PopFont();

                ImGui::SameLine(0.0f, ui_design::SP_2);
                ui::badge(localized_compat_label(d.compatibility),
                          item.compatible ? ui::SemanticTone::Neutral : ui::SemanticTone::Warning);
                if (d.included_in_complete_edition) {
                    ImGui::SameLine(0.0f, ui_design::SP_1);
                    ui::badge(UI_TR("Complete Edition", "Edição Completa"), ui::SemanticTone::Info);
                }
                if (item.selected && !item.compatible) {
                    ImGui::SameLine(0.0f, ui_design::SP_1);
                    ui::badge(UI_TR("Selected · Inactive", "Selecionado · Inativo"), ui::SemanticTone::Warning);
                }

                // Right-aligned toggle switch (allow turning OFF an already-selected incompatible Custom item)
                ImGui::SameLine();
                const float rem = ImGui::GetContentRegionAvail().x;
                if (rem > 44.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - 44.0f));
                const bool can_toggle = item.compatible || item.selected;
                bool val = item.compatible ? item.effective : item.selected;
                if (ui::toggle_switch("##enh_tog", &val, can_toggle)) {
                    ctrl.toggle_custom_enhancement(d.id, item.compatible ? val : false);
                }

                if (!d.description.empty()) {
                    if (fonts.caption) ImGui::PushFont(fonts.caption);
                    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                    ImGui::TextWrapped("%s", d.description.c_str());
                    ImGui::PopStyleColor();
                    if (fonts.caption) ImGui::PopFont();
                }
                if (i + 1 < resolved.items.size()) ui::divider(ui_design::SP_3);
                ImGui::PopID();
            }
        }
        ui::card_end();
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // Separation card: Cheats and Debug Tools remain cleanly distinct
    if (ui::card_begin("##enh_separation", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
        ImGui::TextColored(t.text_primary, "%s",
                           UI_TR("Looking for Cheats or Debug Tools?",
                                 "Procurando Cheats ou Ferramentas de Diagnóstico?"));
        if (fonts.body_bold) ImGui::PopFont();

        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Cheats (PKHeX item grants and runtime shiny overrides) and Debug / Diagnostics tools are intentionally kept separate from Gameplay Profiles.",
                                 "Cheats (itens via PKHeX e ajustes de shiny em tempo real) e ferramentas de Diagnóstico são mantidos separadamente dos Perfis de Jogo."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Spacing();
        if (ui::button("##enh_goto_cheats", UI_TR("Open Cheats", "Abrir Cheats"),
                       ui::ButtonVariant::Secondary, !st.build.busy, ui_design::Icon::Tools)) {
            ctrl.set_tools_subtab(ToolsSubTab::Cheats);
            ctrl.navigate_to(NavSection::Tools);
        }
        ImGui::SameLine(0.0f, ui_design::SP_2);
        if (ui::button("##enh_goto_diag", UI_TR("Updates & Diagnostics", "Atualizações e Diagnóstico"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Updates)) {
            ctrl.navigate_to(NavSection::UpdatesDiagnostics);
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
