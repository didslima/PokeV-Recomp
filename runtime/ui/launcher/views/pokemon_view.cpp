#include "pokemon_view.h"

#include "../../cjk_font.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../../osk.h"
#include "../components/toast_overlay.h"
#include "../components/game_switcher.h"
#include "../components/inputs.h"
#include "../components/primitives.h"
#include "../components/dialogs.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

namespace {

const char *pk_stat_tr(int k) {
    return UI_TR(pk::STAT_NAMES[k], pk::STAT_NAMES[k]);
}

const char *pk_shown_name(const pk::Mon &m, const std::string &nick) {
    if (m.egg) return UI_TR("Egg", "Ovo");
    return cjk_can_draw(nick) ? nick.c_str() : m.name.c_str();
}

std::string pk_box_label(const pk::Save &save, int b) {
    if (b < 0 || b >= static_cast<int>(save.box_names.size())) return std::string(UI_TR("Box ", "Box ")) + std::to_string(b + 1);
    const std::string &n = save.box_names[static_cast<size_t>(b)];
    return cjk_can_draw(n) ? n : (std::string(UI_TR("Box ", "Box ")) + std::to_string(b + 1));
}

ImU32 pk_type_color(int type_id) {
    static const uint32_t kColors[18] = {
        0xB8B8A0, 0xE0605A, 0xA9B8F5, 0xC07AD0, 0xDDB868, 0xC8B070,
        0xB4C840, 0xA090D0, 0xA8B4C8, 0xF59050, 0x6CA8F5, 0x7CCB66,
        0xF7D548, 0xF880A8, 0x8EDCE0, 0x8C78F8, 0xA89080, 0xF4A0D0,
    };
    const uint32_t c = (type_id >= 0 && type_id < 18) ? kColors[type_id] : 0xFFFFFF;
    return IM_COL32(c >> 16, (c >> 8) & 255, c & 255, 255);
}

void draw_sparkle(ImDrawList *dl, ImVec2 c, float radius, ImU32 col) {
    ImVec2 pts[8];
    for (int k = 0; k < 8; k++) {
        const float a = -1.5707963f + k * 0.7853982f;
        const float r = (k & 1) ? radius * 0.28f : radius;
        pts[k] = ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r);
    }
    dl->AddConcavePolyFilled(pts, 8, col);
}

void draw_category_icon(ImDrawList *dl, ImVec2 p, float h, int category) {
    if (category < 0 || category > 2) return;
    static const ImU32 kBack[3] = {
        IM_COL32(128, 134, 146, 255),
        IM_COL32(205, 62, 36, 255),
        IM_COL32(58, 92, 190, 255),
    };
    const ImVec2 c(p.x + h * 0.85f, p.y + h * 0.5f);
    dl->AddRectFilled(p, ImVec2(p.x + h * 1.7f, p.y + h), kBack[category], h * 0.28f);
    if (category == 1) {
        ImVec2 pts[16];
        for (int k = 0; k < 16; k++) {
            const float a = k * 0.39269908f;
            const float r = h * ((k & 1) ? 0.19f : 0.43f);
            pts[k] = ImVec2(c.x + std::cos(a) * r * 1.25f, c.y + std::sin(a) * r);
        }
        dl->AddConcavePolyFilled(pts, 16, IM_COL32(255, 214, 92, 255));
    } else if (category == 2) {
        dl->AddCircleFilled(c, h * 0.13f, IM_COL32(255, 255, 255, 255), 16);
        dl->AddCircle(c, h * 0.27f, IM_COL32(225, 234, 255, 255), 24, h * 0.09f);
        dl->AddEllipse(c, ImVec2(h * 0.56f, h * 0.41f), IM_COL32(190, 208, 255, 255), 0.0f, 28, h * 0.08f);
    } else {
        dl->AddCircle(c, h * 0.34f, IM_COL32(255, 255, 255, 255), 24, h * 0.09f);
        dl->PathArcTo(c, h * 0.34f, 2.3561945f, 5.4977871f, 16);
        dl->PathFillConvex(IM_COL32(255, 255, 255, 255));
    }
}

void draw_mon_icon(ImDrawList *dl, const PokemonViewCallbacks &cb, const pk::Mon &m, bool shiny,
                   ImVec2 pos, float size, int &icon_budget) {
    uint64_t tex = 0;
    if (cb.lookup_icon) {
        tex = cb.lookup_icon(m.species, m.form, shiny, m.egg, icon_budget);
    }
    if (tex != 0) {
        dl->AddImage(static_cast<ImTextureID>(tex), pos, ImVec2(pos.x + size, pos.y + size));
        return;
    }
    const ImVec2 c(pos.x + size * 0.5f, pos.y + size * 0.5f);
    const float r = size * 0.28f;
    dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 24), 24);
    dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), IM_COL32(255, 255, 255, 56), 1.5f);
    dl->AddCircle(c, r * 0.3f, IM_COL32(255, 255, 255, 56), 14, 1.5f);
}

// OSK-safe persistent text input wrapper (controller OSK writes asynchronously frames later).
bool pk_text_field(const char *id, float width, char *buf, size_t cap, bool digits, bool enabled,
                   const char *title, const char *hint = nullptr) {
    const auto &t = ui_design::tokens();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_design::sc(9.0f), ui_design::sc(5.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_design::sc(ui_design::RAD_SM));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, enabled ? t.bg_sidebar : t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, enabled ? t.surface_2 : t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, enabled ? t.surface_active : t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
    ImGui::SetNextItemWidth(width);
    ImGui::BeginDisabled(!enabled);

    struct Kept {
        char now[64]{};
        char left[64]{};
    };
    static std::map<ImGuiID, Kept> kept;
    Kept &k = kept[ImGui::GetID(id)];
    if (cap > sizeof k.now) cap = sizeof k.now;
    if (std::strcmp(k.now, k.left) == 0) std::snprintf(k.now, cap, "%s", buf);
    const ImGuiInputTextFlags flags =
        digits ? (ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll) : 0;
    const bool r = ui_input_text(id, k.now, cap, flags, hint, title);
    const bool active = ImGui::IsItemActive();
    const bool focused = ImGui::IsItemFocused();
    if (enabled && (active || focused)) {
        ui::draw_focus_ring(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                            ui_design::sc(ui_design::RAD_SM));
    }
    std::snprintf(k.left, sizeof k.left, "%s", k.now);
    std::snprintf(buf, cap, "%s", k.now);

    ImGui::EndDisabled();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(3);
    return r;
}

bool pk_number_field(const char *id, float width, int *val, int lo, int hi, bool enabled, const char *title) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d", *val);
    if (!pk_text_field(id, width, buf, sizeof buf, true, enabled, title) || !std::isdigit(static_cast<unsigned char>(buf[0]))) {
        return false;
    }
    const long n = std::strtol(buf, nullptr, 10);
    const int clamped = static_cast<int>(std::clamp<long>(n, lo, hi));
    if (clamped != n) {
        if (ImGuiInputTextState *st = ImGui::GetInputTextState(ImGui::GetID(id))) {
            st->ReloadUserBufAndMoveToEnd();
        }
    }
    if (clamped == *val) return false;
    *val = clamped;
    return true;
}

// Searchable dropdown picker with ImGuiListClipper + move type/category/PP columns + OSK reopen handling.
bool pk_dropdown(const char *id, const char *label, float width, int *val,
                 const std::vector<pk::Named> &opts, const pk::Catalog &cat, const char *none_label,
                 bool enabled, const ui_design::FontSet &fonts, const pk::Named *shown = nullptr,
                 bool highlight_bad = false, float height = ui_design::sc(28.0f)) {
    const auto &t = ui_design::tokens();
    ImGui::PushID(id);
    if (label && label[0]) {
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s", label);
        if (fonts.caption) ImGui::PopFont();
    }

    static char find_buf[48] = "";
    const float h = height;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ui_invisible_button("##f", ImVec2(width, h), ImGuiButtonFlags_EnableNav);
    const bool hov = enabled && ImGui::IsItemHovered();
    const bool foc = enabled && ImGui::IsItemFocused();
    ImGui::EndDisabled();
    if (clicked) {
        find_buf[0] = '\0';
        ImGui::OpenPopup("##list");
    }

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + width, pos.y + h);
    const ImVec4 fill = !enabled ? t.surface_1 : hov ? t.surface_hover : t.bg_sidebar;
    dl->AddRectFilled(pos, b, ui_design::to_u32(fill), ui_design::sc(ui_design::RAD_SM));
    const ImVec4 bcol = !enabled ? t.border_subtle
                      : highlight_bad ? t.status_danger
                      : hov ? t.border_strong
                      : t.border_subtle;
    dl->AddRect(pos, b, ui_design::to_u32(bcol), ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
    if (foc) ui::draw_focus_ring(dl, pos, b, ui_design::sc(ui_design::RAD_SM));

    const char *cur = shown ? shown->name.c_str() : pk::name_of(opts, *val);
    std::string fallback = "#" + std::to_string(*val);
    if (!cur) cur = (none_label && *val == 0) ? none_label : fallback.c_str();

    float right_pad = ui_design::sc(24.0f);
    // (the type, then the category: every type as wide as the widest, so the four moves line up)
    if (shown && shown->category >= 0) {
        draw_category_icon(dl, ImVec2(b.x - right_pad - ui_design::sc(24.0f), pos.y + (h - ui_design::sc(14.0f)) * 0.5f), ui_design::sc(14.0f), shown->category);
        right_pad += ui_design::sc(30.0f);
    }
    const char *move_type_nm = (shown && shown->type >= 0) ? pk::name_of(cat.types, shown->type) : nullptr;
    if (move_type_nm && width >= ui_design::sc(210.0f)) {
        ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
        const ImVec2 msz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, move_type_nm);
        float max_w = msz.x;
        for (const auto &tp : cat.types) max_w = std::max(max_w, cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, tp.name.c_str()).x);
        const float pw = max_w + ui_design::sc(12.0f);
        const float ph = ui_design::sc(18.0f);
        const float px0 = b.x - right_pad - pw;
        const float py0 = pos.y + (h - ph) * 0.5f;
        dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), pk_type_color(shown->type), ph * 0.5f);
        dl->AddText(cf, cfsz, ImVec2(px0 + (pw - msz.x) * 0.5f, py0 + (ph - msz.y) * 0.5f), IM_COL32(14, 17, 24, 255), move_type_nm);
        right_pad += pw + ui_design::sc(6.0f);
    }
    ImFont *f = fonts.body ? fonts.body : ImGui::GetFont();
    const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
    ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cur);
    dl->PushClipRect(ImVec2(pos.x + ui_design::sc(9.0f), pos.y), ImVec2(std::max(pos.x + ui_design::sc(28.0f), b.x - right_pad), b.y), true);
    const ImVec4 txt_col = !enabled ? t.text_muted : highlight_bad ? t.status_danger : t.text_primary;
    dl->AddText(f, fsz, ImVec2(pos.x + ui_design::sc(9.0f), pos.y + (h - tsz.y) * 0.5f), ui_design::to_u32(txt_col), cur);
    dl->PopClipRect();
    if (enabled) {
        ui_design::draw_icon(dl, ui_design::Icon::ChevDown, ImVec2(b.x - ui_design::sc(12.0f), pos.y + h * 0.5f), ui_design::sc(11.0f),
                             ui_design::to_u32(hov ? t.text_secondary : t.text_muted));
    }

    // Reopen list if gamepad OSK closed the popup while searching
    static ImGuiID listed = 0, again = 0;
    static int listed_at = 0;
    const ImGuiID me = ImGui::GetID("##list");
    if (again == me && !osk_is_open()) {
        again = 0;
        ImGui::OpenPopup("##list");
    }
    if (listed == me && listed_at == ImGui::GetFrameCount() - 1 && osk_is_open()) {
        again = me;
    }

    bool changed = false;
    const bool show_search = opts.size() >= 15;
    const bool is_move_list = !opts.empty() && opts[0].type >= 0;
    const float lw = std::max(width, is_move_list ? ui_design::sc(340.0f) : ui_design::sc(210.0f));
    const float lh = std::min(ui_design::sc(300.0f), ui_design::sc(18.0f) + (show_search ? ui_design::sc(38.0f) : 0.0f) +
                                          ui_design::sc(25.0f) * static_cast<float>(opts.size() + (none_label ? 1 : 0)));  // (headings: only in lists longer than that)
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float px = std::min(pos.x, std::max(ui_design::sc(8.0f), ds.x - lw - ui_design::sc(8.0f)));
    const float py = (b.y + ui_design::sc(4.0f) + lh > ds.y - ui_design::sc(40.0f)) ? std::max(ui_design::sc(8.0f), pos.y - ui_design::sc(4.0f) - lh) : (b.y + ui_design::sc(4.0f));

    ImGui::SetNextWindowPos(ImVec2(px, py));
    ImGui::SetNextWindowSize(ImVec2(lw, lh));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, t.surface_modal);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_strong);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(8.0f), ui_design::sc(8.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_design::sc(8.0f), ui_design::sc(4.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ui_design::sc(6.0f), ui_design::sc(3.0f)));
    if (ImGui::BeginPopup("##list")) {
        listed = me;
        listed_at = ImGui::GetFrameCount();
        std::string needle;
        bool pick_first = false;
        if (show_search) {
            if (ImGui::IsWindowAppearing() && !GImGui->NavCursorVisible) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1.0f);
            pick_first = ui_input_text("##find", find_buf, sizeof find_buf, ImGuiInputTextFlags_EnterReturnsTrue,
                                       UI_TR("Search...", "Buscar..."), UI_TR("Search", "Buscar"));  // (Enter: the first one found)
            needle = pk::fold(find_buf);
        }
        ImGui::BeginChild("##rows", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_NavFlattened);
        static std::string last_needle;
        if (needle != last_needle && !needle.empty()) ImGui::SetScrollY(0.0f);
        last_needle = needle;

        std::vector<int> rows;  // (an option; -1: none_label; HEADING + i: option i's heading)
        constexpr int HEADING = 1 << 20;
        if (none_label && needle.empty()) rows.push_back(-1);
        const std::string *group = nullptr;
        for (size_t i = 0; i < opts.size(); i++) {
            if (!needle.empty() && pk::fold(opts[i].name).find(needle) == std::string::npos) continue;
            if (!opts[i].group.empty() && (!group || *group != opts[i].group)) rows.push_back(HEADING + static_cast<int>(i));
            group = &opts[i].group;
            rows.push_back(static_cast<int>(i));
        }
        const auto row_id = [&](int r) { return r < 0 ? 0 : opts[static_cast<size_t>(r)].id; };
        int sel_row = -1;
        for (size_t k = 0; k < rows.size() && sel_row < 0; k++) {
            if (rows[k] < HEADING && row_id(rows[k]) == *val) sel_row = static_cast<int>(k);
        }
        if (pick_first && !needle.empty()) {
            for (int r : rows) {
                if (r >= HEADING) continue;
                changed = (row_id(r) != *val);
                *val = row_id(r);
                ImGui::CloseCurrentPopup();
                break;
            }
        }

        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(rows.size()));
        if (ImGui::IsWindowAppearing() && sel_row >= 0) clip.IncludeItemByIndex(sel_row);
        while (clip.Step()) {
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; k++) {
                const int ridx = rows[static_cast<size_t>(k)];
                if (ridx >= HEADING) {
                    ImGui::TextColored(t.text_muted, "%s", opts[static_cast<size_t>(ridx - HEADING)].group.c_str());
                    continue;
                }
                const int v = row_id(ridx);
                const bool bad = ridx >= 0 && opts[static_cast<size_t>(ridx)].bad;
                ImGui::PushID(k);
                if (bad) ImGui::PushStyleColor(ImGuiCol_Text, t.status_danger);
                else if (k == sel_row) ImGui::PushStyleColor(ImGuiCol_Text, t.focus_ring);
                const char *rtxt = (ridx < 0) ? none_label : opts[static_cast<size_t>(ridx)].name.c_str();
                const float under = (ridx >= 0 && !opts[static_cast<size_t>(ridx)].group.empty()) ? ui_design::sc(10.0f) : 0.0f;  // (its heading)
                if (under > 0.0f) ImGui::Indent(under);
                const bool picked = ImGui::Selectable(rtxt, k == sel_row);
                if (under > 0.0f) ImGui::Unindent(under);
                if (picked) {
                    changed = (v != *val);
                    *val = v;
                    ImGui::CloseCurrentPopup();
                }
                if (bad || k == sel_row) ImGui::PopStyleColor();

                if (ridx >= 0 && opts[static_cast<size_t>(ridx)].type >= 0) {
                    const pk::Named &mv = opts[static_cast<size_t>(ridx)];
                    const char *ty = pk::name_of(cat.types, mv.type);
                    std::string pp = std::to_string(mv.pp) + " PP";
                    float max_ty_w = ImGui::CalcTextSize("Fighting").x;
                    for (const auto &tp : cat.types) {
                        max_ty_w = std::max(max_ty_w, ImGui::CalcTextSize(tp.name.c_str()).x);
                    }
                    ImVec2 ra = ImGui::GetItemRectMin(), rb = ImGui::GetItemRectMax();
                    const float cat_x = rb.x - ImGui::CalcTextSize("88 PP").x - ui_design::sc(38.0f);
                    const float ty_x = cat_x - ui_design::sc(8.0f) - max_ty_w;
                    const float ty_y = (ra.y + rb.y - ImGui::GetTextLineHeight()) * 0.5f;
                    ImDrawList *wl = ImGui::GetWindowDrawList();
                    if (bad) {  // (not by its colour alone)
                        const float wx = ra.x + ImGui::CalcTextSize(mv.name.c_str()).x + ui_design::sc(16.0f);
                        if (wx + ui_design::sc(8.0f) < ty_x) {
                            ui_design::draw_icon(wl, ui_design::Icon::Warning, ImVec2(wx, (ra.y + rb.y) * 0.5f), ui_design::sc(12.0f),
                                                 ui_design::to_u32(t.status_danger));
                        }
                    }
                    wl->AddText(ImVec2(rb.x - ImGui::CalcTextSize(pp.c_str()).x - ui_design::sc(4.0f), ty_y),
                                ui_design::to_u32(t.text_muted), pp.c_str());
                    if (ty) wl->AddText(ImVec2(ty_x, ty_y), pk_type_color(mv.type), ty);
                    draw_category_icon(wl, ImVec2(cat_x, (ra.y + rb.y) * 0.5f - ui_design::sc(7.0f)), ui_design::sc(14.0f), mv.category);
                }
                if (k == sel_row && ImGui::IsWindowAppearing()) {
                    ImGui::SetScrollHereY();
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
        }
        if (rows.empty()) ImGui::TextDisabled("%s", UI_TR("Nothing found", "Nada encontrado"));
        ImGui::EndChild();
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) && !ui_text_busy()) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::PopID();
    return changed;
}

bool filter_chip(const char *id, const char *label, int count, bool active, ImVec4 accent_col) {
    const auto &t = ui_design::tokens();
    std::string text = (count >= 0) ? (std::string(label) + " " + std::to_string(count)) : std::string(label);
    const ImVec2 tsz = ImGui::CalcTextSize(text.c_str());
    const float w = tsz.x + ui_design::sc(20.0f);
    const float h = ui_design::sc(25.0f);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool clicked = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const bool hov = ImGui::IsItemHovered();
    const bool foc = ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
    const ImVec4 fill = active ? ui_design::with_alpha(accent_col, 0.20f)
                               : (hov ? t.surface_hover : ui_design::with_alpha(accent_col, 0.08f));
    dl->AddRectFilled(pos, b, ui_design::to_u32(fill), h * 0.5f);
    const ImVec4 bcol = active ? accent_col
                      : hov    ? ui_design::with_alpha(accent_col, 0.65f)
                               : ui_design::with_alpha(accent_col, 0.34f);
    dl->AddRect(pos, b, ui_design::to_u32(bcol), h * 0.5f, 0, active ? 1.4f : 1.0f);
    if (foc) ui::draw_focus_ring(dl, pos, b, h * 0.5f);
    dl->AddText(ImVec2(pos.x + ui_design::sc(10.0f), pos.y + (h - tsz.y) * 0.5f),
                ui_design::to_u32(active || count >= 0 ? accent_col : hov ? t.text_primary : t.text_secondary),
                text.c_str());
    return clicked;
}

// Native Smogon-inspired EV slider (0..63 units, each unit = 4 EVs, max 127 units = 508 EVs).
// Preserves keyboard/gamepad nav (ImGui::SliderBehavior), shows exact EV fill, and caps to remaining legal budget.
bool pk_ev_slider(const char *id, float width, float height, int *step, int max_step,
                  int exact_ev, bool enabled, ImVec4 accent_col) {
    const auto &t = ui_design::tokens();
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    ImGuiContext &g = *GImGui;
    const ImGuiID item_id = window->GetID(id);
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + width, pos.y + height));

    ImGui::ItemSize(bb);
    if (!ImGui::ItemAdd(bb, item_id, &bb)) return false;

    const bool hovered = enabled && ImGui::ItemHoverable(bb, item_id, g.LastItemData.ItemFlags);
    const bool focused = enabled && ImGui::IsItemFocused();
    if (enabled) {
        const bool clicked = hovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, item_id);
        const bool make_active = (clicked || g.NavActivateId == item_id);
        if (make_active && clicked) ImGui::SetKeyOwner(ImGuiKey_MouseLeft, item_id);
        if (make_active) {
            ImGui::SetActiveID(item_id, window);
            ImGui::SetFocusID(item_id, window);
            ImGui::FocusWindow(window);
            g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
        }
    }

    int cur_step = *step;
    const int min_s = 0;
    const int max_s = pk::EV_SLIDER_MAX;
    ImRect grab_bb;
    bool changed = false;
    if (enabled) {
        if (ImGui::SliderBehavior(bb, item_id, ImGuiDataType_S32, &cur_step, &min_s, &max_s, "%d",
                                  ImGuiSliderFlags_NoInput, &grab_bb)) {
            const int clamped = std::clamp(cur_step, 0, max_step);
            if (clamped != *step) {
                *step = clamped;
                changed = true;
                ImGui::MarkItemEdited(item_id);
            }
        }
    }

    const bool active = enabled && (g.ActiveId == item_id);
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList *dl = window->DrawList;
    const float track_h = ui_design::sc(6.0f);
    const float track_y = pos.y + (height - track_h) * 0.5f;
    const float pad_x = ui_design::sc(6.0f);
    const float inner_x0 = pos.x + pad_x;
    const float inner_w = std::max(ui_design::sc(8.0f), width - pad_x * 2.0f);
    const float inner_x1 = inner_x0 + inner_w;

    // Dark recessed track background (full 0..252 visual scale)
    dl->AddRectFilled(ImVec2(inner_x0, track_y), ImVec2(inner_x1, track_y + track_h),
                      ui_design::to_u32(t.bg_sidebar), track_h * 0.5f);
    dl->AddRect(ImVec2(inner_x0, track_y), ImVec2(inner_x1, track_y + track_h),
                ui_design::to_u32(t.border_subtle), track_h * 0.5f, 0, 1.0f);

    // Subtle reachable-budget indicator when budget limits this stat below 252
    if (enabled && max_step < pk::EV_SLIDER_MAX && max_step > 0) {
        const float cap_frac = static_cast<float>(max_step) / static_cast<float>(pk::EV_SLIDER_MAX);
        const float cap_x = inner_x0 + inner_w * cap_frac;
        dl->AddRectFilled(ImVec2(inner_x0, track_y + 1.0f), ImVec2(cap_x, track_y + track_h - 1.0f),
                          ui_design::to_u32(ui_design::with_alpha(accent_col, 0.14f)), track_h * 0.5f);
    }

    // Filled EV bar (reflects exact EV fraction on the 0..252 scale)
    const float fill_frac = std::clamp(static_cast<float>(exact_ev) / 252.0f, 0.0f, 1.0f);
    const float thumb_x = inner_x0 + inner_w * fill_frac;
    if (fill_frac > 0.0f) {
        const ImVec4 bar_col = !enabled ? ui_design::with_alpha(t.text_muted, 0.45f)
                             : (active || hovered) ? ui_design::with_alpha(accent_col, 1.0f)
                                                   : ui_design::with_alpha(accent_col, 0.88f);
        dl->AddRectFilled(ImVec2(inner_x0, track_y), ImVec2(std::max(inner_x0 + track_h, thumb_x), track_y + track_h),
                          ui_design::to_u32(bar_col), track_h * 0.5f);
    }

    // Draggable thumb
    const float r = active ? ui_design::scf(6.5f) : hovered ? ui_design::sc(6.0f) : ui_design::scf(5.2f);
    const ImVec2 tc(thumb_x, pos.y + height * 0.5f);
    if (enabled && (active || hovered)) {
        dl->AddCircleFilled(tc, r + ui_design::sc(3.0f), ui_design::to_u32(ui_design::with_alpha(accent_col, 0.22f)), 16);
    }
    const ImVec4 thumb_fill = !enabled ? t.surface_2 : (exact_ev > 0 || active || hovered) ? t.text_primary : t.text_secondary;
    dl->AddCircleFilled(tc, r, ui_design::to_u32(thumb_fill), 16);
    dl->AddCircle(tc, r, ui_design::to_u32(enabled ? accent_col : t.border_subtle), 16, 1.5f);

    if (focused) {
        ui::draw_focus_ring(dl, ImVec2(pos.x + 1.0f, pos.y + 1.0f), ImVec2(pos.x + width - 1.0f, pos.y + height - 1.0f),
                            ui_design::sc(ui_design::RAD_SM));
    }
    return changed;
}

void draw_mon_cell(PokemonWorkflow &wf, const PokemonViewCallbacks &cb, int box, int slot,
                   ImVec2 pos, float w, float h, int &icon_budget) {
    const auto &st = wf.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.slot == GameSlot::Scarlet);
    const ImVec4 slot_accent = ui_design::game_accent(is_scarlet);
    const pk::Mon *m = st.save.at(box, slot);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    if (!m) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.bg_sidebar), ui_design::sc(ui_design::RAD_SM));
        dl->AddRect(pos, b, ui_design::to_u32(ui_design::with_alpha(t.border_subtle, t.border_subtle.w * 0.55f)), ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
        // The party's first free place takes a Pokémon file or a wonder card (the "Add Pokémon" button fills boxes)
        const auto in_party = [](const pk::Mon &o) { return o.box < 0; };
        if (box < 0 && cb.pick_cards && slot == std::count_if(st.save.mons.begin(), st.save.mons.end(), in_party)) {
            const bool can = !st.busy && st.edits.empty() && !st.selecting;
            ImGui::SetCursorScreenPos(pos);
            if (ui_invisible_button("##pk_party_add", ImVec2(w, h), ImGuiButtonFlags_EnableNav) && can) cb.pick_cards(true);
            const bool over = can && ImGui::IsItemHovered();
            if (ImGui::IsItemFocused()) ui::draw_focus_ring(dl, pos, b, ui_design::sc(ui_design::RAD_SM));
            const ImVec2 c(pos.x + w * 0.5f, pos.y + h * 0.5f);
            const float r = ui_design::sc(7.0f);
            const ImU32 col = ui_design::to_u32(over ? t.text_primary : t.text_muted);
            dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, ui_design::sc(1.6f));
            dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), col, ui_design::sc(1.6f));
            if (over) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s", UI_TR("Add a Pokémon to the party", "Adicionar um Pokémon ao time"));
            }
        }
        return;
    }

    const PkSlot at(box, slot);
    auto e = st.edits.find(at);
    auto pv = st.preview.find(at);
    // (While selecting, the highlight is the marks', not the Pokémon open in the editor.)
    const bool marked = st.selecting && box == st.box && st.marked.count(slot);
    const bool selected = st.selecting ? marked : st.has_sel && st.sel == at;
    const bool shiny = (e != st.edits.end()) ? e->second.shiny : m->v.shiny;
    const pk::Mon &shown = (pv != st.preview.end()) ? pv->second : *m;

    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(box * 100 + slot);
    if (ui_invisible_button("##mon", ImVec2(w, h), ImGuiButtonFlags_EnableNav)) {
        // While selecting (the button, or Ctrl+click) a box slot is marked instead of opened; the party isn't.
        if (box >= 0 && box == st.box && (st.selecting || ImGui::GetIO().KeyCtrl)) {
            // (A Ctrl+click that starts it takes the Pokémon already open along, as file managers do.)
            if (!st.selecting && st.has_sel && st.sel.first == box && st.sel.second != slot) wf.toggle_mark(st.sel.second);
            wf.toggle_mark(slot);
        } else if (!st.selecting) {
            wf.select_mon(at);
        }
    }
    const bool hov = ImGui::IsItemHovered();
    const bool foc = ImGui::IsItemFocused();
    bool menu_open = false;
    if (ImGui::BeginPopupContextItem("##mon_menu")) {  // (right click)
        menu_open = true;
        if (ImGui::MenuItem(UI_TR("Remove", "Remover"), nullptr, false, !st.busy && !m->locked && st.edits.empty())) {
            if (marked) {  // (all that are marked, as the trash can)
                wf.ask_remove_marked();
            } else {
                if (!st.selecting) wf.select_mon(at);
                wf.ask_remove(at);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();

    if (selected) {
        ui::draw_subtle_glow(dl, pos, b, slot_accent, ui_design::sc(ui_design::RAD_SM), 0.85f);
    }
    const ImVec4 bg = selected ? ui_design::with_alpha(slot_accent, 0.18f)
                               : (hov ? t.surface_hover : t.surface_2);
    dl->AddRectFilled(pos, b, ui_design::to_u32(bg), ui_design::sc(ui_design::RAD_SM));
    const ImVec4 border = selected ? slot_accent : (hov ? t.border_strong : t.border_subtle);
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::sc(ui_design::RAD_SM), 0, selected ? 1.6f : 1.0f);
    if (foc) ui::draw_focus_ring(dl, pos, b, ui_design::sc(ui_design::RAD_SM));

    const float isz = std::min(w - ui_design::sc(4.0f), h + ui_design::sc(10.0f));
    dl->PushClipRect(pos, b, true);
    draw_mon_icon(dl, cb, *m, shiny, ImVec2(pos.x + (w - isz) * 0.5f, pos.y + h - isz - 1.0f), isz, icon_budget);
    dl->PopClipRect();

    if (shiny && !m->egg) draw_sparkle(dl, ImVec2(b.x - ui_design::sc(10.0f), pos.y + ui_design::sc(10.0f)), ui_design::scf(5.5f), ui_design::to_u32(t.status_warning));
    if (!shown.legal && !m->egg) dl->AddCircleFilled(ImVec2(pos.x + ui_design::sc(9.0f), pos.y + ui_design::sc(9.0f)), ui_design::scf(3.8f), ui_design::to_u32(shown.unknown_origin ? t.status_warning : t.status_danger));
    const int held = (e != st.edits.end()) ? e->second.item : m->v.item;
    if (held && !m->egg && cb.lookup_item_icon) {  // (the item it holds: the bag's icon, once made)
        if (const uint64_t tex = cb.lookup_item_icon(held, icon_budget)) {
            const float is = std::floor(std::min(ui_design::sc(22.0f), h * 0.42f));
            const ImVec2 ia(pos.x + ui_design::sc(3.0f), b.y - is - ui_design::sc(3.0f)), ib(ia.x + is, ia.y + is);
            dl->AddRectFilled(ia, ib, ui_design::to_u32(ui_design::with_alpha(t.bg_canvas, 0.72f)), ui_design::sc(5.0f));
            dl->AddImage(static_cast<ImTextureID>(tex), ia, ib);
        }
    }
    // Distinct cool info blue for unsaved edits so Scarlet's crimson accent never looks like the red illegal dot.
    if (e != st.edits.end()) dl->AddCircleFilled(ImVec2(b.x - ui_design::sc(9.0f), b.y - ui_design::sc(9.0f)), ui_design::scf(3.8f), ui_design::to_u32(t.status_info));
    if (marked) {  // (a tick in the corner: the unsaved edits' dot is never there then, selecting needs none)
        const ImVec2 c(b.x - ui_design::sc(10.0f), b.y - ui_design::sc(10.0f));
        dl->AddCircleFilled(c, ui_design::sc(7.0f), ui_design::to_u32(slot_accent), 16);
        const ImVec2 tick[3] = {ImVec2(c.x - ui_design::sc(3.5f), c.y), ImVec2(c.x - ui_design::sc(1.0f), c.y + ui_design::sc(2.5f)),
                                ImVec2(c.x + ui_design::sc(3.5f), c.y - ui_design::sc(2.5f))};
        dl->AddPolyline(tick, 3, ui_design::to_u32(t.bg_canvas), 0, ui_design::sc(1.8f));
    }

    if (hov && !menu_open) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s · %s %d · %s",
                          pk_shown_name(*m, (e != st.edits.end()) ? e->second.nickname : m->v.nickname),
                          UI_TR("Lv.", "Nv."),
                          (e != st.edits.end()) ? e->second.level : m->v.level,
                          box < 0 ? UI_TR("Party", "Time") : pk_box_label(st.save, box).c_str());
    }
}

// The line under the boxes: what the last save did, or that a backup comes first.
std::string pk_status_note(const PokemonEditorState &st) {
    if (st.status_msg.empty()) {
        return UI_TR("A backup is made before every save · legality by PKHeX.Core",
                     "Um backup é feito antes de cada gravação · legalidade pelo PKHeX.Core");
    }
    return ui::localize_toast_text(st.status_msg);
}

void render_editor_pane(PokemonWorkflow &wf, const ui_design::FontSet &fonts,
                        const PokemonViewCallbacks &cb, float pane_w, float pane_h, int &icon_budget) {
    const auto &st = wf.state();
    const auto &t = ui_design::tokens();

    if (ui::card_begin("##pk_editor_card", ImVec2(pane_w, pane_h), std::nullopt,
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const pk::Mon *base = st.has_sel ? st.save.at(st.sel.first, st.sel.second) : nullptr;
        if (!st.loaded) {
            const char *retry_lbl = (!st.error.empty() && st.error_kind != PokemonLoadErrorKind::NoSave)
                                        ? UI_TR("Retry", "Tentar novamente")
                                        : nullptr;
            if (ui::empty_state("##pk_ed_wait", ui_design::Icon::Pokemon,
                                st.error.empty() ? UI_TR("Reading the save...", "Lendo o save...")
                                                 : pokemon_error_heading(st.error_kind),
                                st.error.empty() ? UI_TR("Loading party, boxes, and PKHeX legality catalog...",
                                                         "Carregando time, boxes e catálogo de legalidade PKHeX...")
                                                 : pokemon_error_body(st.error_kind, st.error),
                                retry_lbl)) {
                wf.retry_load();
                wf.poll();
            }
            ui::card_end();
            return;
        }
        if (!base) {
            ui::empty_state("##pk_ed_none", ui_design::Icon::Pokemon,
                            UI_TR("Pick a Pokémon to edit it.", "Escolha um Pokémon para editar."),
                            UI_TR("Select any Pokémon from your Party or PC Boxes on the left.",
                                  "Selecione qualquer Pokémon do seu Time ou dos Boxes à esquerda."));
            ui::card_end();
            return;
        }

        auto pv = st.preview.find(st.sel);
        const pk::Mon &now = (pv != st.preview.end()) ? pv->second : *base;
        auto it = st.edits.find(st.sel);
        pk::Values v = (it != st.edits.end()) ? it->second : base->v;
        const pk::Values before = v;
        const bool saving = (st.busy && st.active_job == PokemonJobKind::Apply);
        const bool en = !base->egg && !base->locked && !saving;
        const bool waiting = (st.checked_rev != st.rev);

        // Include active game slot in ID so Violet/Scarlet slots never collide in pk_text_field's cache.
        ImGui::PushID(slot_index(st.slot) * 10000 + st.sel.first * 100 + st.sel.second);

        // ---- Header (portrait tile + name + types + legality badge)
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 hpos = ImGui::GetCursorScreenPos();
        const float cw = ImGui::GetContentRegionAvail().x;
        const bool is_scarlet = (st.slot == GameSlot::Scarlet);
        const ImVec4 slot_accent = ui_design::game_accent(is_scarlet);
        const bool compact_v = (pane_h < ui_design::sc(840.0f));
        const float port_sz = compact_v ? ui_design::sc(56.0f) : ui_design::sc(66.0f);
        const ImVec2 port_a(hpos.x, hpos.y);
        const ImVec2 port_b(hpos.x + port_sz, hpos.y + port_sz);
        dl->AddRectFilled(port_a, port_b, ui_design::to_u32(t.bg_sidebar), ui_design::sc(ui_design::RAD_MD));
        dl->AddRect(port_a, port_b,
                    ui_design::to_u32(v.shiny ? ui_design::with_alpha(t.status_warning, 0.55f) : t.border_subtle),
                    ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
        draw_mon_icon(dl, cb, *base, v.shiny, ImVec2(hpos.x + ui_design::sc(2.0f), hpos.y + ui_design::sc(2.0f)), port_sz - ui_design::sc(4.0f), icon_budget);
        if (v.shiny && !base->egg) {
            draw_sparkle(dl, ImVec2(port_b.x - ui_design::sc(9.0f), port_a.y + ui_design::sc(9.0f)), ui_design::sc(5.0f), ui_design::to_u32(t.status_warning));
        }

        // Reserve space for the right-aligned legality badge so title/type pills never collide at 960px.
        float badge_reserved = 0.0f;
        const char *leg_lbl = nullptr;
        ui::SemanticTone leg_tone = ui::SemanticTone::Neutral;
        if (!base->egg) {
            leg_lbl = waiting   ? UI_TR("Checking...", "Verificando...")
                    : now.legal ? UI_TR("Legal", "Legal")
                    : now.unknown_origin ? UI_TR("Unknown origin", "Origem desconhecida")
                                : UI_TR("Not legal", "Ilegal");
            leg_tone = waiting   ? ui::SemanticTone::Neutral
                     : now.legal ? ui::SemanticTone::Success
                     : now.unknown_origin ? ui::SemanticTone::Warning
                                 : ui::SemanticTone::Danger;
            badge_reserved = ImGui::CalcTextSize(leg_lbl).x + ui_design::sc(28.0f);
        }
        const float hdr_right_limit = hpos.x + cw - badge_reserved;
        const float hdr_x = hpos.x + port_sz + ui_design::sc(12.0f);

        ImGui::SetCursorScreenPos(ImVec2(hdr_x, hpos.y + ui_design::sc(2.0f)));
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        const char *shown_nm = pk_shown_name(*base, v.nickname);
        ImGui::TextColored(t.text_primary, "%s", shown_nm);
        if (fonts.h2) ImGui::PopFont();

        // Type pills (clipped cleanly before legality badge)
        float tx = ImGui::GetItemRectMax().x + ui_design::sc(10.0f);
        const float ty = hpos.y + ui_design::sc(5.0f);
        dl->PushClipRect(ImVec2(hdr_x, hpos.y), ImVec2(std::max(hdr_x + ui_design::sc(42.0f), hdr_right_limit), hpos.y + ui_design::sc(32.0f)), true);
        for (size_t k = 0; k < now.types.size() && !base->egg; k++) {
            const char *tn = pk::name_of(st.cat.types, now.types[k]);
            if (!tn) continue;
            ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
            const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
            ImVec2 tsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, tn);
            if (tx + tsz.x + ui_design::sc(14.0f) > hdr_right_limit) break;
            dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tsz.x + ui_design::sc(14.0f), ty + ui_design::sc(20.0f)),
                              pk_type_color(now.types[k]), ui_design::sc(10.0f));
            dl->AddText(cf, cfsz, ImVec2(tx + ui_design::sc(7.0f), ty + (ui_design::sc(20.0f) - tsz.y) * 0.5f),
                        IM_COL32(14, 17, 24, 255), tn);
            tx += tsz.x + ui_design::sc(20.0f);
        }
        dl->PopClipRect();

        // Legality badge right-aligned
        if (!base->egg && leg_lbl) {
            const float bw = ImGui::CalcTextSize(leg_lbl).x + ui_design::sc(22.0f);
            ImGui::SetCursorScreenPos(ImVec2(hpos.x + cw - bw, hpos.y + ui_design::sc(4.0f)));
            ui::badge(leg_lbl, leg_tone);
        }

        // Subtitle line (clipped to header width)
        char sub[192];
        const std::string where = (base->box < 0) ? UI_TR("Party", "Time") : pk_box_label(st.save, base->box);
        std::snprintf(sub, sizeof sub, "%s · %s %d · %s", base->name.c_str(), UI_TR("Lv.", "Nv."), v.level, where.c_str());
        if (cjk_can_draw(base->trainer) && !base->trainer.empty()) {
            const size_t n = std::strlen(sub);
            std::snprintf(sub + n, sizeof sub - n, " · %s %s", UI_TR("OT", "TO"), base->trainer.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(hdr_x, hpos.y + (compact_v ? ui_design::sc(30.0f) : ui_design::sc(34.0f))));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushTextWrapPos(hpos.x + cw);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", sub);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        if (fonts.caption) ImGui::PopFont();

        ImGui::SetCursorScreenPos(ImVec2(hpos.x, hpos.y + port_sz + ui_design::sc(4.0f)));
        ui::divider(compact_v ? ui_design::SP_1 : ui_design::SP_2);

        // ---- Scrollable Form Body (computes exact footer height from active style + DPI scale so
        // Save/Undo buttons never clip at 960x640, 1600x900, 1920x1080 or 125%-200% Windows DPI)
        const float save_btn_h = ui_design::sc(36.0f);
        const float div_sp = ui_design::sc(ui_design::SP_2);
        const float item_sp_y = ImGui::GetStyle().ItemSpacing.y;
        // The footer's buttons, measured before the form gets its height: Undo and Undo all on the left and Save on the
        // right of one row, or Save on a row of its own (long translations, narrow panes). Save never leaves the card.
        const size_t edit_n = st.edits.size() + ((it == st.edits.end()) ? 1 : 0);  // (this Pokémon may get its first edit)
        const char *undo_lbl = UI_TR("Undo this one", "Desfazer este");
        const char *undo_all_lbl = UI_TR("Undo all", "Desfazer tudo");
        char save_lbl[64];
        const auto save_label = [&](size_t n) {
            if (saving) std::snprintf(save_lbl, sizeof save_lbl, "%s", UI_TR("Saving...", "Salvando..."));
            else if (n > 1) std::snprintf(save_lbl, sizeof save_lbl, UI_TR("Save %d Pokémon", "Salvar %d Pokémon"), static_cast<int>(n));
            else std::snprintf(save_lbl, sizeof save_lbl, "%s", UI_TR("Save", "Salvar"));
        };
        save_label(edit_n);
        const float foot_gap = ui_design::sc(ui_design::SP_2);
        const float save_w = std::min(cw, std::max(ImGui::CalcTextSize(save_lbl).x + ui_design::sc(48.0f), ui_design::sc(110.0f)));
        const float undo_w = ui::button_width(undo_lbl, true);
        const float undo_all_w = (edit_n > 1) ? foot_gap + ui::button_width(undo_all_lbl, false) : 0.0f;
        const bool undo_wraps = undo_w + undo_all_w > cw;
        const bool save_wraps = undo_wraps || undo_w + undo_all_w + foot_gap + save_w > cw;
        const float footer_h = std::ceil(item_sp_y * 3.0f + div_sp + save_btn_h + ui_design::sc(6.0f) +
                                         (save_wraps ? save_btn_h + item_sp_y : 0.0f) +
                                         (undo_wraps ? save_btn_h + item_sp_y : 0.0f));
        const float body_h = std::max(ui_design::sc(80.0f), ImGui::GetContentRegionAvail().y - footer_h);
        const float dd_h = std::max(ui_design::sc(compact_v ? 26.0f : 28.0f), ImGui::GetTextLineHeight() + ui_design::sc(10.0f));
        // (wider than its contents by `ring` on each side: a focused field's ring is drawn around it, and was cut off here)
        const float ring = ui_design::sc(8.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() - ring);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ring, ui_design::sc(4.0f)));
        ImGui::BeginChild("##pk_form_scroll", ImVec2(cw + ring * 2.0f, body_h), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NavFlattened);
        ImGui::PopStyleVar();

        const float fcw = ImGui::GetContentRegionAvail().x;
        const float col_gap = ui_design::sc(12.0f);
        const float c2 = std::max(ui_design::sc(120.0f), (fcw - col_gap) * 0.5f);

        // Row 1: Nickname | Gender | Held item | Level | Shiny (aligned label baseline + matched control midline)
        const float gender_w = ui_design::sc(38.0f);
        const float lvl_w = ui_design::sc((fcw < ui_design::sc(420.0f)) ? 72.0f : 88.0f);
        const char *shiny_lbl = UI_TR("Shiny", "Shiny");
        float shiny_lbl_w = 0.0f;
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        shiny_lbl_w = ImGui::CalcTextSize(shiny_lbl).x;
        if (fonts.caption) ImGui::PopFont();
        const float shiny_w = std::max(ui_design::sc(52.0f), std::ceil(shiny_lbl_w) + ui_design::sc(6.0f));
        const float ctrl_h = ImGui::GetTextLineHeight() + ui_design::sc(10.0f);  // Matches pk_text_field
        const float toggle_off_y = std::max(0.0f, std::floor((ctrl_h - ui_design::sc(20.0f)) * 0.5f));

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(col_gap * 0.5f, ui_design::sc(2.0f)));
        if (ImGui::BeginTable("##pk_row1", 5, ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("##pk_c_nick", ImGuiTableColumnFlags_WidthStretch, 0.42f);
            ImGui::TableSetupColumn("##pk_c_gender", ImGuiTableColumnFlags_WidthFixed, gender_w);
            ImGui::TableSetupColumn("##pk_c_item", ImGuiTableColumnFlags_WidthStretch, 0.58f);  // (a TM's has its move's name)
            ImGui::TableSetupColumn("##pk_c_lvl", ImGuiTableColumnFlags_WidthFixed, lvl_w);
            ImGui::TableSetupColumn("##pk_c_shiny", ImGuiTableColumnFlags_WidthFixed, shiny_w);

            // Label row
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Nickname", "Apelido"));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", UI_TR("Nickname (empty: the species' name)", "Apelido (vazio: nome da espécie)"));
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Sex", "Gên."));
            ImGui::TableSetColumnIndex(2);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Held item", "Item"));
            ImGui::TableSetColumnIndex(3);
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Level", "Nível"));
            ImGui::TableSetColumnIndex(4);
            ImGui::TextColored(t.text_muted, "%s", shiny_lbl);
            if (fonts.caption) ImGui::PopFont();

            // Control row
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            char nick[64];
            std::snprintf(nick, sizeof nick, "%s", v.nickname.c_str());
            if (pk_text_field("##nick", -FLT_MIN, nick, sizeof nick, false, en, UI_TR("Nickname", "Apelido"))) {
                v.nickname = nick;
            }
            ImGui::TableSetColumnIndex(1);
            {
                const bool can_gender = en && base->gender_editable;
                const int g = (v.gender == 0 || v.gender == 1) ? v.gender : base->gender;
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                const ImVec2 gb(gp.x + gender_w, gp.y + ctrl_h);
                ImGui::BeginDisabled(!can_gender);
                const bool g_click = ui_invisible_button("##pk_gender_btn", ImVec2(gender_w, ctrl_h), ImGuiButtonFlags_EnableNav);
                const bool g_hov = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                const bool g_foc = can_gender && ImGui::IsItemFocused();
                ImGui::EndDisabled();
                ImDrawList *gdl = ImGui::GetWindowDrawList();
                const ImVec4 g_col = (g == 0) ? ImVec4(0.36f, 0.68f, 1.00f, can_gender ? 1.0f : 0.45f)
                                   : (g == 1) ? ImVec4(0.96f, 0.45f, 0.71f, can_gender ? 1.0f : 0.45f)
                                              : ImVec4(t.text_muted.x, t.text_muted.y, t.text_muted.z, 0.55f);
                const ImVec4 g_bg = !can_gender ? t.surface_1 : (g_hov ? t.surface_hover : t.bg_sidebar);
                const ImVec4 g_bdr = !can_gender ? t.border_subtle : (g_hov ? g_col : t.border_subtle);
                gdl->AddRectFilled(gp, gb, ui_design::to_u32(g_bg), ui_design::sc(ui_design::RAD_SM));
                gdl->AddRect(gp, gb, ui_design::to_u32(g_bdr), ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
                if (g_foc) ui::draw_focus_ring(gdl, gp, gb, ui_design::sc(ui_design::RAD_SM));
                const ImVec2 gc(gp.x + gender_w * 0.5f, gp.y + ctrl_h * 0.5f);
                const float sw = std::max(1.5f, ui_design::sc(1.8f));
                const ImU32 gu32 = ui_design::to_u32(g_col);
                if (g == 0) {
                    // Male symbol (♂) vector
                    const float r = ui_design::sc(4.4f);
                    const ImVec2 cc(gc.x - ui_design::sc(1.8f), gc.y + ui_design::sc(1.8f));
                    gdl->AddCircle(cc, r, gu32, 18, sw);
                    const ImVec2 tip(cc.x + r * 0.72f + ui_design::sc(4.2f), cc.y - r * 0.72f - ui_design::sc(4.2f));
                    gdl->AddLine(ImVec2(cc.x + r * 0.70f, cc.y - r * 0.70f), tip, gu32, sw);
                    gdl->AddLine(tip, ImVec2(tip.x - ui_design::sc(4.0f), tip.y), gu32, sw);
                    gdl->AddLine(tip, ImVec2(tip.x, tip.y + ui_design::sc(4.0f)), gu32, sw);
                } else if (g == 1) {
                    // Female symbol (♀) vector
                    const float r = ui_design::sc(4.4f);
                    const ImVec2 cc(gc.x, gc.y - ui_design::sc(2.6f));
                    gdl->AddCircle(cc, r, gu32, 18, sw);
                    gdl->AddLine(ImVec2(cc.x, cc.y + r), ImVec2(cc.x, cc.y + r + ui_design::sc(6.0f)), gu32, sw);
                    gdl->AddLine(ImVec2(cc.x - ui_design::sc(3.2f), cc.y + r + ui_design::sc(3.4f)),
                                 ImVec2(cc.x + ui_design::sc(3.2f), cc.y + r + ui_design::sc(3.4f)), gu32, sw);
                } else {
                    // Genderless dash
                    gdl->AddLine(ImVec2(gc.x - ui_design::sc(4.5f), gc.y), ImVec2(gc.x + ui_design::sc(4.5f), gc.y), gu32, sw);
                }
                if (g_click && can_gender) {
                    v.gender = (g == 0) ? 1 : 0;
                }
                if (g_hov) {
                    if (can_gender) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s", g == 0 ? UI_TR("Male — click to change to Female", "Macho — clique para mudar para Fêmea")
                                                       : UI_TR("Female — click to change to Male", "Fêmea — clique para mudar para Macho"));
                    } else {
                        ImGui::SetTooltip("%s", UI_TR("This Pokémon's gender cannot be changed (fixed gender or species with gender-specific form/stats).",
                                                      "O gênero deste Pokémon não pode ser alterado (gênero fixo ou espécie com forma/stats diferentes por gênero)."));
                    }
                }
            }
            ImGui::TableSetColumnIndex(2);
            pk_dropdown("item", nullptr, ImGui::GetContentRegionAvail().x, &v.item, st.cat.items, st.cat, UI_TR("None", "Nenhum"),
                        en, fonts, nullptr, false, ctrl_h);
            ImGui::TableSetColumnIndex(3);
            pk_number_field("##level", -FLT_MIN, &v.level, 1, 100, en, UI_TR("Level", "Nível"));
            ImGui::TableSetColumnIndex(4);
            if (toggle_off_y > 0.0f) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + toggle_off_y);
            ui::toggle_switch("##shiny", &v.shiny, en);

            ImGui::EndTable();
        }
        ImGui::PopStyleVar();

        const float row_sp = compact_v ? ui_design::sc(2.0f) : ui_design::sc(ui_design::SP_2);
        ImGui::Dummy(ImVec2(0.0f, row_sp));

        // Row 2: Nature | Ability. One nature is shown, the one the stats follow: changing it is what a mint does, and the
        // nature by birth stays (marked in the list; but see nature_by_birth).
        std::vector<pk::Named> natures = pk::nature_choices(st.cat.natures);
        for (auto &n : natures) {
            const int up = pk::nature_up(n.id);
            n.group = up ? std::string("+ ") + pk_stat_tr(up) : std::string(UI_TR("Neutral", "Neutra"));
            if (n.id == base->v.nature) n.name += UI_TR(" · original", " · original");
        }
        ImGui::BeginGroup();
        pk_dropdown("nature", UI_TR("Nature", "Natureza"), c2, &v.stat_nature, natures, st.cat, nullptr, en, fonts,
                    pk::entry_of(st.cat.natures, v.stat_nature), false, dd_h);
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, col_gap);
        std::vector<pk::Named> abilities;
        for (int k = 0; k < 3; k++) {
            const char *an = pk::name_of(st.cat.abilities, now.abilities[k]);
            if (k == 1 && now.abilities[1] == now.abilities[0] && v.ability_slot != 1) continue;
            abilities.push_back({k, std::string(an ? an : "?") + (k == 2 ? UI_TR(" (hidden)", " (oculta)") : "")});
        }
        ImGui::BeginGroup();
        pk_dropdown("ability", UI_TR("Ability", "Habilidade"), c2, &v.ability_slot, abilities, st.cat, nullptr, en, fonts, nullptr, false, dd_h);
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, row_sp));

        // Row 3: Tera Type | Ball
        ImGui::BeginGroup();
        pk_dropdown("tera", UI_TR("Tera Type", "Tera Type"), c2, &v.tera, pk::by_name(st.cat.types), st.cat, nullptr,
                    en && base->tera_editable, fonts, nullptr, false, dd_h);
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, col_gap);
        ImGui::BeginGroup();
        pk_dropdown("ball", UI_TR("Ball", "Bola"), c2, &v.ball, st.cat.balls, st.cat, nullptr, en, fonts, nullptr, false, dd_h);
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, compact_v ? ui_design::sc(ui_design::SP_1) : ui_design::sc(ui_design::SP_3)));

        // Row 4: Moves + "All moves" toggle (those it can't have are marked in the list)
        {   // (both texts level with the middle of the switch)
            const ImVec2 mp = ImGui::GetCursorScreenPos();
            const float sw_w = ui_design::sc(38.0f), sw_h = ui_design::sc(20.0f);
            const char *im_lbl = UI_TR("All moves", "Todos os golpes");
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            const float text_y = mp.y + std::floor((sw_h - ImGui::GetTextLineHeight()) * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(mp.x, text_y));
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Moves", "Golpes"));
            ImGui::SetCursorScreenPos(ImVec2(mp.x + fcw - sw_w - ui_design::sc(8.0f) - ImGui::CalcTextSize(im_lbl).x, text_y));
            ImGui::TextColored(st.show_illegal_moves ? t.status_danger : t.text_muted, "%s", im_lbl);
            if (fonts.caption) ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2(mp.x + fcw - sw_w, mp.y));
            bool show_ill = st.show_illegal_moves;
            if (ui::toggle_switch("##illegal_moves", &show_ill, true)) wf.set_show_illegal_moves(show_ill);
        }

        for (int k = 0; k < 4; k++) {
            if (k & 1) ImGui::SameLine(0.0f, col_gap);
            char mid[12];
            std::snprintf(mid, sizeof mid, "move%d", k);
            std::vector<pk::Named> moves;
            for (const auto &m : st.cat.moves) {
                bool dup = false;
                for (int i = 0; i < 4; i++) dup |= (i != k && v.moves[i] == m.id);
                const bool can = now.can_learn(m.id);
                if (dup || !(st.show_illegal_moves || can)) continue;
                moves.push_back(m);
                moves.back().bad = !can;
            }
            const pk::Named *cur_m = pk::entry_of(st.cat.moves, v.moves[k]);
            const bool bad_move = (v.moves[k] != 0 && !waiting && !base->egg && !now.can_learn(v.moves[k]));
            ImGui::BeginGroup();
            pk_dropdown(mid, nullptr, c2, &v.moves[k], moves, st.cat, "—", en, fonts, cur_m, bad_move, dd_h);
            ImGui::EndGroup();
        }

        ImGui::Dummy(ImVec2(0.0f, compact_v ? ui_design::sc(ui_design::SP_1) : ui_design::sc(ui_design::SP_3)));

        // ---- Row 5: Unified Stats, IVs & EVs distribution panel
        // Columns: Stat (+Nature) | Base | IV | EV Allocation | EV | Final
        // Slider scale: 0..63 units (step 1 = 4 EVs, max effective distributable budget 127 units = 508 EVs).
        // Non-multiple-of-4 existing EVs are preserved untouched until the user adjusts that stat's slider.
        const bool compact_grid = (fcw < ui_design::sc(430.0f));
        const int nat_up = pk::nature_up(v.stat_nature);
        const int nat_down = pk::nature_down(v.stat_nature);
        ImDrawList *gdl = ImGui::GetWindowDrawList();
        ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
        ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
        const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;

        {
            const int total_evs = pk::ev_total(v.evs);
            const int rem_eff = pk::ev_remaining_effective(v.evs);
            const bool ev_valid = pk::ev_is_valid(v.evs);
            const bool has_exact = pk::ev_has_non_multiple_of_4(v.evs);

            const float pad_x = ui_design::sc(12.0f);
            const float pad_y = ui_design::sc(compact_v ? 7.0f : 10.0f);
            const float hdr_h = std::max(ui_design::sc(24.0f), bfsz + ui_design::sc(8.0f));
            const float bar_h = ui_design::sc(4.0f);
            const float col_hdr_h = std::max(ui_design::sc(15.0f), cfsz + ui_design::sc(2.0f));
            const float iv_field_h = ImGui::GetTextLineHeight() + ui_design::sc(10.0f);
            const float row_h = std::max({ui_design::sc(compact_v ? 28.0f : 32.0f), iv_field_h + ui_design::sc(4.0f), bfsz + ui_design::sc(8.0f)});
            const float panel_h = pad_y * 2.0f + hdr_h + ui_design::sc(5.0f) + bar_h + ui_design::sc(6.0f) +
                                  col_hdr_h + ui_design::sc(3.0f) + 6.0f * row_h;

            const ImVec2 sp = ImGui::GetCursorScreenPos();
            const ImVec2 sb(sp.x + fcw, sp.y + panel_h);
            gdl->AddRectFilled(sp, sb, ui_design::to_u32(t.surface_1), ui_design::sc(ui_design::RAD_MD));
            gdl->AddRect(sp, sb, ui_design::to_u32(ev_valid ? t.border_subtle : t.status_danger),
                         ui_design::sc(ui_design::RAD_MD), 0, 1.0f);

            const float inner_x = sp.x + pad_x;
            const float inner_w = std::max(ui_design::sc(240.0f), fcw - pad_x * 2.0f);
            const char *max_iv_lbl = UI_TR("Max IVs", "Máx IVs");
            const char *clear_lbl = UI_TR("Clear", "Zerar");
            const float max_iv_w = std::max(ui_design::sc(compact_grid ? 58.0f : 68.0f),
                                            ImGui::CalcTextSize(max_iv_lbl).x + ui_design::sc(20.0f));
            const float clear_w = std::max(ui_design::sc(compact_grid ? 52.0f : 60.0f),
                                           ImGui::CalcTextSize(clear_lbl).x + ui_design::sc(20.0f));
            const float btn_gap = ui_design::sc(6.0f);
            const float btns_total_w = max_iv_w + btn_gap + clear_w;

            // Header: title left | compact EV budget indicator | Max IVs + Clear right
            const char *panel_title = UI_TR("Stats, IVs & EVs", "Status, IVs e EVs");
            gdl->AddText(bf, bfsz, ImVec2(inner_x, sp.y + pad_y + ui_design::sc(4.0f)),
                         ui_design::to_u32(t.text_primary), panel_title);

            char budget_txt[96];
            if (!ev_valid) {
                std::snprintf(budget_txt, sizeof budget_txt,
                              UI_TR("%d / 510 EVs · Over limit", "%d / 510 EVs · Acima do limite"), total_evs);
            } else if (has_exact) {
                std::snprintf(budget_txt, sizeof budget_txt,
                              UI_TR("%d / 510 EVs · %d left (exact)", "%d / 510 EVs · %d rest. (exato)"),
                              total_evs, rem_eff);
            } else {
                std::snprintf(budget_txt, sizeof budget_txt,
                              UI_TR("%d / 508 EVs · %d left", "%d / 508 EVs · %d rest."),
                              total_evs, rem_eff);
            }
            const ImVec4 budget_col = !ev_valid ? t.status_danger
                                    : (rem_eff == 0) ? t.status_success
                                    : (total_evs > 0) ? slot_accent
                                    : t.text_muted;
            const ImVec2 btsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, budget_txt);
            const float pill_pad = ui_design::sc(8.0f);
            const float pill_w = btsz.x + pill_pad * 2.0f;
            const float pill_h = ui_design::sc(20.0f);
            const float pill_x = sp.x + fcw - pad_x - btns_total_w - ui_design::sc(8.0f) - pill_w;
            const float pill_y = sp.y + pad_y + ui_design::sc(2.0f);
            const float title_end = inner_x + bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, panel_title).x + ui_design::sc(8.0f);
            if (pill_x > title_end) {
                gdl->AddRectFilled(ImVec2(pill_x, pill_y), ImVec2(pill_x + pill_w, pill_y + pill_h),
                                   ui_design::to_u32(ui_design::with_alpha(budget_col, 0.14f)), pill_h * 0.5f);
                gdl->AddRect(ImVec2(pill_x, pill_y), ImVec2(pill_x + pill_w, pill_y + pill_h),
                             ui_design::to_u32(ui_design::with_alpha(budget_col, 0.42f)), pill_h * 0.5f, 0, 1.0f);
                gdl->AddText(cf, cfsz, ImVec2(pill_x + pill_pad, pill_y + (pill_h - btsz.y) * 0.5f),
                             ui_design::to_u32(budget_col), budget_txt);
            } else {
                char short_b[32];
                std::snprintf(short_b, sizeof short_b, "%d/%d", total_evs, has_exact ? 510 : 508);
                const ImVec2 sbsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, short_b);
                const float sx_b = sp.x + fcw - pad_x - btns_total_w - ui_design::sc(8.0f) - sbsz.x;
                if (sx_b > title_end) {
                    gdl->AddText(cf, cfsz, ImVec2(sx_b, pill_y + ui_design::sc(3.0f)),
                                 ui_design::to_u32(budget_col), short_b);
                }
            }

            ImGui::SetCursorScreenPos(ImVec2(sp.x + fcw - pad_x - btns_total_w, sp.y + pad_y));
            if (ui::button("##max_ivs", max_iv_lbl, ui::ButtonVariant::Secondary, en, std::nullopt, max_iv_w, hdr_h)) {
                for (int &iv : v.ivs) iv = 31;
            }
            ImGui::SetCursorScreenPos(ImVec2(sp.x + fcw - pad_x - clear_w, sp.y + pad_y));
            if (ui::button("##clear_evs", clear_lbl, ui::ButtonVariant::Secondary,
                           en && total_evs > 0, std::nullopt, clear_w, hdr_h)) {
                for (int &ev : v.evs) ev = 0;
            }

            // Budget progress bar (0..508 effective slider budget, turns red if > 510)
            const float bar_y = sp.y + pad_y + hdr_h + ui_design::sc(5.0f);
            gdl->AddRectFilled(ImVec2(inner_x, bar_y), ImVec2(inner_x + inner_w, bar_y + bar_h),
                               ui_design::to_u32(t.bg_sidebar), bar_h * 0.5f);
            const float bfrac = std::clamp(static_cast<float>(total_evs) / 508.0f, 0.0f, 1.0f);
            if (bfrac > 0.0f) {
                const ImVec4 bcol = !ev_valid ? t.status_danger : (rem_eff == 0) ? t.status_success : slot_accent;
                gdl->AddRectFilled(ImVec2(inner_x, bar_y),
                                   ImVec2(inner_x + std::max(bar_h, inner_w * bfrac), bar_y + bar_h),
                                   ui_design::to_u32(bcol), bar_h * 0.5f);
            }

            // Column geometry: Stat (+Nature) | Base | IV | EV Allocation | EV | Final
            float max_stat_txt_w = 0.0f;
            for (int k = 0; k < 6; k++) {
                const float tw = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, pk_stat_tr(k)).x;
                if (tw > max_stat_txt_w) max_stat_txt_w = tw;
            }
            const float plus_w = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, "+").x;
            const float stat_col_w = std::max(ui_design::sc(compact_grid ? 56.0f : 68.0f),
                                              std::ceil(max_stat_txt_w + plus_w + ui_design::sc(18.0f)));
            const float base_col_w = ui_design::sc(compact_grid ? 36.0f : 44.0f);
            const float iv_col_w = ui_design::sc(compact_grid ? 44.0f : 52.0f);
            const float ev_col_w = ui_design::sc(compact_grid ? 36.0f : 44.0f);
            const float final_col_w = ui_design::sc(compact_grid ? 40.0f : 48.0f);
            const float cg = ui_design::sc(compact_grid ? 6.0f : 10.0f);
            const float slider_col_w = std::max(ui_design::sc(60.0f),
                                                inner_w - stat_col_w - base_col_w - iv_col_w - ev_col_w - final_col_w - cg * 5.0f);

            const float x_stat = inner_x;
            const float x_base = x_stat + stat_col_w + cg;
            const float x_iv = x_base + base_col_w + cg;
            const float x_slider = x_iv + iv_col_w + cg;
            const float x_ev = x_slider + slider_col_w + cg;
            const float x_final = x_ev + ev_col_w + cg;

            const float ch_y = bar_y + bar_h + ui_design::sc(6.0f);
            auto draw_col_hdr_center = [&](float x0, float col_w, const char *txt) {
                const ImVec2 sz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, txt);
                gdl->AddText(cf, cfsz, ImVec2(x0 + std::max(0.0f, (col_w - sz.x) * 0.5f), ch_y),
                             ui_design::to_u32(t.text_muted), txt);
            };
            gdl->AddText(cf, cfsz, ImVec2(x_stat + ui_design::sc(4.0f), ch_y), ui_design::to_u32(t.text_muted), UI_TR("Stat", "Status"));
            draw_col_hdr_center(x_base, base_col_w, UI_TR("Base", "Base"));
            draw_col_hdr_center(x_iv, iv_col_w, UI_TR("IV", "IV"));
            draw_col_hdr_center(x_slider, slider_col_w, compact_grid ? UI_TR("EVs", "EVs") : UI_TR("EV Allocation", "Alocação de EV"));
            draw_col_hdr_center(x_ev, ev_col_w, UI_TR("EV", "EV"));
            draw_col_hdr_center(x_final, final_col_w, UI_TR("Final", "Final"));

            const float rows_y0 = ch_y + col_hdr_h + ui_design::sc(3.0f);
            gdl->AddLine(ImVec2(inner_x, rows_y0 - ui_design::sc(2.0f)), ImVec2(inner_x + inner_w, rows_y0 - ui_design::sc(2.0f)),
                         ui_design::to_u32(t.border_subtle), 1.0f);

            for (int k = 0; k < 6; k++) {
                const float ry = rows_y0 + k * row_h;
                if (k > 0) {
                    gdl->AddLine(ImVec2(inner_x, ry), ImVec2(inner_x + inner_w, ry),
                                 ui_design::to_u32(t.border_subtle), 1.0f);
                }

                const bool is_up = (k > 0 && k == nat_up);
                const bool is_dn = (k > 0 && k == nat_down);

                // 1) Stat name + clickable Mint Nature indicator (stats 1..5; HP unaffected)
                bool hdr_hot = false;
                bool hdr_foc = false;
                const ImVec2 n_a(x_stat, ry + ui_design::sc(3.0f));
                const ImVec2 n_b(x_stat + stat_col_w, ry + row_h - ui_design::sc(3.0f));
                if (k > 0 && en) {
                    char hid[12];
                    std::snprintf(hid, sizeof hid, "##st%d", k);
                    ImGui::SetCursorScreenPos(n_a);
                    const bool hit = ui_invisible_button(
                        hid, ImVec2(stat_col_w, row_h - ui_design::sc(6.0f)),
                        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_EnableNav);
                    hdr_hot = ImGui::IsItemHovered();
                    hdr_foc = ImGui::IsItemFocused();
                    if (hit) {
                        v.stat_nature = pk::nature_click(v.stat_nature, k, !ImGui::IsMouseReleased(ImGuiMouseButton_Right));
                    }
                    if (hdr_hot) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s",
                                          UI_TR("Left click: raise (+) · right click: lower (-)\nChanges the nature, as a mint does",
                                                "Botão esquerdo: aumenta (+) · direito: diminui (-)\nMuda a natureza, como uma mint"));
                    }
                }
                if (is_up || is_dn) {
                    const ImVec4 nat_c = is_up ? t.status_success : t.status_danger;
                    gdl->AddRectFilled(n_a, n_b, ui_design::to_u32(ui_design::with_alpha(nat_c, 0.16f)), ui_design::sc(ui_design::RAD_SM));
                    gdl->AddRect(n_a, n_b, ui_design::to_u32(ui_design::with_alpha(nat_c, 0.55f)), ui_design::sc(ui_design::RAD_SM), 0, 1.0f);
                } else if (hdr_hot) {
                    gdl->AddRectFilled(n_a, n_b, ui_design::to_u32(t.surface_hover), ui_design::sc(ui_design::RAD_SM));
                }
                if (hdr_foc) ui::draw_focus_ring(gdl, n_a, n_b, ui_design::sc(ui_design::RAD_SM));

                const ImVec4 ncol = is_up ? t.status_success
                                  : is_dn ? t.status_danger
                                  : hdr_hot ? t.text_primary
                                  : t.text_secondary;
                const char *snm = pk_stat_tr(k);
                const ImVec2 snsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, snm);
                const float sym_reserve = (is_up || is_dn)
                                              ? (bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, "+").x + ui_design::sc(10.0f))
                                              : ui_design::sc(4.0f);
                gdl->PushClipRect(ImVec2(x_stat + ui_design::sc(4.0f), ry),
                                  ImVec2(std::max(x_stat + ui_design::sc(16.0f), n_b.x - sym_reserve), ry + row_h), true);
                gdl->AddText(cf, cfsz, ImVec2(x_stat + ui_design::sc(7.0f), ry + (row_h - snsz.y) * 0.5f),
                             ui_design::to_u32(ncol), snm);
                gdl->PopClipRect();
                if (is_up || is_dn) {
                    const char *sym = is_up ? "+" : "-";
                    const ImVec2 symsz = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, sym);
                    gdl->AddText(bf, bfsz, ImVec2(n_b.x - symsz.x - ui_design::sc(6.0f), ry + (row_h - symsz.y) * 0.5f),
                                 ui_design::to_u32(ncol), sym);
                }

                // 2) Base Stat (centered)
                char bbuf[16];
                if (now.has_base_stats && now.base_stats[k] > 0) {
                    std::snprintf(bbuf, sizeof bbuf, "%d", now.base_stats[k]);
                } else {
                    std::snprintf(bbuf, sizeof bbuf, "—");
                }
                const ImVec2 bsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, bbuf);
                gdl->AddText(cf, cfsz, ImVec2(x_base + (base_col_w - bsz.x) * 0.5f, ry + (row_h - bsz.y) * 0.5f),
                             ui_design::to_u32(t.text_secondary), bbuf);

                // 3) IV (0..31 input right between Base and EV Allocation; right-click sets 0)
                char iv_id[12];
                std::snprintf(iv_id, sizeof iv_id, "##iv%d", k);
                ImGui::SetCursorScreenPos(ImVec2(x_iv, ry + std::max(ui_design::sc(2.0f), (row_h - iv_field_h) * 0.5f)));
                pk_number_field(iv_id, iv_col_w, &v.ivs[k], 0, 31, en, "IV");
                if (en && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                    v.ivs[k] = 0;
                }

                // 4) Smogon-style EV Slider (0..63 step = 4 EVs, clamped to remaining budget)
                char ev_id[12];
                std::snprintf(ev_id, sizeof ev_id, "##ev%d", k);
                int step = pk::ev_to_slider(v.evs[k]);
                const int max_step = pk::ev_slider_max_step(v.evs, k);
                ImGui::SetCursorScreenPos(ImVec2(x_slider, ry + ui_design::sc(3.0f)));
                if (pk_ev_slider(ev_id, slider_col_w, row_h - ui_design::sc(6.0f), &step, max_step, v.evs[k], en, slot_accent)) {
                    pk::ev_apply_slider_step(v.evs, k, step);
                }
                if (en && ImGui::IsItemHovered()) {
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) v.evs[k] = 0;
                    if ((v.evs[k] % 4) != 0) {
                        ImGui::SetTooltip(UI_TR("%s EV: %d (kept as it is until moved)\nRight click: 0",
                                                "%s EV: %d (fica como está até mover)\nBotão direito: 0"),
                                          snm, v.evs[k]);
                    } else {
                        ImGui::SetTooltip(UI_TR("%s EV: %d\nRight click: 0", "%s EV: %d\nBotão direito: 0"), snm, v.evs[k]);
                    }
                }

                // 5) Effective EV readout (centered)
                bool ev_hot = false;
                if (en) {
                    const ImVec2 ea(x_ev, ry + ui_design::sc(3.0f));
                    const ImVec2 eb(x_ev + ev_col_w, ry + row_h - ui_design::sc(3.0f));
                    char nid[12];
                    std::snprintf(nid, sizeof nid, "##evn%d", k);
                    ImGui::SetCursorScreenPos(ea);
                    if (ui_invisible_button(nid, ImVec2(eb.x - ea.x, eb.y - ea.y),
                                            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_EnableNav)) {
                        if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) v.evs[k] = 0;
                        else pk::ev_apply_slider_step(v.evs, k, pk::EV_SLIDER_MAX);
                    }
                    ev_hot = ImGui::IsItemHovered();
                    if (ev_hot) {
                        gdl->AddRectFilled(ea, eb, ui_design::to_u32(t.surface_hover), ui_design::sc(ui_design::RAD_SM));
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip(UI_TR("Left click: the most it can have (%d) · right click: 0", "Botão esquerdo: o máximo possível (%d) · direito: 0"),
                                          pk::slider_to_ev(pk::ev_slider_max_step(v.evs, k)));
                    }
                    if (ImGui::IsItemFocused()) ui::draw_focus_ring(gdl, ea, eb, ui_design::sc(ui_design::RAD_SM));
                }
                char evbuf[16];
                if ((v.evs[k] % 4) != 0) std::snprintf(evbuf, sizeof evbuf, "%d*", v.evs[k]);
                else std::snprintf(evbuf, sizeof evbuf, "%d", v.evs[k]);
                const ImVec2 evsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, evbuf);
                const ImVec4 ev_txt_col = (v.evs[k] > 0 || ev_hot) ? t.text_primary : t.text_muted;
                gdl->AddText(cf, cfsz, ImVec2(x_ev + (ev_col_w - evsz.x) * 0.5f, ry + (row_h - evsz.y) * 0.5f),
                             ui_design::to_u32(ev_txt_col), evbuf);

                // 6) Final Calculated Stat (centered)
                char sbuf[16];
                std::snprintf(sbuf, sizeof sbuf, "%d", now.stats[k]);
                const ImVec2 fsz = bf->CalcTextSizeA(bfsz, FLT_MAX, 0.0f, sbuf);
                gdl->AddText(bf, bfsz, ImVec2(x_final + (final_col_w - fsz.x) * 0.5f, ry + (row_h - fsz.y) * 0.5f),
                             ui_design::to_u32(t.text_primary), sbuf);
            }

            ImGui::SetCursorScreenPos(ImVec2(sp.x, sb.y));
            ImGui::Dummy(ImVec2(1.0f, ui_design::sc(6.0f)));
        }

        // Legality issues / Egg / Locked / Refusal diagnostics
        std::string why;
        bool is_bad = false;
        if (base->egg) {
            why = UI_TR("Eggs can't be edited.", "Ovos não podem ser editados.");
        } else if (base->locked) {
            why = UI_TR("Registered for a competition: locked by the game.",
                        "Inscrito numa competição: bloqueado pelo jogo.");
        } else if (!st.refused.empty()) {
            why = std::string(UI_TR("Can't be saved: ", "Não dá para salvar: ")) + st.refused;
            is_bad = true;
        } else if (now.unknown_origin) {
            char origin[512];
            std::snprintf(origin, sizeof origin,
                          UI_TR("Met at Lv. %d in %s: the original game has no such encounter. It was probably caught with a mod that changes wild Pokémon. Online play and Pokémon HOME may refuse it.",
                                "Encontrado no Nv. %d em %s: o jogo original não tem esse encontro. Provavelmente foi capturado com um mod que muda os Pokémon selvagens. O jogo online e o Pokémon HOME podem recusá-lo."),
                          now.met_level, now.met_place.empty() ? "?" : now.met_place.c_str());
            why = origin;
        } else if (!now.legal) {
            for (const auto &iss : now.issues) why += (why.empty() ? "" : "\n") + iss;
            is_bad = true;
        }
        if (!why.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, is_bad ? t.status_danger : t.text_muted);
            ImGui::TextWrapped("%s", why.c_str());
            ImGui::PopStyleColor();
        }

        ImGui::EndChild();

        if (v.stat_nature != before.stat_nature) v.nature = pk::nature_by_birth(v.stat_nature, base->v.nature);

        // Apply form edits back to workflow (triggers 350ms debounced PKHeX legality preview)
        if (!(v == before)) {
            wf.set_edit(st.sel, v);
        }

        // ---- Action Footer (Undo this one | Undo all | Save)
        ui::divider(ui_design::SP_2);
        const size_t edits_now = st.edits.size();
        const bool has_cur_edit = (st.edits.count(st.sel) > 0);
        if (ui::button("##pk_undo", undo_lbl,
                       ui::ButtonVariant::Secondary, has_cur_edit && !saving, ui_design::Icon::Refresh)) {
            wf.undo_slot(st.sel);
        }
        if (edits_now > 1) {
            if (!undo_wraps) ImGui::SameLine(0.0f, foot_gap);
            if (ui::button("##pk_undo_all", undo_all_lbl,
                           ui::ButtonVariant::Ghost, !saving)) {
                wf.undo_all();
            }
        }

        save_label(edits_now);
        if (!save_wraps) ImGui::SameLine(0.0f, foot_gap);
        const float srem = ImGui::GetContentRegionAvail().x;
        if (srem > save_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (srem - save_w));
        const bool can_save = (edits_now > 0 && !st.busy && !waiting && st.refused.empty());
        const ui::GameCta cta(st.slot == GameSlot::Scarlet);
        if (ui::button("##pk_save", save_lbl, ui::ButtonVariant::Primary, can_save, ui_design::Icon::Check, save_w, save_btn_h)) {
            wf.apply_edits();
        }

        ImGui::PopID();
    }
    ui::card_end();
}

}  // namespace

const char *pokemon_error_heading(PokemonLoadErrorKind kind) {
    switch (kind) {
        case PokemonLoadErrorKind::NoSave:
            return UI_TR("No save file found", "Nenhum save encontrado");
        case PokemonLoadErrorKind::HelperMissing:
            return UI_TR("Save editor helper missing", "Utilitário de edição ausente");
        case PokemonLoadErrorKind::HelperLaunchFailed:
            return UI_TR("Save editor helper failed to start", "Falha ao iniciar o utilitário de edição");
        case PokemonLoadErrorKind::HelperFailed:
        case PokemonLoadErrorKind::InvalidResponse:
        case PokemonLoadErrorKind::None:
        default:
            return UI_TR("Could not load Pokémon save", "Não foi possível carregar o save");
    }
}

const char *pokemon_error_body(PokemonLoadErrorKind kind, const std::string &raw_error) {
    switch (kind) {
        case PokemonLoadErrorKind::NoSave:
            return UI_TR("No save file found for this game yet. Launch it and save at least once first.",
                         "Nenhum save encontrado para este jogo ainda. Abra o jogo e salve pelo menos uma vez antes.");
        case PokemonLoadErrorKind::HelperMissing:
            return UI_TR(
                "The save editor helper (zaimport) is missing from this build. Install a full release package or stage zaimport next to the launcher.",
                "O utilitário de edição de save (zaimport) não está nesta build. Instale um pacote completo ou coloque o zaimport ao lado do launcher.");
        case PokemonLoadErrorKind::HelperLaunchFailed:
            return UI_TR(
                "The save editor helper (zaimport) failed to start. Verify that it is executable and its runtime dependencies are available.",
                "O utilitário de edição de save (zaimport) falhou ao iniciar. Verifique se ele é executável e se as dependências estão disponíveis.");
        case PokemonLoadErrorKind::HelperFailed:
        case PokemonLoadErrorKind::InvalidResponse:
        case PokemonLoadErrorKind::None:
        default:
            return raw_error.c_str();
    }
}

bool pokemon_panes_fit(float avail_w) {
    return avail_w >= ui_design::sc(300.0f + ui_design::SP_4 + 320.0f);
}

// Wonder cards and Pokémon files: what they add, asked before anything is written
// Lines a confirmation lists before "+ N more" (the dialog doesn't scroll).
constexpr size_t kListed = 8;

static void render_gift_question(PokemonWorkflow &wf) {
    const auto &st = wf.state();
    if (st.gifts.empty()) return;
    std::string body;
    size_t listed = 0;
    for (const auto &g : st.gifts) {
        if (listed == kListed) {
            body += "+ " + std::to_string(st.gifts.size() - listed) + " " + UI_TR("more", "outros") + "\n";
            break;
        }
        listed++;
        cjk_want_name(g.name.c_str());
        if (g.pokemon) {
            body += g.name + " · " + UI_TR("Lv.", "Nv.") + " " + std::to_string(g.level);
            if (g.shiny) body += std::string(" · ") + UI_TR("Shiny", "Shiny");
            body += " · " + (g.box < 0 ? std::string(UI_TR("Party", "Time")) : pk_box_label(st.save, g.box)) + "\n";
            if (!g.from.empty()) body += std::string("    ") + UI_TR("Converted from", "Convertido de") + " ." + g.from + "\n";
            if (g.item_removed)
                body += std::string("    ") + UI_TR("Its held item doesn't exist here and was removed",
                                                    "O item que segurava não existe aqui e foi removido") + "\n";
            if (!g.caught_before && g.caught_after) body += std::string("    ") + UI_TR("New in the Pokédex", "Novo na Pokédex") + "\n";
            if (!g.legal) {
                body += std::string("    ") + UI_TR("Not legal", "Ilegal") + "\n";
                // PKHeX's reasons: a few for one file, the first alone when several share the dialog
                const size_t most = st.gifts.size() == 1 ? 4 : 1;
                for (size_t k = 0; k < g.issues.size() && k < most; k++) body += "    " + g.issues[k] + "\n";
                if (g.issues.size() > most)
                    body += "    + " + std::to_string(g.issues.size() - most) + " " + UI_TR("more", "outros") + "\n";
            }
        } else {
            for (const auto &item : g.items) {
                cjk_want_name(item.name.c_str());
                if (item.added) body += item.name + " ×" + std::to_string(item.added) + "\n";
                else body += item.name + " · " + UI_TR("the Bag can't hold more", "a mochila não comporta mais") + "\n";
            }
        }
    }
    const char *title = st.slot == GameSlot::Scarlet
                            ? UI_TR("Add to your Scarlet save?", "Adicionar ao seu save de Scarlet?")
                            : UI_TR("Add to your Violet save?", "Adicionar ao seu save de Violet?");
    if (!ImGui::IsPopupOpen("##pk_gifts")) ImGui::OpenPopup("##pk_gifts");
    const auto res = ui::confirm_modal("##pk_gifts", title, body.c_str(), UI_TR("Add", "Adicionar"),
                                       UI_TR("Cancel", "Cancelar"), false,
                                       UI_TR("This edits the save (a backup is made first). It isn't the game's Mystery Gift.",
                                             "Isso edita o save (um backup é feito antes). Não é o Mystery Gift do jogo."));
    if (res == ui::ConfirmResult::Confirmed) wf.apply_gifts();
    else if (res == ui::ConfirmResult::Cancelled) wf.cancel_gifts();
}

static void render_remove_question(PokemonWorkflow &wf) {
    const auto &st = wf.state();
    if (st.removing.empty()) return;
    const bool one = st.removing.size() == 1;
    std::string body;
    bool mount = false;
    size_t listed = 0;
    for (const PkSlot &at : st.removing) {
        const pk::Mon *m = st.save.at(at.first, at.second);
        if (!m) return;
        mount |= m->species == 1007 || m->species == 1008;
        if (listed == kListed) continue;
        listed++;
        body += std::string(pk_shown_name(*m, m->v.nickname)) + " · " + UI_TR("Lv.", "Nv.") + " " +
                std::to_string(m->v.level);
        if (one) body += " · " + (m->box < 0 ? std::string(UI_TR("Party", "Time")) : pk_box_label(st.save, m->box));
        body += "\n";
    }
    if (st.removing.size() > listed)
        body += "+ " + std::to_string(st.removing.size() - listed) + " " + UI_TR("more", "outros") + "\n";
    body += std::string("\n") +
            (one ? UI_TR("It leaves the save, along with the item it holds. The Pokédex keeps its entry.",
                         "Ele sai do save, junto com o item que segura. A Pokédex mantém o registro.")
                 : UI_TR("They leave the save, along with the items they hold. The Pokédex keeps their entries.",
                         "Eles saem do save, junto com os itens que seguram. A Pokédex mantém os registros."));
    if (mount)
        body += std::string("\n\n") + UI_TR("If this is the Pokémon you ride, removing it can break the game.",
                                            "Se este for o Pokémon que você usa como montaria, remover pode quebrar o jogo.");
    const std::string title = one ? std::string(UI_TR("Remove this Pokémon?", "Remover este Pokémon?"))
                                  : std::string(UI_TR("Remove the marked Pokémon?", "Remover os Pokémon marcados?")) +
                                        " (" + std::to_string(st.removing.size()) + ")";
    if (!ImGui::IsPopupOpen("##pk_remove")) ImGui::OpenPopup("##pk_remove");
    const auto res = ui::confirm_modal("##pk_remove", title.c_str(), body.c_str(),
                                       UI_TR("Remove", "Remover"), UI_TR("Cancel", "Cancelar"), true,
                                       UI_TR("A backup is made first.", "Um backup é feito antes."));
    if (res == ui::ConfirmResult::Confirmed) wf.confirm_remove();
    else if (res == ui::ConfirmResult::Cancelled) wf.cancel_remove();
}

void render_pokemon_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                         const PokemonViewCallbacks &cb) {
    const auto &lst = ctrl.state();
    const auto &t = ui_design::tokens();

    if (!cb.workflow) {
        ui::empty_state("##pk_no_wf", ui_design::Icon::Pokemon,
                        UI_TR("Pokémon editor unavailable", "Editor de Pokémon indisponível"),
                        UI_TR("The save editor workflow is not initialized.", "O fluxo de edição de save não foi inicializado."));
        return;
    }

    PokemonWorkflow &wf = *cb.workflow;
    const bool followed = wf.follow_active_game(lst.active_game);  // (before the icons: they come from this game's files)

    if (cb.kick_icons) cb.kick_icons();
    if (cb.kick_item_icons) cb.kick_item_icons();
    wf.poll();

    const auto &st = wf.state();
    const bool is_scarlet = (st.slot == GameSlot::Scarlet);
    int icon_budget = 6;  // Throttle GPU icon uploads to 6/frame for silky 60fps scrolling

    static char find_buf[48] = "";
    static bool find_shiny = false;
    static bool find_illegal = false;
    static int find_page = 0;
    const auto reset_search = [&] {
        osk_cancel();
        find_buf[0] = '\0';
        find_shiny = false;
        find_illegal = false;
        find_page = 0;
    };
    if (followed) reset_search();
    static unsigned seen_jumps = 0;
    if (st.jumps != seen_jumps) seen_jumps = st.jumps, reset_search();  // (a search would hide the box it went to)

    const float total_w = ImGui::GetContentRegionAvail().x;
    const float total_h = ImGui::GetContentRegionAvail().y;
    const float col_gap = ui_design::sc(ui_design::SP_4);
    // One above the other where they don't fit side by side (the page scrolls then, app_shell.cpp). On a short page the
    // boxes scroll inside their card and the editor keeps its Save button in view.
    const bool stacked = !pokemon_panes_fit(total_w);
    const float left_w = stacked ? total_w : std::clamp(total_w * 0.43f, ui_design::sc(300.0f), ui_design::sc(520.0f));
    const float right_w = stacked ? total_w : total_w - left_w - col_gap;
    const bool boxes_scroll = !stacked && total_h < ui_design::sc(540.0f);
    const float boxes_h = stacked ? std::max(total_h, ui_design::sc(540.0f)) : total_h;

    // ===================================================================== LEFT PANE: Party + Search + Boxes
    if (ui::card_begin("##pk_boxes_card", ImVec2(left_w, boxes_h), ui_design::game_accent(is_scarlet),
                       boxes_scroll ? ImGuiWindowFlags_AlwaysVerticalScrollbar  // (its room kept: no jump at the last pixel)
                                    : (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))) {
        // Header row: Pokémon title + independent Violet/Scarlet switcher
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Pokémon", "Pokémon"));
        if (fonts.h2) ImGui::PopFont();

        const float sw_w = (left_w < ui_design::sc(400.0f)) ? ui_design::sc(176.0f) : ui_design::sc(210.0f);
        ui::align_right(sw_w);
        GameSlot cur_slot = st.slot;
        const bool lock_switch = (st.busy && st.active_job == PokemonJobKind::Apply);
        if (ui::game_switcher("##pk_slot_sw", &cur_slot, !lock_switch, true, sw_w)) {
            reset_search();
            wf.select_slot(cur_slot);
            wf.poll();
        }

        ui::divider(ui_design::SP_2);

        if (!st.loaded) {
            const char *retry_lbl = (!st.error.empty() && st.error_kind != PokemonLoadErrorKind::NoSave)
                                        ? UI_TR("Retry", "Tentar novamente")
                                        : nullptr;
            if (ui::empty_state("##pk_list_state", ui_design::Icon::Pokemon,
                                st.error.empty() ? UI_TR("Reading the save...", "Lendo o save...")
                                                 : pokemon_error_heading(st.error_kind),
                                st.error.empty() ? UI_TR("Scanning party and boxes via PKHeX.Core...",
                                                         "Lendo time e boxes via PKHeX.Core...")
                                                 : pokemon_error_body(st.error_kind, st.error),
                                retry_lbl)) {
                wf.retry_load();
                wf.poll();
            }
        } else {
            // Register non-Latin species/nicknames/trainer/box names into CJK_NAMES once per loaded save/lang
            // so Chinese Pokémon names (e.g. 新叶喵) render cleanly without '?'.
            static std::string cjk_synced_key;
            const std::string cjk_key = st.key + "|" + std::to_string(settings_ui_language()) + "|" +
                                        std::to_string(st.save.mons.size());
            if (cjk_synced_key != cjk_key) {
                for (const auto &m : st.save.mons) {
                    if (!m.name.empty()) cjk_want_name(m.name.c_str());
                    if (!m.v.nickname.empty()) cjk_want_name(m.v.nickname.c_str());
                    if (!m.trainer.empty()) cjk_want_name(m.trainer.c_str());
                }
                for (const auto &bn : st.save.box_names) {
                    if (!bn.empty()) cjk_want_name(bn.c_str());
                }
                cjk_synced_key = cjk_key;
            }
            const bool was_on = (find_buf[0] != '\0' || find_shiny || find_illegal);
            const float cw = ImGui::GetContentRegionAvail().x;

            // Search bar
            if (ui::search_bar("##pk_search", find_buf, sizeof find_buf, UI_TR("Search...", "Buscar..."), cw)) {
                find_page = 0;
            }
            ImGui::Spacing();

            // Filter chips (Shiny, Not legal, Clear) — reflect unsaved edits & PKHeX preview so counts match results
            int shinies = 0, illegals = 0;
            for (const auto &m : st.save.mons) {
                if (m.egg) continue;
                auto ed = st.edits.find({m.box, m.slot});
                auto pv = st.preview.find({m.box, m.slot});
                const bool is_shiny = (ed != st.edits.end()) ? ed->second.shiny : m.v.shiny;
                const bool is_legal = (pv != st.preview.end()) ? pv->second.legal : m.legal;
                if (is_shiny) shinies++;
                if (!is_legal) illegals++;
            }
            if (filter_chip("##pk_f_shiny", UI_TR("Shiny", "Shiny"), shinies, find_shiny, t.status_warning)) {
                find_shiny = !find_shiny;
                find_page = 0;
            }
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            if (filter_chip("##pk_f_illegal", UI_TR("Not legal", "Ilegais"), illegals, find_illegal, t.status_danger)) {
                find_illegal = !find_illegal;
                find_page = 0;
            }
            if (was_on) {
                ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
                if (filter_chip("##pk_f_clear", UI_TR("Clear the search", "Limpar busca"), -1, false, t.text_primary)) {
                    find_buf[0] = '\0';
                    find_shiny = false;
                    find_illegal = false;
                    find_page = 0;
                }
            }

            pk::Find find;
            find.text = pk::fold(find_buf);
            find.shiny = find_shiny;
            find.illegal = find_illegal;
            if (was_on && !find.on() && st.has_sel && st.sel.first >= 0) {
                wf.set_box(st.sel.first);
            }

            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

            // PARTY 6-slot strip
            if (fonts.kicker) ImGui::PushFont(fonts.kicker);
            else if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(ui_design::game_accent(is_scarlet), "%s", UI_TR("PARTY", "TIME"));
            if (fonts.kicker || fonts.caption) ImGui::PopFont();
            if (cb.pick_cards) {
                const char *gift_lbl = UI_TR("Add Pokémon", "Adicionar Pokémon");
                const float gift_w = ImGui::CalcTextSize(gift_lbl).x + ui_design::sc(28.0f);
                // The trash can is the controller's way to Remove (the right click is the mouse's), there while the
                // selected Pokémon is one of those on screen: never one of a box that isn't shown.
                const pk::Mon *picked = st.has_sel && (st.sel.first < 0 || st.sel.first == st.box || find.on())
                                            ? st.save.at(st.sel.first, st.sel.second) : nullptr;
                // While selecting it takes the marked ones. The button for that is there with a box on screen that has
                // Pokémon (never with a search's results, which are of many boxes).
                const bool boxed = !find.on() && std::any_of(st.save.mons.begin(), st.save.mons.end(),
                                                             [&](const pk::Mon &m) { return m.box == st.box; });
                if (st.selecting && !boxed) wf.set_selecting(false);
                const char *sel_lbl = st.selecting ? UI_TR("Cancel", "Cancelar") : UI_TR("Select", "Selecionar");
                const bool trash = st.selecting || picked;
                const float gap = ui_design::sc(ui_design::SP_2);
                const float sel_w = boxed ? ImGui::CalcTextSize(sel_lbl).x + ui_design::sc(28.0f) : 0.0f;
                const float trash_w = trash ? ui_design::sc(36.0f) : 0.0f;
                ImGui::SameLine();
                ui::align_right(gift_w + (trash ? trash_w + gap : 0.0f) + (boxed ? sel_w + gap : 0.0f));
                if (boxed) {
                    if (ui::button("##pk_select", sel_lbl, ui::ButtonVariant::Secondary, !st.busy && st.edits.empty(),
                                   std::nullopt, sel_w, ui_design::sc(28.0f)))
                        wf.set_selecting(!st.selecting);
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", UI_TR("Mark several of this box's Pokémon to remove them (or Ctrl+click them).",
                                                      "Marque vários Pokémon desta box para remover (ou use Ctrl+clique)."));
                    ImGui::SameLine(0.0f, gap);
                }
                if (ui::button("##pk_gift", gift_lbl, ui::ButtonVariant::Secondary, !st.busy && st.edits.empty(),
                               std::nullopt, gift_w, ui_design::sc(28.0f)))
                    cb.pick_cards(false);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", UI_TR("Needs Pokémon files (.pk9, or older .pk*) or wonder cards (.wc9): one or several.\nYou can also drag them onto this window. They go to the boxes (the party's + fills the party).",
                                                  "Precisa de arquivos de Pokémon (.pk9, ou .pk* antigos) ou wonder cards (.wc9): um ou vários.\nVocê também pode arrastá-los para a janela. Vão para as boxes (o + do time preenche o time)."));
                if (trash) {  // (last: the one that deletes stays at the edge)
                    ImGui::SameLine(0.0f, gap);
                    const bool can = !st.busy && st.edits.empty() &&
                                     (st.selecting ? !st.marked.empty() : !picked->locked);
                    if (ui::button("##pk_trash", "", ui::ButtonVariant::Secondary, can, ui_design::Icon::Trash, trash_w,
                                   ui_design::sc(28.0f))) {
                        if (st.selecting) wf.ask_remove_marked();
                        else wf.ask_remove(st.sel);
                    }
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        if (st.selecting)
                            ImGui::SetTooltip("%s (%d)", UI_TR("Remove the marked Pokémon", "Remover os Pokémon marcados"),
                                              static_cast<int>(st.marked.size()));
                        else
                            ImGui::SetTooltip("%s", UI_TR("Remove the selected Pokémon", "Remover o Pokémon selecionado"));
                    }
                }
            }

            const float cell_gap = ui_design::sc(6.0f);
            const float cell_w = (cw - cell_gap * 5.0f) / 6.0f;
            const float party_h = (total_h < ui_design::sc(680.0f)) ? ui_design::sc(46.0f) : ui_design::sc(60.0f);
            const ImVec2 party_p = ImGui::GetCursorScreenPos();
            for (int i = 0; i < 6; i++) {
                draw_mon_cell(wf, cb, -1, i, ImVec2(party_p.x + i * (cell_w + cell_gap), party_p.y),
                              cell_w, party_h, icon_budget);
            }
            ImGui::SetCursorScreenPos(ImVec2(party_p.x, party_p.y + party_h + (total_h < ui_design::sc(680.0f) ? ui_design::sc(ui_design::SP_2) : ui_design::sc(ui_design::SP_3))));

            // Compute remaining height for 6x5 Box / Search Grid (leaving 28px bottom status line)
            const std::string note = pk_status_note(st);
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            const float note_h = ImGui::CalcTextSize(note.c_str(), nullptr, false, cw).y;  // (wrapped: PT and ES need two lines)
            if (fonts.caption) ImGui::PopFont();
            const float status_bar_h = std::max(ui_design::sc(28.0f), note_h + ui_design::sc(12.0f));
            const float nav_h = ui_design::sc(34.0f);
            const float grid_avail_h = std::max(ui_design::sc(160.0f), ImGui::GetContentRegionAvail().y - nav_h - status_bar_h - ui_design::sc(8.0f));
            const float cell_h = std::clamp((grid_avail_h - cell_gap * 4.0f) / 5.0f, ui_design::sc(30.0f), ui_design::sc(76.0f));

            if (find.on()) {
                std::vector<PkSlot> hits;
                for (const auto &m : st.save.mons) {
                    auto e = st.edits.find({m.box, m.slot});
                    auto p = st.preview.find({m.box, m.slot});
                    if (pk::found(find, m, e != st.edits.end() ? &e->second : nullptr,
                                  p != st.preview.end() ? &p->second : nullptr)) {
                        hits.push_back({m.box, m.slot});
                    }
                }
                const int n = static_cast<int>(hits.size());
                const int pages = n > 0 ? (n + 29) / 30 : 1;
                if (find_page >= pages) find_page = pages - 1;

                if (ui::button("##find_prev", "<", ui::ButtonVariant::Secondary, pages > 1, std::nullopt, ui_design::sc(36.0f), ui_design::sc(28.0f))) {
                    find_page = (find_page + pages - 1) % pages;
                }
                ImGui::SameLine();
                std::string summary = n > 0 ? (std::to_string(n) + UI_TR(" found", n == 1 ? " encontrado" : " encontrados"))
                                            : std::string(UI_TR("Nothing found", "Nada encontrado"));
                if (pages > 1) summary += " · " + std::to_string(find_page + 1) + "/" + std::to_string(pages);
                const float mid_w = std::max(ui_design::sc(60.0f), cw - ui_design::sc(88.0f));
                const float sw = ImGui::CalcTextSize(summary.c_str()).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (mid_w - sw) * 0.5f));
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(n > 0 ? t.text_primary : t.text_muted, "%s", summary.c_str());
                ImGui::SameLine();
                const float nr = ImGui::GetContentRegionAvail().x;
                if (nr > ui_design::sc(36.0f)) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (nr - ui_design::sc(36.0f)));
                if (ui::button("##find_next", ">", ui::ButtonVariant::Secondary, pages > 1, std::nullopt, ui_design::sc(36.0f), ui_design::sc(28.0f))) {
                    find_page = (find_page + 1) % pages;
                }

                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(6.0f)));
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                ImGui::PushID("found");
                for (int s = 0; s < 30 && find_page * 30 + s < n; s++) {
                    const PkSlot at = hits[static_cast<size_t>(find_page * 30 + s)];
                    draw_mon_cell(wf, cb, at.first, at.second,
                                  ImVec2(gp.x + (s % 6) * (cell_w + cell_gap), gp.y + (s / 6) * (cell_h + cell_gap)),
                                  cell_w, cell_h, icon_budget);
                }
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(gp.x, gp.y + 5.0f * cell_h + 4.0f * cell_gap + ui_design::sc(6.0f)));
            } else {
                const int boxes = std::max(1, st.save.boxes);
                if (ui::button("##box_prev", "<", ui::ButtonVariant::Secondary, boxes > 1, std::nullopt, ui_design::sc(36.0f), ui_design::sc(28.0f))) {
                    wf.set_box(st.box - 1);
                }
                ImGui::SameLine(0.0f, ui_design::sc(8.0f));
                std::vector<pk::Named> bnames;
                bnames.reserve(static_cast<size_t>(boxes));
                for (int b = 0; b < boxes; b++) {
                    int cnt = 0;
                    for (const auto &m : st.save.mons) cnt += (m.box == b ? 1 : 0);
                    bnames.push_back({b, pk_box_label(st.save, b) + " (" + std::to_string(cnt) + ")"});
                }
                int box_val = st.box;
                const float dd_w = std::max(ui_design::sc(120.0f), cw - ui_design::sc(88.0f));
                ImGui::BeginGroup();
                if (pk_dropdown("box", nullptr, dd_w, &box_val, bnames, st.cat, nullptr, true, fonts)) {
                    wf.set_box(box_val);
                }
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, ui_design::sc(8.0f));
                if (ui::button("##box_next", ">", ui::ButtonVariant::Secondary, boxes > 1, std::nullopt, ui_design::sc(36.0f), ui_design::sc(28.0f))) {
                    wf.set_box(st.box + 1);
                }

                ImGui::Dummy(ImVec2(0.0f, ui_design::sc(6.0f)));
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                for (int s = 0; s < st.save.slots; s++) {
                    draw_mon_cell(wf, cb, st.box, s,
                                  ImVec2(gp.x + (s % 6) * (cell_w + cell_gap), gp.y + (s / 6) * (cell_h + cell_gap)),
                                  cell_w, cell_h, icon_budget);
                }
                ImGui::SetCursorScreenPos(ImVec2(gp.x, gp.y + 5.0f * cell_h + 4.0f * cell_gap + ui_design::sc(6.0f)));
            }

            // Bottom backup/status note inside card
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::PushStyleColor(ImGuiCol_Text, st.status_msg.empty() ? t.text_muted
                                                 : st.status_error    ? t.status_danger
                                                                      : t.status_success);
            ImGui::TextWrapped("%s", note.c_str());
            ImGui::PopStyleColor();
            if (fonts.caption) ImGui::PopFont();
        }
    }
    ui::card_end();

    // ===================================================================== RIGHT PANE: Full PKHeX.Core Editor
    if (!stacked) ImGui::SameLine(0.0f, col_gap);
    render_editor_pane(wf, fonts, cb, right_w, std::max(total_h, ui_design::sc(260.0f)), icon_budget);
    render_gift_question(wf);
    render_remove_question(wf);
}

}  // namespace launcher::views
