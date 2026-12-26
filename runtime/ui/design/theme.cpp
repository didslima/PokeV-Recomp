#include "theme.h"

#include <algorithm>

namespace ui_design {

namespace {
float g_ui_scale = 1.0f;
}  // namespace

const UiTokens &tokens() {
    return kDarkTokens;
}

float ui_scale() {
    return g_ui_scale;
}

void set_ui_scale(float dpi_scale) {
    g_ui_scale = std::clamp(dpi_scale, 0.75f, 3.0f);
}

void apply_imgui_style(ImGuiStyle &style, float dpi_scale) {
    const float s = std::clamp(dpi_scale, 1.0f, 3.0f);
    g_ui_scale = s;
    const UiTokens &t = tokens();

    style = ImGuiStyle();
    style.WindowPadding = ImVec2(SP_5 * s, SP_5 * s);
    style.FramePadding = ImVec2(SP_3 * s, SP_2 * s);
    style.CellPadding = ImVec2(SP_2 * s, SP_1 * s);
    style.ItemSpacing = ImVec2(SP_3 * s, SP_2 * s);
    style.ItemInnerSpacing = ImVec2(SP_2 * s, SP_1 * s);
    style.ScrollbarSize = 10.0f * s;
    style.GrabMinSize = 10.0f * s;

    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;

    style.WindowRounding = RAD_LG * s;
    style.ChildRounding = RAD_LG * s;
    style.FrameRounding = RAD_MD * s;
    style.PopupRounding = RAD_LG * s;
    style.ScrollbarRounding = RAD_PILL;
    style.GrabRounding = RAD_SM * s;
    style.TabRounding = RAD_MD * s;

    style.DisabledAlpha = 0.45f;

    ImVec4 *c = style.Colors;
    c[ImGuiCol_Text] = t.text_primary;
    c[ImGuiCol_TextDisabled] = t.text_disabled;
    c[ImGuiCol_WindowBg] = t.bg_canvas;
    c[ImGuiCol_ChildBg] = t.surface_1;
    c[ImGuiCol_PopupBg] = t.surface_modal;
    c[ImGuiCol_Border] = t.border_subtle;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);

    c[ImGuiCol_FrameBg] = t.surface_2;
    c[ImGuiCol_FrameBgHovered] = t.surface_hover;
    c[ImGuiCol_FrameBgActive] = t.surface_active;

    c[ImGuiCol_TitleBg] = t.bg_sidebar;
    c[ImGuiCol_TitleBgActive] = t.bg_sidebar;
    c[ImGuiCol_TitleBgCollapsed] = t.bg_sidebar;
    c[ImGuiCol_MenuBarBg] = t.bg_sidebar;

    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = rgba(0xE8, 0xEC, 0xFF, 34);
    c[ImGuiCol_ScrollbarGrabHovered] = rgba(0x8F, 0x73, 0xFF, 96);
    c[ImGuiCol_ScrollbarGrabActive] = rgba(0x7C, 0x5C, 0xFF, 160);

    c[ImGuiCol_CheckMark] = t.cta_primary;
    c[ImGuiCol_SliderGrab] = t.cta_primary;
    c[ImGuiCol_SliderGrabActive] = t.cta_primary_hover;

    c[ImGuiCol_Button] = t.surface_2;
    c[ImGuiCol_ButtonHovered] = t.surface_hover;
    c[ImGuiCol_ButtonActive] = t.surface_active;

    c[ImGuiCol_Header] = t.surface_2;
    c[ImGuiCol_HeaderHovered] = t.surface_hover;
    c[ImGuiCol_HeaderActive] = t.surface_active;

    c[ImGuiCol_Separator] = t.border_subtle;
    c[ImGuiCol_SeparatorHovered] = t.border_strong;
    c[ImGuiCol_SeparatorActive] = t.focus_ring;

    c[ImGuiCol_ResizeGrip] = rgba(0xFF, 0xFF, 0xFF, 20);
    c[ImGuiCol_ResizeGripHovered] = rgba(0xFF, 0xFF, 0xFF, 48);
    c[ImGuiCol_ResizeGripActive] = t.focus_ring;

    c[ImGuiCol_Tab] = t.surface_1;
    c[ImGuiCol_TabHovered] = t.surface_hover;
    c[ImGuiCol_TabSelected] = t.surface_2;
    c[ImGuiCol_TabSelectedOverline] = t.cta_primary;
    c[ImGuiCol_TabDimmed] = t.bg_sidebar;
    c[ImGuiCol_TabDimmedSelected] = t.surface_1;

    c[ImGuiCol_TableHeaderBg] = t.surface_2;
    c[ImGuiCol_TableBorderStrong] = t.border_strong;
    c[ImGuiCol_TableBorderLight] = t.border_subtle;
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = rgba(0xE8, 0xEC, 0xFF, 5);

    c[ImGuiCol_TextSelectedBg] = with_alpha(t.cta_primary, 0.32f);
    c[ImGuiCol_DragDropTarget] = t.cta_primary;
    c[ImGuiCol_NavCursor] = t.focus_ring;
    c[ImGuiCol_NavWindowingHighlight] = t.focus_ring;
    c[ImGuiCol_NavWindowingDimBg] = t.modal_scrim;
    c[ImGuiCol_ModalWindowDimBg] = t.modal_scrim;
}

ImVec4 game_accent(bool is_scarlet) {
    return is_scarlet ? tokens().scarlet_accent : tokens().violet_accent;
}

ImVec4 game_tint(bool is_scarlet) {
    return is_scarlet ? tokens().scarlet_tint : tokens().violet_tint;
}

ImU32 game_accent_u32(bool is_scarlet) {
    return to_u32(game_accent(is_scarlet));
}

ImU32 game_tint_u32(bool is_scarlet) {
    return to_u32(game_tint(is_scarlet));
}

ImU32 brand_glow_u32(float alpha) {
    return to_u32(with_alpha(tokens().cta_primary, std::clamp(alpha, 0.0f, 1.0f)));
}

ImU32 game_glow_u32(bool is_scarlet, float alpha) {
    return to_u32(with_alpha(game_accent(is_scarlet), std::clamp(alpha, 0.0f, 1.0f)));
}

}  // namespace ui_design
