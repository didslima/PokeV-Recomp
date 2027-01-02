// Settings pages in two panes (runtime/ui/option_rows.mm): option rows on the left - an uppercase label, the value on
// the right (brighter when it isn't the default) - and the selected (controller) or hovered (mouse) row's description on
// the right, instead of tooltips. A / click changes a row (toggle / next value), left / right step it.
//
//   opt_begin("##gameplay", scale);
//   opt_section("Difficulty");
//   if (opt_toggle("One-hit KO", &g_settings.diff_ohko, false, "Any hit defeats Link.")) settings_save();
//   opt_end();
#pragma once

#ifdef IMGUI_VERSION
// ImGui::InvisibleButton, but never zero-sized: ImGui asserts on that (imgui_widgets.cpp:791) and the assert stops the
// program - a window with no size yet, or a pane with no width left, made the start screen's buttons and the option
// rows 0 wide in the middle of a game code build (#39, #53, #69). A zero (or NaN) side takes 1 pixel; negative sides
// keep ImGui's "up to the edge" meaning.
#ifdef POKEV_UI_TEST_RECORD_BUTTON
void pokev_ui_test_record_button(const char *id, ImVec2 min, ImVec2 max);
void pokev_ui_test_record_badge(const char *label, ImVec2 min, ImVec2 max);
void pokev_ui_test_record_text(const char *id, float need, float have);  // (ui::button: its content's width, its own)
#endif
static inline bool ui_invisible_button(const char *id, ImVec2 size, ImGuiButtonFlags flags = 0) {
    if (size.x == 0 || size.x != size.x) size.x = 1;
    if (size.y == 0 || size.y != size.y) size.y = 1;
    const bool pressed = ImGui::InvisibleButton(id, size, flags);
#ifdef POKEV_UI_TEST_RECORD_BUTTON
    pokev_ui_test_record_button(id, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
#endif
    return pressed;
}
#endif

void opt_begin(const char *id, float scale);
// The card layout (Display, Graphics, Audio, Game, Link Play), asked for before opt_begin: one column, each section a
// card, and no right pane - a row's long description is a tooltip behind the "?" after its name (hover it; on the
// selected row: the controller's X or the I key).
void opt_cards_next(void);
// smaller card rows and titles (the F1 menu: it sits over the game)
void opt_dense(bool on);
// the next card row's plain line under its name, and what turning it up costs (0: nothing, 1 low, 2 medium, 3 high;
// -1: turning it on saves). All three 0 says "No cost": every Graphics / Display row says where it stands
void opt_hint(const char *line);
void opt_cost(int gpu, int cpu, int vram);
// a card page's sections fold on their title (kept while the app runs); this: the next one starts folded
void opt_collapsed_next(void);
// (the F1 menu's sections start folded) this: the next one starts open. A section of one row has no title at all
void opt_open_next(void);
// a card without a title, for a page that is a single section
void opt_card(void);
// the button that opens a row's tooltip, as the device last used calls it ("I" for the keyboard); the second: which that is
const char *opt_tip_button(void);
void opt_input_device(bool pad);
bool opt_pad_used(void);
// a Back button with the sub-page's title beside it (before opt_begin: it stays put while the page scrolls); true: pressed
bool opt_back(const char *label, const char *title);
// a card row that opens a list under it (each a name and a line); *v may be -1 (none). True when *v changed
bool opt_dropdown(const char *label, int *v, const char *const *names, const char *const *lines, int n,
                  const char *none_name, const char *desc);
// (before opt_begin, a card page's) a small line at the page's bottom right, outside what scrolls
void opt_footnote(const char *text);
// a wrapped note between rows (a warning, a legend)
void opt_note(const char *text, bool warn);
// one of a few big choices side by side (the graphics presets), each a name, a line and a "?" with its details (tips);
// *v may be -1 (none chosen). One row to the controller: left / right step it, X / I
// shows desc. Too narrow: an ordinary choice row. True when *v changed.
bool opt_tiles(const char *label, int *v, const char *const *names, const char *const *lines, const char *const *tips,
               int n, const char *none_name, const char *desc);
#ifdef IMGUI_VERSION
// The start screen's Settings: labels and section titles as written, the titles in `title` (its other pages' heading
// font), and the description under its row's name at the text's own size. NULL: the F1 menu's look (capitals).
void opt_launcher_look(ImFont *title);
#endif
void opt_section(const char *title);
bool opt_toggle(const char *label, bool *v, bool def, const char *desc);
// wrap: past the last value back to the first (and the other way); false: stops at the ends
bool opt_choice(const char *label, int *v, const char *const *names, int n, int def, const char *desc, bool wrap = true);
// steps of `step` between lo and hi; fmt formats the value (e.g. "%gx")
bool opt_slider(const char *label, float *v, float lo, float hi, float step, float def, const char *fmt, const char *desc);
// whole numbers lo..hi in steps of `step` (holding left / right speeds up); fmt formats it (e.g. "%d rupees"), lo_name
// (if given) is shown for lo instead (e.g. "Any")
bool opt_int(const char *label, int *v, int lo, int hi, int step, int def, const char *fmt, const char *desc,
             const char *lo_name = NULL);
// a Cosmetics colour row (the shared palette, runtime/cosmetic_colour.h): Default, the named colours, Random, Custom;
// with Custom, a row under it shows the colour and opens a colour picker. True when the colour changed.
struct CosColour;
// slot: the row (COL_SLOT_*): on Default it shows the randomizer seed's colour as "Seed: <colour>" when it has one.
bool opt_colour(const char *label, CosColour *c, int slot, const char *desc);
// an action: true when activated
bool opt_button(const char *label, const char *desc);
// one of a set of choices (a ring on the right, filled when selected); true when chosen
bool opt_radio(const char *label, bool selected, const char *desc);
// an action / item row with a value on the right (upper: the label in capitals, as option rows; false: as written,
// e.g. a seed name); true when activated
bool opt_action(const char *label, const char *value, const char *desc, bool upper = true, bool changed = false);
// a row that opens more (a submenu, a list on the right): a chevron on the right; true on A / click / Right
bool opt_link(const char *label, const char *desc);
// text: the value shown on the right (hint when empty); A / click turns the row into a text field (the on-screen
// keyboard with a controller). True when Enter / the keyboard confirmed a change.
#include <stddef.h>
bool opt_text(const char *label, char *buf, size_t cap, const char *hint, const char *desc);
// that text row is being edited (its buffer is the user's: don't overwrite it)
bool opt_text_editing(const char *label);
// the next row is shown greyed out and can't be changed (e.g. forced by the seed)
void opt_disable_next(void);
// the next row is drawn as chosen (a dimmer gold border without the cursor: the list shown beside it)
void opt_mark_next(void);
// the next row's value in red (a problem: e.g. the same button bound twice)
void opt_warn_next(void);
// rows after this sit one step in (+1) or back out (-1): options that belong to the row above
void opt_indent(int step);
void opt_end(void);
// Instead of opt_end: the right pane holds rows of the caller's (e.g. the bindings of the category chosen on the left)
// - opt_split ends the left pane and opens the right one (its own nav scope: up / down stay in it), opt_desc_text
// shows the description there instead, opt_split_end closes it.
void opt_split(void);
void opt_desc_text(void);
void opt_split_end(void);
// the next page's first enabled row (greyed-out rows are passed over) takes the controller's cursor (Down on the tab
// bar, or the first Down on a page just switched to: ImGui's own pick across the nested panes was unreliable - some
// tabs went to a row further down, some nowhere). Cleared by the next opt_begin / call.
void opt_focus_first(bool on);
// this frame's page: the row with this index (in drawing order, opt_row_count) takes the controller's cursor
void opt_focus_row(int i);
// Up (-1) / Down (+1) with the cursor on an option row (the frame before): the row before / after it in the same pane
// takes the cursor this frame (Down on the last row: it stays). False: not on a row, or Up from the top row - the
// caller leaves that move to ImGui. Call before the page's opt_begin and before opt_frame_reset.
bool opt_nav_step(int dir);
// after a page: true if a focus request is still waiting (the page has no enabled option row); clears it
bool opt_focus_first_left(void);
// this frame's page (focus checks, LARECOMP_MENU_FOCUS_LOG): its rows in order, the first enabled one and the focused
// one (indices, -1: none); opt_frame_reset clears them before a page is drawn
int opt_row_count(void);
const char *opt_row_label(int i);
int opt_first_row(void);
int opt_focused_row(void);
void opt_frame_reset(void);
