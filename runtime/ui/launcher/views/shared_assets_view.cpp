#include "shared_assets_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/primitives.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

void render_shared_assets_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const auto &fs = st.font_status;

    // ---- 1. Shared Switch Game Font Card
    if (ui::card_begin("##shared_fonts_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Shared Game Font", "Fonte do Jogo (Compartilhada)"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        ui::kv_row(UI_TR("Text font", "Fonte de texto"),
                   fs.has_standard ? UI_TR("Nintendo font (imported)", "fonte da Nintendo (importada)")
                                   : UI_TR("substitute", "substituta"),
                   fs.has_standard ? std::optional<ImVec4>(t.status_success) : std::nullopt);
        ui::kv_row(UI_TR("Button icons", "Ícones dos botões"),
                   fs.has_extended ? UI_TR("imported", "importados")
                                   : UI_TR("substitute", "substitutos"),
                   fs.has_extended ? std::optional<ImVec4>(t.status_success) : std::nullopt, false);

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Fonts aren't included. Import your own copies of nintendo_udsg-r_std_003.bfttf and nintendo_ext_003.bfttf (.ttf versions with the same names work too).",
                                 "As fontes não vêm junto. Importe suas próprias cópias de nintendo_udsg-r_std_003.bfttf e nintendo_ext_003.bfttf (versões .ttf com os mesmos nomes também servem)."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);

        if (ui::button("##shared_import_fonts", UI_TR("Import fonts", "Importar fontes"),
                       ui::ButtonVariant::Primary, !st.build.busy, ui_design::Icon::Folder)) {
            ctrl.request_choose_fonts();
        }
        if (fs.has_standard || fs.has_extended) {
            ImGui::SameLine(0.0f, ui_design::SP_2);
            if (ui::button("##shared_remove_fonts", UI_TR("Use substitute font", "Usar fonte substituta"),
                           ui::ButtonVariant::Secondary, !st.build.busy)) {
                ctrl.request_remove_fonts();
            }
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));

    // ---- 2. Shared Compilation Cache & HD Textures Overview
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const bool two_col = avail_w >= 760.0f;
    const float col_w = two_col ? std::floor((avail_w - ui_design::SP_4) * 0.5f) : avail_w;

    if (ui::card_begin("##shared_cache_card", ImVec2(col_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Shared Compilation Cache", "Cache de compilação compartilhado"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Compiled object files in cache/objects are reused automatically between Pokémon Violet and Pokémon Scarlet.",
                                 "Os arquivos objeto compilados em cache/objects são reutilizados automaticamente entre Pokémon Violet e Pokémon Scarlet."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);
        if (ui::button("##shared_open_data", UI_TR("Open Data Folder", "Abrir pasta de dados"),
                       ui::ButtonVariant::Secondary, !st.data_root.empty(), ui_design::Icon::Folder)) {
            ctrl.request_open_data_folder();
        }
    }
    ui::card_end();

    if (two_col) {
        ImGui::SameLine(0.0f, ui_design::SP_4);
    } else {
        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_4));
    }

    if (ui::card_begin("##shared_hd_card", ImVec2(col_w, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("HD Textures", "Texturas HD"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Upscaled HD textures in textures/hd are shared across Violet and Scarlet and managed under Tools.",
                                 "Texturas HD em textures/hd são compartilhadas entre Violet e Scarlet e gerenciadas em Ferramentas."));
        ImGui::PopStyleColor();
        if (fonts.caption) ImGui::PopFont();

        ui::divider(ui_design::SP_3);
        if (ui::button("##shared_goto_hd", UI_TR("Open HD Textures", "Abrir Texturas HD"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Tools)) {
            ctrl.set_tools_subtab(ToolsSubTab::HdTextures);
            ctrl.navigate_to(NavSection::Tools);
        }
    }
    ui::card_end();
}

}  // namespace launcher::views
