#include "inputs.h"

#include "primitives.h"
#include "../domain/cheats_model.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../option_rows.h"
#include "../../osk.h"

#include "imgui_internal.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

extern "C" {
#include "settings.h"
}

namespace launcher::ui {

bool text_field(const char *id, char *buf, size_t cap, const char *placeholder,
                float width, ImGuiInputTextFlags flags, const char *osk_title) {
    ImGui::PushItemWidth(width);
    const char *hint = placeholder ? placeholder : "";
    const char *title = (osk_title && *osk_title) ? osk_title : (placeholder && *placeholder ? placeholder : nullptr);
    bool changed = ui_input_text(id, buf, cap, flags, hint, title);
    ImGui::PopItemWidth();
    return changed;
}

bool search_bar(const char *id, char *buf, size_t cap, const char *placeholder, float width) {
    const auto &t = ui_design::tokens();
    bool changed = false;
    ImGui::PushID(id);
    const float clear_w = (buf && buf[0] != '\0') ? ui_design::sc(28.0f) : 0.0f;
    const float gap = ui_design::sc(4.0f);
    const float input_w = std::max(ui_design::sc(80.0f), width - clear_w - (clear_w > 0.0f ? gap : 0.0f));

    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_design::sc(28.0f), ui_design::sc(ui_design::SP_2)));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, t.bg_canvas);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, t.surface_2);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, t.surface_2);
    changed = text_field("##search_in", buf, cap, placeholder, input_w, 0, placeholder);
    const bool focused = ImGui::IsItemActive() || ImGui::IsItemFocused();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

    ImVec2 rmin = ImGui::GetItemRectMin();
    ImVec2 rmax = ImGui::GetItemRectMax();
    if (focused || hovered) {
        ImGui::GetWindowDrawList()->AddRect(
            rmin, rmax,
            ui_design::to_u32(focused ? t.border_accent : t.border_strong),
            ui_design::sc(ui_design::RAD_MD), 0, 1.0f);
    }
    ui_design::draw_icon(ImGui::GetWindowDrawList(), ui_design::Icon::Search,
                         ImVec2(rmin.x + ui_design::sc(14.0f), (rmin.y + rmax.y) * 0.5f), ui_design::sc(14.0f),
                         ui_design::to_u32(focused ? t.text_primary : t.text_muted));
    (void)p;

    if (clear_w > 0.0f) {
        ImGui::SameLine(0.0f, gap);
        if (button("##clear_search", "", ButtonVariant::Ghost, true, ui_design::Icon::Close, clear_w, rmax.y - rmin.y)) {
            buf[0] = '\0';
            changed = true;
        }
    }
    ImGui::PopID();
    return changed;
}

bool toggle_switch(const char *id, bool *value, bool enabled) {
    if (!value) return false;
    const auto &t = ui_design::tokens();
    const float w = ui_design::sc(38.0f);
    const float h = ui_design::sc(20.0f);

    ImGui::BeginDisabled(!enabled);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool pressed = ui_invisible_button(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    bool focused = ImGui::IsItemFocused();
    ImGui::EndDisabled();

    if (enabled && pressed) *value = !(*value);

    const bool on = *value;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + w, pos.y + h);

    ImVec4 track = on ? t.status_success : t.surface_2;
    ImVec4 border = on ? ui_design::with_alpha(t.status_success, 0.65f) : t.border_strong;
    ImVec4 knob = ImVec4(0.97f, 0.98f, 1.0f, 1.0f);
    if (!enabled) {
        track.w *= 0.45f;
        border.w *= 0.45f;
        knob.w *= 0.45f;
    }

    if (on && enabled) {
        draw_subtle_glow(dl, pos, b, t.status_success, ui_design::RAD_PILL, 0.55f);
    }
    dl->AddRectFilled(pos, b, ui_design::to_u32(track), ui_design::RAD_PILL);
    dl->AddRect(pos, b, ui_design::to_u32(border), ui_design::RAD_PILL, 0, 1.0f);
    if (focused && enabled) {
        draw_focus_ring(dl, pos, b, ui_design::RAD_PILL);
    }
    const float kr = ui_design::scf(7.0f);
    const float kx = on ? (b.x - ui_design::sc(10.0f)) : (pos.x + ui_design::sc(10.0f));
    dl->AddCircleFilled(ImVec2(kx, pos.y + h * 0.5f), kr, ui_design::to_u32(knob), 16);

    return enabled && pressed;
}

bool numeric_stepper(const char *id, int *value, int min_val, int max_val, int step, bool enabled) {
    if (!value) return false;
    bool changed = false;
    const float btn_sz = ui_design::sc(30.0f);
    const float gap = ui_design::sc(4.0f);
    ImGui::PushID(id);
    ImGui::BeginDisabled(!enabled);

    if (button("##minus", "-", ButtonVariant::Secondary, enabled && *value > min_val, std::nullopt, btn_sz, btn_sz)) {
        *value = std::max(min_val, *value - step);
        changed = true;
    }
    ImGui::SameLine(0.0f, gap);

    // Persistent per-ImGuiID buffer so controller OSK async writeback (frames later) never touches stack memory.
    struct StepperBuf {
        char now[16]{};
        char left[16]{};
        bool inited = false;
    };
    static std::map<ImGuiID, StepperBuf> s_bufs;
    const ImGuiID wid = ImGui::GetID("##val");
    StepperBuf &sb = s_bufs[wid];
    if (!sb.inited || changed || (std::strcmp(sb.now, sb.left) == 0 && ImGui::GetActiveID() != wid)) {
        std::snprintf(sb.now, sizeof sb.now, "%d", *value);
        sb.inited = true;
    }

    ImGui::PushItemWidth(ui_design::sc(64.0f));
    const bool submitted = ui_input_text("##val", sb.now, sizeof sb.now,
                                         ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll |
                                             ImGuiInputTextFlags_EnterReturnsTrue,
                                         "", UI_TR("Quantity", "Quantidade"));
    const bool deactivated = ImGui::IsItemDeactivatedAfterEdit();
    const bool active = ImGui::IsItemActive();
    ImGui::PopItemWidth();

    if (submitted || deactivated) {
        int parsed = cheat_parse_clamp_qty(sb.now, *value, max_val);
        int clamped = std::clamp(parsed, min_val, max_val);
        if (clamped != *value) {
            *value = clamped;
            changed = true;
        }
        std::snprintf(sb.now, sizeof sb.now, "%d", *value);
    } else if (!active && std::strcmp(sb.now, sb.left) == 0) {
        std::snprintf(sb.now, sizeof sb.now, "%d", *value);
    }
    std::snprintf(sb.left, sizeof sb.left, "%s", sb.now);

    ImGui::SameLine(0.0f, gap);
    if (button("##plus", "+", ButtonVariant::Secondary, enabled && *value < max_val, std::nullopt, btn_sz, btn_sz)) {
        *value = std::min(max_val, *value + step);
        std::snprintf(sb.now, sizeof sb.now, "%d", *value);
        std::snprintf(sb.left, sizeof sb.left, "%s", sb.now);
        changed = true;
    }

    ImGui::EndDisabled();
    ImGui::PopID();
    return changed;
}

}  // namespace launcher::ui
