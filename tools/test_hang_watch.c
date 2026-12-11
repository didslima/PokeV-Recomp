// The stuck-game watch's decision (runtime/nvn/hang_watch.h) against simulated frames, and on real threads: no
// window, no GPU. Build + run: tools/test_hang_watch.py (exits non-zero on a failed check).
// - gameplay: frames stopped for the limit say "stuck" once, frames coming back say so, a stall shorter than the limit
//   is quiet, a new stall is said again;
// - minimized: never stuck, however long, and the count starts over when the window is back;
// - quitting (rq_stopping): no stuck, before or after the limit, and a stall said before the quit is not "resumed";
//   a stall that begins after the quit is quiet too;
// - races: the watch's poller on a thread, the quit flag (an atomic, as rq_stopping's) set by another while a poll is
//   in flight: no poll after the quit says stuck, and a stall without a quit is still said, once.
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../runtime/nvn/hang_watch.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAILED %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SEC_NS 1000000000ull
#define LIMIT (20 * SEC_NS)

// one poll a second, as the watch does
typedef struct { HangWatch w; uint64_t t, frames; } Sim;
static void sim_init(Sim *s) { s->w = (HangWatch){0, 0, false}; s->t = 0; s->frames = 0; }
static HangEvent poll(Sim *s, bool away, bool quitting) {
    uint64_t q;
    s->t += SEC_NS;
    return hang_watch_poll(&s->w, s->frames, s->t, LIMIT, away, quitting, &q);
}
// n polls with the frames as they are; the events counted
static void run(Sim *s, int n, bool away, bool quitting, int *stuck, int *resumed) {
    for (int i = 0; i < n; i++) {
        HangEvent e = poll(s, away, quitting);
        if (e == HANG_STUCK) ++*stuck;
        if (e == HANG_RESUMED) ++*resumed;
    }
}

static void gameplay(void) {
    Sim s;
    int stuck = 0, resumed = 0;
    sim_init(&s);
    for (int i = 0; i < 60; i++) { s.frames += 60; run(&s, 1, false, false, &stuck, &resumed); }
    CHECK(!stuck && !resumed, "frames every second: stuck %d resumed %d", stuck, resumed);
    run(&s, 19, false, false, &stuck, &resumed);  // 19 s without a frame: under the limit
    CHECK(!stuck, "19 s stall said stuck");
    run(&s, 1, false, false, &stuck, &resumed);  // the 20th second
    CHECK(stuck == 1, "20 s stall: stuck %d (want 1)", stuck);
    run(&s, 100, false, false, &stuck, &resumed);  // the same stall goes on: said once
    CHECK(stuck == 1 && !resumed, "one stall said %d times, resumed %d", stuck, resumed);
    s.frames++;
    run(&s, 1, false, false, &stuck, &resumed);
    CHECK(resumed == 1, "frames back: resumed %d (want 1)", resumed);
    run(&s, 25, false, false, &stuck, &resumed);  // another stall: said again
    CHECK(stuck == 2, "a second stall: stuck %d (want 2)", stuck);
    // a stall shorter than the limit that ends: nothing
    sim_init(&s), stuck = resumed = 0;
    s.frames = 1;
    run(&s, 1, false, false, &stuck, &resumed);
    run(&s, 10, false, false, &stuck, &resumed);  // 10 s without a frame, then frames again every second
    for (int i = 0; i < 30; i++) { s.frames++; run(&s, 1, false, false, &stuck, &resumed); }
    CHECK(!stuck && !resumed, "short stall: stuck %d resumed %d", stuck, resumed);
}

static void minimized(void) {
    Sim s;
    int stuck = 0, resumed = 0;
    sim_init(&s);
    s.frames = 5;
    run(&s, 1, false, false, &stuck, &resumed);
    run(&s, 600, true, false, &stuck, &resumed);  // minimized for ten minutes with no frames
    CHECK(!stuck && !resumed, "minimized: stuck %d resumed %d", stuck, resumed);
    run(&s, 19, false, false, &stuck, &resumed);  // back: the count starts from the restore
    CHECK(!stuck, "said stuck 19 s after a restore");
    run(&s, 1, false, false, &stuck, &resumed);
    CHECK(stuck == 1, "stuck after the restore + 20 s: %d (want 1)", stuck);
    // minimized while stuck: the stall is over (as before: the old code said "frames again" for it)
    run(&s, 1, true, false, &stuck, &resumed);
    CHECK(resumed == 1, "minimized after a said stall: resumed %d (want 1)", resumed);
}

static void quitting(void) {
    Sim s;
    int stuck = 0, resumed = 0;
    sim_init(&s);
    s.frames = 100;
    run(&s, 1, false, false, &stuck, &resumed);
    run(&s, 2, false, false, &stuck, &resumed);  // the last frames, then the quit: no more frames, a long shutdown
    run(&s, 300, false, true, &stuck, &resumed);
    CHECK(!stuck && !resumed, "quit: stuck %d resumed %d (want none: the report's 20 s shutdown)", stuck, resumed);
    // a stall that nearly reached the limit, then the quit: the quit's time does not add up
    sim_init(&s), stuck = resumed = 0;
    s.frames = 7;
    run(&s, 1, false, false, &stuck, &resumed);
    run(&s, 18, false, false, &stuck, &resumed);
    run(&s, 100, false, true, &stuck, &resumed);
    CHECK(!stuck, "18 s + a quit said stuck");
    // a stall said before the quit stays said, and the quit is not "frames again"
    sim_init(&s), stuck = resumed = 0;
    s.frames = 7;
    run(&s, 1, false, false, &stuck, &resumed);
    run(&s, 25, false, false, &stuck, &resumed);
    CHECK(stuck == 1, "stall before the quit: stuck %d (want 1)", stuck);
    run(&s, 100, false, true, &stuck, &resumed);
    CHECK(stuck == 1 && !resumed, "quit after a said stall: stuck %d resumed %d", stuck, resumed);
    // quitting and minimized together: quiet
    run(&s, 100, true, true, &stuck, &resumed);
    CHECK(stuck == 1 && !resumed, "quit + minimized: stuck %d resumed %d", stuck, resumed);
}

// ---- real threads
// The watch's poller on its own thread, the game's side (frames, the quit flag: an atomic like rq_stopping's) on
// another. Time is the fake clock, a second a poll, and the polls are granted one at a time by the game thread, so
// what is raced is each poll's reads of the frames and the flag against the game's writes - never real time, never a
// sleep. The flag is set while a poll is in flight; whatever the interleaving, no poll after the quit may say stuck,
// and the same run without the quit must say it exactly once.
#ifdef _WIN32
#include <windows.h>
static void yield_cpu(void) { SwitchToThread(); }
#else
#include <sched.h>
static void yield_cpu(void) { sched_yield(); }
#endif
static _Atomic uint64_t frames;
static atomic_bool quit_flag;
static atomic_int grants, polled, said, said_after_quit, stop;

static void *poller(void *arg) {
    (void)arg;
    HangWatch w = {0, 0, false};
    uint64_t t = 0, q;
    int n = 0;
    for (;;) {
        while (atomic_load(&grants) <= n) {
            if (atomic_load(&stop)) return NULL;
            yield_cpu();
        }
        t += SEC_NS;
        uint64_t f = atomic_load(&frames);
        bool quitting = atomic_load(&quit_flag);  // (after the frames, as hang_watch() reads it)
        if (hang_watch_poll(&w, f, t, LIMIT, false, quitting, &q) == HANG_STUCK) {
            atomic_fetch_add(&said, 1);
            if (quitting) atomic_fetch_add(&said_after_quit, 1);
        }
        n++;
        atomic_store(&polled, n);
    }
}
static void one_poll(int n) {  // grant poll n (1-based) and wait for it
    atomic_store(&grants, n);
    for (long spins = 0; atomic_load(&polled) < n; spins++) {
        if (spins > 2000000000L) { printf("FAILED: the poller did not answer poll %d\n", n); exit(1); }
        yield_cpu();
    }
}
// frames for 50 polls, then none for 40 polls (a stall of 40 s); with_quit: the flag is set at the 4th poll of the stall
static void race(bool with_quit) {
    atomic_store(&frames, 0), atomic_store(&quit_flag, false), atomic_store(&grants, 0), atomic_store(&polled, 0);
    atomic_store(&said, 0), atomic_store(&said_after_quit, 0), atomic_store(&stop, 0);
    pthread_t p;
    pthread_create(&p, NULL, poller, NULL);
    int n = 0;
    for (int i = 0; i < 50; i++) { atomic_fetch_add(&frames, 1); one_poll(++n); }
    CHECK(atomic_load(&said) == 0, "frames every poll said stuck");
    for (int i = 0; i < 40; i++) {
        atomic_store(&grants, n + 1);  // (the poll starts...)
        if (with_quit && i == 3) atomic_store(&quit_flag, true);  // (...while the quit is made)
        for (long spins = 0; atomic_load(&polled) < n + 1; spins++) {
            if (spins > 2000000000L) { printf("FAILED: the poller did not answer\n"); exit(1); }
            yield_cpu();
        }
        n++;
    }
    atomic_store(&stop, 1);
    pthread_join(p, NULL);
    if (with_quit) CHECK(atomic_load(&said) == 0, "a stall that ended in a quit said stuck %d times", atomic_load(&said));
    else CHECK(atomic_load(&said) == 1, "a real stall said stuck %d times (want 1)", atomic_load(&said));
}

static void races(void) {
    for (int round = 0; round < 300; round++) race(true);
    for (int round = 0; round < 50; round++) race(false);
}

int main(void) {
    gameplay();
    minimized();
    quitting();
    races();
    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("hang watch: all checks passed\n");
    return 0;
}
