#include "game_switcher.h"

#include "primitives.h"
#include "../../design/theme.h"
#include "../../option_rows.h"

#include "imgui.h"
#include <algorithm>
#include <string>

namespace launcher::ui {

bool game_switcher(const char *id, GameSlot *slot, bool enabled, bool full_width, float width) {
    if (!slot) return false;
    const auto &t = ui_design::tokens();
    const float h = std::max(ui_design::sc(34.0f), ImGui::GetTextLineHeight() + ui_design::sc(14.0f));
    const float pad = ui_design::sc(3.0f);
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float total_w = width > 0.0f ? std::min(width, avail_w)
                        : full_width ? std::max(ui_design::sc(160.0f), avail_w)
                                     : std::min(ui_design::sc(260.0f), std::max(ui_design::sc(160.0f), avail_w));
    const float seg_w = (total_w - pad * 2.0f) * 0.5f;
    const float rad_md = ui_design::sc(ui_design::RAD_MD);
    const float rad_sm = ui_design::sc(ui_design::RAD_SM);

    ImGui::PushID(id);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    // Recessed dark graphite outer track
    dl->AddRectFilled(origin, ImVec2(origin.x + total_w, origin.y + h),
                      ui_design::to_u32(t.bg_canvas), rad_md);
    dl->AddRect(origin, ImVec2(origin.x + total_w, origin.y + h),
                ui_design::to_u32(t.border_subtle), rad_md, 0, 1.0f);

    bool changed = false;
    const GameSlot order[2] = {GameSlot::Violet, GameSlot::Scarlet};
    const char *ids[2] = {"##slot_violet", "##slot_scarlet"};

    ImGui::BeginDisabled(!enabled);
    for (int i = 0; i < 2; i++) {
        const GameSlot s = order[i];
        const bool is_scarlet = (s == GameSlot::Scarlet);
        const bool active = (*slot == s);
        ImVec2 a(origin.x + pad + i * seg_w, origin.y + pad);
        ImVec2 b(a.x + seg_w, origin.y + h - pad);

        ImGui::SetCursorScreenPos(a);
        bool pressed = ui_invisible_button(ids[i], ImVec2(seg_w, h - pad * 2.0f), ImGuiButtonFlags_EnableNav);
        bool hovered = ImGui::IsItemHovered();
        bool focused = ImGui::IsItemFocused();

        if (active) {
            if (enabled) {
                draw_subtle_glow(dl, a, b, ui_design::game_accent(is_scarlet), rad_sm, 0.55f);
            }
            dl->AddRectFilled(a, b, ui_design::game_tint_u32(is_scarlet), rad_sm);
            dl->AddRect(a, b, ui_design::game_accent_u32(is_scarlet), rad_sm, 0, 1.0f);
        } else if (hovered && enabled) {
            dl->AddRectFilled(a, b, ui_design::to_u32(t.surface_hover), rad_sm);
        }
        if (focused && enabled) {
            draw_focus_ring(dl, a, b, rad_sm);
        }

        const char *label = full_width ? slot_short_name(s) : slot_display_name(s);
        ImVec2 tsz = ImGui::CalcTextSize(label);
        const float dot_r = ui_design::scf(3.5f);
        const float dot_gap = ui_design::sc(6.0f);
        float group_w = dot_r * 2.0f + dot_gap + tsz.x;
        if (!full_width && group_w > seg_w - ui_design::sc(8.0f)) {
            label = slot_short_name(s);
            tsz = ImGui::CalcTextSize(label);
            group_w = dot_r * 2.0f + dot_gap + tsz.x;
        }
        const float cx = (group_w <= seg_w - ui_design::sc(6.0f)) ? (a.x + (seg_w - group_w) * 0.5f) : (a.x + ui_design::sc(5.0f));
        const float cy = (a.y + b.y) * 0.5f;

        ImVec4 dot_col = ui_design::game_accent(is_scarlet);
        ImVec4 text_col = active ? t.text_primary : t.text_secondary;
        if (!enabled) {
            dot_col.w *= 0.45f;
            text_col.w *= 0.45f;
        }
        dl->PushClipRect(ImVec2(a.x + 2.0f, a.y), ImVec2(b.x - 2.0f, b.y), true);
        dl->AddCircleFilled(ImVec2(cx + dot_r, cy), dot_r, ui_design::to_u32(dot_col), 12);
        dl->AddText(ImVec2(cx + dot_r * 2.0f + dot_gap, cy - tsz.y * 0.5f), ui_design::to_u32(text_col), label);
        dl->PopClipRect();

        if (enabled && pressed && !active) {
            *slot = s;
            changed = true;
        }
    }
    ImGui::EndDisabled();

    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(total_w, h));
    ImGui::PopID();
    return changed;
}

void game_target_banner(GameSlot slot, const char *save_path, const char *status_detail) {
    const bool is_scarlet = (slot == GameSlot::Scarlet);
    std::string title = std::string(slot_display_name(slot));
    if (save_path && *save_path) {
        title += "  ·  ";
        title += save_path;
    }
    banner("##target_slot", is_scarlet ? SemanticTone::Scarlet : SemanticTone::Violet,
           title.c_str(), status_detail ? status_detail : "");
}

}  // namespace launcher::ui
