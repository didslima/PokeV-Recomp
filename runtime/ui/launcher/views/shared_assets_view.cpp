#include "shared_assets_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/primitives.h"

#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

namespace {

void draw_card_icon_header(const ui_design::FontSet &fonts, ui_design::Icon icon, const ImVec4 &icon_col,
                           const char *title, const char *badge_lbl = nullptr,
                           ui::SemanticTone badge_tone = ui::SemanticTone::Neutral) {
    const auto &t = ui_design::tokens();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float med = ui_design::sc(30.0f);
    dl->AddRectFilled(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.surface_2), ui_design::sc(ui_design::RAD_MD));
    dl->AddRect(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.border_subtle), ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
    ui_design::draw_icon(dl, icon, ImVec2(p.x + med * 0.5f, p.y + med * 0.5f), ui_design::sc(15.0f), ui_design::to_u32(icon_col));

    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + med + ui_design::sc(ui_design::SP_3));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(4.0f));
    if (fonts.h2) ImGui::PushFont(fonts.h2);
    ImGui::TextColored(t.text_primary, "%s", title);
    if (fonts.h2) ImGui::PopFont();

    if (badge_lbl && *badge_lbl) {
        const float bw = ImGui::CalcTextSize(badge_lbl).x + ui_design::sc(22.0f);
        ui::align_right(bw);
        ui::badge(badge_lbl, badge_tone);
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_1)));
}

}  // namespace

void render_shared_assets_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const auto &fs = st.font_status;
    const bool any_font = fs.has_standard || fs.has_extended;

    // ---- 1. Shared Switch Game Font Card
    if (ui::card_begin("##shared_fonts_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        draw_card_icon_header(
            fonts, ui_design::Icon::Globe, any_font ? t.status_success : t.cta_primary,
            UI_TR("Shared Game Font", "Fonte do Jogo (Compartilhada)"),
            (fs.has_standard && fs.has_extended) ? UI_TR("Imported", "Importada")
            : any_font                           ? UI_TR("Partial", "Parcial")
                                                 : UI_TR("Substitute", "Substituta"),
            (fs.has_standard && fs.has_extended) ? ui::SemanticTone::Success
            : any_font                           ? ui::SemanticTone::Info
                                                 : ui::SemanticTone::Neutral);

        ui::divider(ui_design::SP_3);

        // Recessed metadata well
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
        if (ImGui::BeginChild("##shared_fonts_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ui::kv_row(UI_TR("Text font", "Fonte de texto"),
                       fs.has_standard ? UI_TR("Nintendo font (imported)", "fonte da Nintendo (importada)")
                                       : UI_TR("substitute", "substituta"),
                       fs.has_standard ? std::optional<ImVec4>(t.status_success) : std::nullopt);
            ui::kv_row(UI_TR("Button icons", "Ícones dos botões"),
                       fs.has_extended ? UI_TR("imported", "importados")
                                       : UI_TR("substitute", "substitutos"),
                       fs.has_extended ? std::optional<ImVec4>(t.status_success) : std::nullopt);
            ui::kv_row(UI_TR("Chinese and Korean", "Chinês e coreano"),
                       fs.has_cjk ? UI_TR("Nintendo font (imported)", "fonte da Nintendo (importada)")
                                  : UI_TR("substitute", "substituta"),
                       fs.has_cjk ? std::optional<ImVec4>(t.status_success) : std::nullopt, false);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Fonts aren't included. Import your own copies of nintendo_udsg-r_std_003.bfttf and nintendo_ext_003.bfttf (.ttf versions with the same names work too).",
                                 "As fontes não vêm junto. Importe suas próprias cópias de nintendo_udsg-r_std_003.bfttf e nintendo_ext_003.bfttf (versões .ttf com os mesmos nomes também servem)."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);

        if (ui::button("##shared_import_fonts", UI_TR("Import fonts", "Importar fontes"),
                       ui::ButtonVariant::Primary, !st.build.busy, ui_design::Icon::Import, 0.0f, ui_design::sc(36.0f))) {
            ctrl.request_choose_fonts();
        }
        if (any_font) {
            ui::same_row(ui::button_width(UI_TR("Use substitute font", "Usar fonte substituta"), false), ui_design::sc(ui_design::SP_2));
            if (ui::button("##shared_remove_fonts", UI_TR("Use substitute font", "Usar fonte substituta"),
                           ui::ButtonVariant::Secondary, !st.build.busy, std::nullopt, 0.0f, ui_design::sc(36.0f))) {
                ctrl.request_remove_fonts();
            }
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // ---- 2. Shared Compilation Cache & HD Textures Overview
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool two_col = avail_w >= ui_design::sc(760.0f);
    const float col_w = two_col ? std::floor((avail_w - ui_design::sc(ui_design::SP_4)) * 0.5f) : avail_w;
    const float card_min_h = two_col ? ui_design::sc(182.0f) : 0.0f;

    if (card_min_h > 0.0f) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(col_w, card_min_h), ImVec2(col_w, FLT_MAX));
    }
    if (ui::card_begin("##shared_cache_card", ImVec2(col_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        draw_card_icon_header(fonts, ui_design::Icon::Layers, t.cta_primary,
                              UI_TR("Shared Compilation Cache", "Cache de compilação compartilhado"));
        ui::divider(ui_design::SP_3);
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Compiled object files in cache/objects are reused automatically between Pokémon Violet and Pokémon Scarlet.",
                                 "Os arquivos objeto compilados em cache/objects são reutilizados automaticamente entre Pokémon Violet e Pokémon Scarlet."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        if (ui::button("##shared_open_data", UI_TR("Open Data Folder", "Abrir pasta de dados"),
                       ui::ButtonVariant::Secondary, !st.data_root.empty(),
                       ui_design::Icon::Folder, 0.0f, ui_design::sc(36.0f))) {
            ctrl.request_open_data_folder();
        }
    }
    ui::card_end();

    if (two_col) {
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_4));
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
    }

    if (card_min_h > 0.0f) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(col_w, card_min_h), ImVec2(col_w, FLT_MAX));
    }
    if (ui::card_begin("##shared_hd_card", ImVec2(col_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        draw_card_icon_header(fonts, ui_design::Icon::Tools, t.cta_primary,
                              UI_TR("HD Textures", "Texturas HD"));
        ui::divider(ui_design::SP_3);
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Upscaled HD textures in textures/hd are shared across Violet and Scarlet and managed under Tools.",
                                 "Texturas HD em textures/hd são compartilhadas entre Violet e Scarlet e gerenciadas em Ferramentas."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        if (ui::button("##shared_goto_hd", UI_TR("Open HD Textures", "Abrir Texturas HD"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Tools, 0.0f, ui_design::sc(36.0f))) {
            ctrl.set_tools_subtab(ToolsSubTab::HdTextures);
            ctrl.navigate_to(NavSection::Tools);
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
