// Consistent vector iconography & authentic split Scarlet/Violet "V" brand mark for PokeV-Recomp.
#pragma once

#include "imgui.h"

namespace ui_design {

enum class Icon {
    Home,
    Games,
    Pokemon,
    Enhancements,
    Tools,
    Settings,
    Updates,
    Play,
    Folder,
    Import,
    Export,
    Restore,
    Refresh,
    Close,
    Trash,
    ChevUp,
    ChevDown,
    Search,
    Copy,
    ExternalLink,
    Check,
    Warning,
    Error,
    Info,
    Globe,
    Lock,
    Layers,
    Plus,
    Select,  // a ticked box: picking several
};

// Draws the authentic split Scarlet/Violet "V" brand mark centered at `center` with outer side `size`.
void draw_brand_v_icon(ImDrawList *dl, ImVec2 center, float size);

// Draws a 16/20 px stroke vector icon centered at `center` with outer size `size`.
void draw_icon(ImDrawList *dl, Icon ic, ImVec2 center, float size, ImU32 col);

// Draws the 3-sparkle shiny mark (four-pointed sparkles, matching test_cheats.py invariant).
void draw_shiny_sparkles(ImDrawList *dl, ImVec2 origin, float scale, ImU32 col);

// Draws a clean minimalist Poké Ball fallback centered at `center` with radius `radius`.
void draw_pokeball_fallback(ImDrawList *dl, ImVec2 center, float radius);

// Draws a Pokémon move category badge (0=Status, 1=Physical, 2=Special) inside [pos, pos+size].
void draw_move_category_icon(ImDrawList *dl, int category, ImVec2 pos, ImVec2 size);

}  // namespace ui_design
