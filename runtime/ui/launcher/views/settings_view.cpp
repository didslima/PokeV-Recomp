#include "settings_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../osk.h"
#include "../components/primitives.h"

#include "imgui.h"
#include <algorithm>

extern "C" {
#include "input_bind.h"
#include "settings.h"
}

// Single-source-of-truth category renderer in runtime/ui/menu.mm.
void menu_draw_category_content(int tab_id, float scale, ImFont *font, ImFont *font_big);
extern int g_tab_request_ext;

namespace launcher::views {

namespace {

struct SettingsTabDef {
    SettingsCategory cat;
    int menu_tab_id;
    ui_design::Icon icon;
    const char *label_en;
    const char *label_pt;
};

constexpr SettingsTabDef kSettingsTabs[] = {
    {SettingsCategory::Controls, 8,  ui_design::Icon::Games,        "Controls",     "Controles"},
    {SettingsCategory::Graphics, 0,  ui_design::Icon::Layers,       "Video",        "Vídeo"},
    {SettingsCategory::Audio,    1,  ui_design::Icon::Info,         "Audio",        "Áudio"},
    {SettingsCategory::General,  10, ui_design::Icon::Settings,     "Game",         "Jogo"},
    {SettingsCategory::LinkPlay, 12, ui_design::Icon::Globe,        "Link Play",    "Link Play"},
    {SettingsCategory::Advanced, 13, ui_design::Icon::Enhancements, "Battle Tower", "Battle Tower"},
};
constexpr int kSettingsTabCount = static_cast<int>(sizeof(kSettingsTabs) / sizeof(kSettingsTabs[0]));

int category_to_index(SettingsCategory cat) {
    for (int i = 0; i < kSettingsTabCount; i++) {
        if (kSettingsTabs[i].cat == cat) return i;
    }
    return 0;  // Controls default (matching F1 menu first tab)
}

}  // namespace

void render_settings_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                          bool input_captured) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);
    const ImVec4 gacc = ui_design::game_accent(is_scarlet);

    // Honor screenshot/test tab jump requests (LARECOMP_LAUNCHER_SHOT=...:settings:<id>).
    if (g_tab_request_ext >= 0) {
        for (int i = 0; i < kSettingsTabCount; i++) {
            if (kSettingsTabs[i].menu_tab_id == g_tab_request_ext) {
                ctrl.set_settings_category(kSettingsTabs[i].cat);
                break;
            }
        }
        g_tab_request_ext = -1;
    }

    int cur_idx = category_to_index(st.settings_category);

    // L1/R1 (unmodified Q/E) cycle settings categories when not typing or capturing a binding.
    const ImGuiIO &io = ImGui::GetIO();
    const bool no_mods = !io.KeyCtrl && !io.KeyAlt && !io.KeySuper;
    if (!input_captured && !ui_text_busy() && !io.WantTextInput &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        int step = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || (no_mods && ImGui::IsKeyPressed(ImGuiKey_E, false))) step = 1;
        else if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (no_mods && ImGui::IsKeyPressed(ImGuiKey_Q, false))) step = -1;
        if (step != 0) {
            cur_idx = (cur_idx + step + kSettingsTabCount) % kSettingsTabCount;
            bind_capture_cancel();
            settings_save();
            ctrl.set_settings_category(kSettingsTabs[cur_idx].cat);
            ctrl.mark_refresh_needed();
        }
    }

    // Header row with F1 menu sync pill & subtle auto-save hint
    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Settings", "Configurações"));
    if (fonts.h1) ImGui::PopFont();

    ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(3.0f));
    ui::badge(UI_TR("F1 menu sync", "Sinc. menu F1"), ui::SemanticTone::Info);

    ImGui::SameLine();
    const char *hint = UI_TR("Shared with the in-game F1 menu · saved automatically",
                             "Compartilhado com o menu F1 do jogo · salvo automaticamente");
    if (fonts.caption) ImGui::PushFont(fonts.caption);
    const float hw = ImGui::CalcTextSize(hint).x;
    const float rem = ImGui::GetContentRegionAvail().x;
    if (rem > hw + ui_design::sc(12.0f)) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - hw));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(5.0f));
        ImGui::TextColored(t.text_muted, "%s", hint);
    }
    if (fonts.caption) ImGui::PopFont();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    const char *labels[kSettingsTabCount];
    ui_design::Icon icons[kSettingsTabCount];
    for (int i = 0; i < kSettingsTabCount; i++) {
        labels[i] = UI_TR(kSettingsTabs[i].label_en, kSettingsTabs[i].label_pt);
        icons[i] = kSettingsTabs[i].icon;
    }
    if (ui::subtab_bar("##settings_subtabs", labels, kSettingsTabCount, &cur_idx, is_scarlet, icons)) {
        bind_capture_cancel();
        settings_save();
        ctrl.set_settings_category(kSettingsTabs[cur_idx].cat);
        ctrl.mark_refresh_needed();
    }

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // Full-height dark-graphite card hosting the single-source-of-truth category pane
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float pane_h = std::max(ui_design::sc(320.0f), avail.y - ui_design::sc(4.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_LG));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_5), ui_design::sc(ui_design::SP_4)));

    if (ImGui::BeginChild("##settings_cat_card", ImVec2(avail.x, pane_h), true,
                          ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NavFlattened)) {
        // Subtle 1px top accent sheen tying Settings cleanly to the Dark Graphite + active game accent
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        dl->AddLine(ImVec2(wp.x + ui_design::sc(ui_design::RAD_LG), wp.y + 1.0f),
                    ImVec2(wp.x + ws.x - ui_design::sc(ui_design::RAD_LG), wp.y + 1.0f),
                    ui_design::to_u32(ui_design::with_alpha(gacc, 0.35f)), 1.0f);

        const float ui = ui_design::ui_scale();
        const float scale = ui * std::clamp(ImGui::GetIO().DisplaySize.y / (900.0f * ui), 0.78f, 1.25f);
        menu_draw_category_content(kSettingsTabs[cur_idx].menu_tab_id, scale, fonts.body, fonts.h2);
    }
    ImGui::EndChild();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

}  // namespace launcher::views
