// Unified typography loader for PokeV-Recomp UI.
// Uses bundled DejaVu Sans (Regular + Bold) as the primary desktop UI font throughout, merged with
// NotoSansSC-Medium.otf via cjk_font.h for Simplified Chinese & CJK names. Does not require Baloo 2.
#pragma once

#include "imgui.h"
#include <string>

namespace ui_design {

struct FontSet {
    ImFont *display = nullptr;    // 28 px bold
    ImFont *h1 = nullptr;         // 22 px bold
    ImFont *h2 = nullptr;         // 16 px bold
    ImFont *body = nullptr;       // 14 px regular (default ImGui font)
    ImFont *body_bold = nullptr;  // 14 px bold
    ImFont *caption = nullptr;    // 12 px regular
    ImFont *kicker = nullptr;     // 11 px bold

    float raster_scale = 1.0f;    // Combined rasterization scale (ui_scale * fb_scale) used to build atlas
    float fb_scale = 1.0f;        // Framebuffer density (pw/lw) used for io.FontGlobalScale = 1/fb_scale
    int ui_lang = -1;             // settings_ui_language() at build time
    std::string regular_path;
    std::string bold_path;
};

// Resolves regular and bold DejaVu Sans (with OS fallbacks if bundled files are absent).
void resolve_ui_font_paths(std::string &out_regular, std::string &out_bold);

// Builds all font slots into `io.Fonts` at `raster_scale` (`ui_scale * fb_scale`, clamped 1.0..3.0),
// setting `io.FontGlobalScale = 1.0f / fb_scale` so Retina/Wayland and Windows 150%/200% DPI both stay crisp.
bool build_font_set(ImGuiIO &io, float raster_scale, float fb_scale, int ui_lang, FontSet &out);

// True if `fs` needs rebuilding (language changed, DPI/framebuffer scale changed, or cjk_changed()).
bool font_set_needs_rebuild(const FontSet &fs, float raster_scale, float fb_scale, int ui_lang);

}  // namespace ui_design
