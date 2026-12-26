// PokeV-Recomp Launcher & Shared UI Design Tokens (dark-first neutral palette + restrained Scarlet/Violet identity).
// Pure value header: safe to include from any C++17 UI translation unit (launcher, components, option_rows, menu).
#pragma once

#include "imgui.h"

namespace ui_design {

// Helper: 0..255 RGBA -> ImVec4
static inline constexpr ImVec4 rgba(int r, int g, int b, int a = 255) {
    return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

// Helper: 0..255 RGBA -> ImU32 (matches IM_COL32 byte order)
static inline constexpr ImU32 rgba32(int r, int g, int b, int a = 255) {
    return IM_COL32(r, g, b, a);
}

static inline ImU32 to_u32(const ImVec4 &c) {
    return ImGui::ColorConvertFloat4ToU32(c);
}

static inline ImVec4 with_alpha(const ImVec4 &c, float a) {
    return ImVec4(c.x, c.y, c.z, a);
}

// Spacing scale (4 px base grid, logical pixels)
inline constexpr float SP_1 = 4.0f;
inline constexpr float SP_2 = 8.0f;
inline constexpr float SP_3 = 12.0f;
inline constexpr float SP_4 = 16.0f;
inline constexpr float SP_5 = 20.0f;
inline constexpr float SP_6 = 24.0f;
inline constexpr float SP_8 = 32.0f;

// Corner radii (refined modern gaming desktop proportions)
inline constexpr float RAD_SM = 5.0f;
inline constexpr float RAD_MD = 7.0f;
inline constexpr float RAD_LG = 10.0f;
inline constexpr float RAD_XL = 12.0f;
inline constexpr float RAD_PILL = 999.0f;

// Shell geometry (logical pixels)
inline constexpr float SIDEBAR_WIDTH = 220.0f;
inline constexpr float SIDEBAR_COLLAPSED_WIDTH = 68.0f;
inline constexpr float SIDEBAR_COLLAPSE_BREAKPOINT = 1100.0f;
inline constexpr float STATUS_BAR_HEIGHT = 36.0f;
inline constexpr float CONTENT_MAX_WIDTH = 1120.0f;

// Typography scale (logical pixels, DejaVu Sans primary + NotoSansSC CJK merge)
inline constexpr float TYPE_DISPLAY = 28.0f;
inline constexpr float TYPE_H1 = 22.0f;
inline constexpr float TYPE_H2 = 16.0f;
inline constexpr float TYPE_BODY = 14.0f;
inline constexpr float TYPE_CAPTION = 12.0f;
inline constexpr float TYPE_KICKER = 11.0f;
// Noto Sans SC beside DejaVu: ImGui's size is a font's whole line, and Noto's is 1.448 em against 1.164. At the same size
// the Chinese came out a fifth smaller than the Latin next to it.
inline constexpr float CJK_SIZE = 1.448f / 1.164f;

struct UiTokens {
    // Neutral obsidian / slate surfaces
    ImVec4 bg_canvas;
    ImVec4 bg_sidebar;
    ImVec4 surface_1;
    ImVec4 surface_2;
    ImVec4 surface_hover;
    ImVec4 surface_active;
    ImVec4 surface_modal;
    ImVec4 modal_scrim;

    // Borders & subtle specular/luminous edge highlights
    ImVec4 border_subtle;
    ImVec4 border_strong;
    ImVec4 border_accent;
    ImVec4 surface_sheen;

    // Typography inks
    ImVec4 text_primary;
    ImVec4 text_secondary;
    ImVec4 text_muted;
    ImVec4 text_disabled;

    // Game identity accents (kept separate from global launcher branding: badges, 3 px strip, active switcher)
    ImVec4 violet_accent;
    ImVec4 violet_tint;
    ImVec4 scarlet_accent;
    ImVec4 scarlet_tint;

    // Global launcher primary CTA & keyboard/gamepad focus ring (Indigo-Violet brand identity)
    ImVec4 cta_primary;
    ImVec4 cta_primary_hover;
    ImVec4 cta_primary_active;
    ImVec4 cta_primary_ink;
    ImVec4 cta_scarlet;  // the same button where it plays or prepares Scarlet
    ImVec4 cta_scarlet_hover;
    ImVec4 cta_scarlet_active;
    ImVec4 focus_ring;

    // Semantic status
    ImVec4 status_success;
    ImVec4 status_success_tint;
    ImVec4 status_warning;
    ImVec4 status_warning_tint;
    ImVec4 status_danger;
    ImVec4 status_danger_tint;
    ImVec4 status_info;
    ImVec4 status_info_tint;
};

inline constexpr UiTokens kDarkTokens = {
    // Layered dark graphite / near-black surfaces
    rgba(0x09, 0x0A, 0x0F, 255),   // bg_canvas       #090A0F
    rgba(0x0D, 0x0E, 0x15, 255),   // bg_sidebar      #0D0E15
    rgba(0x12, 0x14, 0x1E, 255),   // surface_1       #12141E (cards)
    rgba(0x18, 0x1B, 0x28, 255),   // surface_2       #181B28 (inset controls / secondary buttons)
    rgba(0x20, 0x24, 0x36, 255),   // surface_hover   #202436
    rgba(0x27, 0x2C, 0x42, 255),   // surface_active  #272C42
    rgba(0x15, 0x18, 0x24, 255),   // surface_modal   #151824 (modals / dropdowns / toasts)
    rgba(0x04, 0x05, 0x09, 178),   // modal_scrim     rgba(4,5,9,0.70)

    // Borders & subtle edge highlights
    rgba(0xE8, 0xEC, 0xFF, 18),    // border_subtle   ~7% cool hairline
    rgba(0xE8, 0xEC, 0xFF, 38),    // border_strong   ~15% elevated hairline
    rgba(0x8F, 0x73, 0xFF, 122),   // border_accent   ~48% subtle violet luminous edge
    rgba(0xFF, 0xFF, 0xFF, 15),    // surface_sheen   ~6% top specular highlight

    // Text (WCAG AA/AAA verified against surface_1 #12141E and surface_2 #181B28)
    rgba(0xF4, 0xF5, 0xFA, 255),   // text_primary    #F4F5FA
    rgba(0xA4, 0xAB, 0xC0, 255),   // text_secondary  #A4ABC0
    rgba(0x74, 0x7C, 0x96, 255),   // text_muted      #747C96
    rgba(0x4C, 0x52, 0x68, 255),   // text_disabled   #4C5268

    // Scarlet / Violet game identity (kept distinct from global Indigo-Violet CTA)
    rgba(0x9B, 0x7B, 0xFF, 255),   // violet_accent   #9B7BFF
    rgba(0x9B, 0x7B, 0xFF, 42),    // violet_tint     16.5%
    rgba(0xE8, 0x53, 0x58, 255),   // scarlet_accent  #E85358
    rgba(0xE8, 0x53, 0x58, 44),    // scarlet_tint    17.3%

    // Global Indigo-Violet Primary CTA & Focus Ring (5.6:1 WCAG AA+ white ink contrast)
    rgba(0x6D, 0x4D, 0xFF, 255),   // cta_primary        #6D4DFF
    rgba(0x7F, 0x63, 0xFF, 255),   // cta_primary_hover  #7F63FF
    rgba(0x5A, 0x3C, 0xE0, 255),   // cta_primary_active #5A3CE0
    rgba(0xF8, 0xF9, 0xFF, 255),   // cta_primary_ink    #F8F9FF
    rgba(0xC9, 0x2F, 0x3B, 255),   // cta_scarlet        #C92F3B (5.1:1 with the ink above)
    rgba(0xD6, 0x3D, 0x48, 255),   // cta_scarlet_hover  #D63D48
    rgba(0xA9, 0x24, 0x30, 255),   // cta_scarlet_active #A92430
    rgba(0xA7, 0x8B, 0xFA, 255),   // focus_ring         #A78BFA

    // Semantic status (restrained, crisp)
    rgba(0x3C, 0xD0, 0x8C, 255),   // status_success      #3CD08C
    rgba(0x3C, 0xD0, 0x8C, 36),    // status_success_tint 14%
    rgba(0xF2, 0xB6, 0x4B, 255),   // status_warning      #F2B64B
    rgba(0xF2, 0xB6, 0x4B, 36),    // status_warning_tint 14%
    rgba(0xF2, 0x5F, 0x66, 255),   // status_danger       #F25F66
    rgba(0xF2, 0x5F, 0x66, 36),    // status_danger_tint  14%
    rgba(0x4F, 0xC3, 0xF7, 255),   // status_info         #4FC3F7
    rgba(0x4F, 0xC3, 0xF7, 36),    // status_info_tint    14%
};

}  // namespace ui_design
