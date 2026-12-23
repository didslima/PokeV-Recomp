// The 60 fps mode's display queue. With FIFO presents (F1 > Frame pacing Smooth) a load or a hitch's catching up
// leaves finished images waiting in the display's queue, and they stay: the game makes images exactly as fast as the
// display takes them. A player's PC (RTX 4060, 60 Hz, 2026-12-23) had two in it all the time: 33 of the 76 ms from the
// controller to the screen. So, from when each image was ready (the GPU done with it) and when it was shown (the
// present waiter, device.c), the pacer's timer (objects.c present_pace) is moved:
// - A whole period left out, once, when even the shortest waits of the last 32 images measured are over a period and
//   (nearly) the target: the display shows the queued image meanwhile, nothing is seen of it.
// - Within a period, a hair later a frame, until the shortest waits are the target: the images then come just before
//   their vsync. Earlier, twice as fast, when they are under it.
// - The target is the room for a late image: a vsync that repeats an image makes it 2 ms longer, a steady minute
//   shorter again (4 - 12 ms). Three repeats close together (a place where the PC doesn't keep up): one image is let
//   wait in the queue for the next ~20 s, which hides such frames as before.
// - Only on a display that is a steady ~60 Hz grid of vsyncs: the spacing of the images shown, within 1 ms. A display
//   that shows an image as soon as it is ready (VRR) has no wait to steer: the timer moved 4 ms earlier and still no
//   wait of 3 ms turns it off until the next swapchain (or the game would run fast). So does one moved 25 ms earlier
//   that never found its target (a 120 Hz display has no wait over 8.3 ms). A place where the GPU's work grows as the
//   timer moves looks like neither: some of its images miss their vsync, and those wait most of a period.
// Tested against simulated displays by tools/test_queue60.py.
#include "queue60.h"

#include <math.h>
#include <string.h>

#define T_MIN 4e6
#define T_MAX 12e6
// (a period is left out up to this far short of the target after it: the late image that put one in the queue also made
// the target 2 ms longer, and steering a whole period away instead took ~5 s, at up to a period more latency)
#define SKIP_SHORT 3e6

void q60_init(Q60 *q) { memset(q, 0, sizeof *q); q->target = 6e6; }

static void forget(Q60 *q, int settle) { q->n = q->at = 0, q->settle = settle, q->early = 0; }

int q60_shown(Q60 *q, uint64_t id, uint64_t ready, uint64_t shown, int64_t *move) {
    *move = 0;
    if (q->off) return Q60_NONE;
    if (q->hold > 0) q->hold--;
    if (q->recent > 0) q->recent--;
    if (q->last_id && id > q->last_id && id - q->last_id <= 4 && shown > q->last_shown) {
        double v = (double)(shown - q->last_shown) / Q60_PERIOD, k = floor(v + 0.5);
        double e = fabs(v - k) * Q60_PERIOD;
        q->dev += (e - q->dev) / 32;
        int extra = (int)k - (int)(id - q->last_id);  // (vsyncs that repeated an image)
        if (k < 1 || e > 4e6 || extra > 6) q->good = 0;
        else if (q->good < 1000) q->good++;
        // (a load's come in bunches, and say nothing of how the place runs: none counts for ~5 s after a long one)
        if (extra >= 3 || !q->on) q->since = 0;
        else if (q->since < 100000) q->since++;
        if (q->on && extra > 0 && q->since > 200 && !q->settle) {
            q->target = fmin(q->target + 2e6, T_MAX);
            q->recent += 300;
            if (q->recent > 600) q->hold = 800, q->recent = 0;
        }
    } else q->good = 0;
    q->last_id = id, q->last_shown = shown;
    q->on = q->good >= 60 && q->dev < 1e6;
    if (!q->on) { forget(q, 0); return Q60_NONE; }
    if (q->settle > 0) { q->settle--; return Q60_NONE; }
    q->target = fmax(q->target - 2e6 / 3600, T_MIN);
    q->ring[q->at] = shown > ready ? (int64_t)(shown - ready) : 0, q->at = (q->at + 1) % 32;
    if (q->n < 32) { q->n++; return Q60_NONE; }
    int64_t a = INT64_MAX, b = INT64_MAX, most = 0;  // (the two shortest: one odd image doesn't steer)
    for (int i = 0; i < 32; i++) {
        if (q->ring[i] > most) most = q->ring[i];
        if (q->ring[i] < a) b = a, a = q->ring[i];
        else if (q->ring[i] < b) b = q->ring[i];
    }
    double room = Q60_PERIOD * (q->hold > 0), over = (double)b - q->target - room;
    if (over > Q60_PERIOD - SKIP_SHORT) {
        *move = (int64_t)Q60_PERIOD;
        forget(q, 6);
        return Q60_SKIP;
    }
    if (q->hold > 0 && over < 0) return Q60_NONE;  // (the next repeat brings the image to wait by itself)
    double m = over > 0 ? fmin(over * 0.02, 100e3) : fmax(over * 0.04, -150e3);
    if (m < 0) {
        q->early += (int64_t)-m - 30000;  // (30 us an image: following a display up to ~0.1% faster than 60 Hz)
        if (q->early < 0) q->early = 0;
        if ((q->early > 4000000 && most < 3000000) || q->early > 25000000) { q->off = true; return Q60_NONE; }
    } else q->early = 0;
    *move = (int64_t)m;
    return Q60_STEER;
}
