#include "primitives.h"

#include "../../design/theme.h"
#include "../../option_rows.h"

#include <algorithm>

namespace launcher::ui {

namespace {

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

void draw_focus_ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float radius) {
    const auto &t = ui_design::tokens();
    dl->AddRect(ImVec2(a.x - 1.5f, a.y - 1.5f), ImVec2(b.x + 1.5f, b.y + 1.5f),
                ui_design::to_u32(t.focus_ring), radius + 1.5f, 0, 2.0f);
}

}  // namespace

bool button(const char *id, const char *label, ButtonVariant variant, bool enabled,
            std::optional<ui_design::Icon> icon, float width, float height) {
    const auto &t = ui_design::tokens();
    const float default_h = (variant == ButtonVariant::HeroPlay) ? 46.0f
                          : (variant == ButtonVariant::Ghost)    ? 30.0f
                                                                 : 34.0f;
    const float h = height > 0.0f ? height : default_h;
    const float pad_x = (variant == ButtonVariant::HeroPlay) ? 22.0f : 14.0f;
    const float icon_sz = (variant == ButtonVariant::HeroPlay) ? 18.0f : 15.0f;
    const float icon_gap = icon.has_value() ? 8.0f : 0.0f;

    ImVec2 text_sz = ImGui::CalcTextSize(label ? label : "", nullptr, true);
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
    const float rad = ui_design::RAD_MD;

    ImVec4 fill = t.surface_2;
    ImVec4 border = t.border_subtle;
    ImVec4 ink = t.text_primary;
    bool has_border = true;

    switch (variant) {
        case ButtonVariant::HeroPlay:
        case ButtonVariant::Primary:
            fill = active ? t.cta_primary_active : (hovered ? t.cta_primary_hover : t.cta_primary);
            ink = t.cta_primary_ink;
            has_border = false;
            break;
        case ButtonVariant::Secondary:
            fill = active ? t.surface_active : (hovered ? t.surface_hover : t.surface_2);
            border = hovered ? t.border_strong : t.border_subtle;
            ink = t.text_primary;
            break;
        case ButtonVariant::Ghost:
            fill = active ? t.surface_active : (hovered ? t.surface_hover : ImVec4(0, 0, 0, 0));
            ink = hovered ? t.text_primary : t.text_secondary;
            has_border = false;
            break;
        case ButtonVariant::Danger:
            fill = active ? ui_design::with_alpha(t.status_danger, 0.28f)
                 : hovered ? ui_design::with_alpha(t.status_danger, 0.20f)
                           : t.status_danger_tint;
            border = ui_design::with_alpha(t.status_danger, 0.45f);
            ink = t.status_danger;
            break;
        case ButtonVariant::DangerSolid:
            fill = active ? ui_design::with_alpha(t.status_danger, 0.85f)
                 : hovered ? ui_design::with_alpha(t.status_danger, 0.95f)
                           : t.status_danger;
            ink = ImVec4(1, 1, 1, 1);
            has_border = false;
            break;
    }

    if (!enabled) {
        fill.w *= 0.45f;
        border.w *= 0.45f;
        ink.w *= 0.45f;
    }

    if (fill.w > 0.0f) dl->AddRectFilled(pos, b, ui_design::to_u32(fill), rad);
    if (has_border) dl->AddRect(pos, b, ui_design::to_u32(border), rad, 0, 1.0f);
    if (focused && enabled) draw_focus_ring(dl, pos, b, rad);

    const float content_w = text_sz.x + (icon.has_value() ? icon_sz + icon_gap : 0.0f);
    float cx = pos.x + (w - content_w) * 0.5f;
    const float cy = pos.y + h * 0.5f;
    const ImU32 ink_u32 = ui_design::to_u32(ink);
    if (icon.has_value()) {
        ui_design::draw_icon(dl, *icon, ImVec2(cx + icon_sz * 0.5f, cy), icon_sz, ink_u32);
        cx += icon_sz + icon_gap;
    }
    if (label && *label) {
        dl->AddText(ImVec2(cx, cy - text_sz.y * 0.5f), ink_u32, label);
    }

    return enabled && pressed;
}

void badge(const char *label, SemanticTone tone, std::optional<ui_design::Icon> icon) {
    if (!label) return;
    ImVec4 fg, tint;
    tone_colors(tone, fg, tint);

    const float h = 24.0f;
    const float pad_x = 8.0f;
    const float icon_sz = 12.0f;
    const float gap = icon.has_value() ? 5.0f : 0.0f;
    ImVec2 tsz = ImGui::CalcTextSize(label, nullptr, true);
    const float w = tsz.x + pad_x * 2.0f + (icon.has_value() ? icon_sz + gap : 0.0f);

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    dl->AddRectFilled(pos, b, ui_design::to_u32(tint), ui_design::RAD_SM);
    dl->AddRect(pos, b, ui_design::to_u32(ui_design::with_alpha(fg, 0.32f)), ui_design::RAD_SM, 0, 1.0f);

    float cx = pos.x + pad_x;
    const float cy = pos.y + h * 0.5f;
    const ImU32 fg_u32 = ui_design::to_u32(fg);
    if (icon.has_value()) {
        ui_design::draw_icon(dl, *icon, ImVec2(cx + icon_sz * 0.5f, cy), icon_sz, fg_u32);
        cx += icon_sz + gap;
    }
    dl->AddText(ImVec2(cx, cy - tsz.y * 0.5f), fg_u32, label);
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
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::RAD_LG);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::SP_4, ui_design::SP_3));

    bool clicked = false;
    ImGui::BeginChild("##banner_box", ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar);
    {
        ImVec2 start = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ui_design::draw_icon(dl, ic, ImVec2(start.x + 9.0f, start.y + 10.0f), 16.0f, ui_design::to_u32(fg));

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 26.0f);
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, t.surface_1);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::RAD_LG);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::SP_5, ui_design::SP_5));

    ImGuiChildFlags cf = ImGuiChildFlags_Borders;
    if (size.y <= 0.0f) cf |= ImGuiChildFlags_AutoResizeY;
    bool open = ImGui::BeginChild(id, size, cf, flags);
    if (open && left_accent.has_value()) {
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        ImGui::GetWindowDrawList()->AddRectFilled(
            wp, ImVec2(wp.x + 3.0f, wp.y + ws.y),
            ui_design::to_u32(*left_accent), ui_design::RAD_LG, ImDrawFlags_RoundCornersLeft);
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
    ImGui::Dummy(ImVec2(0, spacing * 0.5f));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + w, p.y), ui_design::to_u32(t.border_subtle), 1.0f);
    ImGui::Dummy(ImVec2(0, spacing * 0.5f));
}

bool empty_state(const char *id, ui_design::Icon icon, const char *title, const char *body,
                 const char *action_label) {
    const auto &t = ui_design::tokens();
    bool clicked = false;
    ImGui::PushID(id);
    if (card_begin("##empty_card", ImVec2(0, 0))) {
        const float avail = ImGui::GetContentRegionAvail().x;
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(avail, 36.0f));
        ui_design::draw_icon(ImGui::GetWindowDrawList(), icon,
                             ImVec2(p.x + avail * 0.5f, p.y + 18.0f), 28.0f,
                             ui_design::to_u32(t.text_muted));
        if (title && *title) {
            float tw = ImGui::CalcTextSize(title).x;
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
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
            ImGui::TextWrapped("%s", body);
            ImGui::PopStyleColor();
        }
        if (action_label && *action_label) {
            ImGui::Spacing();
            clicked = button("##empty_act", action_label, ButtonVariant::Secondary);
        }
    }
    card_end();
    ImGui::PopID();
    return clicked;
}

void kv_row(const char *label, const char *value,
            std::optional<ImVec4> value_color, bool bottom_divider) {
    const auto &t = ui_design::tokens();
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float line_h = ImGui::GetTextLineHeight();
    const float row_h = line_h + 10.0f;

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, row_h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    const float ty = pos.y + (row_h - line_h) * 0.5f;
    float label_w = 0.0f;
    if (label && *label) {
        label_w = ImGui::CalcTextSize(label).x;
        const float max_label_x = pos.x + std::max(80.0f, avail_w * 0.55f);
        dl->PushClipRect(ImVec2(pos.x, pos.y), ImVec2(max_label_x, pos.y + row_h), true);
        dl->AddText(ImVec2(pos.x, ty), ui_design::to_u32(t.text_muted), label);
        dl->PopClipRect();
        label_w = std::min(label_w, max_label_x - pos.x);
    }
    if (value && *value) {
        ImVec2 vsz = ImGui::CalcTextSize(value);
        const float val_min_x = pos.x + label_w + ui_design::SP_3;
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
        dl->AddLine(ImVec2(pos.x, pos.y + row_h), ImVec2(pos.x + avail_w, pos.y + row_h),
                    ui_design::to_u32(t.border_subtle), 1.0f);
    }
}

bool subtab_bar(const char *id, const char *const *labels, int count, int *selected, bool is_scarlet) {
    if (!labels || count <= 0 || !selected) return false;
    const auto &t = ui_design::tokens();
    const float h = 36.0f;
    const float avail_w = ImGui::GetContentRegionAvail().x;
    bool changed = false;

    ImGui::PushID(id);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    float x = origin.x;
    for (int i = 0; i < count; i++) {
        const char *lbl = labels[i] ? labels[i] : "";
        ImVec2 tsz = ImGui::CalcTextSize(lbl);
        const float w = tsz.x + 24.0f;
        const bool active = (*selected == i);

        ImGui::SetCursorScreenPos(ImVec2(x, origin.y));
        ImGui::PushID(i);
        bool pressed = ui_invisible_button("##subtab", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
        bool hovered = ImGui::IsItemHovered();
        bool focused = ImGui::IsItemFocused();
        ImGui::PopID();

        if (pressed && !active) {
            *selected = i;
            changed = true;
        }
        ImVec4 text_col = active ? t.text_primary : (hovered ? t.text_primary : t.text_secondary);
        dl->AddText(ImVec2(x + 12.0f, origin.y + (h - tsz.y) * 0.5f), ui_design::to_u32(text_col), lbl);

        if (active) {
            dl->AddRectFilled(ImVec2(x, origin.y + h - 2.0f), ImVec2(x + w, origin.y + h),
                              ui_design::game_accent_u32(is_scarlet), 1.0f);
        }
        if (focused) {
            draw_focus_ring(dl, ImVec2(x + 2.0f, origin.y + 2.0f),
                            ImVec2(x + w - 2.0f, origin.y + h - 4.0f), ui_design::RAD_SM);
        }
        x += w + ui_design::SP_2;
    }

    dl->AddLine(ImVec2(origin.x, origin.y + h), ImVec2(origin.x + avail_w, origin.y + h),
                ui_design::to_u32(t.border_subtle), 1.0f);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(avail_w, h + 1.0f));
    ImGui::PopID();
    return changed;
}

}  // namespace launcher::ui
