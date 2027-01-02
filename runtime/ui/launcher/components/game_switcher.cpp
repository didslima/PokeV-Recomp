#include "game_switcher.h"

#include "primitives.h"
#include "../../design/theme.h"
#include "../../option_rows.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <string>

extern "C" {
#include "settings.h"  // (UI_TR)
}

namespace launcher::ui {

namespace {

constexpr float HOLD_DELAY = 0.18f;  // a plain click shows nothing
constexpr float HOLD_FULL = 1.0f;
constexpr float HOLD_BURST = 0.28f;  // the finale, seen before the launcher closes

float hash01(int n) {
    const float v = std::sin((float)n * 12.9898f) * 43758.5453f;
    return v - std::floor(v);
}

// Violet: a plasma sweep with scanlines, sparks running ahead of it and a light tracing the frame.
void fx_future(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, float p, float burst, float time) {
    const float w = b.x - a.x, h = b.y - a.y, x = a.x + w * p, px = ui_design::scf(1.0f);
    dl->AddRectFilled(a, b, IM_COL32(14, 6, 32, 235), rounding);
    dl->PushClipRect(a, b, true);
    dl->AddRectFilledMultiColor(a, ImVec2(x, b.y), IM_COL32(76, 29, 149, 255), IM_COL32(34, 211, 238, 230),
                                IM_COL32(168, 85, 247, 230), IM_COL32(76, 29, 149, 255));
    for (float y = a.y + std::fmod(time * 30.0f, 4.0f * px); y < b.y; y += 4.0f * px)
        dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(190, 240, 255, 30), px);
    for (int i = 0; i < 4; i++)  // (slanted speed lines)
        {
            const float sx = a.x + std::fmod(hash01(i) * w + time * w * (1.3f + hash01(i + 9)), w + h) - h;
            dl->AddLine(ImVec2(sx, b.y), ImVec2(sx + h, a.y), IM_COL32(255, 255, 255, 28), 2.0f * px);
        }
    for (int i = 0; i < 14; i++) {
        const float life = std::fmod(time * (1.6f + hash01(i)) + hash01(i + 31), 1.0f);
        const float sx = x + life * ui_design::scf(22.0f), sy = a.y + hash01(i + 5) * h;
        dl->AddLine(ImVec2(sx, sy), ImVec2(sx + 4.0f * px, sy), IM_COL32(165, 243, 252, (int)(255 * (1.0f - life))), px);
    }
    dl->AddRectFilled(ImVec2(x - 6.0f * px, a.y), ImVec2(x, b.y), IM_COL32(103, 232, 249, 70));
    dl->AddLine(ImVec2(x, a.y), ImVec2(x, b.y), IM_COL32(236, 254, 255, 255), 2.0f * px);
    dl->PopClipRect();

    // the frame, lit clockwise from the top left as far as the hold is
    const ImVec2 pts[5] = {a, ImVec2(b.x, a.y), b, ImVec2(a.x, b.y), a};
    float left = p * 2.0f * (w + h);
    for (int i = 0; i < 4 && left > 0.0f; i++) {
        const float len = (i & 1) ? h : w, k = std::min(1.0f, left / len);
        const ImVec2 e(pts[i].x + (pts[i + 1].x - pts[i].x) * k, pts[i].y + (pts[i + 1].y - pts[i].y) * k);
        dl->AddLine(pts[i], e, IM_COL32(34, 211, 238, 70), 5.0f * px);
        dl->AddLine(pts[i], e, IM_COL32(207, 250, 254, 255), 1.5f * px);
        if (k < 1.0f) dl->AddCircleFilled(e, 3.0f * px, IM_COL32_WHITE, 10);
        left -= len;
    }
    if (burst > 0.0f) {
        const int al = (int)(255 * (1.0f - burst));
        for (int i = 0; i < 3; i++) {
            const float g = burst * ui_design::scf(5.0f + 5.0f * i);
            dl->AddRect(ImVec2(a.x - g, a.y - g), ImVec2(b.x + g, b.y + g),
                        IM_COL32(103, 232, 249, al / (i + 1)), rounding + g, 0, 1.5f * px);
        }
        dl->AddRectFilled(a, b, IM_COL32(236, 254, 255, al * 2 / 3), rounding);
    }
}

// Scarlet: an old console's loading bar, block by block, on a CRT.
void fx_retro(ImDrawList *dl, ImVec2 a, ImVec2 b, float p, float burst, float time) {
    const float w = b.x - a.x, h = b.y - a.y, px = std::max(1.0f, std::floor(ui_design::scf(2.0f)));
    const float cell = std::max(px * 2.0f, std::floor(h / 4.0f));
    const int cols = (int)std::ceil(w / cell), rows = (int)std::ceil(h / cell);
    const int lit = (int)(p * cols * rows);
    dl->AddRectFilled(a, b, IM_COL32(32, 12, 8, 240));
    dl->PushClipRect(a, b, true);
    for (int cx = 0; cx < cols; cx++)
        for (int cy = 0; cy < rows; cy++) {
            const int order = cx * rows + (rows - 1 - cy);  // column by column, from the bottom
            if (order > lit) continue;
            const ImVec2 q(a.x + cx * cell, a.y + cy * cell);
            const ImU32 col = order > lit - rows ? IM_COL32(255, 236, 179, 255)  // (the block just dropped in)
                              : cy == 0          ? IM_COL32(245, 124, 45, 255)
                              : cy == rows - 1   ? IM_COL32(140, 28, 20, 255)
                                                 : IM_COL32(210, 50, 35, 255);
            dl->AddRectFilled(q, ImVec2(q.x + cell - px * 0.5f, q.y + cell - px * 0.5f), col);
        }
    for (float y = a.y; y < b.y; y += px * 2.0f)  // scanlines, and the beam rolling down
        dl->AddRectFilled(ImVec2(a.x, y), ImVec2(b.x, y + px * 0.5f), IM_COL32(0, 0, 0, 70));
    const float beam = a.y + std::fmod(time * 1.4f, 1.0f) * h;
    dl->AddRectFilled(ImVec2(a.x, beam), ImVec2(b.x, beam + px * 2.0f), IM_COL32(255, 236, 179, 40));
    dl->PopClipRect();

    // a stepped pixel frame (no corners), blinking when nearly there
    const bool blink = p > 0.75f && p < 1.0f && std::fmod(time * 10.0f, 1.0f) < 0.5f;
    const ImU32 fr = blink ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 213, 128, 255);
    dl->AddRectFilled(ImVec2(a.x + px, a.y - px), ImVec2(b.x - px, a.y), fr);
    dl->AddRectFilled(ImVec2(a.x + px, b.y), ImVec2(b.x - px, b.y + px), fr);
    dl->AddRectFilled(ImVec2(a.x - px, a.y + px), ImVec2(a.x, b.y - px), fr);
    dl->AddRectFilled(ImVec2(b.x, a.y + px), ImVec2(b.x + px, b.y - px), fr);
    if (burst > 0.0f) {  // pixels thrown out
        const ImVec2 m((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        for (int i = 0; i < 24; i++) {
            const float ang = i * 0.2618f, r = 0.4f + burst * (0.35f + 0.3f * hash01(i));
            const ImVec2 q(std::floor((m.x + std::cos(ang) * w * r) / px) * px,
                           std::floor((m.y + std::sin(ang) * h * r * 1.8f) / px) * px);
            dl->AddRectFilled(q, ImVec2(q.x + px * 2.0f, q.y + px * 2.0f),
                              (i & 1) ? IM_COL32(255, 213, 128, (int)(255 * (1.0f - burst)))
                                      : IM_COL32(245, 124, 45, (int)(255 * (1.0f - burst))));
        }
    }
}

}  // namespace

HoldPlay hold_to_play(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, GameSlot slot) {
    static ImGuiID s_id = 0;  // one hold at a time
    static double s_start = 0.0;
    static bool s_fired = false, s_full = false;
    static int s_frame = 0;  // (the last frame the held item was drawn)

    HoldPlay r;
    const ImGuiID id = ImGui::GetItemID();
    const double now = ImGui::GetTime();
    if (ImGui::IsItemActivated()) {
        s_id = id;
        s_start = now;
        s_fired = s_full = false;
        s_frame = ImGui::GetFrameCount();
    }
    if (s_id != id) return r;
    if (ImGui::GetFrameCount() - s_frame > 1) {  // (the page changed under it: that hold is over)
        s_id = 0;
        return r;
    }
    s_frame = ImGui::GetFrameCount();

    const float held = (float)(now - s_start);
    // (dragging off the button cancels; the finale, once reached, doesn't need it held)
    const bool mouse = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const bool down = ImGui::IsItemActive() && (!mouse || ImGui::IsItemHovered());
    r.consumed = held > 0.35f;
    // (only a frame with it still down counts as full: a hitch on the release frame must not launch)
    if (down && held >= HOLD_FULL) s_full = true;
    if (!down && !s_full) {
        if (!ImGui::IsItemActive()) s_id = 0;  // (this frame's press is the release: `consumed` first)
        return r;
    }
    if (s_fired || held < HOLD_DELAY) return r;

    const float p = std::min(1.0f, (held - HOLD_DELAY) / (HOLD_FULL - HOLD_DELAY));
    const float burst = std::clamp((held - HOLD_FULL) / HOLD_BURST, 0.0f, 1.0f);
    r.drawing = true;
    if (slot == GameSlot::Scarlet) fx_retro(dl, a, b, p, burst, (float)now);
    else fx_future(dl, a, b, rounding, p, burst, (float)now);
    if (p >= 1.0f) r.label = UI_TR("Play!", "Jogar!");
    if (burst >= 1.0f) {
        r.fired = true;
        s_fired = true;
    }
    return r;
}

void play_animation(GameSlot slot) {
    constexpr float FILL = 0.55f;
    static ImGuiID s_id = 0;
    static double s_start = 0.0;
    static int s_frame = 0;

    // (a mouse over it, or the pad / keyboard on it: a focus nobody is steering doesn't count)
    if (!ImGui::IsItemHovered() && !(ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) return;
    const ImGuiID id = ImGui::GetItemID();
    const double now = ImGui::GetTime();
    const int frame = ImGui::GetFrameCount();
    if (s_id != id || frame - s_frame > 1) {  // (from the start each time it is come to)
        s_id = id;
        s_start = now;
    }
    s_frame = frame;

    const float p = std::min(1.0f, (float)(now - s_start) / FILL);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    if (slot == GameSlot::Scarlet) fx_retro(dl, a, b, p, 0.0f, (float)now);
    else fx_future(dl, a, b, ui_design::sc(ui_design::RAD_MD), p, 0.0f, (float)now);

    // the button's own icon and label again, over the effect
    const char *label = UI_TR("Play", "Jogar");
    const ImVec2 sz = ImGui::CalcTextSize(label);
    const float icon = ui_design::sc(16.0f), gap = ui_design::sc(8.0f);
    const float x = (a.x + b.x - icon - gap - sz.x) * 0.5f, cy = (a.y + b.y) * 0.5f;
    ui_design::draw_icon(dl, ui_design::Icon::Play, ImVec2(x + icon * 0.5f, cy), icon, IM_COL32_WHITE);
    const ImVec2 at(x + icon + gap, cy - sz.y * 0.5f);
    dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 220), label);
    dl->AddText(at, IM_COL32_WHITE, label);
}

bool game_switcher(const char *id, GameSlot *slot, bool enabled, bool full_width, float width,
                   unsigned hold_mask, std::optional<GameSlot> *held) {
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

        const bool can_hold = enabled && held && (hold_mask & (1u << slot_index(s)));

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
            draw_focus_ring(dl, a, b, rad_sm, ui_design::game_accent(is_scarlet));
        }

        HoldPlay hold;
        if (can_hold) {
            if (hovered && !ImGui::IsItemActive()) ImGui::SetItemTooltip("%s", UI_TR("Hold to play", "Segure para jogar"));
            hold = hold_to_play(dl, a, b, rad_sm, s);
            if (hold.fired) *held = s;
        }

        const char *label = hold.label ? hold.label : full_width ? slot_short_name(s) : slot_display_name(s);
        ImVec2 tsz = ImGui::CalcTextSize(label);
        const float dot_r = ui_design::scf(3.5f);
        const float dot_gap = ui_design::sc(6.0f);
        float group_w = dot_r * 2.0f + dot_gap + tsz.x;
        if (!hold.label && !full_width && group_w > seg_w - ui_design::sc(8.0f)) {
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
        const ImVec2 tp(cx + dot_r * 2.0f + dot_gap, cy - tsz.y * 0.5f);
        if (hold.drawing) {  // (readable over the effect)
            text_col = t.text_primary;
            dl->AddText(ImVec2(tp.x + 1.0f, tp.y + 1.0f), IM_COL32(0, 0, 0, 220), label);
        }
        dl->AddText(tp, ui_design::to_u32(text_col), label);
        dl->PopClipRect();

        if (enabled && pressed && !active && !hold.consumed) {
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
