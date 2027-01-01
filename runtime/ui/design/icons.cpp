#include "icons.h"

#include "tokens.h"

#include <cmath>

namespace ui_design {

void draw_brand_v_icon(ImDrawList *dl, ImVec2 center, float size) {
    if (!dl || size <= 0.0f) return;
    const float r = size * 0.5f;
    const UiTokens &t = kDarkTokens;

    // Dark graphite rounded-square emblem with subtle violet edge and top specular highlight
    const ImVec2 a(center.x - r, center.y - r);
    const ImVec2 b(center.x + r, center.y + r);
    const float rad = size * 0.24f;
    dl->AddRectFilled(a, b, to_u32(t.surface_2), rad);
    dl->AddRect(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f),
                to_u32(with_alpha(t.cta_primary, 0.22f)), rad + 1.0f, 0, 1.5f);
    dl->AddRect(a, b, to_u32(t.border_accent), rad, 0, 1.0f);
    dl->AddLine(ImVec2(a.x + rad * 0.6f, a.y + 1.0f), ImVec2(b.x - rad * 0.6f, a.y + 1.0f),
                to_u32(t.surface_sheen), 1.0f);

    // Split Scarlet (left arm) / Violet (right arm) geometric "V"
    const float top_y = center.y - r * 0.54f;
    const float bot_y = center.y + r * 0.58f;
    const float outer_x = r * 0.62f;
    const float arm_w = r * 0.30f;

    const ImVec2 left_poly[4] = {
        {center.x - outer_x, top_y},
        {center.x - outer_x + arm_w, top_y},
        {center.x, bot_y - arm_w * 0.48f},
        {center.x, bot_y},
    };
    const ImVec2 right_poly[4] = {
        {center.x + outer_x - arm_w, top_y},
        {center.x + outer_x, top_y},
        {center.x, bot_y},
        {center.x, bot_y - arm_w * 0.48f},
    };
    dl->AddConvexPolyFilled(left_poly, 4, to_u32(t.scarlet_accent));
    dl->AddConvexPolyFilled(right_poly, 4, to_u32(t.violet_accent));
}

void draw_icon(ImDrawList *dl, Icon ic, ImVec2 c, float size, ImU32 col) {
    if (!dl || size <= 0.0f) return;
    const float r = size * 0.42f;
    const float sw = std::fmax(1.4f, size * 0.10f);

    switch (ic) {
        case Icon::Home: {
            ImVec2 roof[3] = {{c.x - r, c.y - r * 0.05f}, {c.x, c.y - r * 0.95f}, {c.x + r, c.y - r * 0.05f}};
            dl->AddPolyline(roof, 3, col, 0, sw);
            ImVec2 body[4] = {{c.x - r * 0.70f, c.y - r * 0.20f}, {c.x - r * 0.70f, c.y + r * 0.85f},
                              {c.x + r * 0.70f, c.y + r * 0.85f}, {c.x + r * 0.70f, c.y - r * 0.20f}};
            dl->AddPolyline(body, 4, col, 0, sw);
            break;
        }
        case Icon::Games: {
            dl->AddRect({c.x - r * 0.85f, c.y - r * 0.85f}, {c.x + r * 0.85f, c.y + r * 0.85f}, col, size * 0.14f, 0, sw);
            dl->AddLine({c.x - r * 0.45f, c.y - r * 0.25f}, {c.x + r * 0.45f, c.y - r * 0.25f}, col, sw);
            dl->AddLine({c.x - r * 0.45f, c.y + r * 0.25f}, {c.x + r * 0.15f, c.y + r * 0.25f}, col, sw);
            break;
        }
        case Icon::Pokemon: {
            dl->AddCircle(c, r * 0.90f, col, 20, sw);
            dl->AddLine({c.x - r * 0.90f, c.y}, {c.x - r * 0.28f, c.y}, col, sw);
            dl->AddLine({c.x + r * 0.28f, c.y}, {c.x + r * 0.90f, c.y}, col, sw);
            dl->AddCircle(c, r * 0.28f, col, 12, sw);
            break;
        }
        case Icon::Enhancements: {
            // Crisp four-pointed diamond sparkle + subtle secondary star
            const float big = r * 0.88f;
            const float mid = r * 0.28f;
            ImVec2 pts[8] = {
                {c.x, c.y - big},         {c.x + mid, c.y - mid},
                {c.x + big, c.y},         {c.x + mid, c.y + mid},
                {c.x, c.y + big},         {c.x - mid, c.y + mid},
                {c.x - big, c.y},         {c.x - mid, c.y - mid},
            };
            dl->AddPolyline(pts, 8, col, ImDrawFlags_Closed, sw);
            dl->AddCircleFilled({c.x + r * 0.72f, c.y - r * 0.72f}, sw * 0.85f, col, 8);
            break;
        }
        case Icon::Tools: {
            dl->AddLine({c.x - r * 0.75f, c.y + r * 0.75f}, {c.x + r * 0.20f, c.y - r * 0.20f}, col, sw * 1.15f);
            dl->AddCircle({c.x + r * 0.42f, c.y - r * 0.42f}, r * 0.40f, col, 14, sw);
            break;
        }
        case Icon::Settings: {
            const float ys[3] = {c.y - r * 0.55f, c.y, c.y + r * 0.55f};
            const float xs[3] = {c.x - r * 0.25f, c.x + r * 0.35f, c.x - r * 0.10f};
            for (int i = 0; i < 3; i++) {
                dl->AddLine({c.x - r * 0.85f, ys[i]}, {c.x + r * 0.85f, ys[i]}, col, sw);
                dl->AddCircleFilled({xs[i], ys[i]}, sw * 1.45f, col, 10);
            }
            break;
        }
        case Icon::Updates: {
            dl->PathArcTo(c, r * 0.82f, -1.2f, 3.6f, 18);
            dl->PathStroke(col, 0, sw);
            dl->AddLine({c.x, c.y - r * 0.35f}, {c.x, c.y + r * 0.32f}, col, sw);
            ImVec2 tip[3] = {{c.x - r * 0.28f, c.y + r * 0.06f}, {c.x, c.y + r * 0.38f}, {c.x + r * 0.28f, c.y + r * 0.06f}};
            dl->AddPolyline(tip, 3, col, 0, sw);
            break;
        }
        case Icon::Play: {
            dl->AddTriangleFilled({c.x - r * 0.45f, c.y - r * 0.75f},
                                  {c.x + r * 0.80f, c.y},
                                  {c.x - r * 0.45f, c.y + r * 0.75f}, col);
            break;
        }
        case Icon::Folder: {
            ImVec2 pts[6] = {
                {c.x - r * 0.90f, c.y - r * 0.60f}, {c.x - r * 0.18f, c.y - r * 0.60f},
                {c.x + r * 0.05f, c.y - r * 0.32f}, {c.x + r * 0.90f, c.y - r * 0.32f},
                {c.x + r * 0.90f, c.y + r * 0.68f}, {c.x - r * 0.90f, c.y + r * 0.68f},
            };
            dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, sw);
            break;
        }
        case Icon::Import: {
            dl->AddLine({c.x, c.y - r * 0.85f}, {c.x, c.y + r * 0.35f}, col, sw);
            ImVec2 arr[3] = {{c.x - r * 0.45f, c.y - r * 0.05f}, {c.x, c.y + r * 0.40f}, {c.x + r * 0.45f, c.y - r * 0.05f}};
            dl->AddPolyline(arr, 3, col, 0, sw);
            dl->AddLine({c.x - r * 0.80f, c.y + r * 0.78f}, {c.x + r * 0.80f, c.y + r * 0.78f}, col, sw);
            break;
        }
        case Icon::Export: {
            dl->AddLine({c.x, c.y + r * 0.35f}, {c.x, c.y - r * 0.85f}, col, sw);
            ImVec2 arr[3] = {{c.x - r * 0.45f, c.y - r * 0.40f}, {c.x, c.y - r * 0.85f}, {c.x + r * 0.45f, c.y - r * 0.40f}};
            dl->AddPolyline(arr, 3, col, 0, sw);
            dl->AddLine({c.x - r * 0.80f, c.y + r * 0.78f}, {c.x + r * 0.80f, c.y + r * 0.78f}, col, sw);
            break;
        }
        case Icon::Restore:
        case Icon::Refresh: {
            dl->PathArcTo(c, r * 0.78f, -2.4f, 1.9f, 16);
            dl->PathStroke(col, 0, sw);
            const float ax = c.x - r * 0.65f, ay = c.y - r * 0.48f;
            ImVec2 tip[3] = {{ax - r * 0.25f, ay + r * 0.30f}, {ax, ay}, {ax + r * 0.35f, ay + r * 0.12f}};
            dl->AddPolyline(tip, 3, col, 0, sw);
            break;
        }
        case Icon::Close: {
            dl->AddLine({c.x - r * 0.65f, c.y - r * 0.65f}, {c.x + r * 0.65f, c.y + r * 0.65f}, col, sw);
            dl->AddLine({c.x + r * 0.65f, c.y - r * 0.65f}, {c.x - r * 0.65f, c.y + r * 0.65f}, col, sw);
            break;
        }
        case Icon::Trash: {
            dl->AddLine({c.x - r * 0.82f, c.y - r * 0.52f}, {c.x + r * 0.82f, c.y - r * 0.52f}, col, sw);
            dl->AddLine({c.x - r * 0.32f, c.y - r * 0.82f}, {c.x + r * 0.32f, c.y - r * 0.82f}, col, sw);
            dl->AddRect({c.x - r * 0.60f, c.y - r * 0.52f}, {c.x + r * 0.60f, c.y + r * 0.82f}, col, size * 0.08f, 0, sw);
            break;
        }
        case Icon::Plus: {
            dl->AddLine({c.x - r * 0.72f, c.y}, {c.x + r * 0.72f, c.y}, col, sw * 1.1f);
            dl->AddLine({c.x, c.y - r * 0.72f}, {c.x, c.y + r * 0.72f}, col, sw * 1.1f);
            break;
        }
        case Icon::Select: {
            dl->AddRect({c.x - r * 0.72f, c.y - r * 0.72f}, {c.x + r * 0.72f, c.y + r * 0.72f}, col, size * 0.12f, 0, sw);
            ImVec2 p[3] = {{c.x - r * 0.36f, c.y}, {c.x - r * 0.08f, c.y + r * 0.28f}, {c.x + r * 0.40f, c.y - r * 0.26f}};
            dl->AddPolyline(p, 3, col, 0, sw);
            break;
        }
        case Icon::ChevUp: {
            ImVec2 p[3] = {{c.x - r * 0.65f, c.y + r * 0.28f}, {c.x, c.y - r * 0.36f}, {c.x + r * 0.65f, c.y + r * 0.28f}};
            dl->AddPolyline(p, 3, col, 0, sw);
            break;
        }
        case Icon::ChevDown: {
            ImVec2 p[3] = {{c.x - r * 0.65f, c.y - r * 0.28f}, {c.x, c.y + r * 0.36f}, {c.x + r * 0.65f, c.y - r * 0.28f}};
            dl->AddPolyline(p, 3, col, 0, sw);
            break;
        }
        case Icon::Search: {
            dl->AddCircle({c.x - r * 0.16f, c.y - r * 0.16f}, r * 0.62f, col, 16, sw);
            dl->AddLine({c.x + r * 0.30f, c.y + r * 0.30f}, {c.x + r * 0.84f, c.y + r * 0.84f}, col, sw * 1.1f);
            break;
        }
        case Icon::Copy: {
            dl->AddRect({c.x - r * 0.30f, c.y - r * 0.30f}, {c.x + r * 0.80f, c.y + r * 0.85f}, col, size * 0.08f, 0, sw);
            ImVec2 back[4] = {{c.x - r * 0.30f, c.y + r * 0.35f}, {c.x - r * 0.80f, c.y + r * 0.35f},
                              {c.x - r * 0.80f, c.y - r * 0.80f}, {c.x + r * 0.32f, c.y - r * 0.80f}};
            dl->AddPolyline(back, 4, col, 0, sw);
            break;
        }
        case Icon::ExternalLink: {
            ImVec2 box[4] = {{c.x + r * 0.10f, c.y - r * 0.72f}, {c.x - r * 0.72f, c.y - r * 0.72f},
                             {c.x - r * 0.72f, c.y + r * 0.72f}, {c.x + r * 0.72f, c.y + r * 0.72f}};
            dl->AddPolyline(box, 4, col, 0, sw);
            dl->AddLine({c.x - r * 0.05f, c.y + r * 0.05f}, {c.x + r * 0.76f, c.y - r * 0.76f}, col, sw);
            ImVec2 head[3] = {{c.x + r * 0.24f, c.y - r * 0.76f}, {c.x + r * 0.76f, c.y - r * 0.76f}, {c.x + r * 0.76f, c.y - r * 0.24f}};
            dl->AddPolyline(head, 3, col, 0, sw);
            break;
        }
        case Icon::Check: {
            ImVec2 p[3] = {{c.x - r * 0.72f, c.y + r * 0.05f}, {c.x - r * 0.18f, c.y + r * 0.58f}, {c.x + r * 0.78f, c.y - r * 0.54f}};
            dl->AddPolyline(p, 3, col, 0, sw * 1.1f);
            break;
        }
        case Icon::Warning: {
            dl->AddTriangle({c.x, c.y - r * 0.86f}, {c.x + r * 0.90f, c.y + r * 0.76f}, {c.x - r * 0.90f, c.y + r * 0.76f}, col, sw);
            dl->AddLine({c.x, c.y - r * 0.24f}, {c.x, c.y + r * 0.26f}, col, sw);
            dl->AddCircleFilled({c.x, c.y + r * 0.52f}, sw * 0.70f, col);
            break;
        }
        case Icon::Error: {
            dl->AddCircle(c, r * 0.88f, col, 18, sw);
            dl->AddLine({c.x - r * 0.38f, c.y - r * 0.38f}, {c.x + r * 0.38f, c.y + r * 0.38f}, col, sw);
            dl->AddLine({c.x + r * 0.38f, c.y - r * 0.38f}, {c.x - r * 0.38f, c.y + r * 0.38f}, col, sw);
            break;
        }
        case Icon::Info: {
            dl->AddCircle(c, r * 0.88f, col, 18, sw);
            dl->AddCircleFilled({c.x, c.y - r * 0.38f}, sw * 0.72f, col);
            dl->AddLine({c.x, c.y - r * 0.06f}, {c.x, c.y + r * 0.46f}, col, sw);
            break;
        }
        case Icon::Globe: {
            dl->AddCircle(c, r * 0.88f, col, 20, sw);
            dl->AddLine({c.x - r * 0.88f, c.y}, {c.x + r * 0.88f, c.y}, col, sw * 0.85f);
            dl->AddLine({c.x, c.y - r * 0.88f}, {c.x, c.y + r * 0.88f}, col, sw * 0.85f);
            break;
        }
        case Icon::Lock: {
            dl->AddRect({c.x - r * 0.68f, c.y - r * 0.06f}, {c.x + r * 0.68f, c.y + r * 0.82f}, col, size * 0.10f, 0, sw);
            dl->PathArcTo({c.x, c.y - r * 0.08f}, r * 0.42f, 3.14159f, 6.28318f, 12);
            dl->PathStroke(col, 0, sw);
            break;
        }
        case Icon::Layers: {
            ImVec2 top[4] = {{c.x, c.y - r * 0.82f}, {c.x + r * 0.90f, c.y - r * 0.30f},
                             {c.x, c.y + r * 0.22f}, {c.x - r * 0.90f, c.y - r * 0.30f}};
            dl->AddPolyline(top, 4, col, ImDrawFlags_Closed, sw);
            ImVec2 bot[3] = {{c.x - r * 0.88f, c.y + r * 0.24f}, {c.x, c.y + r * 0.76f}, {c.x + r * 0.88f, c.y + r * 0.24f}};
            dl->AddPolyline(bot, 3, col, 0, sw);
            break;
        }
    }
}

void draw_shiny_sparkles(ImDrawList *dl, ImVec2 origin, float scale, ImU32 col) {
    if (!dl) return;
    static const float kSpec[3][3] = {
        {0.0f, 0.0f, 5.2f},
        {5.2f, -3.4f, 3.0f},
        {5.8f, 3.4f, 2.6f},
    };
    for (int i = 0; i < 3; i++) {
        const float cx = origin.x + kSpec[i][0] * scale;
        const float cy = origin.y + kSpec[i][1] * scale;
        const float r = kSpec[i][2] * scale;
        const float w = r * 0.28f;
        ImVec2 pts[8] = {
            {cx, cy - r}, {cx + w, cy - w}, {cx + r, cy}, {cx + w, cy + w},
            {cx, cy + r}, {cx - w, cy + w}, {cx - r, cy}, {cx - w, cy - w},
        };
        dl->AddConcavePolyFilled(pts, 8, col);
    }
}

void draw_pokeball_fallback(ImDrawList *dl, ImVec2 center, float radius) {
    if (!dl || radius <= 0.0f) return;
    const ImU32 stroke = rgba32(0x74, 0x80, 0x94, 150);
    const ImU32 fill = rgba32(0x1C, 0x22, 0x2D, 220);
    dl->AddCircleFilled(center, radius, fill, 24);
    dl->AddCircle(center, radius, stroke, 24, 1.5f);
    dl->AddLine({center.x - radius, center.y}, {center.x - radius * 0.30f, center.y}, stroke, 1.5f);
    dl->AddLine({center.x + radius * 0.30f, center.y}, {center.x + radius, center.y}, stroke, 1.5f);
    dl->AddCircle(center, radius * 0.30f, stroke, 16, 1.5f);
}

void draw_move_category_icon(ImDrawList *dl, int category, ImVec2 pos, ImVec2 size) {
    if (!dl || size.x <= 0.0f || size.y <= 0.0f) return;
    const ImVec2 c(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f);
    const float rx = size.x * 0.42f;
    const float ry = size.y * 0.42f;
    if (category == 1) {  // Physical: crimson burst
        dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, rgba32(196, 60, 52, 220), 4.0f);
        ImVec2 pts[10];
        for (int i = 0; i < 10; i++) {
            const float a = -1.5707963f + i * 0.6283185f;
            const float k = (i & 1) ? 0.46f : 0.85f;
            pts[i] = {c.x + std::cos(a) * rx * k, c.y + std::sin(a) * ry * k};
        }
        dl->AddConcavePolyFilled(pts, 10, rgba32(255, 224, 108, 255));
    } else if (category == 2) {  // Special: indigo concentric rings
        dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, rgba32(66, 102, 184, 220), 4.0f);
        dl->AddEllipse(c, {rx * 0.78f, ry * 0.62f}, rgba32(204, 232, 255, 240), 0.0f, 16, 1.4f);
        dl->AddEllipse(c, {rx * 0.36f, ry * 0.28f}, rgba32(204, 232, 255, 240), 0.0f, 12, 1.2f);
    } else {  // Status: neutral split disc
        dl->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, rgba32(114, 124, 140, 220), 4.0f);
        dl->AddCircle(c, std::fmin(rx, ry) * 0.74f, rgba32(236, 240, 246, 235), 16, 1.4f);
        dl->AddLine({c.x - rx * 0.62f, c.y}, {c.x + rx * 0.62f, c.y}, rgba32(236, 240, 246, 235), 1.4f);
    }
}

}  // namespace ui_design
