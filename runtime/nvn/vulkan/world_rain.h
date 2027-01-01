#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

static inline bool rain_program(uint64_t vs, uint64_t fs) {
    return (fs==0xd4516f7767db9a0cull &&
            (vs==0x1a47ce70fdf2106eull || vs==0x9c49fe804e027a5aull)) ||
           (fs==0xded95dd2a6299fa2ull && vs==0x0c21cfca022aa939ull);
}

// Particle draws come after opaque lighting. Only completed frames count,
// and several draws of the same effect in one frame count as one observation.
typedef struct {
    uint64_t frame;
    unsigned streak, missed;
    float amount;
} RainSurface;

static inline float rain_surface_step(RainSurface *s, uint64_t frame, uint64_t seen, bool indoors) {
    if (indoors || frame < s->frame || frame-s->frame > 90)
        *s=(RainSurface){0};
    if (indoors || frame==s->frame) return s->amount;
    if (frame-s->frame>1) s->streak=0;
    s->frame=frame;
    if (seen && seen==frame-1) {
        if (s->streak<3) s->streak++;
        s->missed=0;
        if (s->streak>=3) s->amount=fminf(1.f,s->amount+1.f/45.f);
    } else {
        s->streak=0;
        if (s->missed<6) s->missed++;
        else s->amount=fmaxf(0.f,s->amount-1.f/180.f);
    }
    return s->amount;
}

// Keep the chosen dry coverage as a floor. A zero rainy target opts out.
static inline float rain_coverage(float dry, float target, float amount) {
    return dry+(fmaxf(dry,target)-dry)*amount;
}
