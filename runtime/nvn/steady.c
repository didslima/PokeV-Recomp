// An even frame rate when 60 fps isn't held ("Drop to 30 fps when needed" on: fps60_lock off).
// A place that needs 20 ms a frame ran at ~45 fps on a 120 Hz display (M2 Pro, 2026-12-27): every image was there 17
// or 25 ms, in no order - a third of them off the beat, seen as constant micro stutter, though no frame was slow. So
// the pacer's period is a whole number of the display's vsyncs that this place holds: at 120 Hz 60, 40 or 30 fps, at
// 60 Hz 60 or 30, at 240 Hz 60, 48, 40, 34 or 30. The game's own clock follows the real frame time (framepace.c
// rt_pla_frame_dt_ns), so its speed stays right at each.
// - Slower: a third of a window's frames (half a second) came late, two windows in a row; as many steps as the window's
//   average frame needs. A step that was held for 10 s gets 6 s first: macOS lowers the GPU's clock when every frame
//   is in time for a while, until some just aren't, and only then finds the clock that does (the same place: 16 ms of
//   GPU time a frame, 21 half a minute later). Going slower at once made it lower the clock for that step too.
// - Faster: for the same reason the GPU's time a frame doesn't say what it could do. So 60 fps is tried again: after a
//   load or when the GPU's work drops at once (another place; nothing is seen of it), and every 45 s, a try that fails doubling that up to 6 min.
// Tested by tools/test_steady.py.
#include "steady.h"

#include <math.h>
#include <string.h>

#define P60 (1e9 / 60.0)
#define WINDOW_NS 500e6
#define LATE_NS 700000ull
#define LOAD_NS 300e6
#define TRY_MIN 45e9
#define TRY_MAX 360e9

void st_init(Steady *s, double hz) {
    memset(s, 0, sizeof *s);
    s->wait = TRY_MIN;
    if (hz < 55 || hz > 500) return;
    int m = (int)lround(hz / 60);
    if (fabs(hz / 60 - m) > 0.03 * m) return;  // (75, 144, 165 Hz: no whole number of vsyncs is 60 fps)
    s->vsync = 1e9 / hz;
    for (int k = m; k <= 2 * m && s->tiers < ST_TIERS; k++) s->k[s->tiers++] = k;
    if (s->k[s->tiers - 1] != 2 * m) s->k[s->tiers - 1] = 2 * m;
}

double st_period(const Steady *s) { return s->vsync ? s->k[s->tier] * s->vsync : P60; }

static void window(Steady *s) { s->n = s->late = 0, s->sum = 0; }

bool st_frame(Steady *s, uint64_t now, uint64_t next, double gpu) {
    if (!s->vsync) return false;
    double dt = s->last && now > s->last ? (double)(now - s->last) : 0;
    s->last = now;
    if (gpu > 0 && gpu < 100e6) {
        if (!s->gpu_slow) s->gpu = s->gpu_slow = gpu;
        s->gpu += (gpu - s->gpu) / 8, s->gpu_slow += (gpu - s->gpu_slow) / 80;
    }
    // (much less to draw all at once: through a door, whose load may take no frame long)
    bool light = s->tier && s->gpu < 0.62 * s->gpu_slow && now > s->left_at + 8000000000ull;
    s->run = dt > 45e6 ? s->run + 1 : 0;
    bool load = dt > LOAD_NS || s->run == 4 || light;  // (going through a door is four or five frames of ~60 ms)
    if (!dt || !next || dt > 80e6 || load) {  // (a hitch says nothing of how the place runs)
        window(s);
        if (!load) return false;
        s->bad = s->held = 0, s->wait = TRY_MIN, s->trying = true, s->gpu_slow = s->gpu;  // (its first second is still busy with it)
        if (!s->tier) return false;
        s->tier = 0;
        return true;
    }
    s->n++, s->sum += dt;
    if (now > next + LATE_NS) s->late++;
    if (s->sum < WINDOW_NS) return false;
    double avg = s->sum / s->n;
    bool slow = s->late * 3 >= s->n;
    window(s);
    if (!slow) {
        // (a held second makes good a slow one: the 6 s are of a step that doesn't come back)
        s->bad = s->bad > 1 ? s->bad - 2 : 0;
        if (++s->held > 20 && s->trying) s->trying = false, s->wait = TRY_MIN;
        if (!s->tier || s->bad || now < s->try_at) return false;
        s->tier = 0, s->held = 0, s->trying = true;
        return true;
    }
    if (++s->bad < (s->held >= 20 ? 12 : s->trying ? 4 : 2) || s->tier == s->tiers - 1) return false;
    if (s->trying) s->wait = fmin(s->wait * 2, TRY_MAX);
    s->trying = false, s->bad = s->held = 0, s->left_at = now, s->try_at = now + (uint64_t)s->wait;
    s->tier++;
    while (s->tier < s->tiers - 1 && avg > st_period(s) * 1.1) s->tier++;  // (a load's frames in the window: not yet)
    return true;
}
