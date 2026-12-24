#pragma once
// The Nuzlocke mode's mark in the corner of the picture (runtime/hle/sv_nuzlocke_mark.c when, runtime/ui/menu.mm drawing it)
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rt_sv_nuzlocke_mark_script(uint64_t globals);  // on the scripts' thread, every 8th game frame of a run (framepace.c)
bool rt_sv_nuzlocke_mark_wanted(void);              // any thread: the option is on, a run is on, and the game is being played

// Where the game's picture is in the window, in pixels: x, y, w, h (output_scale.c; set by the renderer before the overlay)
extern float g_picture_rect[4];

// Its place: the picture's bottom left corner - not the window's: with 16:9 kept on a wider screen there are bars beside it.
// 32 pixels a side on a 1080-line picture and as much of any other, on whole pixels (it is made of thin lines)
#define NUZLOCKE_MARK_ALPHA 0.7f
static inline void nuzlocke_mark_place(const float pic[4], float win_w, float win_h, float *x, float *y, float *side) {
    float px = pic[0], py = pic[1], pw = pic[2], ph = pic[3];
    if (!(pw > 0 && ph > 0)) px = py = 0, pw = win_w, ph = win_h;  // (not told: the whole window)
    float u = ph / 1080, s = roundf(32 * u), m = roundf(12 * u);
    if (s < 16) s = 16;  // (nothing to be made out in less)
    *side = s, *x = roundf(px + m), *y = roundf(py + ph - m - s);
    (void)pw;
}

#ifdef __cplusplus
}
#endif
