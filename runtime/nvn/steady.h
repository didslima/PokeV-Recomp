// An even frame rate below 60 fps (steady.c): objects.c present_pace asks for its period, vulkan/device.c reports when
// each image was shown.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ST_TIERS 6
typedef struct {
    double vsync;             // the display's refresh period, ns; 0: not a multiple of 60 Hz - off
    int k[ST_TIERS], tiers;   // vsyncs per image of each step: 60 fps first, 30 fps last
    int tier;
    int n, late, bad, held;   // this window's frames, those late; windows in a row not held / held
    int run;                  // frames over 45 ms in a row
    double sum;               // the window's frame times, ns
    uint64_t last, try_at, left_at;  // the last frame; when to try 60 fps again; when a step was last given up
    bool trying;              // (it is being tried)
    double wait;              // ns until the next try
    double gpu, gpu_slow;     // the GPU's time a frame, over ~8 and ~80 frames, ns
} Steady;

void st_init(Steady *s, double refresh_hz);
// A frame came to the pacer at now, due at next (0: none yet), its GPU time gpu_ns (0: not known). True: the step changed.
bool st_frame(Steady *s, uint64_t now, uint64_t next, double gpu_ns);
double st_period(const Steady *s);
