#include "progress.h"

#include "primitives.h"
#include "../../design/icons.h"
#include "../../design/theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace launcher::ui {

void spinner(ImDrawList *dl, ImVec2 center, float radius, ImU32 col) {
    if (!dl || radius <= 0.0f) return;
    const float t = (float)ImGui::GetTime() * 5.2f;
    dl->AddCircle(center, radius, ui_design::rgba32(0xFF, 0xFF, 0xFF, 36), 24, 1.8f);
    dl->PathArcTo(center, radius, t, t + 1.9f, 16);
    dl->PathStroke(col, 0, 2.0f);
}

void progress_bar(float fraction, const char *right_label, float height) {
    const auto &t = ui_design::tokens();
    const float h = ui_design::sc(height);
    const float rad = ui_design::sc(ui_design::RAD_SM);
    const float avail = std::max(ui_design::sc(40.0f), ImGui::GetContentRegionAvail().x);

    if (right_label && *right_label) {
        ImVec2 tsz = ImGui::CalcTextSize(right_label);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, avail - tsz.x));
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextUnformatted(right_label);
        ImGui::PopStyleColor();
    }

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail, h));
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(pos.x + avail, pos.y + h);

    dl->AddRectFilled(pos, b, ui_design::to_u32(t.bg_canvas), rad);
    dl->AddRect(pos, b, ui_design::to_u32(t.border_subtle), rad, 0, 1.0f);

    if (fraction < 0.0f) {
        // Indeterminate smooth sliding bar
        float phase = std::fmod((float)ImGui::GetTime() * 0.65f, 1.0f);
        float seg_w = avail * 0.28f;
        float sx = pos.x + (avail + seg_w) * phase - seg_w;
        float x0 = std::max(pos.x, sx);
        float x1 = std::min(b.x, sx + seg_w);
        if (x1 > x0) {
            dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(x1, b.y),
                              ui_design::to_u32(t.cta_primary), rad);
        }
    } else {
        float clamped = std::clamp(fraction, 0.0f, 1.0f);
        if (clamped > 0.0f) {
            const ImVec2 fb(pos.x + avail * clamped, b.y);
            dl->AddRectFilled(pos, fb, ui_design::to_u32(t.cta_primary), rad);
            if (fb.x - pos.x > 6.0f && h >= 4.0f) {
                dl->AddLine(ImVec2(pos.x + 2.0f, pos.y + 1.0f), ImVec2(fb.x - 2.0f, pos.y + 1.0f),
                            ui_design::to_u32(t.surface_sheen), 1.0f);
            }
        }
    }
}

void step_checklist(const ChecklistStep *steps, size_t count) {
    if (!steps || count == 0) return;
    const auto &t = ui_design::tokens();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float line_h = ImGui::GetTextLineHeight();

    for (size_t i = 0; i < count; i++) {
        const auto &st = steps[i];
        ImVec2 row = ImGui::GetCursorScreenPos();
        const float icon_x = row.x + ui_design::sc(10.0f);
        const float icon_y = row.y + line_h * 0.5f;

        ImVec4 text_col = t.text_muted;
        if (st.state == StepState::Done) {
            ui_design::draw_icon(dl, ui_design::Icon::Check, ImVec2(icon_x, icon_y), ui_design::sc(14.0f),
                                 ui_design::to_u32(t.status_success));
            text_col = t.text_primary;
        } else if (st.state == StepState::Active) {
            spinner(dl, ImVec2(icon_x, icon_y), ui_design::scf(6.5f), ui_design::to_u32(t.cta_primary));
            text_col = t.text_primary;
        } else if (st.state == StepState::Failed) {
            ui_design::draw_icon(dl, ui_design::Icon::Error, ImVec2(icon_x, icon_y), ui_design::sc(14.0f),
                                 ui_design::to_u32(t.status_danger));
            text_col = t.status_danger;
        } else {
            dl->AddCircle(ImVec2(icon_x, icon_y), ui_design::scf(5.5f), ui_design::to_u32(t.text_muted), 16, ui_design::scf(1.4f));
        }

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(26.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, text_col);
        ImGui::TextUnformatted(st.label ? st.label : "");
        ImGui::PopStyleColor();
    }
}

bool cancellable_task_bar(const char *id, const char *title, float fraction,
                          const char *cancel_label, bool cancel_enabled,
                          const char *safety_caption) {
    const auto &t = ui_design::tokens();
    bool cancelled = false;
    ImGui::PushID(id);
    if (card_begin("##task_bar", ImVec2(0, 0), t.status_info)) {
        if (title && *title) {
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
            ImGui::TextUnformatted(title);
            ImGui::PopStyleColor();
        }
        char pct[16] = "";
        if (fraction >= 0.0f) std::snprintf(pct, sizeof pct, "%d%%", (int)(std::clamp(fraction, 0.0f, 1.0f) * 100.0f));
        progress_bar(fraction, pct[0] ? pct : nullptr);
        if (safety_caption && *safety_caption) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
            ImGui::TextWrapped("%s", safety_caption);
            ImGui::PopStyleColor();
        }
        if (cancel_label && *cancel_label) {
            ImGui::Spacing();
            cancelled = button("##cancel_task", cancel_label, ButtonVariant::Secondary, cancel_enabled,
                               ui_design::Icon::Close);
        }
    }
    card_end();
    ImGui::PopID();
    return cancelled;
}

}  // namespace launcher::ui
