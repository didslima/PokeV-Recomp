// The start screen's window: how large it opens and how small it may get, from the display's scale. Pure, tested by
// tools/test_launcher_dpi.py.
#pragma once

#include <algorithm>

namespace launcher {

struct WindowFit {
    int w, h;          // the size to open with
    int min_w, min_h;  // the smallest the layout is made for (640x360 at 100%)
};

// `ui_scale`: what the interface is multiplied by (RenderHost::compute_scales): 1 where the system scales the window
// itself (macOS, Wayland). On Windows a window's size is in physical pixels, so at 200% an unscaled 1280x720 window has
// the room of a 640x360 one. `usable_w`, `usable_h`: the display's area without its task bar, 0 if unknown; the window
// keeps to 94% of it (its title bar and borders come on top).
inline WindowFit launcher_window_fit(float ui_scale, int usable_w, int usable_h) {
    const float s = (ui_scale >= 1.0f) ? std::min(ui_scale, 3.0f) : 1.0f;
    const auto fit = [](float want, int usable) {
        const int v = static_cast<int>(want + 0.5f);
        return usable > 0 ? std::min(v, usable * 94 / 100) : v;
    };
    WindowFit f;
    f.w = fit(1280.0f * s, usable_w);
    f.h = fit(720.0f * s, usable_h);
    f.min_w = std::min(f.w, fit(640.0f * s, usable_w));
    f.min_h = std::min(f.h, fit(360.0f * s, usable_h));
    return f;
}

}  // namespace launcher
