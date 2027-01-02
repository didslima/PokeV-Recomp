#include "enhancements_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../components/inputs.h"
#include "../components/primitives.h"
#include "../domain/enhancements.h"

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
    const float pad_x = ui_design::sc(16.0f);
    const float pad_y = ui_design::sc(14.0f);
    const float wrap_w = std::max(ui_design::sc(60.0f), width - pad_x * 2.0f);
    ImFont *body_font = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float body_sz = body_font->FontSize * ImGui::GetIO().FontGlobalScale;
    ImVec2 dsz = body_font->CalcTextSizeA(body_sz, FLT_MAX, wrap_w, desc ? desc : "");
    return std::max(ui_design::sc(122.0f), pad_y + ui_design::sc(42.0f) + dsz.y + ui_design::sc(16.0f));
}

bool profile_card(const char *id, const ui_design::FontSet &fonts,
                  ui_design::Icon icon, const char *title, const char *tag_label, const char *desc,
                  bool selected, bool is_scarlet, float width, float height) {
    const auto &t = ui_design::tokens();
    const float h = height;
    const ImVec4 gacc = ui_design::game_accent(is_scarlet);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ui_invisible_button(id, ImVec2(width, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool focused = ImGui::IsItemFocused();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + width, pos.y + h);

    if (selected) {
        ui::draw_subtle_glow(dl, pos, b, gacc, ui_design::sc(ui_design::RAD_LG), 0.70f);
    }

    ImVec4 bg = selected ? t.surface_2 : (hovered ? t.surface_hover : t.surface_1);
    ImVec4 border = selected ? gacc : (hovered ? t.border_strong : t.border_subtle);

    dl->AddRectFilled(pos, b, ui_design::to_u32(bg), ui_design::sc(ui_design::RAD_LG));
    if (selected) {
        // Subtle atmospheric top gradient wash inside the selected profile card
        const ImVec2 wa(pos.x + 1.5f, pos.y + 1.5f);
        const ImVec2 wb(b.x - 1.5f, std::min(b.y - 1.5f, pos.y + ui_design::sc(56.0f)));
        dl->AddRectFilledMultiColor(wa, wb,
                                    ui_design::to_u32(ui_design::with_alpha(gacc, 0.14f)),
                                    ui_design::to_u32(ui_design::with_alpha(gacc, 0.14f)),
                                    ui_design::to_u32(ui_design::with_alpha(gacc, 0.0f)),
                                    ui_design::to_u32(ui_design::with_alpha(gacc, 0.0f)));
        dl->AddRectFilled(pos, ImVec2(pos.x + ui_design::sc(3.0f), b.y),
                          ui_design::game_accent_u32(is_scarlet), ui_design::sc(ui_design::RAD_LG),
                          ImDrawFlags_RoundCornersLeft);
    }
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::sc(ui_design::RAD_LG), 0, selected ? 1.5f : 1.0f);
    if (focused) {
        ui::draw_focus_ring(dl, pos, b, ui_design::sc(ui_design::RAD_LG));
    }

    const float pad_x = ui_design::sc(16.0f);
    const float pad_y = ui_design::sc(14.0f);

    // Icon medallion
    const float med = ui_design::sc(28.0f);
    const ImVec2 med_a(pos.x + pad_x, pos.y + pad_y);
    const ImVec2 med_b(med_a.x + med, med_a.y + med);
    dl->AddRectFilled(med_a, med_b,
                      ui_design::to_u32(selected ? ui_design::with_alpha(gacc, 0.20f) : t.bg_sidebar),
                      ui_design::sc(ui_design::RAD_SM));
    dl->AddRect(med_a, med_b,
                ui_design::to_u32(selected ? ui_design::with_alpha(gacc, 0.55f) : t.border_subtle),
                ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
    ui_design::draw_icon(dl, icon, ImVec2(med_a.x + med * 0.5f, med_a.y + med * 0.5f), ui_design::sc(14.0f),
                         ui_design::to_u32(selected ? gacc : t.text_secondary));

    // Title + compact role tag
    const float title_x = med_b.x + ui_design::sc(10.0f);
    const float title_max_x = b.x - (selected ? ui_design::sc(38.0f) : pad_x);
    dl->PushClipRect(ImVec2(title_x, pos.y + pad_y - ui_design::sc(2.0f)), ImVec2(title_max_x, pos.y + pad_y + ui_design::sc(32.0f)), true);
    ImFont *tf = fonts.h2 ? fonts.h2 : ImGui::GetFont();
    const float tsz = tf->FontSize * ImGui::GetIO().FontGlobalScale;
    dl->AddText(tf, tsz, ImVec2(title_x, pos.y + pad_y - 1.0f), ui_design::to_u32(t.text_primary), title);
    if (tag_label && *tag_label) {
        ImFont *kf = fonts.kicker ? fonts.kicker : (fonts.caption ? fonts.caption : ImGui::GetFont());
        const float ksz = kf->FontSize * ImGui::GetIO().FontGlobalScale;
        dl->AddText(kf, ksz, ImVec2(title_x, pos.y + pad_y + ui_design::sc(18.0f)),
                    ui_design::to_u32(selected ? gacc : t.text_muted), tag_label);
    }
    dl->PopClipRect();

    if (selected) {
        const ImVec2 chk_c(b.x - ui_design::sc(22.0f), pos.y + pad_y + ui_design::sc(14.0f));
        dl->AddCircleFilled(chk_c, ui_design::sc(10.0f), ui_design::to_u32(ui_design::with_alpha(gacc, 0.22f)));
        ui_design::draw_icon(dl, ui_design::Icon::Check, chk_c, ui_design::sc(13.0f), ui_design::game_accent_u32(is_scarlet));
    }

    const float wrap_w = std::max(ui_design::sc(60.0f), width - pad_x * 2.0f);
    ImFont *body_font = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float body_sz = body_font->FontSize * ImGui::GetIO().FontGlobalScale;
    dl->PushClipRect(ImVec2(pos.x + pad_x, pos.y + pad_y + ui_design::sc(38.0f)), ImVec2(b.x - pad_x, b.y - ui_design::sc(8.0f)), true);
    dl->AddText(body_font, body_sz, ImVec2(pos.x + pad_x, pos.y + pad_y + ui_design::sc(42.0f)),
                ui_design::to_u32(t.text_secondary), desc, nullptr, wrap_w);
    dl->PopClipRect();

    return clicked;
}

}  // namespace

// How the Hisuian forms evolve, behind a show / hide button, as the trade evolutions' guide (tools_view.cpp). National
// Dex order. The ones by Soothe Bell, and Lilligant, are what the option adds (tools/za/sv_hisui_forms.py); the others are
// the game's own.
static void hisui_guide(const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    static bool open = false;
    if (ui::button("##hisui_guide_btn",
                   open ? UI_TR("Hide evolution guide", "Ocultar guia de evoluções")
                        : UI_TR("How it works & evolution list (National Dex order)", "Como funciona e lista de evoluções (ordem National Dex)"),
                   ui::ButtonVariant::Ghost, true, open ? ui_design::Icon::ChevUp : ui_design::Icon::ChevDown,
                   0.0f, ui_design::sc(26.0f)))
        open = !open;
    if (!open) return;
    const std::string bell = std::string(" + ") + UI_TR("Soothe Bell", "Soothe Bell");
    const std::string lv = UI_TR("Lv.", "Nv.");
    const std::string use = UI_TR("Use ", "Usar ");
    const struct { const char *dex, *evo; std::string how; } rows[] = {
        {"#058", "Growlithe (Hisui) -> Arcanine", use + UI_TR("Fire Stone", "Fire Stone")},
        {"#100", "Voltorb (Hisui) -> Electrode", use + UI_TR("Leaf Stone", "Leaf Stone")},
        {"#123", "Scyther -> Kleavor", lv + " 30" + bell},
        {"#156", "Quilava -> Typhlosion (Hisui)", lv + " 36" + bell},
        {"#211", "Qwilfish (Hisui) -> Overqwil", UI_TR("Level up knowing Barb Barrage", "Suba de nível sabendo Barb Barrage")},
        {"#215", "Sneasel (Hisui) -> Sneasler", UI_TR("Level up by day + Razor Claw", "Suba de nível de dia + Razor Claw")},
        {"#217", "Ursaring -> Ursaluna", lv + " 30" + bell},
        {"#234", "Stantler -> Wyrdeer", lv + " 25" + bell},
        {"#502", "Dewott -> Samurott (Hisui)", lv + " 36" + bell},
        {"#548", "Petilil -> Lilligant (Hisui)", use + UI_TR("Shiny Stone", "Shiny Stone")},
        {"#550", "Basculin (White) -> Basculegion", UI_TR("Level up after 294 recoil damage", "Suba de nível após 294 de dano de recuo")},
        {"#570", "Zorua (Hisui) -> Zoroark", lv + " 30"},
        {"#627", "Rufflet -> Braviary (Hisui)", lv + " 54" + bell},
        {"#704", "Goomy -> Sliggoo (Hisui)", lv + " 40" + bell},
        {"#705", "Sliggoo (Hisui) -> Goodra", lv + " 50 " + UI_TR("in the rain", "na chuva")},
        {"#712", "Bergmite -> Avalugg (Hisui)", lv + " 37" + bell},
        {"#723", "Dartrix -> Decidueye (Hisui)", lv + " 34" + bell},
    };
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
    ImGui::TextWrapped("%s", UI_TR("Level up at or above the level listed (battle or Rare/Exp. Candy). With Soothe Bell, the Pokémon must be holding it to become the Hisuian one; without it, it evolves as usual. Sneasler, Overqwil, Basculegion and the other forms without the bell are the game's own evolutions.",
                                   "Suba de nível no nível listado ou acima (batalha ou Rare/Exp. Candy). Com Soothe Bell, o Pokémon precisa estar segurando o item para virar o de Hisui; sem ele, evolui normalmente. Sneasler, Overqwil, Basculegion e as outras formas sem o item são evoluções do próprio jogo."));
    ImGui::PopStyleColor();
    if (ImGui::BeginTable("##hisui_evos", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("dex");
        ImGui::TableSetupColumn("evo", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("how", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        for (const auto &r : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(t.text_muted, "%s", r.dex);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", UI_TR(r.evo, r.evo));
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, t.status_success);
            ImGui::TextWrapped("%s", r.how.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
}

void render_enhancements_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const GameSlot slot = st.active_game;
    const int idx = slot_index(slot);
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    const auto &resolved = st.resolved_profile[idx];

    // Header row with active-game identity badge
    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Gameplay Enhancements", "Aprimoramentos de Jogo"));
    if (fonts.h1) ImGui::PopFont();

    ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(3.0f));
    ui::badge(slot_display_name(slot),
              is_scarlet ? ui::SemanticTone::Scarlet : ui::SemanticTone::Violet);

    if (fonts.body) ImGui::PushFont(fonts.body);
    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
    ImGui::TextWrapped("%s",
                       UI_TR("Choose between unmodified Vanilla gameplay, the curated Complete Edition, or a Custom mix. Profiles never modify your save files and remain separate from Cheats.",
                             "Escolha entre a experiência original Vanilla, a Edição Completa curada ou uma combinação Personalizada. Perfis nunca alteram seus saves e ficam separados dos Cheats."));
    ImGui::PopStyleColor();
    if (fonts.body) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));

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
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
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

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    if (fonts.kicker) ImGui::PushFont(fonts.kicker);
    ImGui::TextColored(t.text_muted, "%s", UI_TR("GAMEPLAY PROFILE", "PERFIL DE JOGO"));
    if (fonts.kicker) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    // 3 Profile selector cards (uniform measured height so longer PT/ES/ZH descriptions never clip)
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool three_col = avail_w >= ui_design::sc(720.0f);
    const float card_w = three_col ? std::floor((avail_w - ui_design::sc(ui_design::SP_3) * 2.0f) / 3.0f) : avail_w;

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

    if (profile_card("##prof_vanilla", fonts, ui_design::Icon::Check,
                     UI_TR("Vanilla", "Vanilla"), UI_TR("ORIGINAL", "ORIGINAL"), desc_vanilla,
                     resolved.active_profile == GameplayProfileKind::Vanilla, is_scarlet, card_w,
                     three_col ? row_h : h_van)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::Vanilla);
    }
    if (three_col) ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
    else ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    if (profile_card("##prof_complete", fonts, ui_design::Icon::Enhancements,
                     UI_TR("Complete Edition", "Edição Completa"), UI_TR("CURATED", "CURADO"), desc_complete,
                     resolved.active_profile == GameplayProfileKind::CompleteEdition, is_scarlet, card_w,
                     three_col ? row_h : h_com)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::CompleteEdition);
    }
    if (three_col) ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
    else ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    if (profile_card("##prof_custom", fonts, ui_design::Icon::Settings,
                     UI_TR("Custom", "Personalizado"), UI_TR("MODULAR", "MODULAR"), desc_custom,
                     resolved.active_profile == GameplayProfileKind::Custom, is_scarlet, card_w,
                     three_col ? row_h : h_cus)) {
        ctrl.select_gameplay_profile(GameplayProfileKind::Custom);
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // Modular Enhancements registry card (honest empty state when 0 registered)
    if (ui::card_begin("##enh_list_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Modular Enhancements", "Aprimoramentos modulares"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        char cnt_buf[24];
        std::snprintf(cnt_buf, sizeof cnt_buf, "%zu", resolved.items.size());
        ui::badge(cnt_buf, resolved.items.empty() ? ui::SemanticTone::Neutral : ui::SemanticTone::Info);

        ui::divider(ui_design::SP_3);

        if (resolved.items.empty()) {
            ui::empty_state("##enh_empty", ui_design::Icon::Enhancements,
                            UI_TR("No gameplay enhancements registered in this build",
                                  "Nenhum aprimoramento de jogo registrado nesta versão"),
                            UI_TR("The Gameplay Profile system is ready and persists your Vanilla / Complete Edition / Custom choice. Individual modular enhancements (such as unified encounters, Paradox access, and trade evolution alternatives) will appear here as they are implemented in future updates.",
                                  "O sistema de Perfis de Jogo está pronto e salva sua escolha entre Vanilla, Edição Completa e Personalizado. Aprimoramentos modulares individuais (como encontros unificados, acesso a Paradox e evoluções por troca) aparecerão aqui conforme forem implementados em futuras atualizações."));
        } else {
            for (size_t i = 0; i < resolved.items.size(); i++) {
                const auto &item = resolved.items[i];
                const auto &d = item.descriptor;

                ImGui::PushID(d.id.c_str());
                ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
                ImGui::PushStyleColor(ImGuiCol_Border,
                                      (item.compatible && item.effective)
                                          ? ui_design::with_alpha(ui_design::game_accent(is_scarlet), 0.45f)
                                          : t.border_subtle);
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));
                if (ImGui::BeginChild("##enh_row", ImVec2(0.0f, 0.0f),
                                      ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                    if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                    ImGui::TextColored(item.compatible ? t.text_primary : t.text_disabled, "%s",
                                       ui_tr(d.name.c_str(), d.name_pt.empty() ? d.name.c_str() : d.name_pt.c_str()));
                    if (fonts.body_bold) ImGui::PopFont();

                    ui::same_row(ui::badge_width(localized_compat_label(d.compatibility)), ui_design::sc(ui_design::SP_2));
                    ui::badge(localized_compat_label(d.compatibility),
                              item.compatible ? ui::SemanticTone::Neutral : ui::SemanticTone::Warning);
                    if (d.included_in_complete_edition) {
                        ui::same_row(ui::badge_width(UI_TR("Complete Edition", "Edição Completa")), ui_design::sc(ui_design::SP_1));
                        ui::badge(UI_TR("Complete Edition", "Edição Completa"), ui::SemanticTone::Info);
                    }
                    if (item.selected && !item.compatible) {
                        ui::same_row(ui::badge_width(UI_TR("Selected · Inactive", "Selecionado · Inativo")), ui_design::sc(ui_design::SP_1));
                        ui::badge(UI_TR("Selected · Inactive", "Selecionado · Inativo"), ui::SemanticTone::Warning);
                    }

                    // Right-aligned toggle switch (unavailable controls clearly disabled; incompatible selected items can still be turned OFF)
                    ui::align_right(ui_design::sc(44.0f));
                    const bool can_toggle = item.compatible || item.selected;
                    bool val = item.compatible ? item.effective : item.selected;
                    if (ui::toggle_switch("##enh_tog", &val, can_toggle)) {
                        ctrl.toggle_custom_enhancement(d.id, item.compatible ? val : false);
                    }

                    if (!d.description.empty()) {
                        if (fonts.caption) ImGui::PushFont(fonts.caption);
                        ImGui::PushStyleColor(ImGuiCol_Text, item.compatible ? t.text_secondary : t.text_muted);
                        ImGui::TextWrapped("%s", ui_tr(d.description.c_str(), d.description_pt.empty() ? d.description.c_str()
                                                                                                       : d.description_pt.c_str()));
                        ImGui::PopStyleColor();
                        using Prep = LauncherAppState::ScenePrep;
                        const Prep prep = !item.effective                ? Prep::None
                                          : d.id == kOppositeLegendaryId ? st.opposite_scene[idx]
                                          : d.id == kHisuiFormsId        ? st.hisui_table[idx]
                                                                         : Prep::None;
                        if (prep == Prep::Making || prep == Prep::Failed) {
                            ImGui::PushStyleColor(ImGuiCol_Text, prep == Prep::Making ? t.status_info : t.status_warning);
                            ImGui::TextWrapped("%s", prep == Prep::Making
                                ? UI_TR("Preparing it from your game files… this takes a few seconds.",
                                        "Preparando a partir dos seus arquivos do jogo… leva alguns segundos.")
                                : UI_TR("It couldn't be prepared from your game files, so it stays off. It is tried again the next time you open this program.",
                                        "Não foi possível preparar a partir dos seus arquivos do jogo, então fica desativado. Uma nova tentativa é feita na próxima vez que você abrir este programa."));
                            ImGui::PopStyleColor();
                        }
                        if (fonts.caption) ImGui::PopFont();
                    }
                    if (d.id == kHisuiFormsId) hisui_guide(fonts);
                }
                ImGui::EndChild();
                ImGui::PopStyleVar(3);
                ImGui::PopStyleColor(2);
                if (i + 1 < resolved.items.size()) ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
                ImGui::PopID();
            }
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // Separation card: Cheats and Debug Tools remain cleanly distinct
    if (ui::card_begin("##enh_separation", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float med = ui_design::sc(30.0f);
        dl->AddRectFilled(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_MD));
        dl->AddRect(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.border_subtle), ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
        ui_design::draw_icon(dl, ui_design::Icon::Info,
                             ImVec2(p.x + med * 0.5f, p.y + med * 0.5f), ui_design::sc(15.0f),
                             ui_design::to_u32(t.status_info));

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + med + ui_design::sc(ui_design::SP_3));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(4.0f));
        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
        ImGui::TextColored(t.text_primary, "%s",
                           UI_TR("Looking for Cheats or Debug Tools?",
                                 "Procurando Cheats ou Ferramentas de Diagnóstico?"));
        if (fonts.body_bold) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Cheats (PKHeX item grants and runtime shiny overrides) and Debug / Diagnostics tools are intentionally kept separate from Gameplay Profiles.",
                                 "Cheats (itens via PKHeX e ajustes de shiny em tempo real) e ferramentas de Diagnóstico são mantidos separadamente dos Perfis de Jogo."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        if (ui::button("##enh_goto_cheats", UI_TR("Open Cheats", "Abrir Cheats"),
                       ui::ButtonVariant::Secondary, !st.build.busy, ui_design::Icon::Tools, 0.0f, ui_design::sc(36.0f))) {
            ctrl.set_tools_subtab(ToolsSubTab::Cheats);
            ctrl.navigate_to(NavSection::Tools);
        }
        ui::same_row(ui::button_width(UI_TR("Updates & Diagnostics", "Atualizações e Diagnóstico"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##enh_goto_diag", UI_TR("Updates & Diagnostics", "Atualizações e Diagnóstico"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Updates, 0.0f, ui_design::sc(36.0f))) {
            ctrl.navigate_to(NavSection::UpdatesDiagnostics);
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
