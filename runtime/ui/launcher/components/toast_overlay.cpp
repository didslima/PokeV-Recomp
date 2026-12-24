#include "toast_overlay.h"

#include "primitives.h"
#include "../../design/icons.h"
#include "../../design/theme.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>

namespace launcher::ui {

void draw_toast_overlay(NotificationCenter &center, float bottom_inset) {
    auto items = center.snapshot();
    if (items.empty()) return;

    const auto &t = ui_design::tokens();
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float toast_w = std::min(360.0f, std::max(240.0f, ds.x - 32.0f));
    bool any_hovered = false;

    ImGui::SetNextWindowPos(ImVec2(ds.x - 16.0f, ds.y - bottom_inset - 12.0f),
                            ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(toast_w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));

    ImGuiWindowFlags wf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav |
                          ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##toast_overlay", nullptr, wf)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        for (const auto &it : items) {
            ImVec4 accent = t.status_info;
            ui_design::Icon ic = ui_design::Icon::Info;
            if (it.kind == ToastKind::Success) {
                accent = t.status_success;
                ic = ui_design::Icon::Check;
            } else if (it.kind == ToastKind::Warning) {
                accent = t.status_warning;
                ic = ui_design::Icon::Warning;
            } else if (it.kind == ToastKind::Error) {
                accent = t.status_danger;
                ic = ui_design::Icon::Error;
            }

            ImGui::PushID((int)it.id);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.surface_modal);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_strong);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::RAD_XL);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::SP_4, ui_design::SP_3));

            if (ImGui::BeginChild("##toast", ImVec2(toast_w, 0.0f),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar)) {
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                    any_hovered = true;
                }
                ImVec2 wp = ImGui::GetWindowPos();
                ImVec2 ws = ImGui::GetWindowSize();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(wp, ImVec2(wp.x + 3.0f, wp.y + ws.y),
                                  ui_design::to_u32(accent), ui_design::RAD_XL, ImDrawFlags_RoundCornersLeft);

                ImVec2 p = ImGui::GetCursorScreenPos();
                ui_design::draw_icon(dl, ic, ImVec2(p.x + 10.0f, p.y + 10.0f), 15.0f, ui_design::to_u32(accent));
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 26.0f);
                ImGui::BeginGroup();
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
                ImGui::TextWrapped("%s", it.title.c_str());
                ImGui::PopStyleColor();
                if (!it.detail.empty()) {
                    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                    ImGui::TextWrapped("%s", it.detail.c_str());
                    ImGui::PopStyleColor();
                }
                ImGui::EndGroup();

                if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    center.dismiss(it.id);
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    center.tick((double)ImGui::GetIO().DeltaTime, any_hovered);
}

}  // namespace launcher::ui
