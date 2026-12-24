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

// Corner radii (refined desktop proportions)
inline constexpr float RAD_SM = 4.0f;
inline constexpr float RAD_MD = 6.0f;
inline constexpr float RAD_LG = 8.0f;
inline constexpr float RAD_XL = 10.0f;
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

    // Borders
    ImVec4 border_subtle;
    ImVec4 border_strong;

    // Typography inks
    ImVec4 text_primary;
    ImVec4 text_secondary;
    ImVec4 text_muted;
    ImVec4 text_disabled;

    // Game identity accents (used sparingly: badges, 3 px strip, active switcher)
    ImVec4 violet_accent;
    ImVec4 violet_tint;
    ImVec4 scarlet_accent;
    ImVec4 scarlet_tint;

    // Primary CTA & keyboard/gamepad focus ring
    ImVec4 cta_primary;
    ImVec4 cta_primary_hover;
    ImVec4 cta_primary_active;
    ImVec4 cta_primary_ink;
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
    // Surfaces
    rgba(0x0E, 0x11, 0x16, 255),   // bg_canvas       #0E1116
    rgba(0x0B, 0x0D, 0x12, 255),   // bg_sidebar      #0B0D12
    rgba(0x15, 0x19, 0x21, 255),   // surface_1       #151921
    rgba(0x1C, 0x22, 0x2D, 255),   // surface_2       #1C222D
    rgba(0x23, 0x2A, 0x38, 255),   // surface_hover   #232A38
    rgba(0x2A, 0x33, 0x44, 255),   // surface_active  #2A3344
    rgba(0x17, 0x1C, 0x26, 255),   // surface_modal   #171C26
    rgba(0x00, 0x00, 0x00, 158),   // modal_scrim     rgba(0,0,0,0.62)

    // Borders
    rgba(0xFF, 0xFF, 0xFF, 20),    // border_subtle   ~8%
    rgba(0xFF, 0xFF, 0xFF, 41),    // border_strong   ~16%

    // Text (WCAG AA/AAA verified against surface_1)
    rgba(0xF0, 0xF3, 0xF8, 255),   // text_primary    #F0F3F8 (14.9:1)
    rgba(0xA6, 0xB1, 0xC2, 255),   // text_secondary  #A6B1C2 (7.7:1)
    rgba(0x74, 0x80, 0x94, 255),   // text_muted      #748094 (4.6:1)
    rgba(0x4F, 0x59, 0x6B, 255),   // text_disabled   #4F596B

    // Scarlet / Violet identity
    rgba(0x8B, 0x6C, 0xE0, 255),   // violet_accent   #8B6CE0
    rgba(0x8B, 0x6C, 0xE0, 36),    // violet_tint     14%
    rgba(0xDE, 0x5D, 0x52, 255),   // scarlet_accent  #DE5D52
    rgba(0xDE, 0x5D, 0x52, 36),    // scarlet_tint    14%

    // Primary CTA & Focus
    rgba(0xE8, 0xB2, 0x4B, 255),   // cta_primary       #E8B24B
    rgba(0xF2, 0xC2, 0x64, 255),   // cta_primary_hover #F2C264
    rgba(0xD4, 0x9C, 0x36, 255),   // cta_primary_active #D49C36
    rgba(0x14, 0x10, 0x08, 255),   // cta_primary_ink   #141008
    rgba(0xF0, 0xC6, 0x6B, 255),   // focus_ring        #F0C66B

    // Semantic status
    rgba(0x46, 0xC9, 0x87, 255),   // status_success      #46C987
    rgba(0x46, 0xC9, 0x87, 36),    // status_success_tint 14%
    rgba(0xE8, 0xA8, 0x45, 255),   // status_warning      #E8A845
    rgba(0xE8, 0xA8, 0x45, 36),    // status_warning_tint 14%
    rgba(0xF0, 0x6A, 0x5E, 255),   // status_danger       #F06A5E
    rgba(0xF0, 0x6A, 0x5E, 36),    // status_danger_tint  14%
    rgba(0x5C, 0xB8, 0xE6, 255),   // status_info         #5CB8E6
    rgba(0x5C, 0xB8, 0xE6, 36),    // status_info_tint    14%
};

}  // namespace ui_design
