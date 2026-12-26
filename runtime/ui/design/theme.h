// Theme application and shared color helpers built on runtime/ui/design/tokens.h.
#pragma once

#include "tokens.h"

#include <cmath>

namespace ui_design {

const UiTokens &tokens();

// Current active UI scale factor (1.0 on Linux/macOS logical coords, 1.25..2.0+ on Windows HiDPI).
// Updated automatically by apply_imgui_style() whenever RenderHost initializes or reloads DPI.
float ui_scale();
void set_ui_scale(float dpi_scale);

// Scales a 1x logical pixel metric into the active ImGui coordinate space (never double-scale ImGuiStyle fields).
inline float sc(float px) { return std::round(px * ui_scale()); }
inline float scf(float px) { return px * ui_scale(); }

// Applies the dark-first PokeV-Recomp desktop theme to an ImGuiStyle (dpi_scale >= 1.0).
void apply_imgui_style(ImGuiStyle &style, float dpi_scale = 1.0f);

// Game-identity color helpers (restrained accents for Scarlet / Violet, kept separate from global branding).
ImVec4 game_accent(bool is_scarlet);
ImVec4 game_tint(bool is_scarlet);
ImU32 game_accent_u32(bool is_scarlet);
ImU32 game_tint_u32(bool is_scarlet);

// Subtle luminous highlight helpers (global Indigo-Violet brand vs. game-specific accent).
ImU32 brand_glow_u32(float alpha);
ImU32 game_glow_u32(bool is_scarlet, float alpha);

}  // namespace ui_design
