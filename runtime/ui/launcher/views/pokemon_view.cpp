#include "pokemon_view.h"

#include "../../cjk_font.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../../osk.h"
#include "../components/game_switcher.h"
#include "../components/inputs.h"
#include "../components/primitives.h"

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
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_design::RAD_SM);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, enabled ? t.surface_2 : t.surface_1);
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
    std::snprintf(k.left, sizeof k.left, "%s", k.now);
    std::snprintf(buf, cap, "%s", k.now);

    ImGui::EndDisabled();
    ImGui::PopStyleColor(2);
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
                 bool highlight_bad = false) {
    const auto &t = ui_design::tokens();
    ImGui::PushID(id);
    if (label && label[0]) {
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s", label);
        if (fonts.caption) ImGui::PopFont();
    }

    static char find_buf[48] = "";
    const float h = 28.0f;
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
    dl->AddRectFilled(pos, b, ui_design::to_u32(!enabled ? t.surface_1 : hov ? t.surface_hover : t.surface_2),
                      ui_design::RAD_SM);
    dl->AddRect(pos, b, ui_design::to_u32(foc ? t.focus_ring : hov ? t.border_strong : t.border_subtle),
                ui_design::RAD_SM, 0, foc ? 1.5f : 1.0f);

    const char *cur = shown ? shown->name.c_str() : pk::name_of(opts, *val);
    std::string fallback = "#" + std::to_string(*val);
    if (!cur) cur = (none_label && *val == 0) ? none_label : fallback.c_str();

    const bool has_cat = (shown && shown->category >= 0);
    if (has_cat) {
        draw_category_icon(dl, ImVec2(b.x - 46.0f, pos.y + 7.0f), 14.0f, shown->category);
    }
    ImFont *f = fonts.body ? fonts.body : ImGui::GetFont();
    const float fsz = f->FontSize * ImGui::GetIO().FontGlobalScale;
    ImVec2 tsz = f->CalcTextSizeA(fsz, FLT_MAX, 0.0f, cur);
    dl->PushClipRect(ImVec2(pos.x + 8.0f, pos.y), ImVec2(b.x - (has_cat ? 52.0f : 24.0f), b.y), true);
    const ImVec4 txt_col = !enabled ? t.text_muted : highlight_bad ? t.status_danger : t.text_primary;
    dl->AddText(f, fsz, ImVec2(pos.x + 8.0f, pos.y + (h - tsz.y) * 0.5f), ui_design::to_u32(txt_col), cur);
    dl->PopClipRect();
    if (enabled) {
        const float ax = b.x - 12.0f, ay = pos.y + h * 0.5f;
        dl->AddTriangleFilled(ImVec2(ax - 4.0f, ay - 2.0f), ImVec2(ax + 4.0f, ay - 2.0f),
                              ImVec2(ax, ay + 3.0f), ui_design::to_u32(t.text_muted));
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
    const bool show_search = opts.size() > 30;
    const bool is_move_list = !opts.empty() && opts[0].type >= 0;
    const float lw = std::max(width, is_move_list ? 310.0f : 210.0f);
    const float lh = std::min(300.0f, 18.0f + (show_search ? 38.0f : 0.0f) +
                                          25.0f * static_cast<float>(opts.size() + (none_label ? 1 : 0)));
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float px = std::min(pos.x, std::max(8.0f, ds.x - lw - 8.0f));
    const float py = (b.y + 4.0f + lh > ds.y - 40.0f) ? std::max(8.0f, pos.y - 4.0f - lh) : (b.y + 4.0f);

    ImGui::SetNextWindowPos(ImVec2(px, py));
    ImGui::SetNextWindowSize(ImVec2(lw, lh));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, t.surface_2);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_strong);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 3.0f));
    if (ImGui::BeginPopup("##list")) {
        listed = me;
        listed_at = ImGui::GetFrameCount();
        std::string needle;
        if (show_search) {
            if (ImGui::IsWindowAppearing() && !GImGui->NavCursorVisible) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1.0f);
            ui_input_text("##find", find_buf, sizeof find_buf, 0,
                          UI_TR("Search...", "Buscar..."), UI_TR("Search", "Buscar"));
            needle = pk::fold(find_buf);
        }
        ImGui::BeginChild("##rows", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_NavFlattened);
        static std::string last_needle;
        if (needle != last_needle && !needle.empty()) ImGui::SetScrollY(0.0f);
        last_needle = needle;

        std::vector<int> rows;
        if (none_label && needle.empty()) rows.push_back(-1);
        for (size_t i = 0; i < opts.size(); i++) {
            if (needle.empty() || pk::fold(opts[i].name).find(needle) != std::string::npos) {
                rows.push_back(static_cast<int>(i));
            }
        }
        int sel_row = -1;
        for (size_t k = 0; k < rows.size(); k++) {
            const int v = (rows[k] < 0) ? 0 : opts[static_cast<size_t>(rows[k])].id;
            if (v == *val) {
                sel_row = static_cast<int>(k);
                break;
            }
        }

        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(rows.size()));
        if (ImGui::IsWindowAppearing() && sel_row >= 0) clip.IncludeItemByIndex(sel_row);
        while (clip.Step()) {
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; k++) {
                const int ridx = rows[static_cast<size_t>(k)];
                const int v = (ridx < 0) ? 0 : opts[static_cast<size_t>(ridx)].id;
                ImGui::PushID(k);
                if (k == sel_row) ImGui::PushStyleColor(ImGuiCol_Text, t.cta_primary);
                const char *rtxt = (ridx < 0) ? none_label : opts[static_cast<size_t>(ridx)].name.c_str();
                if (ImGui::Selectable(rtxt, k == sel_row)) {
                    changed = (v != *val);
                    *val = v;
                    ImGui::CloseCurrentPopup();
                }
                if (k == sel_row) ImGui::PopStyleColor();

                if (ridx >= 0 && opts[static_cast<size_t>(ridx)].type >= 0) {
                    const pk::Named &mv = opts[static_cast<size_t>(ridx)];
                    const char *ty = pk::name_of(cat.types, mv.type);
                    std::string pp = std::to_string(mv.pp) + " PP";
                    float max_ty_w = ImGui::CalcTextSize("Fighting").x;
                    for (const auto &tp : cat.types) {
                        max_ty_w = std::max(max_ty_w, ImGui::CalcTextSize(tp.name.c_str()).x);
                    }
                    ImVec2 ra = ImGui::GetItemRectMin(), rb = ImGui::GetItemRectMax();
                    const float ty_x = rb.x - ImGui::CalcTextSize("88 PP").x - 10.0f - max_ty_w;
                    const float ty_y = (ra.y + rb.y - ImGui::GetTextLineHeight()) * 0.5f;
                    ImDrawList *wl = ImGui::GetWindowDrawList();
                    wl->AddText(ImVec2(rb.x - ImGui::CalcTextSize(pp.c_str()).x - 4.0f, ty_y),
                                ui_design::to_u32(t.text_muted), pp.c_str());
                    if (ty) wl->AddText(ImVec2(ty_x, ty_y), pk_type_color(mv.type), ty);
                    draw_category_icon(wl, ImVec2(ty_x - 30.0f, (ra.y + rb.y) * 0.5f - 7.0f), 14.0f, mv.category);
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
    const float w = tsz.x + 18.0f;
    const float h = 24.0f;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    const bool clicked = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const bool hov = ImGui::IsItemHovered();
    const bool foc = ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
    const ImVec4 fill = active ? ImVec4(accent_col.x, accent_col.y, accent_col.z, 0.22f)
                               : (hov ? t.surface_hover : t.surface_2);
    dl->AddRectFilled(pos, b, ui_design::to_u32(fill), h * 0.5f);
    dl->AddRect(pos, b, ui_design::to_u32(foc ? t.focus_ring : active ? accent_col : t.border_subtle),
                h * 0.5f, 0, foc ? 1.5f : 1.0f);
    dl->AddText(ImVec2(pos.x + 9.0f, pos.y + (h - tsz.y) * 0.5f),
                ui_design::to_u32(active ? accent_col : hov ? t.text_primary : t.text_secondary), text.c_str());
    return clicked;
}

void draw_mon_cell(PokemonWorkflow &wf, const PokemonViewCallbacks &cb, int box, int slot,
                   ImVec2 pos, float w, float h, int &icon_budget) {
    const auto &st = wf.state();
    const auto &t = ui_design::tokens();
    const pk::Mon *m = st.save.at(box, slot);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    if (!m) {
        dl->AddRectFilled(pos, b, ui_design::to_u32(t.surface_1), ui_design::RAD_SM);
        dl->AddRect(pos, b, ui_design::to_u32(ImVec4(1.0f, 1.0f, 1.0f, 0.04f)), ui_design::RAD_SM, 0, 1.0f);
        return;
    }

    const PkSlot at(box, slot);
    auto e = st.edits.find(at);
    auto pv = st.preview.find(at);
    const bool selected = st.has_sel && st.sel == at;
    const bool shiny = (e != st.edits.end()) ? e->second.shiny : m->v.shiny;
    const bool legal = (pv != st.preview.end()) ? pv->second.legal : m->legal;

    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(box * 100 + slot);
    if (ui_invisible_button("##mon", ImVec2(w, h), ImGuiButtonFlags_EnableNav)) {
        wf.select_mon(at);
    }
    const bool hov = ImGui::IsItemHovered();
    const bool foc = ImGui::IsItemFocused();
    ImGui::PopID();

    const ImVec4 bg = selected ? ImVec4(t.cta_primary.x, t.cta_primary.y, t.cta_primary.z, 0.20f)
                               : (hov ? t.surface_hover : t.surface_2);
    dl->AddRectFilled(pos, b, ui_design::to_u32(bg), ui_design::RAD_SM);
    const ImVec4 border = foc ? t.focus_ring : selected ? t.cta_primary : (hov ? t.border_strong : t.border_subtle);
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::RAD_SM, 0, (selected || foc) ? 1.6f : 1.0f);

    const float isz = std::min(w - 4.0f, h + 10.0f);
    dl->PushClipRect(pos, b, true);
    draw_mon_icon(dl, cb, *m, shiny, ImVec2(pos.x + (w - isz) * 0.5f, pos.y + h - isz - 1.0f), isz, icon_budget);
    dl->PopClipRect();

    if (shiny && !m->egg) draw_sparkle(dl, ImVec2(b.x - 10.0f, pos.y + 10.0f), 5.5f, ui_design::to_u32(t.cta_primary));
    if (!legal && !m->egg) dl->AddCircleFilled(ImVec2(pos.x + 9.0f, pos.y + 9.0f), 3.8f, ui_design::to_u32(t.status_danger));
    if (e != st.edits.end()) dl->AddCircleFilled(ImVec2(b.x - 9.0f, b.y - 9.0f), 3.8f, ui_design::to_u32(t.cta_primary));

    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s · %s %d · %s",
                          pk_shown_name(*m, (e != st.edits.end()) ? e->second.nickname : m->v.nickname),
                          UI_TR("Lv.", "Nv."),
                          (e != st.edits.end()) ? e->second.level : m->v.level,
                          box < 0 ? UI_TR("Party", "Time") : pk_box_label(st.save, box).c_str());
    }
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

        // ---- Header (icon + name + types + legality badge)
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 hpos = ImGui::GetCursorScreenPos();
        const float cw = ImGui::GetContentRegionAvail().x;
        draw_mon_icon(dl, cb, *base, v.shiny, ImVec2(hpos.x, hpos.y), 68.0f, icon_budget);

        // Reserve space for the right-aligned legality badge so title/type pills never collide at 960px.
        float badge_reserved = 0.0f;
        const char *leg_lbl = nullptr;
        ui::SemanticTone leg_tone = ui::SemanticTone::Neutral;
        if (!base->egg) {
            leg_lbl = waiting   ? UI_TR("Checking...", "Verificando...")
                    : now.legal ? UI_TR("Legal", "Legal")
                                : UI_TR("Not legal", "Ilegal");
            leg_tone = waiting   ? ui::SemanticTone::Neutral
                     : now.legal ? ui::SemanticTone::Success
                                 : ui::SemanticTone::Danger;
            badge_reserved = ImGui::CalcTextSize(leg_lbl).x + 28.0f;
        }
        const float hdr_right_limit = hpos.x + cw - badge_reserved;

        ImGui::SetCursorScreenPos(ImVec2(hpos.x + 78.0f, hpos.y + 4.0f));
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        const char *shown_nm = pk_shown_name(*base, v.nickname);
        ImGui::TextColored(t.text_primary, "%s", shown_nm);
        if (fonts.h2) ImGui::PopFont();

        // Type pills (clipped cleanly before legality badge)
        float tx = ImGui::GetItemRectMax().x + 10.0f;
        const float ty = hpos.y + 7.0f;
        dl->PushClipRect(ImVec2(hpos.x + 78.0f, hpos.y), ImVec2(std::max(hpos.x + 120.0f, hdr_right_limit), hpos.y + 34.0f), true);
        for (size_t k = 0; k < now.types.size() && !base->egg; k++) {
            const char *tn = pk::name_of(st.cat.types, now.types[k]);
            if (!tn) continue;
            ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
            const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
            ImVec2 tsz = cf->CalcTextSizeA(cfsz, FLT_MAX, 0.0f, tn);
            if (tx + tsz.x + 14.0f > hdr_right_limit) break;
            dl->AddRectFilled(ImVec2(tx, ty), ImVec2(tx + tsz.x + 14.0f, ty + 20.0f),
                              pk_type_color(now.types[k]), 10.0f);
            dl->AddText(cf, cfsz, ImVec2(tx + 7.0f, ty + (20.0f - tsz.y) * 0.5f),
                        IM_COL32(16, 20, 28, 255), tn);
            tx += tsz.x + 20.0f;
        }
        dl->PopClipRect();

        // Legality badge right-aligned
        if (!base->egg && leg_lbl) {
            const float bw = ImGui::CalcTextSize(leg_lbl).x + 22.0f;
            ImGui::SetCursorScreenPos(ImVec2(hpos.x + cw - bw, hpos.y + 6.0f));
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
        ImGui::SetCursorScreenPos(ImVec2(hpos.x + 78.0f, hpos.y + 36.0f));
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::PushTextWrapPos(hpos.x + cw);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", sub);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        if (fonts.caption) ImGui::PopFont();

        ImGui::SetCursorScreenPos(ImVec2(hpos.x, hpos.y + 74.0f));
        ui::divider(ui_design::SP_2);

        // ---- Scrollable Form Body (reserves 52px footer for Undo/Save buttons)
        const float footer_h = 52.0f;
        const float body_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - footer_h);
        ImGui::BeginChild("##pk_form_scroll", ImVec2(0.0f, body_h), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NavFlattened);

        const float fcw = ImGui::GetContentRegionAvail().x;
        const float col_gap = 12.0f;
        const float c2 = std::max(120.0f, (fcw - col_gap) * 0.5f);

        // Row 1: Nickname | Level | Shiny (aligned label baseline + matched control midline at every resolution)
        const float lvl_w = (fcw < 420.0f) ? 72.0f : 88.0f;
        const char *shiny_lbl = UI_TR("Shiny", "Shiny");
        float shiny_lbl_w = 0.0f;
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        shiny_lbl_w = ImGui::CalcTextSize(shiny_lbl).x;
        if (fonts.caption) ImGui::PopFont();
        const float shiny_w = std::max(52.0f, std::ceil(shiny_lbl_w) + 6.0f);
        const float ctrl_h = ImGui::GetTextLineHeight() + 10.0f;  // Matches pk_text_field (FramePadding.y = 5.0f)
        const float toggle_off_y = std::max(0.0f, std::floor((ctrl_h - 20.0f) * 0.5f));

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(col_gap * 0.5f, 2.0f));
        if (ImGui::BeginTable("##pk_row1", 3, ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("##pk_c_nick", ImGuiTableColumnFlags_WidthStretch);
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
            ImGui::TextColored(t.text_muted, "%s", UI_TR("Level", "Nível"));
            ImGui::TableSetColumnIndex(2);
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
            pk_number_field("##level", -FLT_MIN, &v.level, 1, 100, en, UI_TR("Level", "Nível"));
            ImGui::TableSetColumnIndex(2);
            if (toggle_off_y > 0.0f) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + toggle_off_y);
            ui::toggle_switch("##shiny", &v.shiny, en);

            ImGui::EndTable();
        }
        ImGui::PopStyleVar();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

        // Row 2: Nature | Mint Nature
        ImGui::BeginGroup();
        int nature = v.nature;
        if (pk_dropdown("nature", UI_TR("Nature", "Natureza"), c2, &nature, st.cat.natures, st.cat, nullptr, en, fonts)) {
            if (v.stat_nature == v.nature) v.stat_nature = nature;
            v.nature = nature;
        }
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, col_gap);
        ImGui::BeginGroup();
        pk_dropdown("mint", UI_TR("Nature for stats (mint)", "Natureza dos status (mint)"), c2,
                    &v.stat_nature, st.cat.natures, st.cat, nullptr, en, fonts);
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

        // Row 3: Ability | Held Item
        std::vector<pk::Named> abilities;
        for (int k = 0; k < 3; k++) {
            const char *an = pk::name_of(st.cat.abilities, now.abilities[k]);
            if (k == 1 && now.abilities[1] == now.abilities[0] && v.ability_slot != 1) continue;
            abilities.push_back({k, std::string(an ? an : "?") + (k == 2 ? UI_TR(" (hidden)", " (oculta)") : "")});
        }
        ImGui::BeginGroup();
        pk_dropdown("ability", UI_TR("Ability", "Habilidade"), c2, &v.ability_slot, abilities, st.cat, nullptr, en, fonts);
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, col_gap);
        ImGui::BeginGroup();
        pk_dropdown("item", UI_TR("Held item", "Item"), c2, &v.item, st.cat.items, st.cat, UI_TR("None", "Nenhum"), en, fonts);
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

        // Row 4: Tera Type | Ball
        ImGui::BeginGroup();
        pk_dropdown("tera", UI_TR("Tera Type", "Tera Type"), c2, &v.tera, st.cat.types, st.cat, nullptr,
                    en && base->tera_editable, fonts);
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, col_gap);
        ImGui::BeginGroup();
        pk_dropdown("ball", UI_TR("Ball", "Bola"), c2, &v.ball, st.cat.balls, st.cat, nullptr, en, fonts);
        ImGui::EndGroup();

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));

        // Row 5: Moves + "Show illegal moves" toggle
        if (fonts.caption) ImGui::PushFont(fonts.caption);
        ImGui::TextColored(t.text_muted, "%s", UI_TR("Moves", "Golpes"));
        const char *im_lbl = UI_TR("Show illegal moves", "Mostrar golpes ilegais");
        const float im_w = ImGui::CalcTextSize(im_lbl).x + 50.0f;
        ImGui::SameLine();
        const float rem_m = ImGui::GetContentRegionAvail().x;
        if (rem_m > im_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem_m - im_w));
        ImGui::TextColored(st.show_illegal_moves ? t.status_danger : t.text_muted, "%s", im_lbl);
        if (fonts.caption) ImGui::PopFont();
        ImGui::SameLine(0.0f, 6.0f);
        bool show_ill = st.show_illegal_moves;
        if (ui::toggle_switch("##illegal_moves", &show_ill, true)) {
            wf.set_show_illegal_moves(show_ill);
        }

        for (int k = 0; k < 4; k++) {
            if (k & 1) ImGui::SameLine(0.0f, col_gap);
            char mid[12];
            std::snprintf(mid, sizeof mid, "move%d", k);
            std::vector<pk::Named> moves;
            for (const auto &m : st.cat.moves) {
                bool dup = false;
                for (int i = 0; i < 4; i++) dup |= (i != k && v.moves[i] == m.id);
                if (!dup && (st.show_illegal_moves || now.can_learn(m.id))) moves.push_back(m);
            }
            const pk::Named *cur_m = pk::entry_of(st.cat.moves, v.moves[k]);
            const bool bad_move = (v.moves[k] != 0 && !waiting && !base->egg && !now.can_learn(v.moves[k]));
            ImGui::BeginGroup();
            pk_dropdown(mid, nullptr, c2, &v.moves[k], moves, st.cat, "—", en, fonts, cur_m, bad_move);
            ImGui::EndGroup();
        }

        ImGui::Dummy(ImVec2(0.0f, ui_design::SP_3));

        // Row 6: IVs / EVs / Stats 6-column grid with clickable Mint nature headers
        const bool compact_grid = (fcw < 430.0f);
        const float lab_w = compact_grid ? 38.0f : 46.0f;
        const float act_w = compact_grid ? 54.0f : 64.0f;
        const float stat_w = std::max(36.0f, (fcw - lab_w - act_w - 6.0f) / 6.0f);
        const ImVec2 grid_p = ImGui::GetCursorScreenPos();
        ImDrawList *gdl = ImGui::GetWindowDrawList();

        int total_evs = 0;
        const int nat_up = pk::nature_up(v.stat_nature);
        const int nat_down = pk::nature_down(v.stat_nature);

        for (int k = 0; k < 6; k++) {
            const float sx = grid_p.x + lab_w + k * stat_w;
            std::string nm = std::string(pk_stat_tr(k)) + (k && k == nat_up ? " +" : k && k == nat_down ? " -" : "");
            bool hdr_hot = false;
            if (k > 0 && en) {
                char hid[12];
                std::snprintf(hid, sizeof hid, "##st%d", k);
                ImGui::SetCursorScreenPos(ImVec2(sx, grid_p.y));
                const bool hit = ui_invisible_button(hid, ImVec2(stat_w - 6.0f, 18.0f),
                                                     ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
                hdr_hot = ImGui::IsItemHovered();
                if (hit) {
                    v.stat_nature = pk::nature_click(v.stat_nature, k, !ImGui::IsMouseReleased(ImGuiMouseButton_Right));
                }
                if (hdr_hot) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s",
                                      UI_TR("Left click: raise (+) · right click: lower (-)\nChanges the nature for stats (mint)",
                                            "Botão esquerdo: aumenta (+) · direito: diminui (-)\nMuda a natureza dos status (mint)"));
                }
            }
            const ImVec4 ncol = (k && k == nat_up) ? t.status_success
                              : (k && k == nat_down) ? t.status_danger
                              : hdr_hot ? t.text_primary : t.text_muted;
            ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
            const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
            gdl->AddText(cf, cfsz, ImVec2(sx + 2.0f, grid_p.y + 1.0f), ui_design::to_u32(ncol), nm.c_str());

            char iv_id[12], ev_id[12];
            std::snprintf(iv_id, sizeof iv_id, "##iv%d", k);
            ImGui::SetCursorScreenPos(ImVec2(sx, grid_p.y + 20.0f));
            pk_number_field(iv_id, stat_w - 6.0f, &v.ivs[k], 0, 31, en, "IV");

            std::snprintf(ev_id, sizeof ev_id, "##ev%d", k);
            ImGui::SetCursorScreenPos(ImVec2(sx, grid_p.y + 52.0f));
            pk_number_field(ev_id, stat_w - 6.0f, &v.evs[k], 0, pk::ev_cap(v.evs, k), en, "EV");
            if (en && ImGui::IsItemHovered()) {
                const int cap = pk::ev_cap(v.evs, k);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && v.evs[k] != cap) {
                    v.evs[k] = cap;
                    if (ImGuiInputTextState *its = ImGui::GetInputTextState(ImGui::GetID(ev_id))) {
                        its->ReloadUserBufAndSelectAll();
                    }
                }
                if (v.evs[k] != cap) {
                    ImGui::SetTooltip(UI_TR("Right click: %d, the most that fits", "Botão direito: %d, o máximo que cabe"), cap);
                }
            }
            total_evs += v.evs[k];

            char sbuf[16];
            std::snprintf(sbuf, sizeof sbuf, "%d", now.stats[k]);
            ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
            const float bfsz = bf->FontSize * ImGui::GetIO().FontGlobalScale;
            gdl->AddText(bf, bfsz, ImVec2(sx + 6.0f, grid_p.y + 86.0f),
                         ui_design::to_u32(now.stats[k] != base->stats[k] ? t.cta_primary : t.text_primary), sbuf);
        }

        // Row labels (IVs / EVs / Stats) + Max / Clear / EV total
        ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
        const float cfsz = cf->FontSize * ImGui::GetIO().FontGlobalScale;
        gdl->AddText(cf, cfsz, ImVec2(grid_p.x, grid_p.y + 25.0f), ui_design::to_u32(t.text_secondary), UI_TR("IVs", "IVs"));
        gdl->AddText(cf, cfsz, ImVec2(grid_p.x, grid_p.y + 57.0f), ui_design::to_u32(t.text_secondary), UI_TR("EVs", "EVs"));
        gdl->AddText(cf, cfsz, ImVec2(grid_p.x, grid_p.y + 87.0f), ui_design::to_u32(t.text_secondary), UI_TR("Stats", "Status"));

        const float ax = grid_p.x + fcw - act_w;
        ImGui::SetCursorScreenPos(ImVec2(ax, grid_p.y + 20.0f));
        if (ui::button("##max_ivs", UI_TR("Max", "Máx"), ui::ButtonVariant::Secondary, en, std::nullopt, act_w, 26.0f)) {
            for (int &iv : v.ivs) iv = 31;
        }
        ImGui::SetCursorScreenPos(ImVec2(ax, grid_p.y + 52.0f));
        if (ui::button("##clear_evs", UI_TR("Clear", "Zerar"), ui::ButtonVariant::Secondary, en, std::nullopt, act_w, 26.0f)) {
            for (int &ev : v.evs) ev = 0;
        }
        char ev_tot[24];
        std::snprintf(ev_tot, sizeof ev_tot, "%d/510", total_evs);
        const ImVec4 tot_col = (total_evs > 510) ? t.status_danger
                             : (total_evs == 510) ? t.cta_primary : t.text_muted;
        gdl->AddText(cf, cfsz, ImVec2(ax + 4.0f, grid_p.y + 87.0f), ui_design::to_u32(tot_col), ev_tot);

        ImGui::SetCursorScreenPos(ImVec2(grid_p.x, grid_p.y + 114.0f));
        ImGui::Dummy(ImVec2(1.0f, 4.0f));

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

        // Apply form edits back to workflow (triggers 350ms debounced PKHeX legality preview)
        if (!(v == before)) {
            wf.set_edit(st.sel, v);
        }

        // ---- Action Footer (Undo this one | Undo all | Save)
        ui::divider(ui_design::SP_2);
        const size_t edit_n = st.edits.size();
        const bool has_cur_edit = (st.edits.count(st.sel) > 0);
        if (ui::button("##pk_undo", UI_TR("Undo this one", "Desfazer este"),
                       ui::ButtonVariant::Secondary, has_cur_edit && !saving, ui_design::Icon::Refresh)) {
            wf.undo_slot(st.sel);
        }
        if (edit_n > 1) {
            ImGui::SameLine(0.0f, ui_design::SP_2);
            if (ui::button("##pk_undo_all", UI_TR("Undo all", "Desfazer tudo"),
                           ui::ButtonVariant::Ghost, !saving)) {
                wf.undo_all();
            }
        }

        char save_lbl[64];
        if (saving) std::snprintf(save_lbl, sizeof save_lbl, "%s", UI_TR("Saving...", "Salvando..."));
        else if (edit_n > 1) std::snprintf(save_lbl, sizeof save_lbl, UI_TR("Save %d Pokémon", "Salvar %d Pokémon"), static_cast<int>(edit_n));
        else std::snprintf(save_lbl, sizeof save_lbl, "%s", UI_TR("Save", "Salvar"));

        const float save_w = std::clamp(ImGui::CalcTextSize(save_lbl).x + 48.0f, 110.0f, 190.0f);
        ImGui::SameLine();
        const float srem = ImGui::GetContentRegionAvail().x;
        if (srem > save_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (srem - save_w));
        const bool can_save = (edit_n > 0 && !st.busy && !waiting && st.refused.empty());
        if (ui::button("##pk_save", save_lbl, ui::ButtonVariant::Primary, can_save, ui_design::Icon::Check, save_w, 36.0f)) {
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
    (void)lst;

    if (cb.kick_icons) cb.kick_icons();
    wf.poll();

    const auto &st = wf.state();
    const bool is_scarlet = (st.slot == GameSlot::Scarlet);
    int icon_budget = 6;  // Throttle GPU icon uploads to 6/frame for silky 60fps scrolling

    static char find_buf[48] = "";
    static bool find_shiny = false;
    static bool find_illegal = false;
    static int find_page = 0;

    const float total_w = ImGui::GetContentRegionAvail().x;
    const float total_h = ImGui::GetContentRegionAvail().y;
    const float col_gap = ui_design::SP_4;
    const float left_w = std::clamp(total_w * 0.43f, 340.0f, 520.0f);
    const float right_w = std::max(320.0f, total_w - left_w - col_gap);

    // ===================================================================== LEFT PANE: Party + Search + Boxes
    if (ui::card_begin("##pk_boxes_card", ImVec2(left_w, total_h), ui_design::game_accent(is_scarlet),
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // Header row: Pokémon title + independent Violet/Scarlet switcher
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Pokémon", "Pokémon"));
        if (fonts.h2) ImGui::PopFont();

        ImGui::SameLine();
        const float sw_w = (left_w < 400.0f) ? 176.0f : 210.0f;
        const float rem = ImGui::GetContentRegionAvail().x;
        if (rem > sw_w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - sw_w));
        ImGui::BeginChild("##pk_slot_sw_box", ImVec2(sw_w, 34.0f), false,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        GameSlot cur_slot = st.slot;
        const bool lock_switch = (st.busy && st.active_job == PokemonJobKind::Apply);
        if (ui::game_switcher("##pk_slot_sw", &cur_slot, !lock_switch, true)) {
            osk_cancel();
            find_buf[0] = '\0';
            find_shiny = false;
            find_illegal = false;
            find_page = 0;
            wf.select_slot(cur_slot);
            wf.poll();
        }
        ImGui::EndChild();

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

            // Filter chips (Shiny, Not legal, Clear)
            int shinies = 0, illegals = 0;
            for (const auto &m : st.save.mons) {
                if (!m.egg && m.v.shiny) shinies++;
                if (!m.egg && !m.legal) illegals++;
            }
            if (filter_chip("##pk_f_shiny", UI_TR("Shiny", "Shiny"), shinies, find_shiny, t.cta_primary)) {
                find_shiny = !find_shiny;
                find_page = 0;
            }
            ImGui::SameLine(0.0f, ui_design::SP_2);
            if (filter_chip("##pk_f_illegal", UI_TR("Not legal", "Ilegais"), illegals, find_illegal, t.status_danger)) {
                find_illegal = !find_illegal;
                find_page = 0;
            }
            if (was_on) {
                ImGui::SameLine(0.0f, ui_design::SP_2);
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

            ImGui::Dummy(ImVec2(0.0f, ui_design::SP_2));

            // PARTY 6-slot strip
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            ImGui::TextColored(t.cta_primary, "%s", UI_TR("PARTY", "TIME"));
            if (fonts.caption) ImGui::PopFont();

            const float cell_gap = 6.0f;
            const float cell_w = (cw - cell_gap * 5.0f) / 6.0f;
            const float party_h = 62.0f;
            const ImVec2 party_p = ImGui::GetCursorScreenPos();
            for (int i = 0; i < 6; i++) {
                draw_mon_cell(wf, cb, -1, i, ImVec2(party_p.x + i * (cell_w + cell_gap), party_p.y),
                              cell_w, party_h, icon_budget);
            }
            ImGui::SetCursorScreenPos(ImVec2(party_p.x, party_p.y + party_h + ui_design::SP_3));

            // Compute remaining height for 6x5 Box / Search Grid (leaving 34px bottom status line)
            const float status_bar_h = 34.0f;
            const float nav_h = 34.0f;
            const float grid_avail_h = std::max(210.0f, ImGui::GetContentRegionAvail().y - nav_h - status_bar_h - 10.0f);
            const float cell_h = std::clamp((grid_avail_h - cell_gap * 4.0f) / 5.0f, 44.0f, 76.0f);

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

                if (ui::button("##find_prev", "<", ui::ButtonVariant::Secondary, pages > 1, std::nullopt, 36.0f, 28.0f)) {
                    find_page = (find_page + pages - 1) % pages;
                }
                ImGui::SameLine();
                std::string summary = n > 0 ? (std::to_string(n) + UI_TR(" found", n == 1 ? " encontrado" : " encontrados"))
                                            : std::string(UI_TR("Nothing found", "Nada encontrado"));
                if (pages > 1) summary += " · " + std::to_string(find_page + 1) + "/" + std::to_string(pages);
                const float mid_w = std::max(60.0f, cw - 88.0f);
                const float sw = ImGui::CalcTextSize(summary.c_str()).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (mid_w - sw) * 0.5f));
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(n > 0 ? t.text_primary : t.text_muted, "%s", summary.c_str());
                ImGui::SameLine();
                const float nr = ImGui::GetContentRegionAvail().x;
                if (nr > 36.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (nr - 36.0f));
                if (ui::button("##find_next", ">", ui::ButtonVariant::Secondary, pages > 1, std::nullopt, 36.0f, 28.0f)) {
                    find_page = (find_page + 1) % pages;
                }

                ImGui::Dummy(ImVec2(0.0f, 6.0f));
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                ImGui::PushID("found");
                for (int s = 0; s < 30 && find_page * 30 + s < n; s++) {
                    const PkSlot at = hits[static_cast<size_t>(find_page * 30 + s)];
                    draw_mon_cell(wf, cb, at.first, at.second,
                                  ImVec2(gp.x + (s % 6) * (cell_w + cell_gap), gp.y + (s / 6) * (cell_h + cell_gap)),
                                  cell_w, cell_h, icon_budget);
                }
                ImGui::PopID();
                ImGui::SetCursorScreenPos(ImVec2(gp.x, gp.y + 5.0f * cell_h + 4.0f * cell_gap + 6.0f));
            } else {
                const int boxes = std::max(1, st.save.boxes);
                if (ui::button("##box_prev", "<", ui::ButtonVariant::Secondary, boxes > 1, std::nullopt, 36.0f, 28.0f)) {
                    wf.set_box(st.box - 1);
                }
                ImGui::SameLine(0.0f, 8.0f);
                std::vector<pk::Named> bnames;
                bnames.reserve(static_cast<size_t>(boxes));
                for (int b = 0; b < boxes; b++) {
                    int cnt = 0;
                    for (const auto &m : st.save.mons) cnt += (m.box == b ? 1 : 0);
                    bnames.push_back({b, pk_box_label(st.save, b) + " (" + std::to_string(cnt) + ")"});
                }
                int box_val = st.box;
                const float dd_w = std::max(120.0f, cw - 88.0f);
                ImGui::BeginGroup();
                if (pk_dropdown("box", nullptr, dd_w, &box_val, bnames, st.cat, nullptr, true, fonts)) {
                    wf.set_box(box_val);
                }
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, 8.0f);
                if (ui::button("##box_next", ">", ui::ButtonVariant::Secondary, boxes > 1, std::nullopt, 36.0f, 28.0f)) {
                    wf.set_box(st.box + 1);
                }

                ImGui::Dummy(ImVec2(0.0f, 6.0f));
                const ImVec2 gp = ImGui::GetCursorScreenPos();
                for (int s = 0; s < st.save.slots; s++) {
                    draw_mon_cell(wf, cb, st.box, s,
                                  ImVec2(gp.x + (s % 6) * (cell_w + cell_gap), gp.y + (s / 6) * (cell_h + cell_gap)),
                                  cell_w, cell_h, icon_budget);
                }
                ImGui::SetCursorScreenPos(ImVec2(gp.x, gp.y + 5.0f * cell_h + 4.0f * cell_gap + 6.0f));
            }

            // Bottom backup/status note inside card
            if (fonts.caption) ImGui::PushFont(fonts.caption);
            if (!st.status_msg.empty()) {
                ImGui::TextColored(st.status_error ? t.status_danger : t.status_success, "%s", st.status_msg.c_str());
            } else {
                ImGui::TextColored(t.text_muted, "%s",
                                   UI_TR("A backup is made before every save · legality by PKHeX.Core",
                                         "Um backup é feito antes de cada gravação · legalidade pelo PKHeX.Core"));
            }
            if (fonts.caption) ImGui::PopFont();
        }
    }
    ui::card_end();

    // ===================================================================== RIGHT PANE: Full PKHeX.Core Editor
    ImGui::SameLine(0.0f, col_gap);
    render_editor_pane(wf, fonts, cb, right_w, total_h, icon_budget);
}

}  // namespace launcher::views
