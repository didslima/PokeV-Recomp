// Reusable desktop UI primitive components built on runtime/ui/design/tokens.h.
// Every interactive control supports keyboard & controller navigation (ImGuiButtonFlags_EnableNav)
// and draws a consistent 2 px focus ring when focused.
#pragma once

#include "../../design/icons.h"
#include "../../design/tokens.h"

#include "imgui.h"
#include <optional>

namespace launcher::ui {

enum class ButtonVariant {
    HeroPlay = 0,
    Primary,
    Secondary,
    Ghost,
    Danger,
    DangerSolid,
};

enum class SemanticTone {
    Neutral = 0,
    Success,
    Warning,
    Danger,
    Info,
    Violet,
    Scarlet,
};

// Shared keyboard/gamepad focus ring (2 px luminous focus border + soft outer halo). `color`: instead of the theme's
// violet (the game switcher's Scarlet).
void draw_focus_ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float radius, std::optional<ImVec4> color = std::nullopt);

// Subtle 2-layer neon edge glow for primary CTAs, active switcher pills, and active indicators.
void draw_subtle_glow(ImDrawList *dl, ImVec2 a, ImVec2 b, ImVec4 color, float radius,
                      float strength = 1.0f);

// Standard auto-sizing (or fixed width when width > 0) accessible button.
bool button(const char *id, const char *label, ButtonVariant variant = ButtonVariant::Secondary,
            bool enabled = true, std::optional<ui_design::Icon> icon = std::nullopt,
            float width = 0.0f, float height = 0.0f);

// While one is alive, HeroPlay and Primary buttons take the colour of the game they act on: red for Scarlet, the usual
// violet otherwise (Play, Compile, Set up).
struct GameCta {
    explicit GameCta(bool is_scarlet);
    ~GameCta();
    GameCta(const GameCta &) = delete;
    GameCta &operator=(const GameCta &) = delete;

private:
    bool prev_;
};

// Compact semantic status badge/chip (non-interactive).
// Width button() gives itself with this label (a row can be laid out before it is drawn).
float button_width(const char *label, bool has_icon, ButtonVariant variant = ButtonVariant::Secondary);

// Next item on the same row if `next_w` more pixels fit after the last item, on a new row otherwise: long translations and
// 125-200% Windows scales wrap instead of running off the card. `gap` in physical pixels.
void same_row(float next_w, float gap);

// Next item, `w` wide, at the right end of the last item's row; on a row of its own if it doesn't fit beside it.
void align_right(float w);

// Width badge() gives itself with this label.
float badge_width(const char *label, bool has_icon = false);

void badge(const char *label, SemanticTone tone = SemanticTone::Neutral,
           std::optional<ui_design::Icon> icon = std::nullopt);

// Full-width inline status/alert banner with optional right-aligned action button.
// Returns true if the optional action button was clicked.
bool banner(const char *id, SemanticTone tone, const char *title, const char *body,
            const char *action_label = nullptr);

// Draws a quiet elevated card surface with 1 px hairline border and optional 3 px left accent strip.
// Pairs with card_end().
bool card_begin(const char *id, ImVec2 size = ImVec2(0, 0),
                std::optional<ImVec4> left_accent = std::nullopt,
                ImGuiWindowFlags flags = 0);
void card_end();

// Section heading with optional uppercase kicker and muted subtitle.
void section_header(const char *title, const char *subtitle = nullptr, const char *kicker = nullptr);

// Subtle 1 px horizontal divider using border_subtle.
void divider(float spacing = ui_design::SP_3);

// Centered empty state with icon, title, concise description, and optional action button.
// Returns true if the optional action button was clicked.
bool empty_state(const char *id, ui_design::Icon icon, const char *title, const char *body,
                 const char *action_label = nullptr);

// Two-column key/value metadata row (muted label left, right-aligned value, optional bottom hairline).
void kv_row(const char *label, const char *value,
            std::optional<ImVec4> value_color = std::nullopt, bool bottom_divider = true, float trailing_width = 0.0f);

// Horizontal underline sub-tab bar (keyboard & controller navigable, optional per-tab icons).
// Returns true when selection changes.
bool subtab_bar(const char *id, const char *const *labels, int count, int *selected,
                bool is_scarlet = false, const ui_design::Icon *icons = nullptr);

}  // namespace launcher::ui
