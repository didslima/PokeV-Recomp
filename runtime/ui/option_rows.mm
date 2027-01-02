// Two-pane settings pages (see option_rows.h): rows on the left, the selected / hovered row's description on the right.
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"  // (SetKeyOwner, NavCursorVisible)

extern "C" {
#include "../cosmetic_colour.h"
}
#include "option_rows.h"
#include "osk.h"
#include "pad_nav.h"
#include "../input_bind.h"
extern "C" {
#include "../settings.h"  // (UI_TR: On / Off in the menu's language)
}

static float g_scale = 1;
static std::string g_desc_hover, g_desc_focus, g_desc_shown;  // this frame's hovered / selected row, and the last shown
static std::string g_desc_first;  // the page's first row (shown until a row is selected or hovered)
static std::string g_name_hover, g_name_focus, g_name_shown, g_name_first;  // ... and those rows' names
static ImFont *g_title_font;  // (opt_launcher_look)
void opt_launcher_look(ImFont *title) { g_title_font = title; }

// what the selected row is drawn in: PokeV-Recomp's gold, or the start screen's violet (design/tokens.h violet_accent)
static ImU32 sel_col(int a = 255) {
    return g_title_font ? IM_COL32(0x9B, 0x7B, 0xFF, a) : IM_COL32(242, 181, 68, a);
}

// Upper case, Portuguese's accented letters too (UTF-8 Latin-1: C3 A0..BE -> C3 80..9E, but not ÷)
static void upper_utf8(std::string &t) {
    for (size_t i = 0; i < t.size(); i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == 0xC3 && i + 1 < t.size()) {
            unsigned char d = (unsigned char)t[i + 1];
            if (d >= 0xA0 && d <= 0xBE && d != 0xB7) t[i + 1] = (char)(d - 0x20);
            i++;
        } else if (c < 0x80) t[i] = (char)toupper(c);
    }
}
static bool g_next_disabled;
void opt_disable_next(void) { g_next_disabled = true; }
static bool g_next_mark, g_next_warn;
void opt_mark_next(void) { g_next_mark = true; }
void opt_warn_next(void) { g_next_warn = true; }
static int g_indent;
static bool g_focus_req, g_take_first;  // (opt_focus_first: requested / this page's first row takes it)
void opt_focus_first(bool on) { g_focus_req = on; }
static int g_focus_row = -1;  // (opt_focus_row: this page's row with that index takes the cursor)
void opt_focus_row(int i) { g_focus_row = i; }
bool opt_focus_first_left(void) {
    bool left = g_focus_req || g_take_first;
    g_focus_req = g_take_first = false;
    g_focus_row = -1;
    return left;
}
// this frame's rows in order (focus checks): labels, the first enabled one, the focused one
static std::vector<std::string> g_rows;
static std::vector<int> g_row_pane;  // (each row's pane: 0 the left one, 1 opt_split's right one)
static int g_row_first = -1, g_row_focus = -1, g_pane;
int opt_row_count(void) { return (int)g_rows.size(); }
const char *opt_row_label(int i) { return i >= 0 && i < (int)g_rows.size() ? g_rows[i].c_str() : ""; }
int opt_first_row(void) { return g_row_first; }
int opt_focused_row(void) { return g_row_focus; }
void opt_frame_reset(void) { g_rows.clear(), g_row_pane.clear(), g_row_first = g_row_focus = -1; }
// Up / Down between option rows go by the rows' order, not ImGui's spatial pick: that skipped indented sub-rows
// (Rumble -> Controller light past Intensity), and past the last row went up to the tab bar
bool opt_nav_step(int dir) {
    int from = g_row_focus, n = (int)g_row_pane.size();  // (the frame before's rows)
    if (from < 0 || from >= n) return false;  // (the cursor isn't on an option row)
    int to = from + dir;
    while (to >= 0 && to < n && g_row_pane[to] != g_row_pane[from]) to += dir;  // (the same pane)
    if (to < 0 || to >= n) {
        if (dir < 0) return false;  // Up from the top row: out of the page (ImGui: the tab bar / controls above)
        to = from;                  // Down from the last row: stays
    }
    g_focus_row = to;
    return true;
}
// ---- the card layout (opt_cards_next): the card behind a section's rows is drawn once their height is known (a draw
// list split in two), and a row's description is a tooltip instead of the right pane
static bool g_cards_next, g_cards, g_dense;
static ImDrawListSplitter g_split;
static bool g_card_open;
static ImVec2 g_card_at;  // (the open card's top left)
static float g_card_w;
static int g_card_rows;
static const char *g_next_hint;
static int g_next_cost[3];
static bool g_next_costed;  // (opt_cost was called: all zero is then "No cost", not silence)
static bool g_next_switch;  // (opt_toggle: its value is drawn as a switch)
static bool g_next_dropdown;  // (opt_dropdown: a downward mark beside the value)
static float g_next_bar = -1;  // (opt_slider: how full its bar is, 0..1; -1: no bar)
static float g_bar_pick = -1;  // (the mouse on the bar: where, 0..1)
static bool g_collapsed_next, g_skip;  // (g_skip: under a folded title, rows are not drawn)
static std::unordered_map<ImGuiID, bool> g_folded;  // (by page and title)
static ImGuiID g_tip_id;    // the row whose tooltip X / I pinned open
// A section of one row has no title to fold it under: how many rows each had the last time it was drawn (folded too),
// and single ones in a run share one card. (opt_card asks for such a card by hand: a page that is one section.)
static std::unordered_map<ImGuiID, int> g_count;
static int *g_count_at;     // the current section's
static bool g_card_single;  // the open card is of single rows, without a title
static bool g_open_next;    // (opt_open_next)
static bool g_pad_used;     // the controller was the last device used (opt_tip_button)
static std::string g_foot, g_foot_next;  // (opt_footnote)
static float foot_size(void) { return ImGui::GetFontSize() * (g_dense ? 0.66f : 0.8f); }
void opt_footnote(const char *text) { g_foot_next = text; }
void opt_cards_next(void) { g_cards_next = true; }
void opt_dense(bool on) { g_dense = on; }
void opt_hint(const char *line) { g_next_hint = line; }
void opt_cost(int gpu, int cpu, int vram) { g_next_cost[0] = gpu, g_next_cost[1] = cpu, g_next_cost[2] = vram, g_next_costed = true; }
void opt_collapsed_next(void) { g_collapsed_next = true; }
void opt_open_next(void) { g_open_next = true; }
void opt_input_device(bool pad) { g_pad_used = pad; }
bool opt_pad_used(void) { return g_pad_used; }
const char *opt_tip_button(void) {  // (the positional left face button: X on Xbox, Square, Nintendo's Y)
    return g_pad_used ? bind_pad_label(SDL_GAMEPAD_BUTTON_WEST, ui_pad_family()) : "I";
}
static void device_seen(void) {  // (once a page: whichever was used last)
    const ImGuiIO &io = ImGui::GetIO();
    for (int k = ImGuiKey_GamepadStart; k <= ImGuiKey_GamepadRStickDown; k++)
        if (ImGui::IsKeyDown((ImGuiKey)k)) { g_pad_used = true; return; }
    bool other = io.MouseClicked[0] || io.MouseClicked[1] || io.MouseWheel != 0;
    for (int k = ImGuiKey_Tab; k < ImGuiKey_GamepadStart && !other; k++) other = ImGui::IsKeyDown((ImGuiKey)k);
    if (other) g_pad_used = false;
}

// (dense: the card's own text smaller, for this window only)
static void dense_font(bool on) {
    if (g_dense && g_cards) ImGui::SetWindowFontScale(on ? 0.88f : 1.0f);
}
static void next_clear(void) {
    g_next_disabled = g_next_mark = g_next_warn = g_next_switch = g_next_dropdown = g_next_costed = false;
    g_next_hint = NULL;
    g_next_cost[0] = g_next_cost[1] = g_next_cost[2] = 0;
}
static bool skipped(void) {
    if (!g_skip) return false;
    if (g_count_at) ++*g_count_at;
    next_clear();  // (what was set for this row mustn't reach the next one drawn)
    return true;
}

// "?" in a circle, centred on the glyph's own box (the line box put it low and to a side)
static void help_mark(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {
    r = fmaxf(r * 0.85f, 5.0f);
    c = ImVec2(floorf(c.x) + 0.5f, floorf(c.y) + 0.5f);
    const float t = fmaxf(1.0f, 1.4f * g_scale);
    dl->AddCircle(c, r, col, 24, t);
    // (the "?" in strokes: the font's, shrunk to this size, blurs, loses its dot and sits off centre)
    dl->PathArcTo(ImVec2(c.x, c.y - r * 0.22f), r * 0.3f, IM_PI, IM_PI * 2.35f, 12);
    dl->PathLineTo(ImVec2(c.x, c.y + r * 0.08f));
    dl->PathLineTo(ImVec2(c.x, c.y + r * 0.22f));
    dl->PathStroke(col, 0, t);
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.52f), fmaxf(0.9f, t * 0.72f), col, 8);
}

// Word-wrapped lines, each centred on cx
static void text_centered(ImDrawList *dl, float size, float cx, float y, float wrap, ImU32 col, const char *text) {
    ImFont *font = ImGui::GetFont();
    const char *p = text, *end = text + strlen(text);
    while (p < end) {
        const char *e = font->CalcWordWrapPositionA(size / font->FontSize, p, end, wrap);
        if (e <= p) e = p + 1;
        float w = font->CalcTextSizeA(size, FLT_MAX, 0, p, e).x;
        dl->AddText(font, size, ImVec2(floorf(cx - w * 0.5f), y), col, p, e);
        y += size;
        for (p = e; p < end && (*p == ' ' || *p == '\n'); p++) {}
    }
}

static void card_end(void) {
    if (!g_card_open) return;
    g_card_open = false;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float y1 = ImGui::GetCursorScreenPos().y, r = ImGui::GetFontSize() * 0.8f;
    g_split.SetCurrentChannel(dl, 0);
    if (y1 - g_card_at.y > 2) {
        ImVec2 b(g_card_at.x + g_card_w, y1);
        dl->AddRectFilled(g_card_at, b, IM_COL32(255, 255, 255, 10), r);
        dl->AddRect(g_card_at, b, IM_COL32(255, 255, 255, 26), r);
    }
    g_split.Merge(dl);
}

static std::unordered_map<ImGuiID, int> g_ids;  // this page's rows so far, by id (two rows with one label)
static bool g_held;  // the last row's left / right has been held a while (steppers go faster)
void opt_indent(int step) { g_indent = g_indent + step < 0 ? 0 : g_indent + step; }

void opt_begin(const char *id, float scale) {
    g_scale = scale;
    g_take_first = g_focus_req;
    g_focus_req = false;
    if (g_take_first) ImGui::NavMoveRequestCancel();  // (this frame's Down goes to the first row instead)
    g_indent = 0;
    g_skip = g_card_single = false, g_count_at = NULL;
    device_seen();
    g_desc_hover.clear(), g_desc_focus.clear(), g_name_hover.clear(), g_name_focus.clear();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    ImGui::PushID(id);
    g_cards = g_cards_next, g_cards_next = false;
    g_foot.swap(g_foot_next), g_foot_next.clear();
    if (!g_cards) g_foot.clear();
    if (!g_foot.empty()) avail.y -= foot_size() + ImGui::GetStyle().ItemSpacing.y;
    ImGui::BeginChild("##rows", ImVec2(g_cards ? avail.x : avail.x * 0.48f, avail.y), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NavFlattened);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x,
                                                          g_cards ? 0 : (g_title_font ? 6 : 4) * scale));  // (rows close)
    g_desc_first.clear(), g_name_first.clear();
    g_ids.clear();
    g_pane = 0;
}

static void card_section(const char *title);  // (below: its title is a row of its own)

void opt_section(const char *title) {
    std::string t = title;
    if (g_cards) {
        card_section(title);
        return;
    }
    if (!g_title_font) upper_utf8(t);
    if (ImGui::GetCursorPosY() > ImGui::GetStyle().WindowPadding.y + 1) ImGui::Dummy(ImVec2(0, 10 * g_scale));
    if (g_title_font) {
        ImGui::PushFont(g_title_font);
        ImGui::TextUnformatted(t.c_str());
        ImGui::PopFont();
        return;
    }
    ImGui::TextColored(ImVec4(0.25f, 0.82f, 0.79f, 1), "%s", t.c_str());  // (section titles in teal)
}

// A row's item: its button, the controller's cursor on it, its place among the page's rows and its left / right.
struct RowState {
    bool clicked, hov, foc, off, mark, warn;
    int step;  // 2 (A / click), -1 / +1 (left / right) or 0
    bool active;  // (the mouse or A held on it)
};
static RowState row_item(const char *label, int dup, float w, float h, const char *desc) {
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));  // (the row's own border shows the selection)
    bool clicked = ui_invisible_button("##row", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    bool off = g_next_disabled;  // (greyed out: still selectable, so its description shows, but it can't change)
    if (g_take_first && !off) {  // (opt_focus_first: the first row that isn't greyed out)
        g_take_first = false;
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
        // the page from its top when the row is in its first screen (its section title shows), else the row at the top
        if (ImGui::GetCursorPosY() < ImGui::GetWindowHeight()) ImGui::SetScrollY(0);
        else ImGui::SetScrollHereY(0);
    }
    if (g_focus_row >= 0 && g_focus_row == (int)g_rows.size()) {  // (opt_focus_row / opt_nav_step)
        g_focus_row = -1;
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    }
    if (!off && g_row_first < 0) g_row_first = (int)g_rows.size();
    if (ImGui::IsItemFocused()) g_row_focus = (int)g_rows.size();
    g_rows.push_back(dup ? std::string(label) + " #" + std::to_string(dup + 1) : std::string(label));
    if (g_count_at) ++*g_count_at;
    g_row_pane.push_back(g_pane);
    bool mark = g_next_mark, warn = g_next_warn;
    g_next_disabled = g_next_mark = g_next_warn = false;
    bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible;
    int step = clicked && !off ? 2 : 0;
    g_held = false;
    if (foc && !off) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickLeft) ||
            ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
            step = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight) ||
            ImGui::IsKeyPressed(ImGuiKey_RightArrow))
            step = 1;
        for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickLeft,
                           ImGuiKey_GamepadLStickRight, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
            if (ImGui::GetKeyData(k)->DownDuration > 1.0f) g_held = true;
        // left / right belong to the row (navigation would otherwise try to move sideways)
        for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
            ImGui::SetKeyOwner(k, ImGui::GetItemID());
    }
    if (foc) g_desc_focus = desc ? desc : "", g_name_focus = label;
    if (hov) g_desc_hover = desc ? desc : "", g_name_hover = label;
    if (g_desc_first.empty() && desc) g_desc_first = desc, g_name_first = label;

    return RowState{clicked, hov, foc, off, mark, warn, step, ImGui::IsItemActive()};
}

// A slider's bar from x0 to x1, its knob at frac. A press of the mouse that started on it drags the knob, also past its
// ends; that press isn't a click on the row (which would step, and wrap from the top to the bottom).
static void slider_bar(float x0, float x1, float cy, float frac, RowState &st, bool hot, float fs) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImGuiIO &io = ImGui::GetIO();
    const float slack = fs * 0.4f, thick = fs * 0.22f, knob = fs * 0.36f;
    const float from = io.MouseClickedPos[0].x;
    if (!st.off && (st.active || st.clicked) && (io.MouseDown[0] || io.MouseReleased[0]) && from >= x0 - slack && from <= x1 + slack) {
        g_bar_pick = fminf(fmaxf((io.MousePos.x - x0) / (x1 - x0), 0), 1);
        frac = g_bar_pick;
        st.step = 0;
    }
    ImU32 full = st.off ? IM_COL32(104, 112, 132, 255) : hot ? sel_col() : IM_COL32(194, 209, 219, 255);
    float kx = x0 + (x1 - x0) * frac;
    dl->AddRectFilled(ImVec2(x0, cy - thick * 0.5f), ImVec2(x1, cy + thick * 0.5f), IM_COL32(255, 255, 255, st.off ? 22 : 40),
                      thick * 0.5f);
    dl->AddRectFilled(ImVec2(x0, cy - thick * 0.5f), ImVec2(kx, cy + thick * 0.5f), full, thick * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, cy), knob, st.off ? IM_COL32(150, 155, 170, 255) : IM_COL32(250, 250, 255, 255));
}

// A card page's section title: a row that folds its card (A / click; left folds, right opens), with a mark that
// points down while open
static void card_open(void) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    g_card_at = ImGui::GetCursorScreenPos(), g_card_w = ImGui::GetContentRegionAvail().x;
    g_card_open = true, g_card_rows = 0;
    g_split.Split(dl, 2);
    g_split.SetCurrentChannel(dl, 1);
}

void opt_card(void) {
    if (!g_cards) return;
    card_end();
    g_skip = g_card_single = false, g_count_at = NULL;
    ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * 0.5f));
    card_open();
}

static void card_section(const char *title) {
    next_clear();
    int dup = g_ids[ImGui::GetID(title)]++;
    ImGui::PushID(title);
    ImGui::PushID(dup);
    const ImGuiID key = ImGui::GetID("##fold");
    ImGui::PopID();
    ImGui::PopID();
    int &count = g_count[key];
    const bool single = count == 1, open = g_open_next, shut = g_collapsed_next;
    count = 0, g_open_next = g_collapsed_next = false;
    g_skip = false, g_count_at = NULL;
    if (single) {  // (no title to fold: the row itself, with the single ones before it)
        g_folded[key] = false;  // (a row it gains shows at once)
        if (!g_card_open || !g_card_single) {
            card_end();
            dense_font(true);
            ImGui::Dummy(ImVec2(0, ImGui::GetFontSize() * (g_dense ? 0.4f : 0.6f)));
            dense_font(false);
            card_open();
            g_card_single = true;
        }
        g_count_at = &count;
        return;
    }
    card_end();
    g_card_single = false;
    auto it = g_folded.find(key);
    bool folded = it != g_folded.end() ? it->second : shut || (g_dense && !open);  // (the F1 menu opens folded)
    ImGui::PushID(title);
    ImGui::PushID(dup);
    dense_font(true);
    float fs = ImGui::GetFontSize();
    ImGui::Dummy(ImVec2(0, fs * (g_dense ? 0.3f : 0.5f)));
    float w = ImGui::GetContentRegionAvail().x, h = fs * (g_dense ? 1.7f : 2.0f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    RowState st = row_item(title, dup, w, h, NULL);
    if (st.step) folded = st.step == 2 ? !folded : st.step < 0;
    g_folded[key] = folded;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool hot = st.hov || st.foc;
    if (hot) {
        ImVec2 a(p.x + 2, p.y + 1), b(p.x + w - 2, p.y + h - 1);
        dl->AddRectFilled(a, b, sel_col(34), fs * 0.6f);
        dl->AddRect(a, b, sel_col(200), fs * 0.6f, 0, 2.0f);
    }
    float cx = p.x + fs * 0.75f, cy = p.y + h * 0.5f, a = fs * 0.28f;
    ImU32 col = hot ? IM_COL32(244, 245, 250, 255) : IM_COL32(164, 171, 192, 255);
    if (folded) dl->AddTriangleFilled(ImVec2(cx - a * 0.7f, cy - a), ImVec2(cx + a * 0.8f, cy), ImVec2(cx - a * 0.7f, cy + a), col);
    else dl->AddTriangleFilled(ImVec2(cx - a, cy - a * 0.7f), ImVec2(cx + a, cy - a * 0.7f), ImVec2(cx, cy + a * 0.8f), col);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + fs * 1.5f, cy - fs * 0.5f), col, title, ImGui::FindRenderedTextEnd(title));
    ImGui::PopID();
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, fs * 0.2f));
    dense_font(false);
    g_count_at = &count;
    if (folded) {
        g_skip = true;
        return;
    }
    card_open();
}

bool opt_back(const char *label, const char *title) {
    g_skip = false, g_count_at = NULL;
    dense_font(true);
    float fs = ImGui::GetFontSize(), h = fs * 2.0f;
    float w = ImGui::CalcTextSize(label, NULL, true).x + fs * 2.4f;
    ImGui::Dummy(ImVec2(0, fs * 0.4f));
    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos();
    next_clear();
    RowState st = row_item(label, 0, w, h, NULL);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool hot = st.hov || st.foc;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hot ? sel_col(48) : IM_COL32(255, 255, 255, 14), fs * 0.6f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hot ? sel_col(230) : IM_COL32(255, 255, 255, 50), fs * 0.6f, 0, hot ? 2.0f : 1.0f);
    float cx = p.x + fs * 0.9f, cy = p.y + h * 0.5f, a = fs * 0.28f;
    const ImVec2 pts[] = {ImVec2(cx + a * 0.6f, cy - a), ImVec2(cx - a * 0.6f, cy), ImVec2(cx + a * 0.6f, cy + a)};
    dl->AddPolyline(pts, 3, IM_COL32(244, 245, 250, 255), 0, fmaxf(1.5f, 2.4f * g_scale));
    dl->AddText(ImVec2(p.x + fs * 1.7f, cy - fs * 0.5f), IM_COL32(244, 245, 250, 255), label);
    dl->AddText(ImGui::GetFont(), fs * 1.15f, ImVec2(p.x + w + fs, cy - fs * 0.57f), IM_COL32(244, 245, 250, 255), title);
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, fs * 0.2f));
    dense_font(false);
    return st.step == 2;
}

// A cost label ("GPU low", "Saves GPU", "No cost") and its width
static float chip_text(char *out, size_t n, int what, int level) {
    static const char *const kind[] = {"GPU", "CPU", "VRAM"};
    if (!level) snprintf(out, n, "%s", UI_TR("No cost", "Sem custo"));
    else if (level < 0) snprintf(out, n, "%s", UI_TR("Saves GPU", "Alivia a GPU"));
    else snprintf(out, n, "%s %s", kind[what], level >= 3 ? UI_TR("high", "alto") : level == 2 ? UI_TR("medium", "médio")
                                                          : UI_TR("low", "baixo"));
    return ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize() * 0.74f, FLT_MAX, 0, out).x + ImGui::GetFontSize() * 0.8f;
}

// X (controller) or I (keyboard) on the selected row: its tooltip. X is also ImGui's own "switch window" button, read
// at the start of the frame (a tap hid the selection and nothing opened), so the selected row claims it ahead of the
// press, until its release
static bool tip_key(ImGuiID id) {
    ImGui::SetKeyOwner(ImGuiKey_GamepadFaceLeft, id, ImGuiInputFlags_LockUntilRelease);
    if (ImGui::GetIO().WantTextInput) return false;
    return ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, ImGuiInputFlags_None, id) || ImGui::IsKeyPressed(ImGuiKey_I, false);
}

static void tooltip(const char *desc, ImVec2 at, float row_h, float w) {
    float fs = ImGui::GetFontSize(), wrap = fs * 30 < w - 2 * fs ? fs * 30 : w - 2 * fs;
    float th = ImGui::CalcTextSize(desc, NULL, false, wrap).y + 24 * g_scale;
    bool above = at.y + row_h + th > ImGui::GetIO().DisplaySize.y;  // (no room under the row)
    ImGui::SetNextWindowPos(ImVec2(at.x + 16 * g_scale, above ? at.y - 2 * g_scale : at.y + row_h + 2 * g_scale),
                            ImGuiCond_Always, ImVec2(0, above ? 1.0f : 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * g_scale, 12 * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ImGui::GetFontSize() * 0.6f);  // (a tooltip is a window)
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(21, 24, 36, 250));
    ImGui::PushStyleColor(ImGuiCol_Border, sel_col(150));
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(232, 236, 245, 255));
    if (ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
}

// The card layout's row: name and "?", a line under it, what it costs, and the value (a switch, or between arrows)
static int card_row(const char *label, int dup, const std::string &value, bool changed, const char *desc, bool arrows,
                    bool chevron) {
    const char *hint = g_next_hint;
    int cost[3] = {g_next_cost[0], g_next_cost[1], g_next_cost[2]};
    bool costed = g_next_costed, sw = g_next_switch, drop = g_next_dropdown;
    const float bar = g_next_bar;
    g_next_bar = -1;
    g_next_hint = NULL, g_next_switch = g_next_dropdown = g_next_costed = false;
    g_next_cost[0] = g_next_cost[1] = g_next_cost[2] = 0;

    dense_font(true);
    ImFont *font = ImGui::GetFont();
    float fs = ImGui::GetFontSize(), small = fs * 0.88f, pad = fs * (g_dense ? 0.85f : 1.15f), indent = g_indent * fs * 1.5f;
    float w = ImGui::GetContentRegionAvail().x;
    float aw = fs * 0.42f, gap = fs * 0.55f;
    float tw = value.empty() ? 0 : ImGui::CalcTextSize(value.c_str()).x;
    // (the arrows line up down a card: one width for most values, more only for a long one)
    float valw = sw ? fs * 2.3f : arrows ? fmaxf(fs * 9.0f, tw + 2 * (aw + gap)) : tw;
    if (chevron || drop) valw += fs * 0.9f;
    const float barw = bar < 0 ? 0 : fminf(fs * 8.0f, w * 0.22f), bar_room = bar < 0 ? 0 : barw + gap * 2;
    char chip[3][32];
    float chipw[3] = {}, chips = 0;
    const bool free_row = costed && !cost[0] && !cost[1] && !cost[2];
    for (int i = 0; i < 3; i++)
        if (cost[i] || (free_row && !i)) chipw[i] = chip_text(chip[i], sizeof chip[i], i, cost[i]), chips += chipw[i] + fs * 0.4f;
    float text_max = w - indent - 2 * pad - valw - bar_room - pad - chips;
    if (text_max < fs * 11) text_max += chips, chips = 0;  // (a narrow window: the labels go first)
    const char *name_end = ImGui::FindRenderedTextEnd(label);
    const float q_room = desc && *desc ? fs * 1.4f : 0;  // (the "?" after the name)
    ImVec2 name_size = font->CalcTextSizeA(fs, FLT_MAX, fmaxf(text_max - q_room, fs), label, name_end);
    float name_w = name_size.x, name_h = fmaxf(name_size.y, fs);
    float hint_h = hint ? font->CalcTextSizeA(small, FLT_MAX, text_max, hint).y : 0;
    const float line_gap = fs * (g_dense ? 0.02f : 0.25f), edge = fs * (g_dense ? 0.32f : 0.75f);
    float h = hint ? 2 * edge + name_h + line_gap + hint_h : name_h + fs * (g_dense ? 0.85f : 2.0f);

    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGuiID id = ImGui::GetID("##row");
    RowState st = row_item(label, dup, w, h, desc);
    bool off = st.off, hot = st.hov || st.foc;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (g_card_rows++ && !hot)
        dl->AddLine(ImVec2(p.x + pad * 0.5f, p.y), ImVec2(p.x + w - pad * 0.5f, p.y), IM_COL32(255, 255, 255, 18));
    if (hot || st.mark) {
        ImVec2 a(p.x + fs * 0.25f, p.y + fs * 0.15f), b(p.x + w - fs * 0.25f, p.y + h - fs * 0.15f);
        if (hot) dl->AddRectFilled(a, b, sel_col(34), fs * 0.6f);
        dl->AddRect(a, b, sel_col(off ? 110 : hot ? 230 : 130), fs * 0.6f, 0, 2.0f);
    }

    float x = p.x + pad + indent, ty = p.y + (hint ? edge : (h - name_h) * 0.5f);
    ImU32 name_col = off ? IM_COL32(104, 112, 132, 255) : IM_COL32(244, 245, 250, 255);
    dl->AddText(font, fs, ImVec2(x, ty), name_col, label, name_end, fmaxf(text_max - q_room, fs));

    bool tip = false;
    if (desc && *desc) {  // the "?": hovered, or pinned by X / I on the selected row
        float r = fs * 0.4f;
        ImVec2 c(x + name_w + r * 2.0f, ty + fs * 0.52f);
        bool over = ImGui::IsMouseHoveringRect(ImVec2(c.x - r * 1.6f, c.y - r * 1.6f), ImVec2(c.x + r * 1.6f, c.y + r * 1.6f)) &&
                    st.hov;
        if (st.foc && tip_key(id)) g_tip_id = g_tip_id == id ? 0 : id;
        if (over && st.clicked) st.step = 0, g_tip_id = g_tip_id == id ? 0 : id;  // (the "?" itself changes nothing)
        if (g_tip_id == id && !st.foc && !st.hov) g_tip_id = 0;
        tip = over || g_tip_id == id;
        static const char *test = getenv("LARECOMP_OPT_TIP");  // (test: this row's tooltip open, by its number)
        if (test && atoi(test) == (int)g_rows.size() - 1) tip = true;
        help_mark(dl, c, r, tip ? sel_col() : IM_COL32(126, 134, 158, 255));
    }
    if (hint)
        dl->AddText(font, small, ImVec2(x, ty + name_h + line_gap), off ? IM_COL32(92, 100, 118, 255) : IM_COL32(164, 171, 192, 255),
                    hint, NULL, text_max);

    float right = p.x + w - pad, cy = p.y + h * 0.5f, vy = cy - fs * 0.5f;
    ImU32 val_col = off ? IM_COL32(104, 112, 132, 255) : st.warn ? IM_COL32(240, 110, 90, 255)
                    : changed ? IM_COL32(255, 255, 255, 255) : IM_COL32(194, 200, 218, 255);
    if (drop) {  // (a downward mark: A / click opens the list)
        float a = fs * 0.3f;
        dl->AddTriangleFilled(ImVec2(right - 2 * a, cy - a * 0.5f), ImVec2(right, cy - a * 0.5f), ImVec2(right - a, cy + a * 0.7f),
                              hot && !off ? sel_col() : IM_COL32(194, 200, 218, 255));
        right -= fs * 0.9f, valw -= fs * 0.9f;
        if (st.step != 2) st.step = 0;  // (left / right don't pick: a preset replaces everything)
    }
    if (chevron) {
        float cw = fs * 0.2f;
        const ImVec2 pts[] = {ImVec2(right - cw, cy - cw * 1.1f), ImVec2(right, cy), ImVec2(right - cw, cy + cw * 1.1f)};
        dl->AddPolyline(pts, 3, hot && !off ? sel_col() : IM_COL32(194, 200, 218, 255), 0, 2.4f * g_scale);
        right -= fs * 0.9f, valw -= fs * 0.9f;
        if (st.step == 1) st.step = 2;
    }
    if (sw) {
        bool on = value == UI_TR("On", "Ligado");
        float sw_w = fs * 2.3f, sw_h = fs * 1.25f;
        ImVec2 a(right - sw_w, cy - sw_h * 0.5f), b(right, cy + sw_h * 0.5f);
        dl->AddRectFilled(a, b, on ? IM_COL32(0x9B, 0x7B, 0xFF, off ? 90 : 235) : IM_COL32(255, 255, 255, off ? 22 : 40),
                          sw_h * 0.5f);
        dl->AddCircleFilled(ImVec2(on ? b.x - sw_h * 0.5f : a.x + sw_h * 0.5f, cy), sw_h * 0.37f,
                            off ? IM_COL32(150, 155, 170, 255) : IM_COL32(250, 250, 255, 255));
    } else if (arrows && !value.empty()) {
        float lx = right - valw, rx = right - aw;
        ImU32 ac = off ? IM_COL32(104, 112, 132, 255) : hot ? sel_col() : IM_COL32(140, 150, 178, 255);
        dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + aw, cy - aw * 0.75f), ImVec2(lx + aw, cy + aw * 0.75f), ac);
        dl->AddTriangleFilled(ImVec2(rx + aw, cy), ImVec2(rx, cy - aw * 0.75f), ImVec2(rx, cy + aw * 0.75f), ac);
        dl->AddText(ImVec2(lx + (valw - tw) * 0.5f, vy), val_col, value.c_str());
        if (bar >= 0) slider_bar(lx - gap * 2 - barw, lx - gap * 2, cy, bar, st, hot, fs);
        if (st.clicked && !off && st.step) {
            float mx = ImGui::GetIO().MousePos.x;
            if (mx >= lx - gap && mx <= lx + aw + gap) st.step = -1;
            else if (mx >= rx - gap && mx <= rx + aw + gap) st.step = 1;
        }
    } else if (!value.empty()) {
        dl->AddText(ImVec2(right - tw, vy), val_col, value.c_str());
    }
    float chx = right - valw - bar_room - pad;
    for (int i = 2; i >= 0 && chips > 0; i--) {
        if (!cost[i] && !(free_row && !i)) continue;
        // (saves, no cost, low, medium, high)
        static const ImU32 fg[] = {IM_COL32(160, 208, 255, 255), IM_COL32(170, 177, 196, 255), IM_COL32(159, 227, 195, 255),
                                   IM_COL32(242, 206, 122, 255), IM_COL32(255, 196, 198, 255)};
        static const ImU32 bg[] = {IM_COL32(90, 170, 255, 40), IM_COL32(255, 255, 255, 16), IM_COL32(111, 214, 170, 30),
                                   IM_COL32(242, 181, 68, 40), IM_COL32(232, 83, 88, 80)};
        const int k = cost[i] < 0 ? 0 : cost[i] > 3 ? 4 : cost[i] + 1;
        float ch = fs * 1.2f;
        chx -= chipw[i];
        dl->AddRectFilled(ImVec2(chx, cy - ch * 0.5f), ImVec2(chx + chipw[i], cy + ch * 0.5f), bg[k], ch * 0.5f);
        dl->AddText(font, fs * 0.74f, ImVec2(chx + fs * 0.4f, cy - fs * 0.37f), fg[k], chip[i]);
        chx -= fs * 0.4f;
    }
    dense_font(false);
    if (tip) tooltip(desc, p, h, w);
    return st.step;
}

// One row: draws it, handles A / click and left / right while selected. Returns 2 (A / click), -1 / +1 (left / right) or 0.
// arrows: ◀ value ▶ (a choice of several, or a stepper): left / right step it, and the arrows click too
// chevron: a ">" on the right (opt_link)
static int row(const char *label, const std::string &value, bool changed, const char *desc, bool upper = true,
               bool arrows = false, bool chevron = false) {
    if (skipped()) return 0;
    // a label a row above already has (Save Editor: Bombs, Magic Powder under Equipment and Ammo) gets an id of its
    // own: two rows with one id share the controller's cursor - ImGui kept the later one's place, so Up / Down from
    // the first went on from the second (a row far below, or the edge of the view)
    int dup = g_ids[ImGui::GetID(label)]++;
    ImGui::PushID(label);
    if (dup) ImGui::PushID(dup);
    if (g_cards) {
        int step = card_row(label, dup, value, changed, desc, arrows, chevron);
        if (dup) ImGui::PopID();
        ImGui::PopID();
        return step;
    }
    const float bar = g_next_bar;
    g_next_bar = -1;
    g_next_hint = NULL, g_next_switch = g_next_dropdown = g_next_costed = false;
    g_next_cost[0] = g_next_cost[1] = g_next_cost[2] = 0;
    if (g_indent) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + g_indent * 28 * g_scale);  // (an option of the row above)
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFontSize() * (g_title_font ? 2.4f : 1.9f);
    RowState st = row_item(label, dup, w, h, desc);
    bool clicked = st.clicked, hov = st.hov, foc = st.foc, off = st.off, mark = st.mark, warn = st.warn;
    int step = st.step;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float r = 9 * g_scale, pad = 16 * g_scale, fs = ImGui::GetFontSize();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov || foc ? IM_COL32(255, 255, 255, 22) : IM_COL32(0, 0, 0, 40), r);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hov || foc ? sel_col(off ? 120 : 255)
                                             : mark ? sel_col(130) : IM_COL32(255, 255, 255, off ? 18 : 38),
                r, 0, hov || foc || mark ? 2.0f : 1.0f);
    std::string t = label;
    if (upper && !g_title_font)
        upper_utf8(t);
    float ty = p.y + (h - fs) * 0.5f;
    ImU32 label_col = off ? IM_COL32(100, 116, 128, 255) : IM_COL32(238, 243, 246, 255);  // (greyed out: clearly dim)
    float right = p.x + w - pad;  // (the value's right edge)
    float lx = right;  // (the left arrow's x: the label stops short of it)
    if (arrows && !value.empty()) {  // ◀ value ▶, drawn (the fonts have no arrow glyphs); a click on one steps
        float aw = fs * 0.42f, gap = fs * 0.55f, cy = ty + fs * 0.52f;
        float rx = right - aw;
        lx = rx - gap - ImGui::CalcTextSize(value.c_str()).x - gap - aw;
        ImU32 ac = off ? IM_COL32(100, 116, 128, 255) : hov || foc ? sel_col() : IM_COL32(159, 179, 194, 255);
        dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + aw, cy - aw * 0.75f), ImVec2(lx + aw, cy + aw * 0.75f), ac);
        dl->AddTriangleFilled(ImVec2(rx + aw, cy), ImVec2(rx, cy - aw * 0.75f), ImVec2(rx, cy + aw * 0.75f), ac);
        if (clicked && !off) {
            float mx = ImGui::GetIO().MousePos.x, hit = gap;
            if (mx >= lx - hit && mx <= lx + aw + hit) step = -1;
            else if (mx >= rx - hit && mx <= rx + aw + hit) step = 1;
        }
        right = rx - gap;
        if (bar >= 0) {
            float barw = fminf(fs * 8.0f, w * 0.22f), x1 = lx - gap * 1.5f;
            RowState held = st;
            held.step = step, held.clicked = clicked;
            slider_bar(x1 - barw, x1, cy, bar, held, hov || foc, fs);
            step = held.step, lx = x1 - barw - gap;
        }
    }
    if (chevron) {  // ">", drawn (as the arrows above)
        float cw = fs * 0.2f, cy = ty + fs * 0.52f;
        ImU32 cc = off ? IM_COL32(110, 110, 100, 255) : hov || foc ? sel_col() : IM_COL32(205, 205, 195, 255);
        const ImVec2 pts[] = {ImVec2(right - cw, cy - cw * 1.1f), ImVec2(right, cy), ImVec2(right - cw, cy + cw * 1.1f)};
        dl->AddPolyline(pts, 3, cc, 0, 2.6f * g_scale);
        right -= cw + fs * 0.55f;
        if (step == 1) step = 2;  // (Right opens it too)
    }
    float vx = right;  // (the value's left edge)
    if (!value.empty()) {
        float vw = ImGui::CalcTextSize(value.c_str()).x;
        vx = right - vw;
        dl->AddText(ImVec2(vx, ty), off ? IM_COL32(100, 116, 128, 255) : warn ? IM_COL32(240, 110, 90, 255)
                                    : changed ? IM_COL32(255, 255, 255, 255) : IM_COL32(194, 209, 219, 255), value.c_str());
    }
    // the label last, clipped short of the value (as PokeL-ARecomp's): a long label in a narrow menu ran under it
    float label_max = (arrows && !value.empty() ? lx : vx) - 6 * g_scale;
    ImVec4 clip(p.x + pad, p.y, label_max > p.x + pad ? label_max : p.x + pad, p.y + h);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + pad, ty), label_col, t.c_str(), NULL, 0.0f, &clip);
    if (dup) ImGui::PopID();
    ImGui::PopID();
    return step;
}

bool opt_toggle(const char *label, bool *v, bool def, const char *desc) {
    g_next_switch = true;
    if (!row(label, *v ? UI_TR("On", "Ligado") : UI_TR("Off", "Desligado"), *v != def, desc)) return false;  // (any step flips it)
    *v = !*v;
    return true;
}

bool opt_choice(const char *label, int *v, const char *const *names, int n, int def, const char *desc, bool wrap) {
    int cur = *v >= 0 && *v < n ? *v : 0;
    int step = row(label, names[cur], cur != def, desc, true, true);
    if (!step) return false;
    int nv = cur + (step == 2 ? 1 : step);
    nv = wrap ? (nv + n) % n : nv < 0 ? 0 : nv >= n ? n - 1 : nv;
    if (nv == cur) return false;
    *v = nv;
    return true;
}

bool opt_slider(const char *label, float *v, float lo, float hi, float step, float def, const char *fmt, const char *desc) {
    char buf[32];
    snprintf(buf, sizeof buf, fmt, *v);
    g_next_bar = hi > lo ? fminf(fmaxf((*v - lo) / (hi - lo), 0), 1) : 0;
    g_bar_pick = -1;
    int s = row(label, buf, fabsf(*v - def) > step * 0.01f, desc, true, true);
    g_next_bar = -1;  // (a row that wasn't drawn)
    if (g_bar_pick >= 0) {  // (the mouse on the bar: the nearest step)
        float n = fminf(fmaxf(roundf((lo + g_bar_pick * (hi - lo)) / step) * step, lo), hi);
        g_bar_pick = -1;
        if (fabsf(n - *v) <= step * 0.01f) return false;
        *v = n;
        return true;
    }
    if (!s) return false;
    float eps = step * 0.01f, n = roundf(*v / step) * step + (s == 2 ? step : s * step);
    if (s == 2 && n > hi + eps) n = lo;  // (A / click past the top wraps to the bottom; left / right stop at the ends)
    *v = n < lo ? lo : n > hi ? hi : n;
    return true;
}

bool opt_int(const char *label, int *v, int lo, int hi, int step, int def, const char *fmt, const char *desc,
             const char *lo_name) {
    char buf[48];
    if (lo_name && *v == lo) snprintf(buf, sizeof buf, "%s", lo_name);
    else snprintf(buf, sizeof buf, fmt, *v);
    int s = row(label, buf, *v != def, desc, true, true);
    if (!s) return false;
    int d = s == 2 ? step : s * step * (g_held && hi - lo > 40 * step ? 10 : 1);
    int n = *v + d;
    if (s == 2 && n > hi) n = lo;  // (A / click past the top wraps; left / right stop at the ends)
    n = n < lo ? lo : n > hi ? hi : n;
    if (n == *v) return false;
    *v = n;
    return true;
}

bool opt_button(const char *label, const char *desc) { return row(label, "", false, desc) == 2; }

bool opt_radio(const char *label, bool selected, const char *desc) {
    if (skipped()) return false;
    bool off = g_next_disabled;
    bool chosen = row(label, "", false, desc) == 2;
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    float r = ImGui::GetFontSize() * 0.32f, cx = b.x - 16 * g_scale - r, cy = (a.y + b.y) * 0.5f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImU32 col = off ? IM_COL32(120, 136, 148, 255) : selected ? sel_col() : IM_COL32(194, 209, 219, 255);
    dl->AddCircle(ImVec2(cx, cy), r, col, 0, 2.0f);
    if (selected) dl->AddCircleFilled(ImVec2(cx, cy), r * 0.55f, col);
    return chosen && !selected;
}

bool opt_action(const char *label, const char *value, const char *desc, bool upper, bool changed) {
    return row(label, value ? value : "", changed, desc, upper) == 2;
}

bool opt_colour(const char *label, CosColour *c, int slot, const char *desc) {
    if (skipped()) return false;
    int prev = c->pick;
    const char *names[N_COL];
    for (int i = 0; i < N_COL; i++) names[i] = g_col_names[i];
    char seed[48];
    int sp = col_pick(c, slot);  // (Default: the seed's own colour, shown as such)
    if (c->pick == COL_DEFAULT && sp != COL_DEFAULT) snprintf(seed, sizeof seed, "Seed: %s", g_col_names[sp]), names[0] = seed;
    bool changed = opt_choice(label, &c->pick, names, N_COL, COL_DEFAULT, desc);
    if (changed && c->pick == COL_CUSTOM && prev != COL_CUSTOM)  // (Custom starts from the colour it was on)
        c->rgb = prev > COL_DEFAULT && prev < COL_RANDOM ? g_col_rgb[prev] : (c->rgb ? c->rgb : 0xF2F0EA);
    if (c->pick != COL_CUSTOM) return changed;
    ImGui::PushID(label);
    char hex[16];
    snprintf(hex, sizeof hex, "#%06X", (unsigned)(c->rgb & 0xFFFFFF));
    opt_indent(1);
    bool open = opt_action("Custom color", hex, "Any color: pick its hue, saturation and brightness.", true, true);
    opt_indent(-1);
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    {   // a swatch of it, left of the value
        float fs = ImGui::GetFontSize(), sw = fs * 1.1f, vw = ImGui::CalcTextSize(hex).x;
        float x1 = mx.x - 16 * g_scale - vw - fs * 0.5f, y0 = (mn.y + mx.y - sw) * 0.5f;
        ImU32 col = IM_COL32(c->rgb >> 16 & 255, c->rgb >> 8 & 255, c->rgb & 255, 255);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x1 - sw, y0), ImVec2(x1, y0 + sw), col, 4 * g_scale);
        ImGui::GetWindowDrawList()->AddRect(ImVec2(x1 - sw, y0), ImVec2(x1, y0 + sw), IM_COL32(255, 255, 255, 90),
                                            4 * g_scale);
    }
    static int test_open = -1;  // LARECOMP_OPEN_PICKER=1 (test): the first Custom row's picker opens by itself
    if (test_open < 0) test_open = getenv("LARECOMP_OPEN_PICKER") != NULL;
    if (test_open) test_open = 0, open = true;
    if (open) ImGui::OpenPopup("##picker");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * g_scale, 14 * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 9 * g_scale);
    ImGui::PushStyleColor(ImGuiCol_Border, sel_col());
    ImGui::SetNextWindowPos(ImVec2(mx.x + 12 * g_scale, mn.y), ImGuiCond_Appearing);  // (beside the row, over the description)
    if (ImGui::BeginPopup("##picker")) {
        float f[3] = {(c->rgb >> 16 & 255) / 255.0f, (c->rgb >> 8 & 255) / 255.0f, (c->rgb & 255) / 255.0f};
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11);
        if (ImGui::ColorPicker3("##colour", f, ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview |
                                                   ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoAlpha)) {
            c->rgb = (uint32_t)lroundf(f[0] * 255) << 16 | (uint32_t)lroundf(f[1] * 255) << 8 | (uint32_t)lroundf(f[2] * 255);
            changed = true;
        }
        if (ImGui::Button("Done") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return changed;
}

bool opt_link(const char *label, const char *desc) { return row(label, "", false, desc, true, false, true) == 2; }

static ImGuiID g_text_editing;  // the text row turned into a field (one at a time)
bool opt_text_editing(const char *label) { return g_text_editing && g_text_editing == ImGui::GetID(label); }

bool opt_text(const char *label, char *buf, size_t cap, const char *hint, const char *desc) {
    if (skipped()) return false;
    ImGuiID &editing = g_text_editing;
    if (g_count_at && editing == ImGui::GetID(label)) ++*g_count_at;  // (a field, not a row_item)
    static int focus;        // frames left to give it the keyboard focus
    ImGuiID id = ImGui::GetID(label);
    if (editing != id) {
        if (row(label, buf[0] ? buf : (hint ? hint : ""), false, desc) == 2) editing = id, focus = 2;
        return false;
    }
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(-1);
    if (focus > 0) ImGui::SetKeyboardFocusHere(), focus--;
    bool done = ui_input_text("##text", buf, cap, ImGuiInputTextFlags_EnterReturnsTrue, hint, label);
    if (ImGui::IsItemFocused()) g_desc_focus = desc ? desc : "", g_name_focus = label;
    if (done || ui_input_text_cancelled() || (focus == 0 && !ImGui::IsItemActive() && !osk_is_open())) editing = 0;
    ImGui::PopID();
    return done;
}

void opt_note(const char *text, bool warn) {
    if (g_skip) return;
    dense_font(true);
    float fs = ImGui::GetFontSize(), pad = g_cards ? (g_card_open ? fs * 1.15f : fs * 0.25f) : 0;
    if (g_cards) ImGui::Dummy(ImVec2(0, fs * (g_card_open && !g_card_rows ? 0.6f : 0.25f)));  // (first in a card: off its edge)
    if (pad > 0) ImGui::Indent(pad);
    ImGui::PushStyleColor(ImGuiCol_Text, warn ? ImVec4(0.95f, 0.71f, 0.27f, 1) : ImVec4(0.64f, 0.67f, 0.75f, 1));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - pad);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (pad > 0) ImGui::Unindent(pad);
    if (g_cards) ImGui::Dummy(ImVec2(0, fs * 0.35f));
    dense_font(false);
}

bool opt_dropdown(const char *label, int *v, const char *const *names, const char *const *lines, int n,
                  const char *none_name, const char *desc) {
    if (skipped()) return false;
    g_next_dropdown = true;
    bool open = row(label, *v >= 0 && *v < n ? names[*v] : none_name, false, desc) == 2;
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImGui::PushID(label);
    if (open) ImGui::OpenPopup("##dropdown");
    dense_font(true);
    float fs = ImGui::GetFontSize();
    dense_font(false);
    const float item_h = fs * 2.5f, pw = fminf(fs * 25.0f, mx.x - mn.x - fs);
    const bool above = mx.y + item_h * n + fs > ImGui::GetIO().DisplaySize.y && mn.y > item_h * n;
    ImGui::SetNextWindowPos(ImVec2(mx.x - fs * 0.4f, above ? mn.y : mx.y), ImGuiCond_Appearing, ImVec2(1, above ? 1.0f : 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(fs * 0.4f, fs * 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, fs * 0.6f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(21, 24, 36, 252));
    ImGui::PushStyleColor(ImGuiCol_Border, sel_col(150));
    ImGui::PushStyleColor(ImGuiCol_Header, sel_col(70));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, sel_col(45));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, sel_col(90));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, sel_col());
    bool picked = false;
    if (ImGui::BeginPopup("##dropdown")) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const int at = *v >= 0 && *v < n ? *v : 0;
        for (int i = 0; i < n; i++) {
            ImGui::PushID(i);
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##item", i == *v, 0, ImVec2(pw, item_h)) && i != *v) *v = i, picked = true;
            if (ImGui::IsWindowAppearing() && i == at) ImGui::SetItemDefaultFocus();
            dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + fs * 0.6f, p.y + fs * 0.25f), IM_COL32(244, 245, 250, 255), names[i]);
            ImVec4 clip(p.x, p.y, p.x + pw - fs * 0.4f, p.y + item_h);
            dl->AddText(ImGui::GetFont(), fs * 0.82f, ImVec2(p.x + fs * 0.6f, p.y + fs * 1.35f), IM_COL32(164, 171, 192, 255),
                        lines[i], NULL, 0.0f, &clip);
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return picked;
}

bool opt_tiles(const char *label, int *v, const char *const *names, const char *const *lines, const char *const *tips,
               int n, const char *none_name, const char *desc) {
    if (g_count_at) *g_count_at += n;  // (several cards: their section keeps its title)
    if (skipped()) return false;
    ImFont *font = ImGui::GetFont();
    float fs = ImGui::GetFontSize(), small = fs * 0.88f, gap = fs * 0.5f, pad = fs * 0.7f;
    // (inset: the chosen tile's and the selection's outlines were cut at the page's edge)
    float inset = fs * 0.3f, w = ImGui::GetContentRegionAvail().x - 2 * inset, tw = (w - gap * (n - 1)) / n;
    if (tw < fs * 5.8f) {  // (no room side by side: one row that steps through them)
        std::vector<const char *> all(names, names + n);
        int cur = *v >= 0 && *v < n ? *v : n;
        if (cur == n) all.push_back(none_name);
        if (!opt_choice(label, &cur, all.data(), (int)all.size(), *v, desc) || cur >= n) return false;
        *v = cur;
        return true;
    }
    float lines_h = 0;
    for (int i = 0; i < n; i++) lines_h = fmaxf(lines_h, font->CalcTextSizeA(small, FLT_MAX, tw - 2 * pad, lines[i]).y);
    // (a centred name keeps clear of the "?" in the corner on both sides)
    const float r = fs * 0.38f, name_room = tw - 2 * (2 * r + fs * 0.45f);
    float name_fs = fs * 1.35f, longest = 0;
    for (int i = 0; i < n; i++) longest = fmaxf(longest, font->CalcTextSizeA(name_fs, FLT_MAX, 0, names[i]).x);
    if (longest > name_room) name_fs *= name_room / longest;
    float h = 2 * pad + fs * 0.4f + name_fs + fs * 0.6f + lines_h;
    if (g_card_open && !g_card_rows) {  // (the tiles are cards of their own: none behind them)
        g_card_open = false;
        g_split.Merge(ImGui::GetWindowDrawList());
    }
    ImGui::PushID(label);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + inset);
    ImGui::Dummy(ImVec2(0, fs * 0.2f));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + inset);
    ImVec2 p = ImGui::GetCursorScreenPos();
    next_clear();
    ImGuiID id = ImGui::GetID("##row");
    RowState st = row_item(label, 0, w, h, desc);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    int pick = -1;
    const char *tip = NULL;
    ImVec2 tip_at;
    float tip_h = h;
    if (st.foc && tip_key(id)) g_tip_id = g_tip_id == id ? 0 : id;
    if (g_tip_id == id && !st.foc) g_tip_id = 0;
    if (g_tip_id == id) tip = desc, tip_at = p;
    for (int i = 0; i < n; i++) {
        ImVec2 a(p.x + i * (tw + gap), p.y), b(a.x + tw, a.y + h);
        bool over = st.hov && ImGui::IsMouseHoveringRect(a, b), on = i == *v;
        dl->AddRectFilled(a, b, on ? sel_col(52) : IM_COL32(255, 255, 255, over ? 22 : 10), fs * 0.8f);
        dl->AddRect(a, b, on ? sel_col(255) : IM_COL32(255, 255, 255, over ? 90 : 28), fs * 0.8f, 0, on ? 2.0f : 1.0f);
        const float mid = (a.x + b.x) * 0.5f, ny = a.y + pad + fs * 0.2f;
        const float nw = font->CalcTextSizeA(name_fs, FLT_MAX, 0, names[i]).x;
        dl->AddText(font, name_fs, ImVec2(floorf(mid - nw * 0.5f), ny), IM_COL32(244, 245, 250, 255), names[i]);
        text_centered(dl, small, mid, ny + name_fs + fs * 0.6f, tw - 2 * pad, IM_COL32(195, 201, 219, 255), lines[i]);
        ImVec2 c(b.x - fs * 0.3f - r, a.y + fs * 0.3f + r);
        bool q = st.hov && ImGui::IsMouseHoveringRect(ImVec2(c.x - r * 1.7f, c.y - r * 1.7f), ImVec2(c.x + r * 1.7f, c.y + r * 1.7f));
        help_mark(dl, c, r, q ? sel_col() : IM_COL32(126, 134, 158, 255));
        if (q) tip = tips[i], tip_at = a;
        if (over && st.clicked && !q) pick = i;
    }
    if (st.foc) dl->AddRect(ImVec2(p.x - 3, p.y - 3), ImVec2(p.x + w + 3, p.y + h + 3), sel_col(150), fs, 0, 2.0f);  // (inside the inset)
    // A with the controller (a click that hit no tile) and Right go on, Left goes back
    if (pick < 0 && st.step) {
        bool mouse = st.step == 2 && st.hov && ImGui::IsMouseReleased(0);  // (a click on a "?" or between tiles)
        if (!mouse) pick = *v < 0 ? (st.step == -1 ? n - 1 : 0) : (*v + (st.step == -1 ? n - 1 : 1)) % n;
    }
    if (tip) tooltip(tip, ImVec2(tip_at.x < p.x + w * 0.6f ? tip_at.x : p.x + w * 0.6f, tip_at.y), tip_h, w);
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, fs * 0.5f));
    if (pick < 0 || pick == *v) return false;
    *v = pick;
    return true;
}

// the left pane's end: its child window, and the description the right pane shows
static void left_end(void) {
    card_end();
    ImGui::PopStyleVar();
    if (const char *t = getenv("LARECOMP_OPT_SCROLL")) ImGui::SetScrollY(ImGui::GetScrollMaxY() * (float)atof(t));  // (test)
    ImGui::EndChild();
    // the description: the hovered row (mouse) wins, else the selected one (controller), else the last shown
    if (!g_desc_hover.empty()) g_desc_shown = g_desc_hover, g_name_shown = g_name_hover;
    else if (!g_desc_focus.empty()) g_desc_shown = g_desc_focus, g_name_shown = g_name_focus;
    else if (g_desc_shown.empty()) g_desc_shown = g_desc_first, g_name_shown = g_name_first;
}

// the right pane's child window, after a line between the two
static void right_begin(const char *id, ImGuiWindowFlags flags) {
    ImGui::SameLine(0, 0);
    ImVec2 p = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
    float gap = 24 * g_scale;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + gap * 0.5f, p.y), ImVec2(p.x + gap * 0.5f, p.y + avail.y),
                                        g_title_font ? IM_COL32(255, 255, 255, 22) : sel_col(110), 1.0f);
    ImGui::SetCursorScreenPos(ImVec2(p.x + gap, p.y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * g_scale, 6 * g_scale));
    ImGui::BeginChild(id, ImVec2(0, avail.y), ImGuiChildFlags_AlwaysUseWindowPadding, flags);
    ImGui::PopStyleVar();
}

void opt_desc_text(void) {
    if (g_title_font) {
        ImGui::PushTextWrapPos(0);
        if (!g_desc_shown.empty()) {
            ImGui::PushFont(g_title_font);
            ImGui::TextUnformatted(g_name_shown.c_str(), ImGui::FindRenderedTextEnd(g_name_shown.c_str()));
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0, 4 * g_scale));
        }
        ImGui::TextUnformatted(g_desc_shown.c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    ImGui::SetWindowFontScale(1.3f);  // (the description reads at a glance)
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(g_desc_shown.c_str());
    ImGui::PopTextWrapPos();
    ImGui::SetWindowFontScale(1.0f);
}

void opt_end(void) {
    g_skip = false, g_count_at = NULL;
    if (g_cards) {  // (one column: no right pane)
        card_end();
        ImGui::Dummy(ImVec2(0, 8 * g_scale));
        left_end();
        g_cards = false;
        if (!g_foot.empty()) {  // (inset: the F1 window's resize corner is there)
            const float fs = foot_size(), w = ImGui::GetContentRegionAvail().x;
            const float tw = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0.0f, g_foot.c_str()).x;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), fs, ImVec2(floorf(p.x + w - tw - 14 * g_scale), floorf(p.y)),
                                                IM_COL32(150, 160, 182, 220), g_foot.c_str());
            ImGui::Dummy(ImVec2(w, fs));
            g_foot.clear();
        }
        ImGui::PopID();
        return;
    }
    left_end();
    right_begin("##desc", ImGuiWindowFlags_NoNav);
    opt_desc_text();
    ImGui::EndChild();
    ImGui::PopID();
}

void opt_split(void) {
    left_end();
    right_begin("##right", ImGuiWindowFlags_None);
    g_pane = 1;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 4 * g_scale));  // (as the left)
    g_indent = 0;
}

void opt_split_end(void) {
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopID();
}
