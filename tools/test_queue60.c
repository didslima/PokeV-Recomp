// The 60 fps display queue's steering (runtime/nvn/queue60.c) against simulated displays: the pacer (objects.c
// present_pace), an image ready some ms after its present, a FIFO display queue of a 3-image swapchain, and the present
// waiter's one slot (an image handed over while it waits for another replaces the one there).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../runtime/nvn/queue60.h"

typedef struct { const char *name; double hz, jitter; int late_every, queued; double grow; bool vrr, steer; double max_wait; int max_repeats; bool want_off; } Case;
static const Case cases[] = {
    {"60 Hz, two images queued", 60, 1.0, 0, 2, 0, false, true, 11, 1, false},
    {"59.94 Hz, two images queued", 59.94, 1.0, 0, 2, 0, false, true, 11, 1, false},
    {"60.05 Hz (the display faster)", 60.05, 1.0, 0, 1, 0, false, true, 11, 1, false},
    {"60 Hz, uneven GPU times", 60, 3.0, 0, 2, 0, false, true, 16, 6, false},
    {"60 Hz, a 12 ms late image every 10 s", 60, 1.0, 600, 2, 0, false, true, 20, 26, false},
    {"60 Hz, a 12 ms late image every 30 s", 60, 1.0, 1800, 2, 0, false, true, 11.4, 8, false},
    {"60 Hz, a 12 ms late image every 0.5 s", 60, 1.0, 30, 2, 0, false, true, 34, 120, false},
    {"VRR", 60, 0.5, 0, 0, 0, true, true, 2, 9999, true},
    {"60 Hz, the GPU's work growing and shrinking", 60, 1.0, 0, 2, 8, false, true, 15, 12, false},
    {"120 Hz", 120, 1.0, 0, 0, 0, false, true, 8.4, 9999, false},
    {"120 Hz, a late image every 5 s", 120, 1.0, 300, 0, 0, false, true, 8.4, 9999, false},
    {"144 Hz", 144, 1.0, 0, 0, 0, false, true, 8, 9999, false},
    {"60 Hz, no steering (as before)", 60, 1.0, 0, 2, 0, false, false, 50, 1, false},
};
static uint32_t seed = 12345;
static double rnd(void) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; }

int main(int argc, char **argv) {
    int n = sizeof cases / sizeof *cases;
    if (argc < 2) { printf("%d\n", n); return 0; }
    const Case *c = &cases[atoi(argv[1])];
    Q60 q;
    q60_init(&q);
    double T = 1e9 / c->hz, next = 1e9, last_shown = 0, waiter_free = 0, move = 0;
    double shown_at[4] = {0};
    int frames = 60 * 180, repeats = 0, skips = 0, meas = 0;
    double sum = 0, begin = 0, end = 0;
    struct { bool on; uint64_t id; double ready, shown; } slot = {0}, cur = {0};
    double now = next;
    for (int f = 1; f <= frames; f++) {
        now = next + move, next = now + (f <= c->queued ? 1000 : 16666667.0), move = 0;  // (this present; the timer's moves since; a load's catching up first)
        double ready = now + 20e6 + (rnd() + rnd() - 1) * c->jitter * 1e6;
        ready += c->grow * 1e6 * (0.5 + 0.5 * sin(f / 240.0));  // (up and down within 25 s: 0.03 ms an image)
        if (c->late_every && f % c->late_every == 0) ready += 12e6;
        double blocked = shown_at[(f + 1) & 3];                       // (3 images: this one's is free when the one 3 before went)
        if (f > 3 && ready < blocked) ready = blocked;
        double s = ready > last_shown ? ready : last_shown + 1;
        s = c->vrr ? fmax(ready + 0.3e6, last_shown + 6.9e6) : ceil(s / T + (s <= last_shown ? 1e-9 : 0)) * T;
        if (!c->vrr && s <= last_shown + T * 0.5) s = last_shown + T;
        if (f > 1200 && last_shown && s - last_shown > 16666667 * 1.5) repeats++;
        // the present waiter: done with an image when it is shown, then takes the slot's
        while (cur.on && cur.shown <= now) {
            int64_t mv;
            int r = c->steer ? q60_shown(&q, cur.id, (uint64_t)cur.ready, (uint64_t)cur.shown, &mv) : Q60_NONE;
            if (r != Q60_NONE) move += mv;
            if (r == Q60_SKIP) skips++;
            waiter_free = cur.shown;
            cur = slot, slot.on = false;
        }
        (void)waiter_free;
        if (!cur.on) cur.on = true, cur.id = f, cur.ready = ready, cur.shown = s;
        else slot.on = true, slot.id = f, slot.ready = ready, slot.shown = s;
        if (f > 3600) sum += s - ready, meas++;
        if (f == 3600) begin = now;
        end = now;
        shown_at[f & 3] = s, last_shown = s;
    }
    double wait = sum / meas / 1e6, rate = (frames - 3600) / ((end - begin) / 1e9);
    bool ok = wait <= c->max_wait && repeats <= c->max_repeats && q.off == c->want_off && fabs(rate - (c->vrr || c->hz > 61 ? 60 : c->hz)) < 0.12;
    printf("%-40s wait %5.1f ms, %3d repeated, %2d periods left out, %.3f fps, target %4.1f%s: %s\n", c->name, wait, repeats, skips, rate,
           q.target / 1e6, q.off ? ", off" : "", ok ? "ok" : "FAILED");
    return !ok;
}
