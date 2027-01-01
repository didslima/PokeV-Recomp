#include "battle_view.h"

#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../../option_rows.h"
#include "../../battle_poll.h"
#include "../components/dialogs.h"
#include "../components/primitives.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <cmath>
#include <cstdio>

extern "C" {
#include "settings.h"
}

namespace launcher::views {

namespace {

// A small five-pointed star (the fonts have no glyph for one), for a past day's winner.
void draw_winner_star(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {
    ImVec2 p[10];
    for (int i = 0; i < 10; i++) {
        const float a = -1.5707963f + i * 0.6283185f, d = (i & 1) ? r * 0.45f : r;
        p[i] = ImVec2(c.x + std::cos(a) * d, c.y + std::sin(a) * d);
    }
    for (int i = 0; i < 10; i++) dl->AddTriangleFilled(c, p[i], p[(i + 1) % 10], col);
}

// Whole percents that add up to 100.
void battle_percent(const BattleDay &d, int *a, int *b) {
    const long long total = static_cast<long long>(d.votes_a) + d.votes_b;
    *a = total ? static_cast<int>((d.votes_a * 100LL + total / 2) / total) : 0;
    *b = total ? 100 - *a : 0;
}

// A square button with just an icon, named by its tooltip.
bool icon_button(const char *id, ui_design::Icon icon, const char *tip, bool enabled = true) {
    const auto &t = ui_design::tokens();
    const float side = ui_design::sc(28.0f);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + side, a.y + side);
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ui_invisible_button(id, ImVec2(side, side), ImGuiButtonFlags_EnableNav);
    ImGui::EndDisabled();
    const bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (hov && enabled) dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_hover), ui_design::sc(ui_design::RAD_SM));
    if (foc) ui::draw_focus_ring(dl, a, b, ui_design::sc(ui_design::RAD_SM));
    ui_design::draw_icon(dl, icon, ImVec2(a.x + side * 0.5f, a.y + side * 0.5f), ui_design::sc(14.0f),
                         ui_design::to_u32(!enabled ? t.text_disabled : hov ? t.text_primary : t.text_secondary));
    if (hov) ImGui::SetTooltip("%s", tip);
    return clicked;
}

// Text slanted by shearing its quads (the fonts have no italic): the name the player voted for.
void add_text_slanted(ImDrawList *dl, ImVec2 p, ImU32 col, const char *text, bool slanted) {
    const int from = dl->VtxBuffer.Size;
    dl->AddText(p, col, text);
    const float base = p.y + ImGui::GetTextLineHeight();
    for (int i = from; slanted && i < dl->VtxBuffer.Size; i++)
        dl->VtxBuffer[i].pos.x += (base - dl->VtxBuffer[i].pos.y) * 0.22f;
}

// The time left, after a little clock.
void time_left(int seconds) {
    const float h = ImGui::GetTextLineHeight(), r = h * 0.40f;
    const ImU32 col = ui_design::to_u32(ui_design::tokens().text_muted);
    const ImVec2 p = ImGui::GetCursorScreenPos(), c(p.x + r + 1.0f, p.y + h * 0.5f);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float sw = ui_design::scf(1.2f);
    dl->AddCircle(c, r, col, 16, sw);
    dl->AddLine(c, ImVec2(c.x, c.y - r * 0.6f), col, sw);
    dl->AddLine(c, ImVec2(c.x + r * 0.5f, c.y), col, sw);
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(r * 2.0f + 2.0f, h));
    ImGui::SameLine(0.0f, ui_design::sc(4.0f));
    ImGui::TextColored(ui_design::tokens().text_muted, "%dh %02dmin", seconds / 3600, seconds / 60 % 60);
    ImGui::EndGroup();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", UI_TR("Time left", "Tempo restante"));
}

// The panel's content: the vote or today's result, then the past days. True: "never show" was asked for.
bool render_battle_panel(const ui_design::FontSet &fonts, const BattleSnapshot &s) {
    const auto &t = ui_design::tokens();
    if (fonts.h2) ImGui::PushFont(fonts.h2);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Daily Poll", "Enquete do dia"));
    if (fonts.h2) ImGui::PopFont();

    const float gap = ui_design::sc(ui_design::SP_2), side = ui_design::sc(28.0f);
    bool never = false;
    ui::align_right(side * 2.0f + gap);
    if (icon_button("##battle_refresh", ui_design::Icon::Refresh, UI_TR("Refresh", "Atualizar"), !s.busy)) battle_poll_refresh();
    ImGui::SameLine(0.0f, gap);
    if (icon_button("##battle_never", ui_design::Icon::Close, UI_TR("Never show", "Nunca mostrar"))) never = true;

    const BattleDay &d = s.today;
    const float w = ImGui::GetContentRegionAvail().x;
    if (!s.mine) {
        const char *vs = "vs";
        const float vsw = ImGui::CalcTextSize(vs).x;
        const float bw = std::floor((w - vsw - gap * 4.0f) * 0.5f);
        if (ui::button("##battle_a", d.name_a, ui::ButtonVariant::Secondary, !s.busy, std::nullopt, bw))
            battle_poll_vote(1);
        ImGui::SameLine(0.0f, gap * 2.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(t.text_muted, "%s", vs);
        ImGui::SameLine(0.0f, gap * 2.0f);
        if (ui::button("##battle_b", d.name_b, ui::ButtonVariant::Secondary, !s.busy, std::nullopt, bw))
            battle_poll_vote(2);
    } else {
        int pa, pb;
        battle_percent(d, &pa, &pb);
        const ImU32 lead = ui_design::to_u32(t.scarlet_accent), text = ui_design::to_u32(t.text_secondary);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float line = ImGui::GetTextLineHeight();

        // Names (the leader's in scarlet), the bar, the percentages
        ImVec2 p = ImGui::GetCursorScreenPos();
        add_text_slanted(dl, p, pa > pb ? lead : text, d.name_a, s.mine == 1);
        // (room for the slant at the right edge)
        add_text_slanted(dl, ImVec2(p.x + w - ImGui::CalcTextSize(d.name_b).x - (s.mine == 2 ? line * 0.22f : 0.0f), p.y),
                         pb > pa ? lead : text, d.name_b, s.mine == 2);
        ImGui::Dummy(ImVec2(w, line));
        p = ImGui::GetCursorScreenPos();
        const float h = ui_design::sc(14.0f), r = h * 0.5f;
        const float split = std::floor(w * pa / 100.0f);
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ui_design::to_u32(t.surface_2), r);
        if (split > 0.0f)
            dl->AddRectFilled(p, ImVec2(p.x + split, p.y + h), pa > pb ? lead : ui_design::to_u32(t.border_accent), r,
                              pa == 100 ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersLeft);
        if (w - split > 0.0f && pb > 0)
            dl->AddRectFilled(ImVec2(p.x + split + (pa ? ui_design::sc(2.0f) : 0.0f), p.y), ImVec2(p.x + w, p.y + h),
                              pb > pa ? lead : ui_design::to_u32(t.border_accent), r,
                              pb == 100 ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersRight);
        ImGui::Dummy(ImVec2(w, h));
        char ab[16], bb[16];
        std::snprintf(ab, sizeof ab, "%d%%", pa);
        std::snprintf(bb, sizeof bb, "%d%%", pb);
        p = ImGui::GetCursorScreenPos();
        dl->AddText(p, pa > pb ? lead : text, ab);
        dl->AddText(ImVec2(p.x + w - ImGui::CalcTextSize(bb).x, p.y), pb > pa ? lead : text, bb);
        ImGui::Dummy(ImVec2(w, line));
    }

    if (fonts.caption) ImGui::PushFont(fonts.caption);
    char info[96];
    if (s.mine) std::snprintf(info, sizeof info, UI_TR("Votes: %d", "Votos: %d"), d.votes_a + d.votes_b);
    else std::snprintf(info, sizeof info, "%s", UI_TR("Vote to see the result", "Vote para ver o resultado"));
    ImGui::TextColored(t.text_muted, "%s", info);
    ImGui::SameLine(0.0f, gap * 2.0f);
    time_left(s.seconds_left);

    for (int i = 0; i < s.n_past; i++) {
        const BattleDay &o = s.past[i];
        int pa, pb;
        battle_percent(o, &pa, &pb);
        char when[48], a[96], b[96];
        if (d.day - o.day == 1) std::snprintf(when, sizeof when, "%s", UI_TR("Yesterday", "Ontem"));
        else std::snprintf(when, sizeof when, UI_TR("%d days ago", "Há %d dias"), d.day - o.day);
        std::snprintf(a, sizeof a, "%s %d%%", o.name_a, pa);
        std::snprintf(b, sizeof b, "%d%% %s", pb, o.name_b);
        const float star = ImGui::GetTextLineHeight();
        const ImU32 win = ui_design::to_u32(t.scarlet_accent);
        auto side = [&](const char *txt, bool won) {
            if (won) {
                const ImVec2 q = ImGui::GetCursorScreenPos();
                draw_winner_star(ImGui::GetWindowDrawList(), ImVec2(q.x + star * 0.5f, q.y + star * 0.5f), star * 0.45f, win);
                ImGui::Dummy(ImVec2(star, star));
                ImGui::SameLine(0.0f, ui_design::sc(3.0f));
            }
            ImGui::TextColored(won ? t.text_primary : t.text_muted, "%s", txt);
        };
        ImGui::TextColored(t.text_muted, "%s", when);
        ImGui::SameLine(0.0f, gap * 2.0f);
        side(a, pa > pb);
        ImGui::SameLine(0.0f, gap);
        ImGui::TextColored(t.text_muted, "%s", "vs");
        ImGui::SameLine(0.0f, gap);
        side(b, pb > pa);
    }
    if (fonts.caption) ImGui::PopFont();
    return never;
}

}  // namespace

float render_battle_status(const ui_design::FontSet &fonts, float right, float bar_y, float bar_h) {
    if (!g_settings.battle_poll) return right;
    BattleSnapshot s{};
    battle_poll_snapshot(&s);
    if (!s.asked || (s.has_data && s.seconds_left == 0 && !s.failed)) battle_poll_refresh();
    if (!s.has_data) return right;

    const auto &t = ui_design::tokens();
    char label[64];
    if (s.mine) {
        int pa, pb;
        battle_percent(s.today, &pa, &pb);
        std::snprintf(label, sizeof label, "%s %d%% \xc3\x97 %d%%", UI_TR("Poll", "Enquete"), pa, pb);
    } else {
        std::snprintf(label, sizeof label, "%s", UI_TR("Poll: vote", "Enquete: votar"));
    }
    ImFont *cap = fonts.caption ? fonts.caption : ImGui::GetFont();
    const float cap_sz = cap->FontSize * ImGui::GetIO().FontGlobalScale;
    const ImVec2 tsz = cap->CalcTextSizeA(cap_sz, FLT_MAX, 0.0f, label);
    const bool fresh = s.today.day != g_settings.battle_seen;  // (today's: not looked at yet)
    const float dot = fresh ? ui_design::sc(12.0f) : 0.0f;
    const float w = tsz.x + dot + ui_design::sc(16.0f);
    const ImVec2 a(right - w, bar_y + ui_design::sc(4.0f));

    ImGui::SetCursorScreenPos(a);
    if (ui_invisible_button("##status_battle_btn", ImVec2(w, bar_h - ui_design::sc(8.0f)), ImGuiButtonFlags_EnableNav)) {
        battle_poll_refresh();
        ImGui::OpenPopup("##battle_panel");
    }
    const bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 b(right, a.y + bar_h - ui_design::sc(8.0f));
    if (hov) dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_hover), ui_design::sc(ui_design::RAD_SM));
    if (foc) ui::draw_focus_ring(dl, a, b, ui_design::sc(ui_design::RAD_SM));
    if (fresh)
        dl->AddCircleFilled(ImVec2(a.x + ui_design::sc(11.0f), bar_y + bar_h * 0.5f), ui_design::scf(3.5f),
                            ui_design::to_u32(t.scarlet_accent), 12);
    dl->AddText(cap, cap_sz, ImVec2(a.x + ui_design::sc(8.0f) + dot, bar_y + (bar_h - tsz.y) * 0.5f),
                ui_design::to_u32(hov ? t.text_primary : t.text_secondary), label);

    ImGui::SetNextWindowPos(ImVec2(right, bar_y - ui_design::sc(8.0f)), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(ui_design::sc(440.0f), 0.0f), ImVec2(ui_design::sc(440.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_4)));
    bool never = false;
    if (ImGui::BeginPopup("##battle_panel")) {
        if (s.today.day != g_settings.battle_seen) {
            g_settings.battle_seen = s.today.day;
            settings_save();
        }
        never = render_battle_panel(fonts, s);
        if (never) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    if (never) ImGui::OpenPopup("##battle_never_confirm");
    // (not confirm_modal: here Hide goes first; Cancel still has the focus)
    if (ui::modal_begin("##battle_never_confirm", 420.0f)) {
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Hide the daily poll?", "Ocultar a enquete do dia?"));
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", UI_TR("You can bring it back in Settings > Game.",
                                       "Dá para trazer de volta em Configurações > Jogo."));
        ImGui::PopStyleColor();
        ui::divider(ui_design::SP_3);
        if (ui::button("##battle_hide", UI_TR("Hide", "Ocultar"), ui::ButtonVariant::Primary)) {
            g_settings.battle_poll = false;
            settings_save();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        if (ui::button("##battle_keep", UI_TR("Cancel", "Cancelar")) || ui::modal_cancel_requested())
            ImGui::CloseCurrentPopup();
        ui::modal_end();
    }
    return a.x;
}

}  // namespace launcher::views
