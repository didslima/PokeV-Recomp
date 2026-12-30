// The even frame rate's steps (runtime/nvn/steady.c) against simulated places: see tools/test_steady.py
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../runtime/nvn/steady.h"
static uint64_t now, nxt; static Steady s; static int changes;
// secs of a place whose frames need ms (a little either way); clock: macOS's, slower after 20 s in time, found again after 3 s
static double run(double secs, double ms, int clock) {
    uint64_t end = now + (uint64_t)(secs * 1e9), start = now; double at = 0; int n = 0;
    while (now < end) {
        double t = (now - start) / 1e9, need = ms * (1 + 0.04 * sin(n * 1.7)) * 1e6;
        if (clock && t > 20 && t < 23) need = st_period(&s) * 1.1;
        now += (uint64_t)need;
        if (st_frame(&s, now, nxt, ms * 0.8e6)) changes++;
        uint64_t p = (uint64_t)st_period(&s);
        if (nxt > now && nxt - now <= p + 1000000) now = nxt; else if (nxt && now - nxt < p && nxt <= now) nxt += (now - nxt) / 16; else nxt = now;
        nxt += p;
        at += p, n++;
    }
    return 1e9 / (at / n);
}
static void load(void) { now += 900000000ull; }
static void check(const char *what, bool ok) { printf("%s %s (%.0f fps, %d changes)\n", ok ? "ok  " : "FAIL", what, 1e9 / st_period(&s), changes); if (!ok) exit(1); changes = 0; }
static double fps(void) { return round(1e9 / st_period(&s)); }
int main(void) {
    now = 1000000000ull; st_init(&s, 120);
    run(30, 12, 0); check("120 Hz, 12 ms a frame: 60", fps() == 60 && !changes);
    run(4, 21, 0); run(4, 21, 0); check("21 ms after 30 s held: 40 within 8 s", fps() == 40 && changes == 1);
    run(36, 21, 1); check("the GPU's clock lowered: stays at 40", fps() == 40 && !changes);
    run(20, 21, 0); check("60 tried once, back to 40", fps() == 40 && changes == 2);
    run(70, 21, 0); check("not again within 90 s", fps() == 40 && !changes);
    load(); run(10, 12, 0); check("a load, 12 ms: 60 at once", fps() == 60 && changes == 1);
    load(); run(3, 30, 0); check("a load, 30 ms: 30 within 3 s", fps() == 30 && changes == 1);
    run(0.3, 60, 0); run(4, 12, 0); check("a door (60 ms frames), 12 ms: 60", fps() == 60 && changes == 1);
    run(0.3, 60, 0); run(4, 21, 0); check("a door, 21 ms: 40 within 4 s", fps() == 40 && changes == 1);
    run(10, 21, 0); run(4, 9, 0); check("a door without a load, 9 ms: 60", fps() == 60 && changes == 1);
    run(0.3, 60, 0); run(12, 21, 0); check("21 ms again: 40", fps() == 40 && changes == 1);
    run(100, 14, 0); check("light again without a load: 60", fps() == 60 && changes == 1);
    run(600, 12, 0); check("ten minutes at 60", !changes);
    st_init(&s, 60); nxt = 0; run(5, 21, 0); check("60 Hz, 21 ms: 30", fps() == 30 && changes == 1);
    st_init(&s, 144); nxt = 0; run(5, 21, 0); check("144 Hz: off", s.vsync == 0 && !changes);
    st_init(&s, 240); nxt = 0; check("240 Hz: 60 ... 30", s.k[0] == 4 && s.k[s.tiers - 1] == 8);
}
