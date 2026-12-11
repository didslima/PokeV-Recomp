// The stuck-game watch's decision (vulkan/device.c hang_watch), apart from its thread, window and log: given the
// frames shown so far, the time, and whether the window is minimized or the game is quitting, is the game stuck, or
// has it come back? Header-only and backend-free, so tools/test_hang_watch.py runs it against simulated frames.
//
// Quitting is rq_stopping() (rqueue.c; set by rq_stop, the first thing backend_quit does - on the window's close
// and on exit() from any thread, before the render thread stops, so before the last frame): from then on no frames are
// shown on purpose, and the pipeline cache's save, the GPU's idling and exit()'s handlers can take longer than the
// limit (a report: 220 MB of cache) without the game being stuck. Like a minimized window, it restarts the
// count at every poll, quietly: nothing is said about a stall that ended in a quit.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t frames;  // the frames shown at the last poll
    uint64_t since;   // ns: when they last changed (or the watch last had a reason not to count)
    bool told;        // the stall is said already (once per stall)
} HangWatch;

typedef enum { HANG_NONE, HANG_STUCK, HANG_RESUMED } HangEvent;

// One poll. limit_ns: how long without a frame is "stuck". away: the window is minimized. quitting: rq_stopping().
// HANG_STUCK: say it (once per stall; *quiet_ns the time without a frame); HANG_RESUMED: frames are back after a
// stall that was said (*quiet_ns its length).
static inline HangEvent hang_watch_poll(HangWatch *w, uint64_t frames, uint64_t now, uint64_t limit_ns, bool away,
                                        bool quitting, uint64_t *quiet_ns) {
    *quiet_ns = now - w->since;
    if (quitting) {  // (no frames from here on, said nothing: the quit's own time is not a stall)
        w->frames = frames, w->since = now, w->told = false;
        return HANG_NONE;
    }
    if (frames != w->frames || away) {
        HangEvent e = w->told ? HANG_RESUMED : HANG_NONE;
        w->frames = frames, w->since = now, w->told = false;
        return e;
    }
    if (w->told || *quiet_ns < limit_ns) return HANG_NONE;
    w->told = true;
    return HANG_STUCK;
}
