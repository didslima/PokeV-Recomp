#pragma once
#include <stdbool.h>
#include <stdint.h>
// The 60 fps mode's display queue (queue60.c)
typedef struct {
    int64_t ring[32];             // the last images' waits: ready -> shown, ns
    int n, at;
    double target;                // the wait aimed at, ns
    uint64_t last_id, last_shown;
    double dev;                   // how far the images' spacing is from whole 60 Hz vsyncs, ns, filtered
    int good;                     // images in a row on that grid
    int since;                    // images since the last load (a gap of 3 vsyncs or more), or the steering's start
    int settle;                   // images left out after a period left out
    int hold;                     // images for which the queue keeps an image
    int recent;                   // repeated vsyncs lately: + 300 each, - 1 an image
    int64_t early;                // how far the timer was moved earlier in a row, ns
    bool on, off;                 // steering; off: not a grid of vsyncs (VRR...), until the next swapchain
} Q60;
enum { Q60_NONE, Q60_STEER, Q60_SKIP };
#define Q60_PERIOD 16666667.0
void q60_init(Q60 *q);
int q60_shown(Q60 *q, uint64_t id, uint64_t ready, uint64_t shown, int64_t *move);  // move: ns later (< 0: earlier), a frame
