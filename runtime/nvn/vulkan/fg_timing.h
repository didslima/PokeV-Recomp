// One interval per real frame. A cut or a missing frame seeds history but never shows the SDK's reset output.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct { uint64_t frame, ns; uint32_t w, h; } FgTiming;

static inline uint64_t fg_half_interval(FgTiming *t, uint64_t frame, uint64_t ns, uint32_t w, uint32_t h, bool cut) {
    uint64_t dt = ns - t->ns;
    bool continuous = t->ns && frame == t->frame + 1 && t->w == w && t->h == h && !cut;
    *t = (FgTiming){frame, ns, w, h};
    return continuous && dt >= 1000000 && dt <= 50000000 ? dt / 2 : 0;
}
