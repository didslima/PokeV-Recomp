#include "primitives.h"

#include "../../design/theme.h"
#include "../../option_rows.h"

#include <algorithm>
#include <cstring>

namespace launcher::ui {

namespace {

const char *find_display_text_end(const char *s) {
    if (!s) return "";
    const char *h = std::strstr(s, "##");
    return h ? h : (s + std::strlen(s));
}

void tone_colors(SemanticTone tone, ImVec4 &fg, ImVec4 &tint) {
    const auto &t = ui_design::tokens();
    switch (tone) {
        case SemanticTone::Success: fg = t.status_success; tint = t.status_success_tint; break;
        case SemanticTone::Warning: fg = t.status_warning; tint = t.status_warning_tint; break;
        case SemanticTone::Danger:  fg = t.status_danger;  tint = t.status_danger_tint; break;
        case SemanticTone::Info:    fg = t.status_info;    tint = t.status_info_tint; break;
        case SemanticTone::Violet:  fg = t.violet_accent;  tint = t.violet_tint; break;
        case SemanticTone::Scarlet: fg = t.scarlet_accent; tint = t.scarlet_tint; break;
        case SemanticTone::Neutral:
        default:                    fg = t.text_secondary; tint = t.surface_2; break;
    }
}

}  // namespace

void draw_focus_ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float radius, std::optional<ImVec4> color) {
    if (!dl) return;
    const auto &t = ui_design::tokens();
    const float o1 = ui_design::scf(3.0f);
    const float o2 = ui_design::scf(1.5f);
    const float th = ui_design::scf(2.0f);
    const ImVec4 ring = color.value_or(t.focus_ring);
    dl->AddRect(ImVec2(a.x - o1, a.y - o1), ImVec2(b.x + o1, b.y + o1),
                ui_design::to_u32(ui_design::with_alpha(ring, 0.18f)), radius + o1, 0, th);
    dl->AddRect(ImVec2(a.x - o2, a.y - o2), ImVec2(b.x + o2, b.y + o2),
                ui_design::to_u32(ring), radius + o2, 0, th);
}

void draw_subtle_glow(ImDrawList *dl, ImVec2 a, ImVec2 b, ImVec4 color, float radius, float strength) {
    if (!dl || strength <= 0.0f) return;
    const float outer_a = std::clamp(0.11f * strength, 0.0f, 0.35f);
    const float inner_a = std::clamp(0.24f * strength, 0.0f, 0.55f);
    const float o1 = ui_design::scf(2.5f);
    const float o2 = ui_design::scf(1.0f);
    dl->AddRect(ImVec2(a.x - o1, a.y - o1), ImVec2(b.x + o1, b.y + o1),
                ui_design::to_u32(ui_design::with_alpha(color, outer_a)), radius + o1, 0, ui_design::scf(2.5f));
    dl->AddRect(ImVec2(a.x - o2, a.y - o2), ImVec2(b.x + o2, b.y + o2),
                ui_design::to_u32(ui_design::with_alpha(color, inner_a)), radius + o2, 0, ui_design::scf(1.5f));
}

static bool s_cta_scarlet = false;  // (UI thread only)

GameCta::GameCta(bool is_scarlet) : prev_(s_cta_scarlet) { s_cta_scarlet = is_scarlet; }
GameCta::~GameCta() { s_cta_scarlet = prev_; }

bool button(const char *id, const char *label, ButtonVariant variant, bool enabled,
            std::optional<ui_design::Icon> icon, float width, float height) {
    const auto &t = ui_design::tokens();
    const float default_h = ui_design::sc((variant == ButtonVariant::HeroPlay) ? 46.0f
                                        : (variant == ButtonVariant::Ghost)    ? 30.0f
                                                                               : 34.0f);
    const float pad_x = ui_design::sc((variant == ButtonVariant::HeroPlay) ? 22.0f : 14.0f);
    const float icon_sz = ui_design::sc((variant == ButtonVariant::HeroPlay) ? 18.0f : 15.0f);
    const float icon_gap = icon.has_value() ? ui_design::sc(8.0f) : 0.0f;

    const char *label_begin = label ? label : "";
    const char *label_end = find_display_text_end(label_begin);
    ImVec2 text_sz = ImGui::CalcTextSize(label_begin, label_end, false);
    const float h = height > 0.0f ? height : std::max(default_h, text_sz.y + ui_design::sc(10.0f));
    float w = width > 0.0f ? width : (text_sz.x + pad_x * 2.0f + (icon.has_value() ? icon_sz + icon_gap : 0.0f));
    w = std::max(w, h);

    ImGui::BeginDisabled(!enabled);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool focused = ImGui::IsItemFocused();
    ImGui::EndDisabled();

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
    const float rad = ui_design::sc(ui_design::RAD_MD);

    ImVec4 fill = t.surface_2;
    ImVec4 border = t.border_subtle;
    ImVec4 ink = t.text_primary;
    bool has_border = true;
    bool top_sheen = false;
    float glow_strength = 0.0f;
    const ImVec4 cta = s_cta_scarlet ? t.cta_scarlet : t.cta_primary;
    const ImVec4 cta_hover = s_cta_scarlet ? t.cta_scarlet_hover : t.cta_primary_hover;
    const ImVec4 cta_active = s_cta_scarlet ? t.cta_scarlet_active : t.cta_primary_active;
    const ImVec4 cta_edge = s_cta_scarlet ? t.scarlet_accent : t.focus_ring;

    switch (variant) {
        case ButtonVariant::HeroPlay:
            fill = active ? cta_active : (hovered ? cta_hover : cta);
            border = ui_design::with_alpha(cta_edge, hovered ? 0.65f : 0.40f);
            ink = t.cta_primary_ink;
            has_border = true;
            top_sheen = true;
            glow_strength = active ? 0.55f : (hovered ? 1.15f : 0.70f);
            break;
        case ButtonVariant::Primary:
            fill = active ? cta_active : (hovered ? cta_hover : cta);
            border = ui_design::with_alpha(cta_edge, hovered ? 0.55f : 0.30f);
            ink = t.cta_primary_ink;
            has_border = true;
            top_sheen = true;
            glow_strength = hovered ? 0.75f : 0.0f;
            break;
        case ButtonVariant::Secondary:
            fill = active ? t.surface_active : (hovered ? t.surface_hover : t.surface_2);
            border = hovered ? t.border_accent : t.border_subtle;
            ink = t.text_primary;
            top_sheen = true;
            break;
        case ButtonVariant::Ghost:
            fill = active ? t.surface_active : (hovered ? t.surface_hover : ImVec4(0, 0, 0, 0));
            border = hovered ? t.border_subtle : ImVec4(0, 0, 0, 0);
            ink = hovered ? t.text_primary : t.text_secondary;
            has_border = hovered;
            break;
        case ButtonVariant::Danger:
            fill = active ? ui_design::with_alpha(t.status_danger, 0.28f)
                 : hovered ? ui_design::with_alpha(t.status_danger, 0.20f)
                           : t.status_danger_tint;
            border = ui_design::with_alpha(t.status_danger, 0.48f);
            ink = t.status_danger;
            break;
        case ButtonVariant::DangerSolid:
            fill = active ? ui_design::with_alpha(t.status_danger, 0.85f)
                 : hovered ? ui_design::with_alpha(t.status_danger, 0.95f)
                           : t.status_danger;
            ink = ImVec4(1, 1, 1, 1);
            has_border = false;
            top_sheen = true;
            break;
    }

    if (!enabled) {
        fill.w *= 0.45f;
        border.w *= 0.45f;
        ink.w *= 0.45f;
        glow_strength = 0.0f;
        top_sheen = false;
    }

    if (glow_strength > 0.0f) {
        draw_subtle_glow(dl, pos, b, cta, rad, glow_strength);
    }
    if (fill.w > 0.0f) dl->AddRectFilled(pos, b, ui_design::to_u32(fill), rad);
    if (top_sheen && w > rad * 2.0f) {
        dl->AddLine(ImVec2(pos.x + rad, pos.y + 1.0f), ImVec2(b.x - rad, pos.y + 1.0f),
                    ui_design::to_u32(t.surface_sheen), 1.0f);
    }
    if (has_border && border.w > 0.0f) dl->AddRect(pos, b, ui_design::to_u32(border), rad, 0, 1.0f);
    if (focused && enabled) {  // (Scarlet's Play: its own colour, not the theme's violet)
        const bool red = s_cta_scarlet && (variant == ButtonVariant::HeroPlay || variant == ButtonVariant::Primary);
        draw_focus_ring(dl, pos, b, rad, red ? std::optional<ImVec4>(t.scarlet_accent) : std::nullopt);
    }

    const bool has_text = (label_end > label_begin);
    const float content_w = (has_text ? text_sz.x : 0.0f) + (icon.has_value() ? icon_sz + (has_text ? icon_gap : 0.0f) : 0.0f);
    const float clip_pad = ui_design::sc(4.0f);
#ifdef POKEV_UI_TEST_RECORD_BUTTON
    pokev_ui_test_record_text(id, content_w, w - clip_pad);
#endif
    float cx = (content_w <= w - clip_pad * 2.0f) ? (pos.x + (w - content_w) * 0.5f) : (pos.x + clip_pad);
    const float cy = pos.y + h * 0.5f;
    const ImU32 ink_u32 = ui_design::to_u32(ink);
    dl->PushClipRect(ImVec2(pos.x + clip_pad * 0.5f, pos.y), ImVec2(b.x - clip_pad * 0.5f, b.y), true);
    if (icon.has_value()) {
        ui_design::draw_icon(dl, *icon, ImVec2(cx + icon_sz * 0.5f, cy), icon_sz, ink_u32);
        cx += icon_sz + icon_gap;
    }
    if (has_text) {
        dl->AddText(ImVec2(cx, cy - text_sz.y * 0.5f), ink_u32, label_begin, label_end);
    }
    dl->PopClipRect();

    return enabled && pressed;
}

float button_width(const char *label, bool has_icon, ButtonVariant variant) {
    const bool hero = variant == ButtonVariant::HeroPlay;
    const char *begin = label ? label : "";
    const float text_w = ImGui::CalcTextSize(begin, find_display_text_end(begin), false).x;
    return text_w + ui_design::sc(hero ? 22.0f : 14.0f) * 2.0f +
           (has_icon ? ui_design::sc(hero ? 18.0f : 15.0f) + ui_design::sc(8.0f) : 0.0f);
}

// Room to the right of the last item (the cursor is already at the start of the next row).
static float room_after_last_item() {
    return ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - ImGui::GetItemRectMax().x;
}

void same_row(float next_w, float gap) {
    if (room_after_last_item() >= gap + next_w) ImGui::SameLine(0.0f, gap);
}

void align_right(float w) {
    if (room_after_last_item() >= ImGui::GetStyle().ItemSpacing.x + w) ImGui::SameLine();
    const float rem = ImGui::GetContentRegionAvail().x;
    if (rem > w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (rem - w));
}

float badge_width(const char *label, bool has_icon) {
    const char *begin = label ? label : "";
    return ImGui::CalcTextSize(begin, find_display_text_end(begin), false).x + ui_design::sc(8.0f) * 2.0f +
           (has_icon ? ui_design::sc(12.0f) + ui_design::sc(5.0f) : 0.0f);
}

void badge(const char *label, SemanticTone tone, std::optional<ui_design::Icon> icon) {
    if (!label) return;
    ImVec4 fg, tint;
    tone_colors(tone, fg, tint);

    const float pad_x = ui_design::sc(8.0f);
    const float icon_sz = ui_design::sc(12.0f);
    const float gap = icon.has_value() ? ui_design::sc(5.0f) : 0.0f;
    const char *label_end = find_display_text_end(label);
    ImVec2 tsz = ImGui::CalcTextSize(label, label_end, false);
    const float h = std::max(ui_design::sc(24.0f), tsz.y + ui_design::sc(8.0f));
    const float w = tsz.x + pad_x * 2.0f + (icon.has_value() ? icon_sz + gap : 0.0f);
    const float rad = ui_design::sc(ui_design::RAD_SM);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);
#ifdef POKEV_UI_TEST_RECORD_BUTTON
    pokev_ui_test_record_badge(label, pos, b);
#endif

    dl->AddRectFilled(pos, b, ui_design::to_u32(tint), rad);
    dl->AddRect(pos, b, ui_design::to_u32(ui_design::with_alpha(fg, 0.38f)), rad, 0, 1.0f);

    float cx = pos.x + pad_x;
    const float cy = pos.y + h * 0.5f;
    const ImU32 fg_u32 = ui_design::to_u32(fg);
    if (icon.has_value()) {
        ui_design::draw_icon(dl, *icon, ImVec2(cx + icon_sz * 0.5f, cy), icon_sz, fg_u32);
        cx += icon_sz + gap;
    }
    dl->AddText(ImVec2(cx, cy - tsz.y * 0.5f), fg_u32, label, label_end);
}

bool banner(const char *id, SemanticTone tone, const char *title, const char *body,
            const char *action_label) {
    ImVec4 fg, tint;
    tone_colors(tone, fg, tint);
    const auto &t = ui_design::tokens();

    ui_design::Icon ic = ui_design::Icon::Info;
    if (tone == SemanticTone::Success) ic = ui_design::Icon::Check;
    else if (tone == SemanticTone::Warning) ic = ui_design::Icon::Warning;
    else if (tone == SemanticTone::Danger) ic = ui_design::Icon::Error;

    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, tint);
    ImGui::PushStyleColor(ImGuiCol_Border, ui_design::with_alpha(fg, 0.35f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_LG));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));

    bool clicked = false;
    ImGui::BeginChild("##banner_box", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar);
    {
        ImVec2 start = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float ic_sz = ui_design::sc(16.0f);
        ui_design::draw_icon(dl, ic, ImVec2(start.x + ui_design::sc(9.0f), start.y + ui_design::sc(10.0f)), ic_sz, ui_design::to_u32(fg));

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(26.0f));
        ImGui::BeginGroup();
        if (title && *title) {
            ImGui::PushStyleColor(ImGuiCol_Text, fg);
            ImGui::TextWrapped("%s", title);
            ImGui::PopStyleColor();
        }
        if (body && *body) {
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
            ImGui::TextWrapped("%s", body);
            ImGui::PopStyleColor();
        }
        if (action_label && *action_label) {
            ImGui::Spacing();
            clicked = button("##banner_act", action_label,
                             tone == SemanticTone::Danger ? ButtonVariant::Danger : ButtonVariant::Secondary);
        }
        ImGui::EndGroup();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::PopID();
    return clicked;
}

bool card_begin(const char *id, ImVec2 size, std::optional<ImVec4> left_accent, ImGuiWindowFlags flags) {
    const auto &t = ui_design::tokens();
    const float rad = ui_design::sc(ui_design::RAD_LG);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rad);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_5), ui_design::sc(ui_design::SP_5)));

    ImGuiChildFlags cf = ImGuiChildFlags_Borders;
    if (size.y <= 0.0f) cf |= ImGuiChildFlags_AutoResizeY;
    bool open = ImGui::BeginChild(id, size, cf, flags);
    if (open) {
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        // Subtle 1 px top specular line gives dark graphite cards layered depth.
        if (ws.x > rad * 2.0f) {
            dl->AddLine(ImVec2(wp.x + rad, wp.y + 1.0f),
                        ImVec2(wp.x + ws.x - rad, wp.y + 1.0f),
                        ui_design::to_u32(t.surface_sheen), 1.0f);
        }
        if (left_accent.has_value()) {
            const float strip = ui_design::sc(3.0f);
            const ImU32 bleed_l = ui_design::to_u32(ui_design::with_alpha(*left_accent, 0.06f));
            const ImU32 bleed_r = ui_design::to_u32(ui_design::with_alpha(*left_accent, 0.0f));
            dl->AddRectFilledMultiColor(ImVec2(wp.x + strip, wp.y + 1.0f),
                                        ImVec2(wp.x + std::min(ui_design::sc(28.0f), ws.x * 0.25f), wp.y + ws.y - 1.0f),
                                        bleed_l, bleed_r, bleed_r, bleed_l);
            dl->AddRectFilled(
                wp, ImVec2(wp.x + strip, wp.y + ws.y),
                ui_design::to_u32(*left_accent), rad, ImDrawFlags_RoundCornersLeft);
        }
    }
    return open;
}

void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void section_header(const char *title, const char *subtitle, const char *kicker) {
    const auto &t = ui_design::tokens();
    if (kicker && *kicker) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
        ImGui::TextUnformatted(kicker);
        ImGui::PopStyleColor();
    }
    if (title && *title) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
    }
    if (subtitle && *subtitle) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", subtitle);
        ImGui::PopStyleColor();
    }
}

void divider(float spacing) {
    const auto &t = ui_design::tokens();
    const float sp = ui_design::sc(spacing);
    ImGui::Dummy(ImVec2(0, sp * 0.5f));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + w, p.y), ui_design::to_u32(t.border_subtle), 1.0f);
    ImGui::Dummy(ImVec2(0, sp * 0.5f));
}

bool empty_state(const char *id, ui_design::Icon icon, const char *title, const char *body,
                 const char *action_label) {
    const auto &t = ui_design::tokens();
    bool clicked = false;
    const float rad_md = ui_design::sc(ui_design::RAD_MD);
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rad_md);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_5), ui_design::sc(ui_design::SP_5)));
    const ImGuiChildFlags cf = ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY;
    if (ImGui::BeginChild("##empty_card", ImVec2(0, 0), cf, ImGuiWindowFlags_NoScrollbar)) {
        const float avail = ImGui::GetContentRegionAvail().x;
        ImDrawList *dl = ImGui::GetWindowDrawList();

        // Recessed icon badge centered at top
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float box_sz = ui_design::sc(44.0f);
        const ImVec2 ba(p.x + (avail - box_sz) * 0.5f, p.y);
        const ImVec2 bb(ba.x + box_sz, ba.y + box_sz);
        dl->AddRectFilled(ba, bb, ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.13f)), rad_md);
        dl->AddRect(ba, bb, ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.30f)), rad_md, 0, 1.0f);
        ui_design::draw_icon(dl, icon, ImVec2(ba.x + box_sz * 0.5f, ba.y + box_sz * 0.5f), ui_design::sc(22.0f),
                             ui_design::to_u32(t.violet_accent));
        ImGui::Dummy(ImVec2(avail, box_sz + ui_design::sc(6.0f)));

        if (title && *title) {
            const float tw = ImGui::CalcTextSize(title).x;
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
            if (tw <= avail) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - tw) * 0.5f);
                ImGui::TextUnformatted(title);
            } else {
                ImGui::TextWrapped("%s", title);
            }
            ImGui::PopStyleColor();
        }
        if (body && *body) {
            ImGui::Spacing();
            const float bw = ImGui::CalcTextSize(body).x;
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
            if (bw <= avail) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - bw) * 0.5f);
                ImGui::TextUnformatted(body);
            } else {
                ImGui::TextWrapped("%s", body);
            }
            ImGui::PopStyleColor();
        }
        if (action_label && *action_label) {
            ImGui::Dummy(ImVec2(1.0f, ui_design::sc(ui_design::SP_2)));
            const float act_w = std::min(avail, std::max(ui_design::sc(120.0f), ImGui::CalcTextSize(action_label).x + ui_design::sc(32.0f)));
            if (act_w < avail) {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - act_w) * 0.5f);
            }
            clicked = button("##empty_act", action_label, ButtonVariant::Secondary, true, std::nullopt, act_w);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::PopID();
    return clicked;
}

void kv_row(const char *label, const char *value,
            std::optional<ImVec4> value_color, bool bottom_divider, float trailing_width) {
    const auto &t = ui_design::tokens();
    const float full_width = ImGui::GetContentRegionAvail().x;
    const float avail_w = std::max(0.0f, full_width - trailing_width);
    const float line_h = ImGui::GetTextLineHeight();
    const float row_h = line_h + ui_design::sc(10.0f);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, row_h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    const float ty = pos.y + (row_h - line_h) * 0.5f;
    float label_w = 0.0f;
    if (label && *label) {
        label_w = ImGui::CalcTextSize(label).x;
        const float max_label_x = pos.x + std::max(ui_design::sc(80.0f), avail_w * 0.55f);
        dl->PushClipRect(ImVec2(pos.x, pos.y), ImVec2(max_label_x, pos.y + row_h), true);
        dl->AddText(ImVec2(pos.x, ty), ui_design::to_u32(t.text_muted), label);
        dl->PopClipRect();
        label_w = std::min(label_w, max_label_x - pos.x);
    }
    if (value && *value) {
        ImVec2 vsz = ImGui::CalcTextSize(value);
        const float val_min_x = pos.x + label_w + ui_design::sc(ui_design::SP_3);
        const float val_max_x = pos.x + avail_w;
        const float val_avail = std::max(0.0f, val_max_x - val_min_x);
        const float vx = (vsz.x <= val_avail) ? (val_max_x - vsz.x) : val_min_x;
        dl->PushClipRect(ImVec2(val_min_x, pos.y), ImVec2(val_max_x, pos.y + row_h), true);
        dl->AddText(ImVec2(vx, ty),
                    ui_design::to_u32(value_color.value_or(t.text_primary)), value);
        dl->PopClipRect();
        if (hovered && vsz.x > val_avail) {
            ImGui::SetTooltip("%s", value);
        }
    }
    if (bottom_divider) {
        dl->AddLine(ImVec2(pos.x, pos.y + row_h), ImVec2(pos.x + full_width, pos.y + row_h),
                    ui_design::to_u32(t.border_subtle), 1.0f);
    }
}

bool subtab_bar(const char *id, const char *const *labels, int count, int *selected,
                bool is_scarlet, const ui_design::Icon *icons) {
    if (!labels || count <= 0 || !selected) return false;
    const auto &t = ui_design::tokens();
    const float h = std::max(ui_design::sc(38.0f), ImGui::GetTextLineHeight() + ui_design::sc(18.0f));
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float rad_sm = ui_design::sc(ui_design::RAD_SM);
    const float tab_gap = ui_design::sc(ui_design::SP_2);
    const float icon_lead = icons ? ui_design::sc(22.0f) : 0.0f;
    const float pad_h = ui_design::sc(24.0f);
    bool changed = false;

    ImGui::PushID(id);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    float x = origin.x;
    float y = origin.y;
    for (int i = 0; i < count; i++) {
        const char *lbl = labels[i] ? labels[i] : "";
        ImVec2 tsz = ImGui::CalcTextSize(lbl);
        const float w = std::min(avail_w, tsz.x + icon_lead + pad_h);
        if (i > 0 && x + w > origin.x + avail_w + 1.0f) {
            x = origin.x;
            y += h + ui_design::sc(2.0f);
        }
        const bool active = (*selected == i);

        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushID(i);
        bool pressed = ui_invisible_button("##subtab", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
        bool hovered = ImGui::IsItemHovered();
        bool focused = ImGui::IsItemFocused();
        ImGui::PopID();

        if (pressed && !active) {
            *selected = i;
            changed = true;
        }
        const float vy_pad = ui_design::sc(4.0f);
        if (hovered && !active) {
            dl->AddRectFilled(ImVec2(x, y + vy_pad), ImVec2(x + w, y + h - vy_pad),
                              ui_design::to_u32(ui_design::with_alpha(t.surface_hover, 0.70f)), rad_sm);
        } else if (active) {
            dl->AddRectFilled(ImVec2(x, y + vy_pad), ImVec2(x + w, y + h - vy_pad),
                              ui_design::to_u32(ui_design::with_alpha(ui_design::game_accent(is_scarlet), 0.10f)),
                              rad_sm);
        }
        const ImVec4 text_col = active ? t.text_primary : (hovered ? t.text_primary : t.text_secondary);
        if (icons) {
            const ImU32 ic_col = active ? ui_design::game_accent_u32(is_scarlet) : ui_design::to_u32(text_col);
            ui_design::draw_icon(dl, icons[i], ImVec2(x + ui_design::sc(18.0f), y + h * 0.5f), ui_design::sc(14.0f), ic_col);
        }
        dl->PushClipRect(ImVec2(x + ui_design::sc(4.0f), y), ImVec2(x + w - ui_design::sc(4.0f), y + h), true);
        dl->AddText(ImVec2(x + ui_design::sc(12.0f) + icon_lead, y + (h - tsz.y) * 0.5f), ui_design::to_u32(text_col), lbl);
        dl->PopClipRect();

        if (active) {
            dl->AddRectFilled(ImVec2(x + 2.0f, y + h - ui_design::sc(5.0f)), ImVec2(x + w - 2.0f, y + h),
                              ui_design::game_glow_u32(is_scarlet, 0.24f), 2.0f);
            dl->AddRectFilled(ImVec2(x, y + h - ui_design::sc(2.0f)), ImVec2(x + w, y + h),
                              ui_design::game_accent_u32(is_scarlet), 1.0f);
        }
        if (focused) {
            draw_focus_ring(dl, ImVec2(x + 2.0f, y + 2.0f),
                            ImVec2(x + w - 2.0f, y + h - ui_design::sc(4.0f)), rad_sm);
        }
        x += w + tab_gap;
    }

    const float total_h = (y - origin.y) + h;
    dl->AddLine(ImVec2(origin.x, origin.y + total_h), ImVec2(origin.x + avail_w, origin.y + total_h),
                ui_design::to_u32(t.border_subtle), 1.0f);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(avail_w, total_h + 1.0f));
    ImGui::PopID();
    return changed;
}

}  // namespace launcher::ui
